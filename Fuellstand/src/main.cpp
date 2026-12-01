#include <Arduino.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include "driver/gpio.h"
#include "pinout.h"
#include "config.h"
#include "pump.h"
#include "notify.h"
#include "web.h"
#include "cyclelog.h"
#include "masterlink.h"

// ========== Pumpe beim Start sofort aus ==========
// Die Pumpen-Pins liegen inzwischen auf GPIO3/10 (die urspruenglichen GPIO6/7 sind JTAG-Pins
// mit Pull-ups nach dem Reset, die Pumpe lief dort beim Booten kurz an). Trotzdem so frueh wie
// moeglich aktiv auf LOW: ein globaler Konstruktor laeuft beim Firmware-Start noch vor setup()
// (vor Serial, WLAN, Einstellungen) -- bis dahin sind die Pins sonst nur offene Eingaenge.
__attribute__((constructor)) static void pumpPinsOffEarly() {
    const gpio_num_t pins[] = {(gpio_num_t)PUMP_IN1_PIN, (gpio_num_t)PUMP_IN2_PIN};
    for (gpio_num_t p : pins) {
        gpio_reset_pin(p);   // JTAG-Funktion und Pull-up weg
        gpio_set_direction(p, GPIO_MODE_OUTPUT);
        gpio_set_level(p, 0);
    }
}

// ========== WLAN ==========
// Nicht blockierend, als kleine Zustandsmaschine in wifiLoop() -- die Pumpensteuerung in loop()
// laeuft immer weiter, auch waehrend des Verbindungsaufbaus.
//   CONNECTING -- Client-Verbindung zum Router laeuft (max. WIFI_CONNECT_TIMEOUT_MS)
//   ONLINE     -- verbunden; bei kurzen Aussetzern reconnectet der Core selbst
//   FALLBACK   -- Router nicht erreichbar: Hotspot AP_SSID an, Client-Suche RUHT. Der ESP32 hat
//                 nur ein Funkteil -- sucht der Client-Teil dauernd nach dem Router, springt er
//                 ueber alle Kanaele und der eigene Hotspot ist praktisch nicht erreichbar (Geraet
//                 wirkt "haengend"). Deshalb nur alle WIFI_RETRY_INTERVAL_MS ein kurzer Versuch,
//                 und nur, wenn gerade niemand mit dem Hotspot verbunden ist.
//   AP_ONLY    -- noch kein WLAN gespeichert
#define WIFI_CONNECT_TIMEOUT_MS   12000UL   // pro Sendeleistungsstufe
#define WIFI_LOST_FALLBACK_MS     60000UL   // so lange Verbindung weg -> Hotspot an
#define WIFI_RETRY_INTERVAL_MS   300000UL   // im Hotspot-Betrieb alle 5 min Router erneut versuchen
#define WIFI_STABLE_AP_OFF_MS    120000UL   // so lange stabil verbunden -> Hotspot aus

// ESP32-C3 Super Mini: die Antenne ist schlecht angepasst -- bei voller Sendeleistung (20 dBm)
// verzerrt das Signal oft so stark, dass der Router die Anmeldung nicht annimmt, der eigene
// Hotspot nicht in der WLAN-Liste erscheint und der schwache 3,3-V-Regler beim Senden einbricht
// (Reset). Zu wenig Leistung reicht dagegen bei groesserem Abstand nicht: schon die Suche nach
// dem Router sendet Anfragen, die er dann nicht hoert ("SSID nicht gefunden").
// Daher dynamisch: niedrig anfangen, pro gescheitertem Versuch eine Stufe hoeher, die
// erfolgreiche Stufe merken (beim naechsten Start zuerst). Muss nach jedem WiFi.mode() neu
// gesetzt werden.
static const wifi_power_t TX_LEVELS[] = {
    WIFI_POWER_8_5dBm, WIFI_POWER_11dBm, WIFI_POWER_13dBm,
    WIFI_POWER_15dBm,  WIFI_POWER_17dBm, WIFI_POWER_19_5dBm };
static const char* TX_NAMES[] = { "8,5", "11", "13", "15", "17", "19,5" };
#define TX_LEVEL_COUNT (sizeof(TX_LEVELS) / sizeof(TX_LEVELS[0]))

static uint8_t txLevel = 0;   // aktuelle Stufe
static uint8_t txTried = 0;   // in der laufenden Runde schon probierte Stufen

static void applyTxPower() {
    WiFi.setTxPower(TX_LEVELS[txLevel]);
}

static const char* wifiStatusText(wl_status_t s) {
    switch (s) {
    case WL_NO_SSID_AVAIL:  return "SSID nicht gefunden (Name falsch / zu weit weg / 5-GHz-Netz?)";
    case WL_CONNECT_FAILED: return "Anmeldung fehlgeschlagen (Passwort falsch?)";
    case WL_CONNECTION_LOST: return "Verbindung verloren";
    case WL_DISCONNECTED:   return "keine Verbindung (Timeout)";
    case WL_IDLE_STATUS:    return "keine Antwort";
    default:                return "unbekannt";
    }
}

enum WifiState { WS_AP_ONLY, WS_CONNECTING, WS_ONLINE, WS_FALLBACK };

static WifiState wifiState      = WS_AP_ONLY;
static uint32_t  wifiStateSince = 0;
static uint32_t  lastRetryMs    = 0;
static uint32_t  stableSince    = 0;   // ONLINE: seit wann ununterbrochen verbunden (0 = gerade nicht)
static uint32_t  lostSince      = 0;   // ONLINE: seit wann Verbindung weg (0 = verbunden)
static bool      apActive       = false;
static bool      mdnsStarted    = false;

static void setWifiState(WifiState s) {
    wifiState      = s;
    wifiStateSince = millis();
    stableSince    = 0;
    lostSince      = 0;
}

static void startAP() {
    if (apActive) return;
    WiFi.mode(wifiCreds.ssid[0] ? WIFI_AP_STA : WIFI_AP);
    WiFi.softAP(AP_SSID, AP_PASSWORD);
    applyTxPower();
    apActive = true;
    Serial.printf("[WiFi] Hotspot %s aktiv: http://%s\n", AP_SSID, WiFi.softAPIP().toString().c_str());
}

static void stopAP() {
    if (!apActive) return;
    WiFi.softAPdisconnect(true);
    WiFi.mode(WIFI_STA);
    applyTxPower();
    apActive = false;
    Serial.println("[WiFi] Hotspot aus (Router-Verbindung stabil)");
}

// Startet einen Verbindungsversuch zum Router mit der aktuellen Stufe -- kehrt sofort zurueck.
// newRound = neue Runde ueber alle Stufen (Start, Retry aus dem Hotspot-Betrieb).
static void startConnect(bool newRound) {
    if (newRound) txTried = 0;
    if (!apActive) WiFi.mode(WIFI_STA);
    applyTxPower();
    WiFi.setAutoReconnect(true);
    WiFi.begin(wifiCreds.ssid, wifiCreds.password);
    applyTxPower();   // manche Core-Versionen setzen sie in begin() zurueck
    Serial.printf("[WiFi] Verbinde mit %s (Sendeleistung %s dBm) ...\n", wifiCreds.ssid, TX_NAMES[txLevel]);
    setWifiState(WS_CONNECTING);
}

// Client-Teil ruhen lassen, damit der Hotspot stabil erreichbar bleibt.
static void enterFallback(const char* why) {
    Serial.printf("[WiFi] Router nicht erreichbar (%s) -- Hotspot, neuer Versuch in %lu min\n",
                  why, WIFI_RETRY_INTERVAL_MS / 60000UL);
    WiFi.setAutoReconnect(false);
    WiFi.disconnect(false, false);   // nur Client trennen, gespeicherte Daten bleiben
    startAP();
    lastRetryMs = millis();
    setWifiState(WS_FALLBACK);
}

static void wifiBegin() {
    WiFi.setHostname(HOSTNAME);
    if (wifiCreds.ssid[0] == 0) {
        Serial.println("[WiFi] Kein WLAN gespeichert");
        startAP();
        setWifiState(WS_AP_ONLY);
        return;
    }
    txLevel = loadTxLevel();
    if (txLevel >= TX_LEVEL_COUNT) txLevel = 0;
    startConnect(true);
}

static void wifiLoop() {
    uint32_t now       = millis();
    bool     connected = WiFi.status() == WL_CONNECTED;

    if (connected && !mdnsStarted) {
        mdnsStarted = MDNS.begin(HOSTNAME);
        if (mdnsStarted) MDNS.addService("http", "tcp", 80);
    }

    switch (wifiState) {
    case WS_AP_ONLY:
        break;

    case WS_CONNECTING:
        if (connected) {
            Serial.printf("[WiFi] Verbunden: %s (Empfang %d dBm, Sendeleistung %s dBm)\n",
                          WiFi.localIP().toString().c_str(), WiFi.RSSI(), TX_NAMES[txLevel]);
            if (txLevel != loadTxLevel()) saveTxLevel(txLevel);   // beim naechsten Start zuerst
            setWifiState(WS_ONLINE);
        } else if (now - wifiStateSince > WIFI_CONNECT_TIMEOUT_MS) {
            Serial.printf("[WiFi] Kein Erfolg mit %s dBm: %s\n", TX_NAMES[txLevel], wifiStatusText(WiFi.status()));
            if (++txTried < TX_LEVEL_COUNT) {
                txLevel = (txLevel + 1) % TX_LEVEL_COUNT;   // naechste Stufe, nach 19,5 wieder 8,5
                WiFi.disconnect(false, false);
                startConnect(false);
            } else {
                enterFallback("alle Sendeleistungsstufen probiert");
            }
        }
        break;

    case WS_ONLINE:
        // Kurze Aussetzer ueberbrueckt der Core per Auto-Reconnect; erst nach
        // WIFI_LOST_FALLBACK_MS ohne Verbindung geht der Hotspot an.
        if (connected) {
            lostSince = 0;
            if (stableSince == 0) stableSince = now;
            if (apActive && now - stableSince > WIFI_STABLE_AP_OFF_MS) stopAP();
        } else {
            stableSince = 0;
            if (lostSince == 0) {
                lostSince = now;
                Serial.println("[WiFi] Verbindung verloren -- warte auf Reconnect");
            }
            if (now - lostSince > WIFI_LOST_FALLBACK_MS) enterFallback("Verbindung verloren");
        }
        break;

    case WS_FALLBACK:
        // Niemand am Hotspot und Intervall um -> kurzer Versuch (Hotspot bleibt dabei an)
        if (now - lastRetryMs > WIFI_RETRY_INTERVAL_MS && WiFi.softAPgetStationNum() == 0) {
            lastRetryMs = now;
            startConnect(true);
        }
        break;
    }
}

void setup() {
    Serial.begin(115200);
    delay(300);
    Serial.printf("\n[MAIN] Fuellstand %s startet...\n", FW_VERSION);

    loadAll();
    cyclelog_begin();   // Log + NTP (Uhrzeit kommt, sobald das WLAN steht)
    masterlink_begin(); // Zyklen an die Aeroponik-Steuerung melden
    pump_begin();     // vor dem WLAN: Pumpe soll auch ohne Netz sofort arbeiten
    notify_begin();
    wifiBegin();      // kehrt sofort zurueck, Verbindung baut sich in wifiLoop() auf
    web_begin();
    notify("Gestartet (Firmware " FW_VERSION ")");
}

void loop() {
    pump_loop();
    web_loop();
    wifiLoop();
    masterlink_loop(pump_state() == PS_IDLE || pump_state() == PS_LOCKED);
    delay(2);
}
