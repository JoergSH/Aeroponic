// Entfeuchter -- ESP32-C3 Super Mini statt des Midea-WLAN-Dongles (EU-SK105)
//
// Der Entfeuchter spricht ueber die USB-A-Buchse an seinem Kabel (kein echtes USB!) UART 9600 8N1
// mit 5-V-Pegeln -- Anschluss ueber einen Pegelwandler, siehe README.md und pinout.h.
// Steuerquellen: Hand/Netzwerk (Web, HTTP-API, MQTT/Home Assistant), Aeroponik-Steuerung (ESP-NOW),
// Steuereingang (Schaltsignal oder 0-10 V).
//
// Serielle Befehle (115200 Baud, mit Enter): Q abfragen, R Rohdaten an/aus, AN, AUS,
// H<35..85>, F<40|60|80>, M<1..4>, INFO. BOOT-Taster 3 s = ESP-NOW-Kopplung loesen.

#include <Arduino.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include <esp_task_wdt.h>
#include "pinout.h"
#include "config.h"
#include "dehum.h"
#include "input.h"
#include "control.h"
#include "masterlink.h"
#include "mqtt.h"
#include "notify.h"
#include "web.h"

#define WDT_TIMEOUT_MS 30000
#define UNPAIR_HOLD_MS 3000

// ========== WLAN ==========
// Nicht blockierend, als kleine Zustandsmaschine in wifiLoop() -- die Geraetesteuerung in loop()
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

//   ESPNOW     -- kein WLAN gespeichert, Steuerquelle Aeroponik-Steuerung: kein Hotspot, damit die
//                 Funkeinheit frei die Kanaele nach der Steuerung absuchen kann. Hotspot erst, wenn
//                 die Suche ohne Kopplung abgelaufen ist (masterlink) oder per BOOT-Taster.
enum WifiState { WS_AP_ONLY, WS_CONNECTING, WS_ONLINE, WS_FALLBACK, WS_ESPNOW };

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
    // STA-Teil bleibt fuer ESP-NOW bzw. den Router-Client erhalten
    WiFi.mode(wifiCreds.ssid[0] || settings.source == SRC_MASTER ? WIFI_AP_STA : WIFI_AP);
    // Mit ESP-NOW: Hotspot auf dem Kanal der Steuerung, sonst waere sie nicht erreichbar
    uint8_t ch = masterlink_channel();
    WiFi.softAP(AP_SSID, AP_PASSWORD, ch >= 1 && ch <= 13 ? ch : 1);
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
        if (settings.source == SRC_MASTER) {
            Serial.printf("[WiFi] Kein WLAN gespeichert -- erst Kopplung mit der Steuerung, Hotspot nur, wenn "
                          "sie nach %lu min nicht klappt (oder BOOT kurz druecken)\n", MASTERLINK_SEARCH_MS / 60000UL);
            WiFi.mode(WIFI_STA);
            applyTxPower();
            setWifiState(WS_ESPNOW);
            return;
        }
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

    case WS_ESPNOW:
        if (masterlink_search_stopped()) {
            Serial.println("[WiFi] keine Kopplung mit einer Steuerung -- Hotspot zum Einrichten");
            startAP();
            setWifiState(WS_AP_ONLY);
        }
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

// ========== Serielle Konsole ==========
static void runCommand(String c) {
    c.trim(); c.toUpperCase();
    if (!c.length()) return;
    const DehumState& s = dehum_state();
    if (c == "Q") { dehum_query_now(); return; }
    if (c == "R") { dehum_set_raw(!dehum_raw()); Serial.printf("Rohdaten %s\n", dehum_raw() ? "an" : "aus"); return; }
    if (c == "INFO") {
        Serial.printf("[INFO] FW %s | Quelle: %s | UART %s | Eingang %.2f V | MQTT %s | ESP-NOW %s Node %u Kanal %u%s\n",
                      FW_VERSION, sourceName(settings.source), s.uart_ok ? "ok" : "keine Antwort",
                      input_mv() / 1000.0f, mqtt_status(),
                      masterlink_active() ? (masterlink_online() ? "online" : "sucht") : "aus",
                      masterlink_node_id(), masterlink_channel(), masterlink_fallback() ? " NOTBETRIEB" : "");
        return;
    }
    if (!s.valid) { Serial.println("Noch kein Status vom Geraet"); return; }
    // Handbefehle zum Testen -- eine aktive Steuerquelle stellt ihre Vorgabe wieder her
    bool on = s.on; uint8_t mode = s.mode, fan = s.fan, soll = s.soll;
    if (c == "AN") on = true;
    else if (c == "AUS") on = false;
    else if (c[0] == 'H') soll = constrain(c.substring(1).toInt(), 35, 85);
    else if (c[0] == 'F') fan = normFan(c.substring(1).toInt());
    else if (c[0] == 'M') mode = constrain(c.substring(1).toInt(), 1, 4);
    else { Serial.println("Befehle: Q R AN AUS H<35..85> F<40|60|80> M<1..4> INFO"); return; }
    dehum_set(on, mode, fan, soll);
}

static void handleSerial() {
    static String line;
    while (Serial.available()) {
        char c = Serial.read();
        if (c == '\n' || c == '\r') { runCommand(line); line = ""; }
        else if (line.length() < 24) line += c;
    }
}

// BOOT kurz: Hotspot einschalten (z. B. gekoppelt ohne WLAN -- sonst ist die Weboberflaeche nicht
// erreichbar). BOOT 3 s: ESP-NOW-Kopplung loesen.
static void handleBootButton() {
    static uint32_t pressedSince = 0;
    static bool     done = false;
    static bool     wasPressed = false;
    bool pressed = digitalRead(BOOT_BUTTON_PIN) == LOW;
    if (!pressed && wasPressed && !done && pressedSince && millis() - pressedSince >= 50) {
        Serial.println("[MAIN] BOOT kurz gedrueckt -> Hotspot");
        startAP();
        if (wifiState == WS_ESPNOW) setWifiState(WS_AP_ONLY);
    }
    wasPressed = pressed;
    if (pressed) {
        if (pressedSince == 0) pressedSince = millis();
        if (!done && millis() - pressedSince >= UNPAIR_HOLD_MS) {
            done = true;
            Serial.println("[MAIN] BOOT-Taster 3 s gehalten -> ESP-NOW-Kopplung loesen");
            masterlink_unpair();
        }
    } else {
        pressedSince = 0;
        done = false;
    }
}

void setup() {
    Serial.begin(115200);
    delay(300);
    Serial.printf("\n[MAIN] Entfeuchter %s startet...\n", FW_VERSION);
    pinMode(BOOT_BUTTON_PIN, INPUT_PULLUP);

    loadAll();
    Serial.printf("[MAIN] Steuerquelle: %s\n", sourceName(settings.source));
    dehum_begin();
    input_begin();
    control_begin();
    notify_begin();
    wifiBegin();        // kehrt sofort zurueck, Verbindung baut sich in wifiLoop() auf
    masterlink_begin(); // nur mit Steuerquelle "Aeroponik-Steuerung"
    mqtt_begin();
    web_begin();
    notify("Gestartet (Firmware " FW_VERSION ")");

    esp_task_wdt_config_t wdt = {};
    wdt.timeout_ms    = WDT_TIMEOUT_MS;
    wdt.trigger_panic = true;
    if (esp_task_wdt_reconfigure(&wdt) != ESP_OK) esp_task_wdt_init(&wdt);
    enableLoopWDT();
}

void loop() {
    dehum_loop();
    input_loop();
    masterlink_loop();
    control_loop();
    web_loop();
    wifiLoop();
    if (WiFi.status() == WL_CONNECTED) masterlink_wifi_channel(WiFi.channel());
    mqtt_loop();
    handleSerial();
    handleBootButton();
    delay(2);
}
