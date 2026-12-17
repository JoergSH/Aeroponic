/*
 * ESP32 Aeroponik Steuerung
 */

#include <Arduino.h>
#include <WiFi.h>
#include <ETH.h>
#include <SPI.h>
#include <WebServer.h>
#include <ArduinoJson.h>
#include <EEPROM.h>
#include <Update.h>
#include <MD5Builder.h>
#include <esp_wifi.h>
#include <esp_system.h>
#include <esp_task_wdt.h>
#include "ping/ping_sock.h"
#include <OneWire.h>
#include <DallasTemperature.h>
#include <Wire.h>
#include <RTClib.h>
#include <Adafruit_AHTX0.h>
#include <DFRobot_ENS160.h>
#include <Preferences.h>
#include "time.h"

#include "config.h"
#include "page.h"
#include "valves.h"
#include "flowsensor.h"
#include "flowmonitor.h"
#include "tank.h"
#include "rs485.h"
#include "scheduler.h"
#include "storage.h"
#include "co2ctrl.h"
#include "humidctrl.h"
#include "heizctrl.h"
#include "entfctrl.h"
#include "vpdctrl.h"
#include "raumlichtctrl.h"
#include "ds18b20cfg.h"
#include "gehaeusefan.h"
#include "fanctrl.h"
#include "wifictrl.h"
#include "outputctrl.h"
#include "gp8403.h"
#include "notify.h"
#include "lueftmodul.h"
#include "dbg.h"
#include "rs485log.h"
#include "espnow/espnow_master.h"

// HSPI (SPI3) für W5500 + SD: GPIO-Matrix erzwingt korrekte MOSI=13/MISO=11 Richtungen
// SPI2 (FSPI) würde GPIO11/13 per IO-MUX in native Richtungen zwingen und die Vertauschung ignorieren
static SPIClass BUS(HSPI);

WebServer server(80);

// DS18B20
OneWire           oneWire(DS18B20_PIN);
DallasTemperature sensors(&oneWire);
float tempVorrat  = -127.0;
float tempPflanze = -127.0;
float tempInnen   = -127.0;  // Innentemperatur der Steuerung (DS18B20 Index 2)

// DS18B20-Konvertierung läuft nicht-blockierend (setWaitForConversion(false) in setup())
static bool     tempConversionPending = false;
static uint32_t tempConversionStartMs = 0;
static uint16_t tempConversionDelayMs = 750;  // wird in setup() aus sensors.millisToWaitForConversion(12) gesetzt

// AHT21B (am Haupt-I2C-Bus, Wire — siehe pinout.h)
static Adafruit_AHTX0 aht21;
static bool           aht21Ok   = false;
static float          aht21Temp = NAN;
static float          aht21Hum  = NAN;

// ENS160 (optional, z.B. DFRobot Gravity ENS160+AHT21-Kombimodul SEN0515, Standardadresse 0x52,
// gleicher I2C-Bus wie AHT21). Braucht Temp/Feuchte zur Kompensation (setTempAndHum() in loop()),
// deshalb nur sinnvoll, solange auch der AHT21 gefunden wird.
static DFRobot_ENS160_I2C ens160(&Wire, 0x52);
static bool     ens160Ok   = false;
static uint16_t ens160Eco2 = 0;

// Druck (Pumpendruck, GPIO5) -- per Web-UI deaktivierbar, falls Sensor nicht verbaut/defekt ist
// (siehe loadDruckSensorConfig()); Startseite zeigt die Karte dann gar nicht erst an.
float druckPSI  = 0.0;
float druckBar  = 0.0;
static bool druckSensorEnabled = true;

void loadDruckSensorConfig();
void saveDruckSensorConfig();
void handleApiDruckSensorGet();
void handleApiDruckSensorSave();

// Füllstand
int     distanzMM         = -1;   // nur bei Sensortyp Ultraschall gueltig
int32_t tankDruckRoh      = 0;    // nur bei Sensortyp Drucksensor gueltig (HX710B-Rohwert)
int     wasserHoeheMM     = 0;
int     fuellstandProzent = 0;
float   volumenLiter      = 0.0;

// RTC
RTC_DS3231 rtc;
bool rtcOK = false;

// rtc.now() mit Plausibilitaetspruefung fuer alles, was SCHALTET (Licht, Licht-/Dunkelphase).
// Bei einem gestoerten I2C-Lesevorgang liefert RTClib Muell (0xFF-Bytes -> z. B. 165:165 Uhr),
// den schedRel() per % 1440 auf eine beliebige Uhrzeit abbildet -- oft "Nacht", das Licht ging
// dann fuer einen Scheduler-Takt (30 s) aus. Daher zweimal lesen und nur bei gueltigen, sich
// deckenden Werten verwenden; sonst den Takt auslassen (der letzte Zustand bleibt einfach stehen).
static bool rtcNowValid(DateTime& out) {
  DateTime a = rtc.now();
  DateTime b = rtc.now();
  bool ok = a.year() >= 2024 && a.year() <= 2099 && a.month() >= 1 && a.month() <= 12 &&
            a.day() >= 1 && a.day() <= 31 && a.hour() < 24 && a.minute() < 60 && a.second() < 60 &&
            b.unixtime() >= a.unixtime() && b.unixtime() - a.unixtime() <= 2;
  if (!ok) {
    static uint32_t errCount = 0;
    errCount++;
    dbgPrintf("[RTC] Unplausibler Lesewert verworfen (%04d-%02d-%02d %02d:%02d:%02d, %lu x seit Start)\n",
              a.year(), a.month(), a.day(), a.hour(), a.minute(), a.second(), (unsigned long)errCount);
    return false;
  }
  out = b;
  return true;
}
unsigned long lastNtpSync = 0;
unsigned long lastRtcRetryMs = 0;
// Aktueller Lichtstatus fuer die licht-/dunkelphasenabhaengige Bewaesserung — Fallback ohne
// RTC ist true (Lichtphase-Werte, entspricht dem Verhalten vor dieser Funktion).
bool lichtAnCached = true;
static bool lichtStatusBekannt = false;   // erst nach der ersten RTC-Abfrage gesetzt (VPD-Zielbereich)
#define WDT_TIMEOUT_S 30  // Watchdog-Timeout: haengt loop() laenger als das, Reset-Ausloeser
#define RTC_RETRY_INTERVAL_MS 30000UL  // Falls rtc.begin() beim Boot einmal fehlschlaegt
                                        // (z.B. I2C-Timing-Race mit SD/W5500-Init), hier
                                        // periodisch erneut versuchen statt bis zum naechsten
                                        // manuellen Reset auf rtcOK=false stehen zu bleiben.

// Grund des letzten Neustarts (siehe setup()) — hilft nachtraeglich zu erkennen, ob ein
// Ausfall ein Watchdog-Reset (haengender loop()), ein Absturz (Panic), ein Spannungseinbruch
// (Brownout) oder ein normaler Neustart/Stromausfall war, auch ohne live angeschlossenen
// seriellen Monitor im Moment des Ausfalls.
static String bootResetReasonText;

static const char* resetReasonToText(esp_reset_reason_t r) {
    switch (r) {
        case ESP_RST_POWERON:   return "Power-On";
        case ESP_RST_EXT:       return "Extern (Reset-Pin)";
        case ESP_RST_SW:        return "Software (Neustart-Knopf/Update)";
        case ESP_RST_PANIC:     return "Absturz (Panic)";
        case ESP_RST_INT_WDT:   return "Interner Watchdog";
        case ESP_RST_TASK_WDT:  return "Task-Watchdog (loop() haengengeblieben)";
        case ESP_RST_WDT:       return "Sonstiger Watchdog";
        case ESP_RST_BROWNOUT:  return "Spannungseinbruch (Brownout)";
        case ESP_RST_SDIO:      return "SDIO";
        default:                return "Unbekannt";
    }
}

// Netzspannungsueberwachung (GPIO38, siehe pinout.h): HIGH = Netz vorhanden, LOW = USV-
// Betrieb. Kurz entprellt, damit ein einzelner Messstoerer nicht sofort als Netzausfall
// gilt. Reine Statusanzeige — eine Benachrichtigung bei Ausfall folgt spaeter (WhatsApp).
bool netzOk = true;
static bool     netzOkRaw       = true;
static uint32_t netzOkChangedMs = 0;
#define NETZ_OK_DEBOUNCE_MS 2000UL

// Kurze Netzaussetzer: netzOk oben ist bewusst 2 s entprellt und verschluckt damit genau die Einbrueche,
// bei denen die USV nahtlos uebernimmt (Master/Module laufen weiter), die LED-Treiber hinter den SSRs
// aber kurz ausgehen. Deshalb zusaetzlich per Interrupt jede LOW-Phase an GPIO38 mit Dauer erfassen.
#define NETZ_DROP_MIN_MS 2   // kuerzere Impulse als Stoerung ignorieren
static volatile bool     netzDropActive  = false;
static volatile uint32_t netzDropStartMs = 0;
static volatile uint32_t netzDropLastMs  = 0;     // Dauer des zuletzt beendeten Aussetzers
static volatile bool     netzDropPending = false; // neuer Aussetzer, in loop() noch nicht gemeldet
static volatile uint16_t netzDropCount   = 0;     // seit der letzten Log-Zeile
static volatile uint32_t netzDropMaxMs   = 0;     // laengster seit der letzten Log-Zeile

static void IRAM_ATTR onNetzOkChange() {
  bool high = digitalRead(NETZ_OK_PIN);
  uint32_t now = millis();
  if (!high && !netzDropActive) {
    netzDropActive  = true;
    netzDropStartMs = now;
  } else if (high && netzDropActive) {
    netzDropActive = false;
    uint32_t dur = now - netzDropStartMs;
    if (dur >= NETZ_DROP_MIN_MS) {
      netzDropLastMs  = dur;
      netzDropPending = true;
      netzDropCount++;
      if (dur > netzDropMaxMs) netzDropMaxMs = dur;
    }
  }
}

// Forward-Deklaration
void syncRtcMitNtp();
static void wifiWatchdogBootCheck();

// Ethernet
static bool ethConnected = false;
static bool ethPresent   = false;  // Modul beim Boot per SPI erkannt? (siehe w5500_present())

static volatile bool ethJustConnected = false;
static bool phyConfigured = false;

// WLAN-Abbrueche (Grund aus dem Disconnect-Event, siehe onNetworkEvent / loopWifiWatchdog)
static volatile uint8_t  wifiLastReason     = 0;
static volatile uint16_t wifiDisconnectCnt  = 0;   // seit der letzten Log-Zeile (CSV-Spalte)

// Liest das VERSIONR-Register (Common-Register-Block, Adresse 0x0039) direkt per SPI,
// noch bevor ETH.begin() den Chip uebernimmt — ein echter W5500 antwortet dort immer mit
// 0x04. Damit laesst sich ein nicht bestuecktes/angeschlossenes Modul erkennen und
// ETH.begin() (das sonst ins Leere liefe) komplett ueberspringen — praktisch fuer Aufbauten
// ohne LAN, wo kein W5500 angeschlossen ist.
static bool w5500_present() {
    BUS.beginTransaction(SPISettings(4000000, MSBFIRST, SPI_MODE0));
    digitalWrite(SPI_CS_W5500, LOW);
    BUS.transfer(0x00); BUS.transfer(0x39); BUS.transfer(0x00);  // Adresse 0x0039, Read/Common/Variable
    uint8_t version = BUS.transfer(0x00);
    digitalWrite(SPI_CS_W5500, HIGH);
    BUS.endTransaction();
    return version == 0x04;
}

// W5500 PHYCFGR (0x002E): Auto-Negotiation abschalten, 100BT Full-Duplex erzwingen
// Wird aus loop() aufgerufen wenn ETH_CONNECTED feuert (nicht aus IRQ-Kontext)
static void w5500_force_phy_100fd() {
    // PHYCFGR: OPMD=1 (verwende OPMDC), OPMDC=011 (100BT FD), RST=0 → dann RST=1
    BUS.beginTransaction(SPISettings(4000000, MSBFIRST, SPI_MODE0));
    digitalWrite(SPI_CS_W5500, LOW);
    BUS.transfer(0x00); BUS.transfer(0x2E); BUS.transfer(0x04); // Adresse + Write-Control
    BUS.transfer(0x58); // OPMD=1, OPMDC=011, RST=0
    digitalWrite(SPI_CS_W5500, HIGH);
    delayMicroseconds(200);
    digitalWrite(SPI_CS_W5500, LOW);
    BUS.transfer(0x00); BUS.transfer(0x2E); BUS.transfer(0x04);
    BUS.transfer(0xD8); // RST=1 → PHY-Reset zum Übernehmen der Config
    digitalWrite(SPI_CS_W5500, HIGH);
    BUS.endTransaction();
    dbgPrintln("[ETH] PHYCFGR: 100BT Full-Duplex erzwungen");
}

static void onNetworkEvent(arduino_event_id_t event, arduino_event_info_t info) {
    switch (event) {
        case ARDUINO_EVENT_ETH_START:
            ETH.setHostname("aeroponik");
            break;
        case ARDUINO_EVENT_ETH_CONNECTED:
            dbgPrintln("[ETH] Kabel verbunden");
            ethJustConnected = true;
            break;
        case ARDUINO_EVENT_ETH_GOT_IP:
            dbgPrintf("[ETH] IP: %s  %dMbps  %s-duplex\n",
                          ETH.localIP().toString().c_str(),
                          ETH.linkSpeed(),
                          ETH.fullDuplex() ? "Full" : "Half");
            ethConnected = true;
            syncRtcMitNtp();  // NTP bevorzugt über LAN
            break;
        case ARDUINO_EVENT_ETH_DISCONNECTED:
            dbgPrintln("[ETH] Kabel getrennt");
            ethConnected = false;
            break;
        case ARDUINO_EVENT_WIFI_STA_DISCONNECTED:
            // Kommt bei jedem gescheiterten (Auto-)Reconnect-Versuch erneut -- nur zaehlen,
            // die eigentliche Auswertung macht loopWifiWatchdog()
            wifiLastReason = info.wifi_sta_disconnected.reason;
            wifiDisconnectCnt++;
            break;
        default: break;
    }
}

// Logging
static uint32_t lastLogMs = 0;
constexpr uint32_t LOG_INTERVAL_MS = 60000UL;   // 1 Minute (bis FW 1.20.1: 5 Minuten)

// OTA Master
bool otaInProgress = false;

// OTA Slave-Nodes (Firmware im PSRAM buffern, dann per HTTP an Node)
static uint8_t*  ota_buf       = nullptr;
static size_t    ota_buf_len   = 0;
static uint8_t   ota_buf_node  = 0;
static char      ota_ap_pass[9] = {};
static bool      ota_ap_active  = false;
static uint32_t  ota_ap_start   = 0;
#define OTA_BUF_MAX    (2UL * 1024 * 1024)
#define OTA_AP_TIMEOUT 120000UL

static void generateOtaPass() {
    static const char chars[] = "ABCDEFGHJKMNPQRSTUVWXYZabcdefghjkmnpqrstuvwxyz23456789";
    for (int i = 0; i < 8; i++)
        ota_ap_pass[i] = chars[esp_random() % (sizeof(chars) - 1)];
    ota_ap_pass[8] = '\0';
}

unsigned long lastTempRead = 0;
unsigned long lastUltraRead = 0;

// ========== Ultraschall (interrupt-basiert, nicht-blockierend) ==========
// pulseIn() würde bis zu 30ms blockieren (Webserver/RS485/ESP-NOW stehen still) -
// stattdessen Echo-Flanken per Interrupt erfassen, Laufzeit in loop() auswerten.
static portMUX_TYPE ultraMux = portMUX_INITIALIZER_UNLOCKED;
static volatile uint32_t ultraEchoStartUs    = 0;
static volatile uint32_t ultraEchoDurationUs = 0;
static volatile bool     ultraEchoActive     = false;
static volatile bool     ultraEchoReady      = false;
static bool     ultraWaitingEcho = false;
static uint32_t ultraTriggerMs   = 0;
constexpr uint32_t ULTRA_ECHO_TIMEOUT_MS = 30;

// Median statt Mittelwert: einzelne Ausreisser (Fehlechos springen mal kurz, mal weit)
// werden dadurch komplett verworfen statt nur verduennt — bei einem simplen Mittelwert
// wuerde ein Ausreisser bei N=5 trotzdem noch mit 20% ins Ergebnis einfliessen.
constexpr int  ULTRA_FILTER_N = 5;
static int     ultraFilterBuf[ULTRA_FILTER_N];
static uint8_t ultraFilterLen = 0;
static uint8_t ultraFilterIdx = 0;

int ultraFilterMedian(int neuerWert) {
    ultraFilterBuf[ultraFilterIdx] = neuerWert;
    ultraFilterIdx = (ultraFilterIdx + 1) % ULTRA_FILTER_N;
    if (ultraFilterLen < ULTRA_FILTER_N) ultraFilterLen++;

    int sortiert[ULTRA_FILTER_N];
    memcpy(sortiert, ultraFilterBuf, ultraFilterLen * sizeof(int));
    for (int i = 1; i < ultraFilterLen; i++) {
        int key = sortiert[i], j = i - 1;
        while (j >= 0 && sortiert[j] > key) { sortiert[j + 1] = sortiert[j]; j--; }
        sortiert[j + 1] = key;
    }
    return sortiert[ultraFilterLen / 2];
}

// ========== Durchflussmesser (Test — zaehlt nur und gibt auf Serial aus) ==========
static volatile uint32_t flowPulseCount = 0;
static volatile uint32_t flowPulseTotal = 0;   // laeuft nur hoch (Diagnose, siehe flowsensor_total_pulses)

void IRAM_ATTR flowSensorISR() {
    flowPulseCount++;
    flowPulseTotal++;
}

void IRAM_ATTR ultraEchoISR() {
    portENTER_CRITICAL_ISR(&ultraMux);
    if (digitalRead(ULTRASONIC_ECHO) == HIGH) {
        ultraEchoStartUs = micros();
        ultraEchoActive  = true;
    } else if (ultraEchoActive) {
        ultraEchoDurationUs = micros() - ultraEchoStartUs;
        ultraEchoActive     = false;
        ultraEchoReady      = true;
    }
    portEXIT_CRITICAL_ISR(&ultraMux);
}

// ========== ESP-NOW Sensordaten ==========

struct NodeData {
    float    temperature;
    float    humidity;
    uint16_t co2;
    float    ppfd;
    uint8_t  relay_mask;
    uint16_t pwm_ch1;
    uint16_t pwm_ch2;
    bool     has_air;
    bool     has_light;
    bool     light_sensor_ok = true;  // false = AS7341 am Multisensor-Node fehlt/defekt
    bool     has_relays;
    bool     has_pwm;
    uint32_t last_update_ms;
    // AS7341 Spektrum-Sensor (gemeldet vom Multisensor-Node, sensor_type 0x02)
    uint8_t  spektrum[8];    // Kanäle F1-F8 normiert 0-255
    bool     has_sensor_channels;  // SUBTYPE_LIGHT 12 Bytes: Gain + 8 Kanäle
};
static NodeData nodeData[ESPNOW_MAX_NODES];

// EC-Messungen vom EC-Meter (Handgeraet, auf Tastendruck) -- je Kategorie die letzte Messung
// seit der vorigen CSV-Zeile (pending=false -> leere Zellen, wie bei den Duesen-Impulsen).
struct EcMessung {
    bool     pending;
    uint16_t ec25;      // uS/cm, auf 25 °C kompensiert
    float    temp;      // °C
    bool     tempOk;
    bool     phOk;      // nur EC/pH-Meter (Paket mit EC_MEAS_LEN_PH Bytes, Flag EC_PHFLAG_OK)
    float    ph;
};
static EcMessung ecMessung[EC_KAT_ANZAHL];             // Index = EC_KAT_* - 1
static_assert(EC_LOG_KATS == EC_KAT_ANZAHL, "storage.h EC_LOG_KATS an EC_KAT_ANZAHL anpassen");
static int16_t   ecLastMeasId[ESPNOW_MAX_NODES];       // Duplikat-Erkennung (Wiederholung nach verlorenem ACK)
static bool      ecLastMeasIdInit = false;
static const char* ecKatName(uint8_t kat) {
    switch (kat) {
        case EC_KAT_NAEHRLOESUNG: return "Naehrloesung";
        case EC_KAT_RUECKLAUF:    return "Ruecklauf";
        case EC_KAT_CALMAG:       return "Cal-Mag";
        case EC_KAT_ROHWASSER:    return "Rohwasser";
        case EC_KAT_VE_WASSER:    return "VE-Wasser";
        default:                  return "?";
    }
}

static int findNodeIndex(uint8_t node_id) {
    for (int i = 0; i < ESPNOW_MAX_NODES; i++)
        if (espnow_nodes[i].registered && espnow_nodes[i].node_id == node_id)
            return i;
    return -1;
}

// ========== Lichtausgang Steckdosen-Node (outputctrl.h, seit 1.30.0) ==========
// Kanal 1..n des gestuften Zeitplans = 1. bis n. gewaehlter Ausgang des Nodes. Es werden nur
// diese Bits geschaltet, die uebrigen Ausgaenge des Nodes (Heizung, Raumlicht ...) bleiben.

static uint8_t lichtSdStufen = 0;   // zuletzt gewuenschte Kanal-Maske (Log, Status)

static uint8_t lichtSdKanaele() {
    uint8_t n = __builtin_popcount(lichtSteckdoseConfig.relay_sel & 0x0F);
    return n ? n : 1;
}

static uint8_t lichtSdZuRelais(uint8_t stufen) {
    uint8_t out = 0, k = 0;
    for (uint8_t b = 0; b < 4; b++) {
        if (!(lichtSteckdoseConfig.relay_sel & (1 << b))) continue;
        if (stufen & (1 << k)) out |= 1 << b;
        k++;
    }
    return out;
}

// -1 = Node offline/unbekannt, sonst die tatsaechlich geschalteten Kanaele als Stufen-Maske
static int lichtSdIstStufen() {
    int idx = findNodeIndex(lichtSteckdoseConfig.node_id);
    if (lichtSteckdoseConfig.node_id == 0 || idx < 0 || !espnow_nodes[idx].online) return -1;
    uint8_t m = nodeData[idx].relay_mask, out = 0, k = 0;
    for (uint8_t b = 0; b < 4; b++) {
        if (!(lichtSteckdoseConfig.relay_sel & (1 << b))) continue;
        if (m & (1 << b)) out |= 1 << k;
        k++;
    }
    return out;
}

// Setzt die Bits sel des Nodes auf bits, laesst die anderen stehen; true = stimmt bzw. gesendet
static bool lichtSdSchalte(uint8_t node, uint8_t sel, uint8_t bits) {
    int idx = findNodeIndex(node);
    if (node == 0 || idx < 0 || !espnow_nodes[idx].online) return false;
    uint8_t mask = nodeData[idx].relay_mask;
    uint8_t want = (mask & ~sel) | (bits & sel);
    if (want == mask) return true;
    return espnow_send_relay_mask(node, want);
}

// Gestufte Kanal-Maske an den gewaehlten Relais-Lichtausgang (Lichtx4 oder Steckdosen-Node)
static void lichtRelaisSchreibe(uint8_t stufen) {
    if (lichtIstSteckdose()) {
        lichtSdStufen = stufen;
        lichtSdSchalte(lichtSteckdoseConfig.node_id, lichtSteckdoseConfig.relay_sel, lichtSdZuRelais(stufen));
    } else {
        rs485_set_licht_mask(stufen);
    }
}


// Zuletzt von der Steckdose selbst gemeldeter Zustand eines Relais (0/1), -1 = Steckdose
// offline oder hat noch keinen Status geschickt -- im Gegensatz zum Wunschzustand der Regelung.
static int8_t steckdoseRelais(uint8_t node_id, uint8_t bit) {
    int idx = findNodeIndex(node_id);
    if (idx < 0 || !espnow_nodes[idx].online || !nodeData[idx].has_relays) return -1;
    return (nodeData[idx].relay_mask >> (bit & 0x03)) & 1;
}

void onEspNowSensor(uint8_t node_id, uint8_t /*node_type*/, const uint8_t* payload, uint8_t len) {
    int idx = findNodeIndex(node_id);
    if (idx < 0 || len < 1) return;
    NodeData& d = nodeData[idx];
    d.last_update_ms = millis();
    uint8_t sensor_type = payload[0];
    if ((sensor_type == 0x01 || sensor_type == 0x03) && len >= 7) {
        d.temperature = (int16_t)((payload[1] << 8) | payload[2]) / 100.0f;
        d.humidity    = (uint16_t)((payload[3] << 8) | payload[4]) / 100.0f;
        d.co2         = (uint16_t)((payload[5] << 8) | payload[6]);
        d.has_air     = true;
    }
    if (sensor_type == 0x03 && len >= 9) {
        d.ppfd      = (uint16_t)((payload[7] << 8) | payload[8]) / 10.0f;
        d.has_light = true;
    } else if (sensor_type == 0x02 && len >= 3) {
        d.ppfd      = (uint16_t)((payload[1] << 8) | payload[2]) / 10.0f;
        d.has_light = true;
        // Byte 3 = AS7341-Gain-Index (0-10 gueltig); der Multisensor-Node sendet hier
        // 0xFF, wenn der Sensor beim Boot nicht gefunden wurde/defekt ist (kein Fake-PPFD
        // mehr, siehe as7341_handler.cpp) — dann sind ppfd/Kanaele nicht aussagekraeftig.
        d.light_sensor_ok = !(len >= 4 && payload[3] == 0xFF);
        if (len >= 12) {
            for (int j = 0; j < 8; j++) d.spektrum[j] = payload[4 + j];
            d.has_sensor_channels = true;
        }
    }
    if (sensor_type == SUBTYPE_DEHUM_STATUS && node_id == entfConfig.node_id) entfOnStatus(payload, len);
    if (sensor_type == SUBTYPE_RELAY_STATUS && len >= 2) {
        d.relay_mask = payload[1];
        d.has_relays = true;
    }
    if (sensor_type == SUBTYPE_PWM_STATUS && len >= 5) {
        d.pwm_ch1 = (uint16_t)((payload[1] << 8) | payload[2]);
        d.pwm_ch2 = (uint16_t)((payload[3] << 8) | payload[4]);
        d.has_pwm = true;
    }
    if (sensor_type == SUBTYPE_EC_MEASUREMENT && len >= EC_MEAS_LEN) {
        if (!ecLastMeasIdInit) {
            for (int i = 0; i < ESPNOW_MAX_NODES; i++) ecLastMeasId[i] = -1;
            ecLastMeasIdInit = true;
        }
        uint8_t kat    = payload[1];
        uint8_t measId = payload[9];
        if (kat < 1 || kat > EC_KAT_ANZAHL) return;
        if (ecLastMeasId[idx] == measId) return;   // Wiederholung, schon uebernommen
        ecLastMeasId[idx] = measId;
        EcMessung& m = ecMessung[kat - 1];
        m.ec25    = (uint16_t)((payload[2] << 8) | payload[3]);
        m.temp    = (int16_t)((payload[4] << 8) | payload[5]) / 100.0f;
        m.tempOk  = payload[6] & EC_FLAG_TEMP_OK;
        m.pending = true;
        m.phOk    = len >= EC_MEAS_LEN_PH && (payload[12] & EC_PHFLAG_OK);
        m.ph      = m.phOk ? ((payload[10] << 8) | payload[11]) / 100.0f : 0.0f;
        bool phCal = len >= EC_MEAS_LEN_PH && (payload[12] & EC_PHFLAG_CAL);
        uint16_t ecRaw = (uint16_t)((payload[7] << 8) | payload[8]);
        char phTxt[24] = "";
        if (m.phOk) snprintf(phTxt, sizeof(phTxt), ", pH %.2f%s", m.ph, phCal ? "" : " (unkalibriert)");
        dbgPrintf("[EC] %s: EC25 %u uS/cm (roh %u), %.2f C%s%s%s (Node %u)\n", ecKatName(kat), m.ec25, ecRaw,
                  m.temp, m.tempOk ? "" : " OHNE Temperaturfuehler", (payload[6] & EC_FLAG_OVERRANGE) ? " UEBER MESSBEREICH" : "",
                  phTxt, node_id);
        // Zusaetzlich in die eigene Datei EC-Messungen.csv (tagesuebergreifend, fuer die Auswertung)
        if (rtcOK && storage_is_ok())
            storage_log_ec(rtc.now().unixtime(), ecKatName(kat), m.ec25, m.tempOk, m.temp, ecRaw,
                           payload[6] & EC_FLAG_OVERRANGE, m.phOk ? m.ph : -1.0f, phCal);
        else
            dbgPrintln("[EC] Nicht in EC-Messungen.csv geschrieben (RTC oder SD fehlt)");
    }
}

// ========== API ==========

void handleApiRs485() {
    const Rs485SensorData& d = rs485_get_ms2();
    JsonDocument doc;
    JsonObject ms2 = doc["ms2"].to<JsonObject>();
    ms2["addr"]    = RS485_ADDR_MS2;
    ms2["online"]  = d.online;
    if (d.online) {
        ms2["age_s"] = (millis() - d.last_update_ms) / 1000;
        ms2["co2"]   = d.co2_ppm;
        ms2["temp"]  = serialized(String(d.temp_c,  1));
        ms2["hum"]   = serialized(String(d.hum_pct, 1));
        ms2["ppfd"]  = serialized(String(d.ppfd,    1));
        ms2["status"] = d.status;
        // Status-Byte (siehe RS485_REG_STATUS im Multisensor): Bit0=SCD41 ok, Bit1=AS7341 ok.
        // Kein Fake mehr bei fehlendem AS7341 (siehe as7341_handler.cpp) — stattdessen hier
        // explizit als "nicht ok" markiert, damit das Webinterface das anzeigen kann.
        ms2["co2_sensor_ok"]   = (d.status & 0x01) != 0;   // eigentlich "Klima ok" (SCD41 oder AHT21)
        ms2["co2_valid"]       = (d.status & 0x05) == 0x01;
        ms2["co2_estimate"]    = (d.status & 0x08) != 0;
        ms2["light_sensor_ok"] = (d.status & 0x02) != 0;
        JsonArray ch = ms2["channels"].to<JsonArray>();
        for (int i = 0; i < 8; i++) ch.add(d.channels[i]);
    }

    const Rs485LichtData& l = rs485_get_licht();
    JsonObject licht = doc["licht"].to<JsonObject>();
    if (lichtIstSteckdose()) {
        int ist = lichtSdIstStufen();
        licht["online"] = ist >= 0;
        if (ist >= 0) licht["mask"] = ist;
    } else {
        licht["online"] = l.online;
        if (l.online) licht["mask"] = l.mask;
    }

    String response;
    serializeJson(doc, response);
    server.send(200, "application/json", response);
}

void handleApiLogsList() {
    JsonDocument doc;
    JsonArray arr = doc["files"].to<JsonArray>();
    storage_list_logs([](const char* name, size_t size, void* ctx) {
        JsonArray* a = (JsonArray*)ctx;
        JsonObject f = a->add<JsonObject>();
        f["name"] = name;
        f["size"] = size;
    }, &arr);
    String response;
    serializeJson(doc, response);
    server.send(200, "application/json", response);
}

void handleApiLogsDownload() {
    if (!server.hasArg("file")) { server.send(400, "text/plain", "file fehlt"); return; }
    String name = server.arg("file");
    if (name.indexOf('/') >= 0 || name.indexOf("..") >= 0) {
        server.send(400, "text/plain", "Ungueltiger Dateiname");
        return;
    }
    File f = storage_open_log(name.c_str());
    if (!f) { server.send(404, "text/plain", "Datei nicht gefunden"); return; }
    server.sendHeader("Content-Disposition", "attachment; filename=\"" + name + "\"");
    server.streamFile(f, "text/csv");
    f.close();
}

// Upload einer bearbeiteten EC-Messungen.csv (Auswertung -> EC-Messungen -> "CSV hochladen").
// Das Frontend normalisiert die Datei vorher (Excel-Semikolon, Dezimalkomma, Kategorienamen).
static bool ecUploadOk = false;
void handleApiEcUpload() {
    HTTPUpload& u = server.upload();
    if (u.status == UPLOAD_FILE_START) {
        ecUploadOk = storage_ec_upload_begin();
        dbgPrintf("[EC] Upload EC-Messungen.csv gestartet%s\n", ecUploadOk ? "" : " -- SD nicht bereit");
    } else if (u.status == UPLOAD_FILE_WRITE) {
        esp_task_wdt_reset();
        if (ecUploadOk) storage_ec_upload_write(u.buf, u.currentSize);
    } else if (u.status == UPLOAD_FILE_ABORTED) {
        storage_ec_upload_abort();
        ecUploadOk = false;
    }
}

void handleApiEcUploadDone() {
    char err[120] = "";
    bool ok = ecUploadOk && storage_ec_upload_finish(err, sizeof(err));
    if (!ecUploadOk && !err[0]) snprintf(err, sizeof(err), "SD-Karte nicht bereit");
    ecUploadOk = false;
    JsonDocument doc;
    doc["ok"] = ok;
    if (!ok) doc["error"] = err;
    String r;
    serializeJson(doc, r);
    server.send(ok ? 200 : 400, "application/json", r);
}

// Ruecklauf vom Fuellstand-Modul: ein abgeschlossener Pumpzyklus je Aufruf.
// JSON: {"start":"YYYY-MM-DD HH:MM:SS" (Ortszeit des Moduls, leer = unbekannt), "dauer_s", "bis_min_s",
//        "art":"auto|manuell|stopp|alarm", "volumen_ml"}
// Wiederholungen (Antwort ging verloren, Modul sendet erneut) erkennt der Master an derselben Startzeit.
void handleApiRuecklauf() {
    JsonDocument doc;
    if (deserializeJson(doc, server.arg("plain"))) {
        server.send(400, "application/json", "{\"ok\":false,\"error\":\"JSON ungueltig\"}");
        return;
    }
    static char lastStart[20] = "";
    const char* start = doc["start"] | "";
    const char* artIn = doc["art"] | "auto";
    char art[10];
    strlcpy(art, artIn, sizeof(art));
    for (char* c = art; *c; c++) if (*c == ',' || *c == '\n' || *c == '\r') *c = ' ';
    uint32_t dauer = doc["dauer_s"] | 0, bisMin = doc["bis_min_s"] | 0, ml = doc["volumen_ml"] | 0;

    char datum[11], zeit[9];
    int Y, M, D, h, m, s;
    if (sscanf(start, "%d-%d-%d %d:%d:%d", &Y, &M, &D, &h, &m, &s) == 6 && Y > 2020) {
        if (strcmp(start, lastStart) == 0) {   // schon gespeichert
            server.send(200, "application/json", "{\"ok\":true,\"dup\":true}");
            return;
        }
        strlcpy(lastStart, start, sizeof(lastStart));
        snprintf(datum, sizeof(datum), "%04d-%02d-%02d", Y, M, D);
        snprintf(zeit, sizeof(zeit), "%02d:%02d:%02d", h, m, s);
    } else if (rtcOK) {                        // Modul ohne Uhrzeit: Empfangszeit minus Dauer
        DateTime t = DateTime(rtc.now().unixtime() - dauer);
        snprintf(datum, sizeof(datum), "%04d-%02d-%02d", t.year(), t.month(), t.day());
        snprintf(zeit, sizeof(zeit), "%02d:%02d:%02d", t.hour(), t.minute(), t.second());
    } else {
        server.send(503, "application/json", "{\"ok\":false,\"error\":\"keine Uhrzeit\"}");
        return;
    }
    if (!storage_is_ok()) {
        server.send(503, "application/json", "{\"ok\":false,\"error\":\"SD-Karte nicht bereit\"}");
        return;
    }
    storage_log_ruecklauf(datum, zeit, dauer, bisMin, art, ml);
    dbgPrintf("[Ruecklauf] %s %s: %lus (bis MIN %lus), %s, %lu ml\n", datum, zeit, (unsigned long)dauer,
              (unsigned long)bisMin, art, (unsigned long)ml);
    server.send(200, "application/json", "{\"ok\":true}");
}

void handleApiLogsDelete() {
    if (server.method() != HTTP_POST) { server.send(405); return; }
    JsonDocument doc;
    deserializeJson(doc, server.arg("plain"));
    String name = doc["file"] | "";
    if (name.isEmpty() || name.indexOf('/') >= 0 || name.indexOf("..") >= 0) {
        server.send(400, "application/json", "{\"success\":false}");
        return;
    }
    bool ok = storage_delete_log(name.c_str());
    server.send(ok ? 200 : 404, "application/json", ok ? "{\"success\":true}" : "{\"success\":false}");
}

void handleApiLogsDeleteAll() {
    if (server.method() != HTTP_POST) { server.send(405); return; }
    uint32_t n = storage_delete_all_logs();
    JsonDocument doc;
    doc["success"] = true;
    doc["deleted"] = n;
    String response;
    serializeJson(doc, response);
    server.send(200, "application/json", response);
}

void handleApiOutputTest() {
    if (server.method() != HTTP_POST) { server.send(405); return; }
    JsonDocument doc;
    deserializeJson(doc, server.arg("plain"));
    if (doc["testmode"].is<bool>()) {
        output_test_mode(doc["testmode"]);
    } else if (doc["index"].is<int>() && doc["on"].is<bool>()) {
        if (!output_test_active()) { server.send(400, "application/json", "{\"error\":\"Testmodus nicht aktiv\"}"); return; }
        output_test_set((uint8_t)(int)doc["index"], (bool)doc["on"]);
    }
    JsonDocument resp;
    resp["success"]  = true;
    resp["state"]    = output_test_get_state();
    resp["testmode"] = output_test_active();
    resp["pending"]  = output_test_pending();
    JsonArray names = resp["names"].to<JsonArray>();
    for (uint8_t i = 0; i < OUTPUT_TEST_COUNT; i++) names.add(output_test_name(i));
    String response;
    serializeJson(resp, response);
    server.send(200, "application/json", response);
}

// Nur-Lese-Status fuer periodisches Polling (siehe output_test_mode()/testModePending in
// valves.cpp) -- damit die UI selbststaendig mitbekommt, wenn ein angeforderter Testmodus nach
// Ende des laufenden Giesszyklus von selbst aktiv wird.
void handleApiOutputTestStatus() {
    JsonDocument resp;
    resp["state"]    = output_test_get_state();
    resp["testmode"] = output_test_active();
    resp["pending"]  = output_test_pending();
    JsonArray names = resp["names"].to<JsonArray>();
    for (uint8_t i = 0; i < OUTPUT_TEST_COUNT; i++) names.add(output_test_name(i));
    String response;
    serializeJson(resp, response);
    server.send(200, "application/json", response);
}

// Zugriffsschicht fuer flowmonitor.cpp (siehe flowsensor.h) -- Zaehler/ISR leben hier.
// (Die ml-Kalibrierung ist mit FW 1.19.0 entfallen: Ueberwacht wird in Impulsen pro Sekunde,
// Mengen lassen sich bei Bedarf aus den Impulsen im SD-Log selbst ausrechnen.)
uint32_t flowsensor_take_pulses() {
    noInterrupts();
    uint32_t p = flowPulseCount;
    flowPulseCount = 0;
    interrupts();
    return p;
}

uint32_t flowsensor_total_pulses() {
    return flowPulseTotal;   // 32-Bit-Lesen ist auf dem ESP32 atomar
}

// ========== Duesen-Ueberwachung API (siehe flowmonitor.h) ==========

void handleApiFlowMonGet() {
    JsonDocument doc;
    doc["enabled"]          = flowMonitorConfig.enabled;
    doc["toleranz_prozent"] = flowMonitorConfig.toleranz_prozent;
    JsonArray soll   = doc["erwartet_impulse_s"].to<JsonArray>();
    JsonArray impulse = doc["last_cycle_pulses"].to<JsonArray>();
    JsonArray dauer   = doc["last_cycle_s"].to<JsonArray>();
    for (uint8_t i = 0; i < BEHAELTER_ANZAHL; i++) {
        soll.add(serialized(String(flowMonitorConfig.erwartet_impulse_s[i], 1)));
        impulse.add(flowMonitorState.last_cycle_pulses[i]);
        dauer.add(serialized(String(flowMonitorState.last_cycle_s[i], 1)));
    }

    String response;
    serializeJson(doc, response);
    server.send(200, "application/json", response);
}

void handleApiFlowMonSave() {
    if (server.method() != HTTP_POST) { server.send(405); return; }
    JsonDocument doc;
    deserializeJson(doc, server.arg("plain"));
    if (doc["enabled"].is<bool>()) flowMonitorConfig.enabled = doc["enabled"];
    if (doc["toleranz_prozent"].is<int>())
        flowMonitorConfig.toleranz_prozent = (uint8_t)constrain((int)doc["toleranz_prozent"], 1, 100);
    if (doc["erwartet_impulse_s"].is<JsonArray>()) {
        JsonArray arr = doc["erwartet_impulse_s"];
        for (uint8_t i = 0; i < BEHAELTER_ANZAHL && i < arr.size(); i++)
            flowMonitorConfig.erwartet_impulse_s[i] = constrain((float)arr[i], 0.0f, 1000.0f);
    }
    saveFlowMonitorConfig();
    server.send(200, "application/json", "{\"success\":true}");
}

// Die Seite ist ~490 KB gross und braucht uebers Handy-WLAN 5-12 s (synchron, blockiert loop()).
// Sie aendert sich nur mit der Firmware -> ETag aus Version + Kompilierzeit. Laedt der Browser
// die Seite neu (z. B. Handy nach dem Aufwecken), fragt er mit If-None-Match nach und bekommt
// ein 304 ohne Inhalt statt der ganzen Seite (seit 1.27.7).
#define PAGE_ETAG "\"" FW_VERSION "-" __DATE__ "-" __TIME__ "\""
void handleRoot() {
  server.sendHeader("ETag", PAGE_ETAG);
  server.sendHeader("Cache-Control", "no-cache");
  if (server.header("If-None-Match") == PAGE_ETAG) {
    server.send(304);
    return;
  }
  server.send(200, "text/html", htmlPage);
}

// ========== HTTP-Anfragen protokollieren (Diagnose der Watchdog-Neustarts) ==========
// Der WebServer laeuft synchron in loop() -- eine lange Antwort (Seite ~380 KB, CSV-Tagesdatei
// ~500 KB) blockiert die ganze Steuerung und kann bei schwachem WLAN den Watchdog (WDT_TIMEOUT_S)
// ausloesen. Die laufende Anfrage steht deshalb in RTC-Speicher, der einen Watchdog-/Software-
// Reset uebersteht; nach dem Neustart meldet setup() sie mit "[HTTP] Neustart waehrend ...".
// Ins serielle Log kommen nur grosse Anfragen (Start + Ende) und alle, die laenger als
// HTTP_LOG_SLOW_MS dauern -- die Status-Abfragen der offenen Seite (~16 alle 2 s) wuerden es
// sonst fluten.
#define HTTP_LOG_SLOW_MS     500
#define HTTP_INFLIGHT_MAGIC  0x48545450UL   // "HTTP"

struct HttpInFlight {
  uint32_t magic;
  uint32_t uptimeS;     // Laufzeit beim Start der Anfrage
  char     line[112];   // "GET /api/logs/download?file=... von 192.168.1.x"
};
static RTC_NOINIT_ATTR HttpInFlight httpInFlight;

static const char* httpMethodName(HTTPMethod m) {
  switch (m) {
    case HTTP_GET:    return "GET";
    case HTTP_POST:   return "POST";
    case HTTP_DELETE: return "DELETE";
    case HTTP_PUT:    return "PUT";
    default:          return "?";
  }
}

// Grosse/blockierende Antworten -- die werden immer mit Start und Ende protokolliert.
static bool httpIsHeavy(const String& uri) {
  return uri == "/" || uri == "/api/logs/download" || uri == "/update" ||
         uri.startsWith("/api/ota") || uri == "/ota.bin" || uri.startsWith("/api/rs485/ota/upload") ||
         uri.startsWith("/api/notify/test") || uri == "/api/rs485/scanfan" ||
         uri == "/api/ds18b20/scan" || uri == "/api/logs/delete-all";
}

static bool httpLogMiddleware(WebServer& srv, Middleware::Callback next) {
  const String uri = srv.uri();
  char line[sizeof(httpInFlight.line)];
  if (uri == "/api/logs/download" && srv.hasArg("file"))
    snprintf(line, sizeof(line), "%s %s?file=%s von %s", httpMethodName(srv.method()), uri.c_str(),
             srv.arg("file").c_str(), srv.client().remoteIP().toString().c_str());
  else
    snprintf(line, sizeof(line), "%s %s von %s", httpMethodName(srv.method()), uri.c_str(),
             srv.client().remoteIP().toString().c_str());

  const bool heavy = httpIsHeavy(uri);
  memcpy(httpInFlight.line, line, sizeof(line));
  httpInFlight.uptimeS = millis() / 1000;
  httpInFlight.magic   = HTTP_INFLIGHT_MAGIC;
  if (heavy) dbgPrintf("[HTTP] > %s\n", line);

  const unsigned long t0 = millis();
  const bool handled = next();
  const unsigned long dt = millis() - t0;

  httpInFlight.magic = 0;
  if (heavy || dt >= HTTP_LOG_SLOW_MS)
    dbgPrintf("[HTTP] < %s  %lu ms%s\n", line, dt, dt >= (unsigned long)WDT_TIMEOUT_S * 500UL ? "  LANGSAM" : "");
  return handled;
}

// Nach dem Neustart: lief beim Reset gerade eine Anfrage? (RTC-Speicher ist nach Stromausfall
// zufaellig -- daher die Magic-Pruefung.) Der Text wird gemerkt und von httpBootReportRepeat()
// spaeter noch einmal ausgegeben: beim Reset trennt sich der native USB-Port, und bis der
// USB-Logger wieder verbunden ist, koennen die ersten Bootzeilen verloren sein.
static String httpBootReportText;

static void httpBootReport() {
  char buf[200];
  if (httpInFlight.magic == HTTP_INFLIGHT_MAGIC) {
    httpInFlight.line[sizeof(httpInFlight.line) - 1] = '\0';
    snprintf(buf, sizeof(buf), "[HTTP] Neustart waehrend Anfrage: %s (gestartet bei Laufzeit %lu s)",
             httpInFlight.line, (unsigned long)httpInFlight.uptimeS);
  } else {
    snprintf(buf, sizeof(buf), "[HTTP] Neustart: keine Anfrage in Bearbeitung");
  }
  httpInFlight.magic = 0;
  httpBootReportText = buf;
  dbgPrintln(buf);
}

#define HTTP_BOOT_REPEAT_MS 30000UL
static void httpBootReportRepeat() {
  static bool done = false;
  if (done || millis() < HTTP_BOOT_REPEAT_MS) return;
  done = true;
  dbgPrintf("[BOOT] Wiederholung: Firmware %s, letzter Neustart: %s\n", FW_VERSION, bootResetReasonText.c_str());
  dbgPrintf("[BOOT] Wiederholung: %s\n", httpBootReportText.c_str());
}

void handleApiData() {
  JsonDocument doc;
  doc["tempVorrat"]        = (tempVorrat  > -100) ? tempVorrat  : 0.0;
  doc["tempPflanze"]       = (tempPflanze > -100) ? tempPflanze : 0.0;
  doc["tempVorratOk"]      = tempVorrat  > -100;   // false: Webseite zeigt "--" statt 0.0
  doc["tempPflanzeOk"]     = tempPflanze > -100;
  doc["aht21Ok"]           = aht21Ok;
  if (aht21Ok) {
    doc["aht21Temp"] = serialized(String(aht21Temp, 1));
    doc["aht21Hum"]  = serialized(String(aht21Hum,  1));
  }
  doc["ens160Ok"] = ens160Ok;
  if (ens160Ok) doc["ens160Co2"] = ens160Eco2;
  doc["netzOk"]            = netzOk;
  doc["lastResetReason"]   = bootResetReasonText;
  doc["druckBar"]          = serialized(String(druckBar, 2));
  doc["druckSensorEnabled"] = druckSensorEnabled;
  doc["sensorTyp"]         = tankSensorConfig.sensor_type;
  if (tankSensorConfig.sensor_type == TANK_SENSOR_ULTRASCHALL) {
    doc["distanzMM"]       = distanzMM;
  } else {
    doc["tankDruckRoh"]    = tankDruckRoh;
  }
  doc["wasserHoeheMM"]     = wasserHoeheMM;
  doc["fuellstandProzent"] = fuellstandProzent;
  doc["volumenLiter"]      = serialized(String(volumenLiter, 1));

  if (rtcOK) {
    DateTime now = rtc.now();
    char buf[20];
    snprintf(buf, sizeof(buf), "%02d.%02d.%04d %02d:%02d:%02d",
             now.day(), now.month(), now.year(),
             now.hour(), now.minute(), now.second());
    doc["datetime"] = buf;
  } else {
    doc["datetime"] = "RTC fehlt";
  }
  doc["fwVersion"]   = FW_VERSION;
  doc["freeHeap"]    = ESP.getFreeHeap();
  doc["uptime"]      = millis() / 1000;
  doc["chipModel"]   = ESP.getChipModel();
  doc["chipRevision"] = ESP.getChipRevision();
  doc["flashSize"]   = ESP.getFlashChipSize();
  doc["sketchSize"]  = ESP.getSketchSize();

  if (WiFi.getMode() == WIFI_AP) {
    doc["wifiMode"]  = "AP";
    doc["ipAddress"] = WiFi.softAPIP().toString();
  } else {
    doc["wifiMode"]  = "STA";
    doc["ipAddress"] = WiFi.localIP().toString();
    doc["wifiOk"]    = (WiFi.status() == WL_CONNECTED);   // WLAN-Symbol im Kopf (seit 1.31.0)
    doc["wifiRssi"]  = WiFi.RSSI();
    doc["wifiSsid"]  = WiFi.SSID();
  }
  if (ethConnected) {
    doc["ethIP"]  = ETH.localIP().toString();
    doc["sdOk"]   = storage_is_ok();
  }

  String response;
  serializeJson(doc, response);
  server.send(200, "application/json", response);
}

// ========== ESP-NOW API ==========

// Offline-Meldung je Node abschaltbar (seit 1.29.1): Bit gesetzt = keine Telegram-Meldung,
// wenn dieser Node ausfaellt. Eigener NVS-Eintrag (EEPROM ist voll), Index = Node-ID.
static uint8_t nodeNotifyOff[32] = {0};
static bool nodeNotifyEnabled(uint8_t id) { return !(nodeNotifyOff[id >> 3] & (1 << (id & 7))); }
static void loadNodeNotify() {
    Preferences p;
    p.begin("nodenotify", true);
    if (p.isKey("off")) p.getBytes("off", nodeNotifyOff, sizeof(nodeNotifyOff));
    p.end();
}
static void setNodeNotify(uint8_t id, bool on) {
    if (on) nodeNotifyOff[id >> 3] &= ~(1 << (id & 7));
    else    nodeNotifyOff[id >> 3] |=  (1 << (id & 7));
    Preferences p;
    p.begin("nodenotify", false);
    p.putBytes("off", nodeNotifyOff, sizeof(nodeNotifyOff));
    p.end();
}

void handleApiEspNowNotify() {
    JsonDocument doc;
    deserializeJson(doc, server.arg("plain"));
    int id = doc["node_id"] | 0;
    if (id < 1 || id > 254) { server.send(400, "application/json", "{\"success\":false}"); return; }
    setNodeNotify((uint8_t)id, doc["on"] | true);
    server.send(200, "application/json", "{\"success\":true}");
}

void handleApiEspNow() {
    JsonDocument doc;
    JsonArray arr = doc["nodes"].to<JsonArray>();
    int count = 0;
    unsigned long now = millis();
    for (int i = 0; i < ESPNOW_MAX_NODES; i++) {
        if (!espnow_nodes[i].registered) continue;
        JsonObject n = arr.add<JsonObject>();
        n["id"]     = espnow_nodes[i].node_id;
        n["type"]   = espnow_nodes[i].node_type;
        n["online"] = espnow_nodes[i].online;
        n["since_s"] = (now - espnow_nodes[i].last_heartbeat_ms) / 1000;
        n["notify"]  = nodeNotifyEnabled(espnow_nodes[i].node_id);
        if (nodeData[i].last_update_ms > 0) {
            n["age_s"] = (now - nodeData[i].last_update_ms) / 1000;
            if (nodeData[i].has_air) {
                n["temperature"] = serialized(String(nodeData[i].temperature, 2));
                n["humidity"]    = serialized(String(nodeData[i].humidity,    2));
                n["co2"]         = nodeData[i].co2;
            }
            if (nodeData[i].has_light) {
                n["ppfd"] = serialized(String(nodeData[i].ppfd, 1));
                n["light_sensor_ok"] = nodeData[i].light_sensor_ok;
            }
            if (nodeData[i].has_sensor_channels) {
                JsonArray sp = n["spektrum"].to<JsonArray>();
                for (int j = 0; j < 8; j++) sp.add(nodeData[i].spektrum[j]);
            }
            if (nodeData[i].has_relays)
                n["relay_mask"] = nodeData[i].relay_mask;
            if (nodeData[i].has_pwm) {
                n["pwm_ch1"] = nodeData[i].pwm_ch1;
                n["pwm_ch2"] = nodeData[i].pwm_ch2;
            }
        }
        count++;
    }
    doc["count"] = count;
    // Nicht gekoppelte Nodes, die sich gemeldet haben (siehe espnow_pair())
    JsonArray disc = doc["discovered"].to<JsonArray>();
    for (int i = 0; i < ESPNOW_MAX_DISCOVERED; i++) {
        const espnow_discovered_t& d = espnow_discovered[i];
        if (!d.valid) continue;
        JsonObject o = disc.add<JsonObject>();
        char mac[18];
        snprintf(mac, sizeof(mac), "%02X:%02X:%02X:%02X:%02X:%02X", d.mac[0], d.mac[1], d.mac[2], d.mac[3], d.mac[4], d.mac[5]);
        o["mac"]         = mac;
        o["id"]          = d.node_id;
        o["type"]        = d.node_type;
        o["age_s"]       = (now - d.last_seen_ms) / 1000;
        o["id_conflict"] = d.node_id != NODE_ID_UNASSIGNED && espnow_id_in_use(d.node_id);
        o["can_assign"]  = (d.caps & NODE_CAP_ID_ASSIGN) != 0;
        o["suggest_id"]  = espnow_suggest_id(d);
    }
    String response;
    serializeJson(doc, response);
    server.send(200, "application/json", response);
}

void handleApiEspNowPair() {
    JsonDocument doc;
    deserializeJson(doc, server.arg("plain"));
    const char* macStr = doc["mac"] | "";
    unsigned int m[6];
    if (sscanf(macStr, "%x:%x:%x:%x:%x:%x", &m[0], &m[1], &m[2], &m[3], &m[4], &m[5]) != 6) {
        server.send(400, "application/json", "{\"success\":false,\"error\":\"MAC ungueltig\"}");
        return;
    }
    uint8_t mac[6];
    for (int i = 0; i < 6; i++) mac[i] = (uint8_t)m[i];
    int id = doc["id"] | 0;   // 0 = ID, mit der sich der Node meldet
    if (id < 0 || id > 254) {
        server.send(200, "application/json", "{\"success\":false,\"error\":\"Node-ID muss 1..254 sein\"}");
        return;
    }
    const char* err = espnow_pair(mac, (uint8_t)id);
    JsonDocument res;
    res["success"] = (err == nullptr);
    if (err) res["error"] = err;
    String response;
    serializeJson(res, response);
    server.send(200, "application/json", response);
}

void handleApiEspNowUnpair() {
    JsonDocument doc;
    deserializeJson(doc, server.arg("plain"));
    int idx = espnow_unpair((uint8_t)(doc["node_id"] | 0));
    if (idx >= 0) memset(&nodeData[idx], 0, sizeof(nodeData[idx]));
    server.send(200, "application/json", idx >= 0 ? "{\"success\":true}" : "{\"success\":false,\"error\":\"Node unbekannt\"}");
}

void handleApiPwmSet() {
    if (server.method() != HTTP_POST) { server.send(405, "text/plain", "Method Not Allowed"); return; }
    JsonDocument doc;
    deserializeJson(doc, server.arg("plain"));
    uint8_t  node_id = doc["node_id"] | 0;
    uint16_t ch1     = constrain((int)(doc["ch1"] | 0), 0, 1000);
    uint16_t ch2     = constrain((int)(doc["ch2"] | 0), 0, 1000);
    bool ok = espnow_send_pwm(node_id, ch1, ch2);
    server.send(200, "application/json", ok ? "{\"success\":true}" : "{\"success\":false}");
}

void handleApiRelaySet() {
    if (server.method() != HTTP_POST) { server.send(405, "text/plain", "Method Not Allowed"); return; }
    JsonDocument doc;
    deserializeJson(doc, server.arg("plain"));
    uint8_t node_id = doc["node_id"] | 0;
    uint8_t mask    = doc["mask"]    | 0;
    bool ok = espnow_send_relay_mask(node_id, mask);
    server.send(200, "application/json", ok ? "{\"success\":true}" : "{\"success\":false}");
}

// ========== Scheduler API ==========

// Ueberspringt den 30s-Throttle in loopScheduler() einmalig, wenn sich die Konfiguration
// (Zeiten, manuelle Helligkeit, Aktiv-Schalter) gerade geaendert hat — sonst dauert es bis
// zu 30s, bis eine per Regler/Formular gesetzte Aenderung tatsaechlich an Lichtx4/Analog
// rausgeschrieben wird.
static bool sched_force_check = false;
static int16_t lichtKalibOverride = -1;   // >= 0: Lampen-Kennlinie setzt den 0-10V-Lichtausgang (siehe loopLichtKalib())
static bool sched_force_write = false;    // Lichtausgang neu schreiben, auch wenn sich pct nicht geaendert hat
static float lkKorrigiert(uint8_t pct);   // Kennlinien-Korrektur, siehe unten

void handleApiSchedulerGet() {
    JsonDocument doc;
    doc["enabled"]     = schedConfig.enabled;
    doc["manual_percent"] = schedConfig.manual_percent;
    doc["dawn_start"]  = schedConfig.dawn_start;
    doc["dawn_end"]    = schedConfig.dawn_end;
    doc["dusk_start"]  = schedConfig.dusk_start;
    doc["dusk_end"]    = schedConfig.dusk_end;
    doc["num_ssr"]     = schedConfig.num_ssr;
    doc["kombi_max"]   = kombiConfig.max_pct;
    doc["kombi_mask"]  = kombiConfig.mask;
    if (rtcOK) {
        DateTime now = rtc.now();
        uint16_t now_min = now.hour() * 60 + now.minute();
        doc["now_min"]      = now_min;
        doc["cur_mask"]     = schedConfig.enabled ? schedComputeRelayMask(now_min) : 0;
        doc["cur_ssr_count"] = schedConfig.enabled ? __builtin_popcount(schedComputeRelayMask(now_min)) : 0;
    }
    String response;
    serializeJson(doc, response);
    server.send(200, "application/json", response);
}

void handleApiSchedulerSave() {
    if (server.method() != HTTP_POST) { server.send(405); return; }
    JsonDocument doc;
    deserializeJson(doc, server.arg("plain"));
    if (doc["enabled"].is<bool>())    schedConfig.enabled     = doc["enabled"];
    if (doc["manual_percent"].is<int>()) schedConfig.manual_percent = constrain((int)doc["manual_percent"], 0, 100);
    if (doc["dawn_start"].is<int>())  schedConfig.dawn_start  = constrain((int)doc["dawn_start"], 0, 1439);
    if (doc["dawn_end"].is<int>())    schedConfig.dawn_end    = constrain((int)doc["dawn_end"],   0, 1439);
    if (doc["dusk_start"].is<int>())  schedConfig.dusk_start  = constrain((int)doc["dusk_start"], 0, 1439);
    if (doc["dusk_end"].is<int>())    schedConfig.dusk_end    = constrain((int)doc["dusk_end"],   0, 1439);  // 0 = 00:00, Fenster duerfen ueber Mitternacht gehen (siehe schedRel())
    if (doc["num_ssr"].is<int>())     schedConfig.num_ssr     = constrain((int)doc["num_ssr"],    1, 4);
    if (lichtIstSteckdose())          schedConfig.num_ssr     = lichtSdKanaele();
    saveScheduleConfig();
    if (doc["kombi_max"].is<int>() || doc["kombi_mask"].is<int>()) {
        if (doc["kombi_max"].is<int>())  kombiConfig.max_pct = constrain((int)doc["kombi_max"], 1, 100);
        if (doc["kombi_mask"].is<int>()) kombiConfig.mask    = (int)doc["kombi_mask"] & 0x0F;
        saveKombiConfig();
        sched_force_write = true;
    }
    sched_force_check = true;
    server.send(200, "application/json", "{\"success\":true}");
}

// ========== Tank API ==========

void handleApiTankConfig() {
  JsonDocument doc;
  doc["hoehe_mm"]        = tankConfig.hoehe_mm;
  doc["radius_unten_mm"] = tankConfig.radius_unten_mm;
  doc["radius_oben_mm"]  = tankConfig.radius_oben_mm;
  doc["leer_abstand_mm"] = tankConfig.leer_abstand_mm;
  doc["min_mm"]          = tankConfig.min_mm;
  doc["max_mm"]          = tankConfig.max_mm;
  doc["offset_mm"]       = tankConfig.offset_mm;
  doc["sensor_type"]         = tankSensorConfig.sensor_type;
  doc["druck_null_raw"]      = tankSensorConfig.druck_null_raw;
  doc["druck_counts_pro_mm"] = serialized(String(tankSensorConfig.druck_counts_pro_mm, 3));
  String response;
  serializeJson(doc, response);
  server.send(200, "application/json", response);
}

void handleApiTankConfigSave() {
  if (server.method() != HTTP_POST) {
    server.send(405, "text/plain", "Method Not Allowed");
    return;
  }
  JsonDocument doc;
  deserializeJson(doc, server.arg("plain"));
  if (doc["hoehe_mm"].is<int>())        tankConfig.hoehe_mm        = constrain((int)doc["hoehe_mm"],        50, 2000);
  if (doc["radius_unten_mm"].is<int>()) tankConfig.radius_unten_mm = constrain((int)doc["radius_unten_mm"], 10, 1000);
  if (doc["radius_oben_mm"].is<int>())  tankConfig.radius_oben_mm  = constrain((int)doc["radius_oben_mm"],  10, 1000);
  if (doc["leer_abstand_mm"].is<int>()) tankConfig.leer_abstand_mm = constrain((int)doc["leer_abstand_mm"], 50, 5000);
  if (doc["min_mm"].is<int>())          tankConfig.min_mm          = constrain((int)doc["min_mm"],          20,  500);
  if (doc["max_mm"].is<int>())          tankConfig.max_mm          = constrain((int)doc["max_mm"],         100, 10000);
  if (doc["offset_mm"].is<int>())       tankConfig.offset_mm       = constrain((int)doc["offset_mm"],     -200,  200);
  saveTankConfig();

  if (doc["sensor_type"].is<int>())
    tankSensorConfig.sensor_type = (uint8_t)constrain((int)doc["sensor_type"], 0, 1);
  if (doc["druck_null_raw"].is<long>())
    tankSensorConfig.druck_null_raw = (int32_t)(long)doc["druck_null_raw"];
  if (doc["druck_counts_pro_mm"].is<float>())
    tankSensorConfig.druck_counts_pro_mm = (float)doc["druck_counts_pro_mm"];
  saveTankSensorConfig();

  server.send(200, "application/json", "{\"success\":true}");
}

// ========== Ventil API ==========

void handleApiVentilStatus() {
  JsonDocument doc;
  for (int i = 0; i < BEHAELTER_ANZAHL; i++) {
    JsonObject b = doc["behaelter"][i].to<JsonObject>();
    b["zustand"]        = ventilZustandText(behaelterZustand[i].zustand);
    b["aktiv"]          = ventilConfig.behaelter[i].aktiv;
    b["oeffnungszeit_s"]        = ventilConfig.behaelter[i].oeffnungszeit_s;
    b["pausenzeit_min"]         = ventilConfig.behaelter[i].pausenzeit_min;
    b["oeffnungszeit_s_dunkel"] = ventilConfig.behaelter[i].oeffnungszeit_s_dunkel;
    b["pausenzeit_min_dunkel"]  = ventilConfig.behaelter[i].pausenzeit_min_dunkel;
    b["menge_imp"]              = ventilConfig.behaelter[i].menge_imp;
    b["menge_imp_dunkel"]       = ventilConfig.behaelter[i].menge_imp_dunkel;
    unsigned long vergangen = (millis() - behaelterZustand[i].timerStart) / 1000;
    b["timer_s"]        = vergangen;
  }
  doc["druckaufbau_s"]      = ventilConfig.druckaufbau_s;
  doc["gleiche_zeiten"]     = ventilConfig.gleiche_zeiten;
  doc["nach_menge"]         = ventilConfig.nach_menge;
  doc["nur_pumpe"]            = ventilConfig.nur_pumpe;
  doc["np_spruehen_s"]        = ventilConfig.np_spruehen_s;
  doc["np_pause_min"]         = ventilConfig.np_pause_min;
  doc["np_spruehen_s_dunkel"] = ventilConfig.np_spruehen_s_dunkel;
  doc["np_pause_min_dunkel"]  = ventilConfig.np_pause_min_dunkel;
  doc["np_spray"]             = nurPumpeSprueht();
  doc["np_timer_s"]           = nurPumpeTimerS();
  doc["pumpe_aktiv"]        = pumpeAktiv();
  doc["umwaelzpumpe_aktiv"] = umwaelzpumpeAktiv();
  doc["umwaelz_manuell_s"]  = umwaelzManuellRestS();
  doc["licht_an"]          = lichtAnCached;
  String response;
  serializeJson(doc, response);
  server.send(200, "application/json", response);
}

void handleApiUmwaelzGet() {
  JsonDocument doc;
  doc["aktiv"]          = umwaelzConfig.aktiv;
  doc["laufzeit_s"]      = umwaelzConfig.laufzeit_s;
  doc["pausenzeit_min"]  = umwaelzConfig.pausenzeit_min;
  doc["laeuft"]          = umwaelzpumpeAktiv();
  String response;
  serializeJson(doc, response);
  server.send(200, "application/json", response);
}

void handleApiUmwaelzManuell() {
  JsonDocument doc;
  deserializeJson(doc, server.arg("plain"));
  umwaelzManuell(doc["on"] | false);
  server.send(200, "application/json", "{\"success\":true}");
}

void handleApiUmwaelzSave() {
  if (server.method() != HTTP_POST) { server.send(405); return; }
  JsonDocument doc;
  deserializeJson(doc, server.arg("plain"));
  if (doc["aktiv"].is<bool>())          umwaelzConfig.aktiv          = doc["aktiv"];
  if (doc["laufzeit_s"].is<int>())      umwaelzConfig.laufzeit_s     = constrain((int)doc["laufzeit_s"],     1, 255);
  if (doc["pausenzeit_min"].is<int>())  umwaelzConfig.pausenzeit_min = constrain((int)doc["pausenzeit_min"], 1, 255);
  saveUmwaelzConfig();
  server.send(200, "application/json", "{\"success\":true}");
}

void handleApiVentilConfig() {
  if (server.method() != HTTP_POST) {
    server.send(405, "text/plain", "Method Not Allowed");
    return;
  }
  JsonDocument doc;
  deserializeJson(doc, server.arg("plain"));

  bool wasGleicheZeiten = ventilConfig.gleiche_zeiten;
  bool wasNurPumpe      = ventilConfig.nur_pumpe;

  for (int i = 0; i < BEHAELTER_ANZAHL; i++) {
    if (doc["behaelter"][i]["oeffnungszeit_s"].is<int>())
      ventilConfig.behaelter[i].oeffnungszeit_s = constrain((int)doc["behaelter"][i]["oeffnungszeit_s"], 1, 60);
    if (doc["behaelter"][i]["pausenzeit_min"].is<int>())
      ventilConfig.behaelter[i].pausenzeit_min  = constrain((int)doc["behaelter"][i]["pausenzeit_min"], 1, 60);
    if (doc["behaelter"][i]["oeffnungszeit_s_dunkel"].is<int>())
      ventilConfig.behaelter[i].oeffnungszeit_s_dunkel = constrain((int)doc["behaelter"][i]["oeffnungszeit_s_dunkel"], 1, 60);
    if (doc["behaelter"][i]["pausenzeit_min_dunkel"].is<int>())
      ventilConfig.behaelter[i].pausenzeit_min_dunkel  = constrain((int)doc["behaelter"][i]["pausenzeit_min_dunkel"], 1, 60);
    if (doc["behaelter"][i]["aktiv"].is<bool>())
      ventilConfig.behaelter[i].aktiv = doc["behaelter"][i]["aktiv"];
    if (doc["behaelter"][i]["menge_imp"].is<int>())
      ventilConfig.behaelter[i].menge_imp = constrain((int)doc["behaelter"][i]["menge_imp"], 1, 255);
    if (doc["behaelter"][i]["menge_imp_dunkel"].is<int>())
      ventilConfig.behaelter[i].menge_imp_dunkel = constrain((int)doc["behaelter"][i]["menge_imp_dunkel"], 1, 255);
  }
  if (doc["nach_menge"].is<bool>())
    ventilConfig.nach_menge = doc["nach_menge"];
  if (doc["druckaufbau_s"].is<int>())
    ventilConfig.druckaufbau_s = constrain((int)doc["druckaufbau_s"], 0, 30);
  if (doc["gleiche_zeiten"].is<bool>())
    ventilConfig.gleiche_zeiten = doc["gleiche_zeiten"];
  if (doc["nur_pumpe"].is<bool>())
    ventilConfig.nur_pumpe = doc["nur_pumpe"];
  if (doc["np_spruehen_s"].is<int>())
    ventilConfig.np_spruehen_s = constrain((int)doc["np_spruehen_s"], 1, 120);
  if (doc["np_pause_min"].is<int>())
    ventilConfig.np_pause_min = constrain((int)doc["np_pause_min"], 1, 60);
  if (doc["np_spruehen_s_dunkel"].is<int>())
    ventilConfig.np_spruehen_s_dunkel = constrain((int)doc["np_spruehen_s_dunkel"], 1, 120);
  if (doc["np_pause_min_dunkel"].is<int>())
    ventilConfig.np_pause_min_dunkel = constrain((int)doc["np_pause_min_dunkel"], 1, 60);

  // Im Batch-Modus muessen alle Behaelter dieselbe Zeit haben — Behaelter 1 ist die
  // massgebliche Quelle (das Frontend zeigt dann ohnehin nur noch ein gemeinsames Feld).
  if (ventilConfig.gleiche_zeiten) {
    for (int i = 1; i < BEHAELTER_ANZAHL; i++) {
      ventilConfig.behaelter[i].oeffnungszeit_s        = ventilConfig.behaelter[0].oeffnungszeit_s;
      ventilConfig.behaelter[i].pausenzeit_min         = ventilConfig.behaelter[0].pausenzeit_min;
      ventilConfig.behaelter[i].oeffnungszeit_s_dunkel = ventilConfig.behaelter[0].oeffnungszeit_s_dunkel;
      ventilConfig.behaelter[i].pausenzeit_min_dunkel  = ventilConfig.behaelter[0].pausenzeit_min_dunkel;
      ventilConfig.behaelter[i].menge_imp              = ventilConfig.behaelter[0].menge_imp;
      ventilConfig.behaelter[i].menge_imp_dunkel       = ventilConfig.behaelter[0].menge_imp_dunkel;
    }
  }

  saveVentilConfig();
  // Modus-Wechsel: sauberer Reset, damit kein Ventil aus dem vorherigen Modus offen bleibt.
  if (ventilConfig.gleiche_zeiten != wasGleicheZeiten || ventilConfig.nur_pumpe != wasNurPumpe) {
    resetVentilRuntimeState();
    if (ventilConfig.nur_pumpe) nurPumpeJetzt();   // gleich einmal spruehen statt erst die Pause abzuwarten
  }
  server.send(200, "application/json", "{\"success\":true}");
}

// Nur-Pumpe-Modus: sofort einen Spruehvorgang ausloesen
void handleApiNurPumpeJetzt() {
  if (!ventilConfig.nur_pumpe) {
    server.send(400, "application/json", "{\"error\":\"Nur-Pumpe-Modus ist aus\"}");
    return;
  }
  if (output_test_active() || output_test_pending()) {
    server.send(400, "application/json", "{\"error\":\"Ausgangstest aktiv\"}");
    return;
  }
  nurPumpeJetzt();
  server.send(200, "application/json", "{\"success\":true}");
}

// ========== Manueller Einzelzyklus pro Behaelter ==========
// Button auf der Aeroponik-Seite: oeffnet das Ventil des gewaehlten Behaelters einmal fuer die
// konfigurierte Oeffnungszeit (je nach aktueller Licht-/Dunkelphase, siehe lichtAnCached) und
// schliesst danach automatisch wieder. Nutzt denselben Ausgangs-Direkttest wie beim
// Verkabelungstest/der Durchflussmesser-Kalibrierung -- pausiert dabei die normale Automatik.
static int8_t   manualDoseBehaelter = -1;   // -1 = inaktiv, sonst Index 0..BEHAELTER_ANZAHL-1
static uint32_t manualDoseEndMs     = 0;   // Ende Druckaufbau bzw. (Ventil offen) Ende Oeffnungszeit
static uint8_t  manualDoseSekunden  = 0;
static bool     manualDoseValveOpen = false;
// Der Testmodus wird nicht sofort aktiv, solange gerade ein Giesszyklus laeuft (Ventil offen,
// Druckaufbau oder Nachlauf, siehe output_test_mode()). Bis dahin regelt
// loopVentile() die Pumpe weiter selbst und wuerde sie sofort wieder ausschalten -- daher
// erst starten, wenn output_test_active() true ist.
static bool     manualDoseStarted   = false;
// Mengendosierung: Soll-Impulse + Impulsstand beim Oeffnen; manualDoseEndMs ist dann das
// Sicherheitslimit (siehe ventilMengeLimitMs()).
static uint8_t  manualDoseSollImp   = 0;
static uint32_t manualDoseStartPuls = 0;

void handleApiManualDoseStatus() {
    JsonDocument doc;
    doc["active"] = (manualDoseBehaelter >= 0);
    if (manualDoseBehaelter >= 0) {
        doc["index"] = manualDoseBehaelter;
        doc["waiting"] = !manualDoseStarted;
        uint32_t now = millis();
        uint32_t rest;
        if (!manualDoseStarted)
            rest = ventilConfig.druckaufbau_s + manualDoseSekunden;
        else
            rest = (manualDoseEndMs > now) ? (manualDoseEndMs - now + 999) / 1000 : 0;
        if (manualDoseStarted && !manualDoseValveOpen) rest += manualDoseSekunden;   // Druckaufbau + folgende Spruehzeit
        // Mengendosierung, Ventil offen: Restzeit aus den noch fehlenden Impulsen schaetzen
        if (ventilConfig.nach_menge && manualDoseStarted && manualDoseValveOpen) {
            uint32_t ist  = flowsensor_total_pulses() - manualDoseStartPuls;
            float    rate = flowMonitorConfig.erwartet_impulse_s[manualDoseBehaelter];
            if (rate > 0.1f && ist < manualDoseSollImp) {
                uint32_t est = (uint32_t)((manualDoseSollImp - ist) / rate + 0.999f);
                if (est < rest) rest = est;
            }
            doc["imp_ist"]  = ist;
            doc["imp_soll"] = manualDoseSollImp;
        }
        doc["remaining_s"] = rest;
    }
    String response;
    serializeJson(doc, response);
    server.send(200, "application/json", response);
}

void handleApiManualDoseStart() {
    if (server.method() != HTTP_POST) { server.send(405); return; }
    if (manualDoseBehaelter >= 0) {
        server.send(400, "application/json", "{\"error\":\"Laeuft bereits\"}");
        return;
    }
    JsonDocument doc;
    deserializeJson(doc, server.arg("plain"));
    int idx = doc["index"] | -1;
    if (ventilConfig.nur_pumpe) {   // keine Ventile -- "einmal ausloesen" = einmal spruehen
        nurPumpeJetzt();
        server.send(200, "application/json", "{\"success\":true}");
        return;
    }
    if (idx < 0 || idx >= BEHAELTER_ANZAHL) {
        server.send(400, "application/json", "{\"error\":\"Ungueltiger Index\"}");
        return;
    }
    uint8_t sekunden = lichtAnCached ? ventilConfig.behaelter[idx].oeffnungszeit_s
                                     : ventilConfig.behaelter[idx].oeffnungszeit_s_dunkel;
    manualDoseSollImp = ventilSollImpulse(idx, lichtAnCached);
    if (ventilConfig.nach_menge)   // Sicherheitslimit statt fester Oeffnungszeit
        sekunden = (uint8_t)((ventilMengeLimitMs(idx, manualDoseSollImp) + 999) / 1000);
    output_test_mode(true, true);   // Umwaelzpumpe bleibt unberuehrt; wartet nur auf laufenden Giesszyklus
    manualDoseBehaelter  = idx;
    manualDoseSekunden   = sekunden;
    manualDoseValveOpen  = false;
    manualDoseStarted    = false;   // Pumpe/Ventil schaltet loopManualDose(), sobald Testmodus aktiv
    server.send(200, "application/json", "{\"success\":true}");
}

void handleApiManualDoseCancel() {
    if (server.method() != HTTP_POST) { server.send(405); return; }
    if (manualDoseBehaelter >= 0) {
        if (manualDoseStarted) {
            output_test_set((uint8_t)manualDoseBehaelter, false);
            output_test_set(5, false);
        }
        output_test_mode(false);   // zieht auch eine noch wartende Anfrage zurueck
        manualDoseBehaelter = -1;
        manualDoseStarted   = false;
    }
    server.send(200, "application/json", "{\"success\":true}");
}

void loopManualDose() {
    if (manualDoseBehaelter < 0) return;
    if (!manualDoseStarted) {
        if (!output_test_active()) return;   // Automatik laeuft noch -- warten
        output_test_set(5, true);   // Pumpe an -- erst Druck aufbauen (wie im Automatikbetrieb)
        manualDoseEndMs   = millis() + (uint32_t)ventilConfig.druckaufbau_s * 1000UL;   // Ende Druckaufbau
        manualDoseStarted = true;
        dbgPrintf("Manueller Zyklus Behälter %d: Druckaufbau\n", manualDoseBehaelter + 1);
        return;
    }
    if (!manualDoseValveOpen) {
        // Druckaufbau vorbei -> Duesenventil auf, ab jetzt laeuft die eigentliche Oeffnungszeit
        if (millis() >= manualDoseEndMs) {
            output_test_set((uint8_t)manualDoseBehaelter, true);
            if (ventilConfig.druckaufbau_s > 0) output_test_set(5, false);   // wie Automatik: Pumpe aus beim Spruehen
            manualDoseValveOpen = true;
            manualDoseEndMs     = millis() + (uint32_t)manualDoseSekunden * 1000UL;
            manualDoseStartPuls = flowsensor_total_pulses();
        }
        return;
    }
    bool mengeErreicht = ventilConfig.nach_menge &&
                         flowsensor_total_pulses() - manualDoseStartPuls >= manualDoseSollImp;
    if (mengeErreicht || millis() >= manualDoseEndMs) {
        if (ventilConfig.nach_menge)
            dbgPrintf("Manueller Zyklus Behälter %d: %u von %u Impulsen%s\n", manualDoseBehaelter + 1,
                      (unsigned)(flowsensor_total_pulses() - manualDoseStartPuls), manualDoseSollImp,
                      mengeErreicht ? "" : " -- Sicherheitslimit erreicht");
        output_test_set((uint8_t)manualDoseBehaelter, false);
        output_test_set(5, false);
        output_test_mode(false);
        manualDoseBehaelter = -1;
        manualDoseStarted   = false;
    }
}

// ========== NTP → RTC Sync ==========

void syncRtcMitNtp() {
  if (!rtcOK || WiFi.status() != WL_CONNECTED) return;

  configTzTime(NTP_TZ, NTP_SERVER);

  struct tm timeinfo;
  if (!getLocalTime(&timeinfo, 3000)) {
    dbgPrintln("NTP: kein Signal");
    return;
  }

  // Beide als Lokalzeit vergleichen: RTClib kennt keine Timezone,
  // unixtime() behandelt die gespeicherte Zeit als wäre sie UTC.
  // mktime() würde Lokalzeit → echtes UTC umrechnen → 7200s Offset.
  DateTime ntpLokal(timeinfo.tm_year + 1900, timeinfo.tm_mon + 1,
                    timeinfo.tm_mday, timeinfo.tm_hour,
                    timeinfo.tm_min, timeinfo.tm_sec);
  long abweichung = abs((long)((int32_t)ntpLokal.unixtime() - (int32_t)rtc.now().unixtime()));

  if (abweichung > NTP_MAX_ABWEICHUNG) {
    rtc.adjust(ntpLokal);
    dbgPrintf("RTC gestellt (Abweichung: %ld s)\n", abweichung);
  } else {
    dbgPrintf("RTC OK (Abweichung: %ld s)\n", abweichung);
  }
  lastNtpSync = millis();
}

// ========== OTA ==========

void handleOTAUpdate() {
  if (server.method() != HTTP_POST) {
    server.send(405, "text/plain", "Method Not Allowed");
    return;
  }

  HTTPUpload& upload = server.upload();

  if (upload.status == UPLOAD_FILE_START) {
    dbgPrintf("OTA Start: %s\n", upload.filename.c_str());
    otaInProgress = true;
    esp_task_wdt_reset();
    if (!Update.begin(UPDATE_SIZE_UNKNOWN)) {
      Update.printError(Serial);
    }
  } else if (upload.status == UPLOAD_FILE_WRITE) {
    // Der Upload wird komplett innerhalb eines einzigen loop()-Durchlaufs verarbeitet
    // (blockierendes Lesen in handleClient()) und dauert bei ~1.6MB oft laenger als
    // WDT_TIMEOUT_S -- hier pro empfangenem Chunk fuettern, sonst Watchdog-Reset mitten im Update.
    esp_task_wdt_reset();
    if (Update.write(upload.buf, upload.currentSize) != upload.currentSize) {
      Update.printError(Serial);
    }
  } else if (upload.status == UPLOAD_FILE_END) {
    esp_task_wdt_reset();
    if (Update.end(true)) {
      dbgPrintf("OTA OK: %u bytes\n", upload.totalSize);
      delay(2000);
      ESP.restart();
    } else {
      Update.printError(Serial);
    }
    otaInProgress = false;
  } else if (upload.status == UPLOAD_FILE_ABORTED) {
    // Verbindung waehrend des Uploads abgerissen (Browser neu geladen, WLAN-Aussetzer):
    // Update verwerfen und otaInProgress zuruecksetzen -- sonst bliebe die WLAN-Ueberwachung
    // (pausiert waehrend OTA) bis zum naechsten Neustart abgeschaltet.
    Update.abort();
    otaInProgress = false;
    dbgPrintf("OTA abgebrochen nach %u bytes -- alte Firmware laeuft weiter\n", upload.totalSize);
  }
}

void handleOTAResult() {
  server.sendHeader("Connection", "close");
  server.send(200, "text/plain", Update.hasError() ? "FAIL" : "OK");
}

// ========== Node-OTA (Slave-Firmware) ==========

void handleNodeOtaUpload() {
    HTTPUpload& u = server.upload();
    if (u.status == UPLOAD_FILE_START) {
        ota_buf_node = (uint8_t)server.arg("node_id").toInt();
        if (!ota_buf)
            ota_buf = (uint8_t*)heap_caps_malloc(OTA_BUF_MAX, MALLOC_CAP_SPIRAM);
        ota_buf_len = 0;
        dbgPrintf("[NODE-OTA] Upload Start fuer Node %d\n", ota_buf_node);
    } else if (u.status == UPLOAD_FILE_WRITE) {
        if (ota_buf && ota_buf_len + u.currentSize <= OTA_BUF_MAX) {
            memcpy(ota_buf + ota_buf_len, u.buf, u.currentSize);
            ota_buf_len += u.currentSize;
        }
    } else if (u.status == UPLOAD_FILE_END) {
        dbgPrintf("[NODE-OTA] Upload fertig: %u Bytes\n", (unsigned)ota_buf_len);
    }
}

void handleNodeOtaUploadDone() {
    if (!ota_buf || ota_buf_len == 0) {
        server.send(500, "application/json", "{\"error\":\"Upload fehlgeschlagen\"}");
        return;
    }
    char resp[80];
    snprintf(resp, sizeof(resp), "{\"ok\":true,\"size\":%u,\"node_id\":%u}",
             (unsigned)ota_buf_len, (unsigned)ota_buf_node);
    server.send(200, "application/json", resp);
}

void handleNodeOtaFlash() {
    if (server.method() != HTTP_POST) { server.send(405); return; }
    if (!ota_buf || ota_buf_len == 0) {
        server.send(400, "application/json", "{\"error\":\"Kein Firmware im Buffer\"}");
        return;
    }
    JsonDocument doc;
    deserializeJson(doc, server.arg("plain"));
    uint8_t node_id = doc["node_id"] | 0;
    if (node_id != ota_buf_node) {
        server.send(400, "application/json", "{\"error\":\"node_id passt nicht zum Upload\"}");
        return;
    }
    generateOtaPass();
    WiFi.softAP(OTA_AP_SSID, ota_ap_pass);
    ota_ap_active = true;
    ota_ap_start  = millis();
    dbgPrintf("[NODE-OTA] AP '%s' gestartet  Pass=%s  IP=%s\n",
                  OTA_AP_SSID, ota_ap_pass, WiFi.softAPIP().toString().c_str());
    bool ok = espnow_trigger_ota(node_id, ota_ap_pass);
    char resp[80];
    snprintf(resp, sizeof(resp), "{\"success\":%s,\"size\":%u}",
             ok ? "true" : "false", (unsigned)ota_buf_len);
    server.send(200, "application/json", resp);
}

void handleNodeOtaBin() {
    if (!ota_buf || ota_buf_len == 0) {
        server.send(404, "text/plain", "kein Firmware");
        return;
    }
    dbgPrintf("[NODE-OTA] Sende %u Bytes\n", (unsigned)ota_buf_len);
    server.setContentLength(ota_buf_len);
    server.send(200, "application/octet-stream", "");
    WiFiClient client = server.client();
    const size_t CHUNK = 1024;
    size_t sent = 0;
    while (sent < ota_buf_len) {
        size_t n = min(CHUNK, ota_buf_len - sent);
        size_t w = client.write(ota_buf + sent, n);
        if (w == 0) break;
        sent += w;
    }
    dbgPrintf("[NODE-OTA] Gesendet: %u Bytes\n", (unsigned)sent);
}

// ========== Scheduler Loop ==========

void loopScheduler() {
    static uint8_t  last_mask    = 0xFF;  // 0xFF = unbekannt, erzwingt ersten Send
    static uint8_t  last_percent = 0xFF;
    static uint32_t last_check   = 0;
    if (!sched_force_check && millis() - last_check < 30000) return;
    sched_force_check = false;
    last_check = millis();

    // Analogmodul und GP8403 sind beide stufenlose 0-10V-Ausgaenge — nur das Schreibziel
    // unterscheidet sich. Lichtx4 dagegen bekommt eine gestufte Relais-Maske.
    // Kombi-Betrieb: beides -- stufenlose Hauptlampe plus Lichtx4-Zusatzkanaele (kombiMask).
    bool lichtStufenlos = lichtHatAnalog();
    bool kombi          = lichtIstKombi();
    int16_t kombiMask   = -1;   // >= 0: diese Lichtx4-Maske schreiben (nur Kombi-Betrieb)

    uint8_t pct;
    if (lichtStufenlos && lichtKalibOverride >= 0) {
        pct = (uint8_t)lichtKalibOverride;   // Lampen-Kennlinie laeuft, siehe loopLichtKalib()
        if (kombi) kombiMask = 0;            // Zusatzlicht aus, sonst misst die Kennlinie es mit
    } else if (schedConfig.enabled) {
        if (!rtcOK) return;  // Rampe braucht die Uhrzeit, manuelle Vorgabe unten nicht
        DateTime now;
        if (!rtcNowValid(now)) return;   // gestoerter Lesewert -- Maske nicht anfassen
        uint16_t now_min = now.hour() * 60 + now.minute();
        if (kombi) {
            uint8_t m;
            schedComputeKombi(now_min, pct, m);
            kombiMask = m;
        } else {
            pct = lichtStufenlos
                ? schedComputeBrightnessPercent(now_min)
                : 0;  // im Lichtx4-Zweig unten direkt ueber schedComputeRelayMask() bestimmt
        }
        if (!lichtStufenlos) {
            uint8_t mask = schedComputeRelayMask(now_min);
            if (mask != last_mask || sched_force_write || lichtIstSteckdose()) {
                sched_force_write = false;
                lichtRelaisSchreibe(mask);
                if (mask != last_mask)
                    dbgPrintf("[Sched] Licht-Maske=0x%02X (%d Kanaele an)\n",
                              mask, __builtin_popcount(mask));
                last_mask = mask;
            }
            return;
        }
    } else {
        // Zeitplan deaktiviert: manuelle Prozent-Vorgabe statt Zeitrampe, unabhaengig
        // von der Uhrzeit/RTC. Bei Lichtx4 wird dieselbe Stufen-Quantisierung wie im
        // Zeitplan verwendet, damit sich "50%" konsistent auf die Kanalzahl abbildet.
        pct = schedConfig.manual_percent;
        if (kombi) {
            uint8_t m;
            schedComputeKombiManual(schedConfig.manual_percent, pct, m);
            kombiMask = m;
        }
        if (!lichtStufenlos) {
            uint8_t n = schedConfig.num_ssr;
            if (n == 0 || n > 4) n = 4;
            uint8_t active = (uint8_t)ceilf(pct / 100.0f * n);
            if (active > n) active = n;
            uint8_t mask = (active == 0) ? 0x00 : (uint8_t)((1 << active) - 1);
            if (mask != last_mask || sched_force_write || lichtIstSteckdose()) {
                sched_force_write = false;
                lichtRelaisSchreibe(mask);
                if (mask != last_mask)
                    dbgPrintf("[Sched] Licht-Maske (manuell)=0x%02X (%d Kanaele an)\n",
                              mask, __builtin_popcount(mask));
                last_mask = mask;
            }
            return;
        }
    }

    if (kombiMask >= 0 && ((uint8_t)kombiMask != last_mask || sched_force_write)) {
        rs485_set_licht_mask((uint8_t)kombiMask);
        last_mask = (uint8_t)kombiMask;
        dbgPrintf("[Sched] Kombi: Lichtx4-Zusatzlicht Maske=0x%02X (%d Kanaele an)\n",
                  last_mask, __builtin_popcount(last_mask));
    }

    if (pct != last_percent || sched_force_write) {
        sched_force_write = false;
        // Waehrend der Kennlinien-Messung roh ausgeben, sonst ggf. ueber die gemessene Kennlinie
        // in die Steuerspannung umrechnen, bei der die Lampe pct % ihrer vollen PPFD liefert.
        float outPct = (lichtKalibOverride >= 0) ? pct : lkKorrigiert(pct);
        uint16_t raw = (uint16_t)roundf(outPct / 100.0f * 4095);
        const char* out;
        if (lichtAnalogGp8403()) { gp8403_set_channel(1, raw); out = "GP8403"; }
        else                                                  { rs485_set_analog_ch2(raw);  out = "Analog"; }
        last_percent = pct;
        dbgPrintf("[Sched] Licht-Helligkeit (%s%s)=%u%% -> Steuerspannung %.1f%%\n",
                      lichtKalibOverride >= 0 ? "Kennlinie, " : schedConfig.enabled ? "" : "manuell, ", out, pct, outPct);
    }
}

// ========== Lampen-Kennlinie (0-10V-Lichtausgang gegen PPFD) ==========
// Faehrt den stufenlosen Lichtausgang in 5-%-Schritten von 0 bis 100 % und misst je Schritt
// die PPFD des Multisensors (MS2, AS7341). Zeigt, wie linear die Lampe auf 0-10 V reagiert.
// Je Schritt: LK_SETTLE_MS warten (ein Messtakt des Sensors, damit kein Wert von vor dem
// Umschalten mitzaehlt), dann den MS2 alle 5 s abfragen (rs485_set_ms2_fast_poll) und weiter,
// sobald LK_SAMPLES Werte in Folge innerhalb der Toleranz liegen -- deren Mittel ist der Wert
// der Stufe. Waehrenddessen ist der Zeitplan ueber lichtKalibOverride ueberstimmt.
#define LK_SCHRITT           5             // % je Stufe
#define LK_STUFEN            (100 / LK_SCHRITT + 1)   // 0, 5, ..., 100 %
#define LK_SETTLE_MS         10000UL       // = Messtakt AS7341 im Multimodul/Multisensor
#define LK_SAMPLES           3             // so viele Werte in Folge "gleich"
#define LK_TOL_REL           0.01f         // "gleich": max - min <= 1 % ...
#define LK_TOL_ABS           0.5f          // ... mindestens aber 0,5 umol/m2/s (Dunkelstufen)
#define LK_STEP_TIMEOUT_MS   90000UL       // nie stabil -> letzte Werte nehmen; gar keine -> Abbruch
#define LK_NVS_NS            "lichtkal"

enum LkState : uint8_t { LK_IDLE, LK_SETTLE, LK_SAMPLE, LK_DONE, LK_ERROR };

static struct {
    LkState  state = LK_IDLE;
    uint8_t  step  = 0;
    uint32_t phaseStartMs = 0;
    uint32_t lastSampleMs = 0;     // ms2.last_update_ms des zuletzt verwendeten Werts
    uint8_t  nSamples = 0;          // gueltige Werte in win[] (max. LK_SAMPLES)
    float    win[LK_SAMPLES];       // letzte Werte, aeltester zuerst
    float    ppfd[LK_STUFEN];
    float    spread[LK_STUFEN];    // max - min der gemittelten Werte (Stabilitaet)
    char     error[80] = "";
} lk;

static bool     lkSavedLoaded = false, lkSavedValid = false;
static float    lkSaved[LK_STUFEN];
static uint32_t lkSavedTs = 0;     // Unixzeit (lokal) der gespeicherten Messung
static bool     lkApply = false;   // Korrektur ueber die gespeicherte Kennlinie aktiv (lkKorrigiert())

static void lkLoadSaved() {
    if (lkSavedLoaded) return;
    lkSavedLoaded = true;
    Preferences p;
    if (!p.begin(LK_NVS_NS, true)) return;
    lkSavedValid = p.getBytes("ppfd5", lkSaved, sizeof(lkSaved)) == sizeof(lkSaved);
    lkSavedTs    = p.getUInt("ts", 0);
    lkApply      = p.getBool("apply", false);
    p.end();
}

// Kennlinien-Korrektur: gewuenschter Lichtanteil (0-100 % der vollen PPFD) -> Steuerspannung
// in %, laut gespeicherter Messung. 0 bleibt 0 (aus). Unterhalb der kleinsten Stufe, ab der die
// Lampe ueberhaupt leuchtet, kommt diese Stufe (weiter runter dimmt sie nicht). 100 % wird die
// erste Stufe, ab der sie nicht mehr heller wird. Dazwischen linear zwischen den Messpunkten.
// Ohne gueltige Messung oder mit ausgeschalteter Korrektur: unveraendert.
static float lkKorrigiert(uint8_t pct) {
    lkLoadSaved();
    if (!lkApply || !lkSavedValid || pct == 0) return pct;
    float basis = lkSaved[0], top = basis;
    for (uint8_t i = 0; i < LK_STUFEN; i++) if (lkSaved[i] > top) top = lkSaved[i];
    if (top - basis < 5.0f) return pct;   // keine brauchbare Messung (Lampe nie an?)

    // relativer Lichtanteil je Stufe, monoton gemacht (Messrauschen darf nicht rueckwaerts laufen)
    float rel[LK_STUFEN], lauf = 0;
    for (uint8_t i = 0; i < LK_STUFEN; i++) {
        float r = (lkSaved[i] - basis) / (top - basis) * 100.0f;
        lauf = max(lauf, min(r, 100.0f));
        rel[i] = lauf;
    }
    float want = pct;
    for (uint8_t i = 1; i < LK_STUFEN; i++) {
        if (rel[i] <= rel[i - 1]) continue;   // flaches Stueck (aus bzw. schon voll) ueberspringen
        if (want <= rel[i]) {
            if (rel[i - 1] <= 0.0f) return i * LK_SCHRITT;   // unterste Stufe, ab der sie leuchtet
            return (i - 1) * LK_SCHRITT + (want - rel[i - 1]) / (rel[i] - rel[i - 1]) * LK_SCHRITT;
        }
    }
    return 100.0f;
}

static void lkSetOutput(int16_t pct) {
    lichtKalibOverride = pct;
    sched_force_check  = true;   // loopScheduler() schreibt sofort statt erst nach 30 s
    rs485_set_ms2_fast_poll(pct >= 0);
}

static void lkStop(LkState endState, const char* error) {
    lk.state = endState;
    strlcpy(lk.error, error ? error : "", sizeof(lk.error));
    lkSetOutput(-1);             // Zeitplan/manuelle Vorgabe uebernimmt wieder
    if (endState == LK_DONE) {
        lkLoadSaved();
        memcpy(lkSaved, lk.ppfd, sizeof(lkSaved));
        DateTime now;
        lkSavedTs    = (rtcOK && rtcNowValid(now)) ? now.unixtime() : 0;
        lkSavedValid = true;
        Preferences p;
        p.begin(LK_NVS_NS, false);
        p.putBytes("ppfd5", lkSaved, sizeof(lkSaved));
        p.putUInt("ts", lkSavedTs);
        p.end();
        dbgPrintln("[Kennlinie] fertig, gespeichert");
    } else {
        dbgPrintf("[Kennlinie] beendet: %s\n", lk.error);
    }
}

static void lkStartStep(uint8_t step) {
    lk.step         = step;
    lk.state        = LK_SETTLE;
    lk.phaseStartMs = millis();
    lkSetOutput(step * LK_SCHRITT);
    dbgPrintf("[Kennlinie] Stufe %u%%\n", step * LK_SCHRITT);
}

static const char* lkStartError() {
    if (lk.state == LK_SETTLE || lk.state == LK_SAMPLE) return "Messung laeuft bereits";
    if (!lichtHatAnalog())
        return "Lichtausgang ist kein 0-10V-Ausgang (Klima -> Geraete)";
    const Rs485SensorData& ms2 = rs485_get_ms2();
    if (!ms2.online || !(ms2.status & 0x02)) return "Kein PPFD-Wert vom Multisensor (AS7341)";
    return nullptr;
}

void loopLichtKalib() {
    if (lk.state != LK_SETTLE && lk.state != LK_SAMPLE) return;
    // Geraete-Auswahl waehrend der Messung geaendert -> Override wirkt nicht mehr
    if (!lichtHatAnalog()) {
        lkStop(LK_ERROR, "Lichtausgang waehrend der Messung umgestellt");
        return;
    }
    const Rs485SensorData& ms2 = rs485_get_ms2();
    uint32_t now = millis();

    if (lk.state == LK_SETTLE) {
        if (now - lk.phaseStartMs < LK_SETTLE_MS) return;
        lk.state        = LK_SAMPLE;
        lk.lastSampleMs = ms2.last_update_ms;   // erst den naechsten, neuen Wert nehmen
        lk.nSamples     = 0;
        return;
    }

    // LK_SAMPLE: jeden neuen Poll-Wert ins Fenster schieben
    bool ppfdOk = ms2.online && (ms2.status & 0x02);
    bool stabil = false;
    if (ppfdOk && ms2.last_update_ms != lk.lastSampleMs) {
        lk.lastSampleMs = ms2.last_update_ms;
        if (lk.nSamples == LK_SAMPLES) {
            memmove(lk.win, lk.win + 1, (LK_SAMPLES - 1) * sizeof(float));
            lk.nSamples--;
        }
        lk.win[lk.nSamples++] = ms2.ppfd;
        if (lk.nSamples == LK_SAMPLES) {
            float mn = lk.win[0], mx = lk.win[0];
            for (uint8_t i = 1; i < LK_SAMPLES; i++) { mn = min(mn, lk.win[i]); mx = max(mx, lk.win[i]); }
            stabil = (mx - mn) <= max(LK_TOL_ABS, mx * LK_TOL_REL);
        }
    }
    bool timeout = now - lk.phaseStartMs > LK_STEP_TIMEOUT_MS;
    if (!stabil && !timeout) return;
    if (lk.nSamples == 0) {
        lkStop(LK_ERROR, "Keine PPFD-Werte mehr vom Multisensor (AS7341)");
        return;
    }
    float sum = 0, mn = lk.win[0], mx = lk.win[0];
    for (uint8_t i = 0; i < lk.nSamples; i++) { sum += lk.win[i]; mn = min(mn, lk.win[i]); mx = max(mx, lk.win[i]); }
    lk.ppfd[lk.step]   = sum / lk.nSamples;
    lk.spread[lk.step] = mx - mn;
    dbgPrintf("[Kennlinie] %u%% -> %.1f umol/m2/s (Streuung %.1f%s) nach %lu s\n",
              lk.step * LK_SCHRITT, lk.ppfd[lk.step], lk.spread[lk.step],
              stabil ? "" : ", nicht stabil geworden", (unsigned long)((now - lk.phaseStartMs) / 1000));
    if (lk.step + 1 < LK_STUFEN) lkStartStep(lk.step + 1);
    else                         lkStop(LK_DONE, nullptr);
}

void handleApiLichtKalib() {
    lkLoadSaved();
    JsonDocument doc;
    static const char* names[] = { "idle", "running", "running", "done", "error" };
    doc["state"] = names[lk.state];
    doc["schritt"] = LK_SCHRITT;
    if (lk.state == LK_SETTLE || lk.state == LK_SAMPLE) {
        doc["step_pct"] = lk.step * LK_SCHRITT;
        doc["phase"]    = lk.state == LK_SETTLE ? "settle" : "sample";
        doc["samples"]  = lk.nSamples;
        // grobe Restzeit: je offener Stufe Einschwingen + LK_SAMPLES Polls a 5 s
        uint32_t perStep = LK_SETTLE_MS / 1000 + LK_SAMPLES * 5;
        doc["remaining_s"] = (LK_STUFEN - lk.step) * perStep;
    }
    if (lk.error[0]) doc["error"] = lk.error;
    if (lk.state != LK_IDLE) {
        JsonArray cur = doc["current"].to<JsonArray>();
        uint8_t done = (lk.state == LK_DONE) ? LK_STUFEN : lk.step;
        for (uint8_t i = 0; i < done; i++) cur.add(serialized(String(lk.ppfd[i], 1)));
    }
    if (lkSavedValid) {
        JsonObject s = doc["saved"].to<JsonObject>();
        s["ts"] = lkSavedTs;
        JsonArray a = s["ppfd"].to<JsonArray>();
        for (uint8_t i = 0; i < LK_STUFEN; i++) a.add(serialized(String(lkSaved[i], 1)));
    }
    doc["start_error"] = lkStartError() ? lkStartError() : "";
    doc["apply"]       = lkApply;
    String response;
    serializeJson(doc, response);
    server.send(200, "application/json", response);
}

void handleApiLichtKalibStart() {
    const char* err = lkStartError();
    if (err) {
        JsonDocument doc;
        doc["success"] = false;
        doc["error"]   = err;
        String response;
        serializeJson(doc, response);
        server.send(200, "application/json", response);
        return;
    }
    for (uint8_t i = 0; i < LK_STUFEN; i++) { lk.ppfd[i] = NAN; lk.spread[i] = 0; }
    lk.error[0] = 0;
    lkStartStep(0);
    server.send(200, "application/json", "{\"success\":true}");
}

void handleApiLichtKalibAbort() {
    if (lk.state == LK_SETTLE || lk.state == LK_SAMPLE) lkStop(LK_ERROR, "Abgebrochen");
    server.send(200, "application/json", "{\"success\":true}");
}

void handleApiLichtKalibApply() {
    JsonDocument doc;
    deserializeJson(doc, server.arg("plain"));
    lkLoadSaved();
    bool on = doc["apply"] | false;
    if (on && !lkSavedValid) {
        server.send(200, "application/json", "{\"success\":false,\"error\":\"Noch keine vollstaendige Messung gespeichert\"}");
        return;
    }
    lkApply = on;
    Preferences p;
    p.begin(LK_NVS_NS, false);
    p.putBool("apply", lkApply);
    p.end();
    sched_force_write = true;   // Lichtausgang sofort mit/ohne Korrektur neu schreiben
    sched_force_check = true;
    dbgPrintf("[Kennlinie] Korrektur %s\n", lkApply ? "an" : "aus");
    server.send(200, "application/json", "{\"success\":true}");
}

// ========== CO2-Steuerung ==========
// Hysterese: CO2 <= co2_min -> Ausgang EIN, CO2 >= co2_max -> Ausgang AUS,
// dazwischen bleibt der Zustand erhalten. CO2-Quelle ist der RS485-Multisensor (MS2).

static bool co2OutputOn = false;

void loopCo2Ctrl() {
    if (!co2Config.enabled) return;
    static uint32_t last_check = 0;
    if (millis() - last_check < 5000) return;
    last_check = millis();

    const Rs485SensorData& ms2 = rs485_get_ms2();
    if (!ms2_co2_ok(ms2)) return;  // keine verlaessliche CO2-Messung (offline, kein CO2-Sensor, ENS160 waermt auf)

    if (ms2.co2_ppm <= co2Config.co2_min)      co2OutputOn = true;
    else if (ms2.co2_ppm >= co2Config.co2_max) co2OutputOn = false;
    // sonst: Zustand halten (Hysterese-Band)

    int idx = findNodeIndex(co2Config.target_node_id);
    if (idx < 0 || !espnow_nodes[idx].online) return;
    uint8_t bit  = co2Config.target_relay_bit & 0x03;
    uint8_t mask = nodeData[idx].relay_mask;
    uint8_t want = co2OutputOn ? (mask | (1 << bit)) : (mask & ~(1 << bit));
    if (want != mask) {
        if (espnow_send_relay_mask(co2Config.target_node_id, want))
            dbgPrintf("[CO2] Node %d Bit %d -> %s (CO2=%u ppm)\n",
                          co2Config.target_node_id, bit, co2OutputOn ? "EIN" : "AUS", ms2.co2_ppm);
    }
}

// ========== CO2 API ==========

void handleApiCo2Get() {
    JsonDocument doc;
    doc["enabled"]          = co2Config.enabled;
    doc["target_node_id"]   = co2Config.target_node_id;
    doc["target_relay_bit"] = co2Config.target_relay_bit;
    doc["co2_min"]          = co2Config.co2_min;
    doc["co2_max"]          = co2Config.co2_max;
    doc["output_on"]        = co2OutputOn;
    doc["node_state"]       = steckdoseRelais(co2Config.target_node_id, co2Config.target_relay_bit);   // -1 = offline
    const Rs485SensorData& ms2 = rs485_get_ms2();
    doc["co2_online"]       = ms2_co2_ok(ms2);
    if (ms2_co2_ok(ms2)) doc["co2_now"] = ms2.co2_ppm;
    doc["co2_geschaetzt"]   = ms2_co2_geschaetzt(ms2);
    String response;
    serializeJson(doc, response);
    server.send(200, "application/json", response);
}

void handleApiCo2Save() {
    if (server.method() != HTTP_POST) { server.send(405); return; }
    JsonDocument doc;
    deserializeJson(doc, server.arg("plain"));
    if (doc["enabled"].is<bool>())          co2Config.enabled          = doc["enabled"];
    if (doc["target_node_id"].is<int>())    co2Config.target_node_id   = constrain((int)doc["target_node_id"],   0, 254);
    if (doc["target_relay_bit"].is<int>())  co2Config.target_relay_bit = constrain((int)doc["target_relay_bit"], 0, 3);
    if (doc["co2_min"].is<int>())           co2Config.co2_min          = constrain((int)doc["co2_min"], 0, 5000);
    if (doc["co2_max"].is<int>())           co2Config.co2_max          = constrain((int)doc["co2_max"], 0, 5000);
    saveCo2Config();
    server.send(200, "application/json", "{\"success\":true}");
}

// ========== Luftbefeuchtung-Steuerung ==========
// 1:1 Kopie der CO2-Steuerung (siehe oben), nur mit Luftfeuchte statt CO2 als Regelgroesse.
// Hysterese: Feuchte <= humid_min -> Ausgang EIN, Feuchte >= humid_max -> Ausgang AUS,
// dazwischen bleibt der Zustand erhalten. Feuchte-Quelle ist der RS485-Multisensor (MS2).

static bool humidOutputOn = false;

void loopHumidCtrl() {
    if (!humidConfig.enabled) return;
    static uint32_t last_check = 0;
    if (millis() - last_check < 5000) return;
    last_check = millis();

    const Rs485SensorData& ms2 = rs485_get_ms2();
    // bit0 der MS2-Status (siehe Multimodul rs485_slave.h) = SCD41 liefert gerade gueltige
    // Werte. ms2.online allein heisst nur "Modbus-Antwort kam an", nicht "Wert ist frisch" --
    // bei haengendem/deaktiviertem AS7341 kam frueher trotzdem eine Antwort mit Feuchte=0%.
    bool humValid = ms2.online && (ms2.status & 0x01);

    if (!humValid) {
        // Keine verlaessliche Feuchte-Messung -> sicherheitshalber abschalten, statt den
        // zuletzt bekannten Zustand (moeglicherweise "EIN") blind weiterlaufen zu lassen.
        humidOutputOn = false;
    } else if (vpdConfig.enabled && vpdConfig.use_humid) {
        // VPD-Regelung fuehrt (siehe vpdctrl.cpp, loopVpdCtrl) -- Min/Max hier bleibt unbenutzt
        humidOutputOn = vpdState.valid && vpdState.humidWant;
    } else {
        uint16_t humNow = (uint16_t)roundf(ms2.hum_pct * 10.0f);
        if (humNow <= humidConfig.humid_min)      humidOutputOn = true;
        else if (humNow >= humidConfig.humid_max) humidOutputOn = false;
        // sonst: Zustand halten (Hysterese-Band)
    }

    int idx = findNodeIndex(humidConfig.target_node_id);
    if (idx < 0 || !espnow_nodes[idx].online) return;
    uint8_t bit  = humidConfig.target_relay_bit & 0x03;
    uint8_t mask = nodeData[idx].relay_mask;
    uint8_t want = humidOutputOn ? (mask | (1 << bit)) : (mask & ~(1 << bit));
    if (want != mask) {
        if (espnow_send_relay_mask(humidConfig.target_node_id, want)) {
            if (humValid)
                dbgPrintf("[HUMID] Node %d Bit %d -> %s (Feuchte=%.1f%%)\n",
                              humidConfig.target_node_id, bit, humidOutputOn ? "EIN" : "AUS", ms2.hum_pct);
            else
                dbgPrintf("[HUMID] Node %d Bit %d -> AUS (keine gueltige Feuchte-Messung)\n",
                              humidConfig.target_node_id, bit);
        }
    }
}

// ========== Luftbefeuchtung API ==========

void handleApiHumidGet() {
    JsonDocument doc;
    doc["enabled"]          = humidConfig.enabled;
    doc["target_node_id"]   = humidConfig.target_node_id;
    doc["target_relay_bit"] = humidConfig.target_relay_bit;
    doc["humid_min"]        = humidConfig.humid_min;
    doc["humid_max"]        = humidConfig.humid_max;
    doc["output_on"]        = humidOutputOn;
    doc["node_state"]       = steckdoseRelais(humidConfig.target_node_id, humidConfig.target_relay_bit);   // -1 = offline
    const Rs485SensorData& ms2 = rs485_get_ms2();
    doc["humid_online"]     = ms2_klima_ok(ms2);
    if (ms2_klima_ok(ms2)) doc["humid_now"] = serialized(String(ms2.hum_pct, 1));
    doc["vpd"]              = vpdConfig.enabled && vpdConfig.use_humid;   // Min/Max ruhen dann
    doc["pulse_pause"]      = vpdConfig.enabled && vpdConfig.use_humid && vpdState.humidDemand && !humidOutputOn;
    if (vpdState.valid) {
        doc["vpd_min"] = serialized(String(vpdState.sollMin, 2));
        doc["vpd_max"] = serialized(String(vpdState.sollMax, 2));
    }
    String response;
    serializeJson(doc, response);
    server.send(200, "application/json", response);
}

void handleApiHumidSave() {
    if (server.method() != HTTP_POST) { server.send(405); return; }
    JsonDocument doc;
    deserializeJson(doc, server.arg("plain"));
    if (doc["enabled"].is<bool>())          humidConfig.enabled          = doc["enabled"];
    if (doc["target_node_id"].is<int>())    humidConfig.target_node_id   = constrain((int)doc["target_node_id"],   0, 254);
    if (doc["target_relay_bit"].is<int>())  humidConfig.target_relay_bit = constrain((int)doc["target_relay_bit"], 0, 3);
    if (doc["humid_min"].is<int>())         humidConfig.humid_min        = constrain((int)doc["humid_min"], 0, 1000);
    if (doc["humid_max"].is<int>())         humidConfig.humid_max        = constrain((int)doc["humid_max"], 0, 1000);
    saveHumidConfig();
    server.send(200, "application/json", "{\"success\":true}");
}

// ========== Zeltheizung (heizctrl.h) ==========
// Steckdosen-Ausgang nach Zelttemperatur (MS2), Soll je Licht an/aus, hoechstens
// HEIZ_ABSTAND_MAX_10 unter "Temperatur max" der VPD-Regelung (dort faehrt die Abluft hoch).
// Temperatur <= Soll - Hysterese -> EIN, >= Soll -> AUS (sofort), Wiedereinschalten fruehestens
// HEIZ_MIN_AUS_MS nach dem Ausschalten. Ohne gueltige Zelttemperatur: AUS.

static bool     heizOutputOn    = false;
static uint32_t heizLastOff     = 0;      // millis() beim letzten Ausschalten (0 = noch nie)
static bool     heizWarten      = false;  // Bedarf da, Mindest-Auszeit laeuft noch (Anzeige)
static bool     heizForceCheck  = false;

static float heizSollAktuell(bool* gedeckelt = nullptr) {
    float soll = (lichtAnCached ? heizConfig.soll_tag : heizConfig.soll_nacht) / 10.0f;
    float cap  = vpdConfig.temp_max - HEIZ_ABSTAND_MAX_10 / 10.0f;
    if (gedeckelt) *gedeckelt = soll > cap;
    return soll > cap ? cap : soll;
}

// Setzt nur das eine Bit des Ziel-Nodes; true = Zustand stimmt bzw. Befehl gesendet
static bool heizSchalte(uint8_t node, uint8_t bit, bool on) {
    int idx = findNodeIndex(node);
    if (idx < 0 || !espnow_nodes[idx].online) return false;
    bit &= 0x03;
    uint8_t mask = nodeData[idx].relay_mask;
    uint8_t want = on ? (mask | (1 << bit)) : (mask & ~(1 << bit));
    if (want == mask) return true;
    return espnow_send_relay_mask(node, want);
}

void loopHeizCtrl() {
    static uint32_t last_check = 0;
    static bool     offPending = false;   // nach dem Deaktivieren Steckdose noch sicher ausschalten
    if (!heizConfig.enabled) {
        heizOutputOn = false;
        heizWarten   = false;
        if (offPending && millis() - last_check >= 5000) {
            last_check = millis();
            if (heizSchalte(heizConfig.target_node_id, heizConfig.target_relay_bit, false)) offPending = false;
        }
        return;
    }
    offPending = true;
    // Erst den echten Lichtstatus abwarten (sonst kurz das Tag-Soll nach dem Start)
    if (!lichtStatusBekannt && millis() < 30000) return;
    if (!heizForceCheck && millis() - last_check < 5000) return;
    heizForceCheck = false;
    last_check = millis();

    const Rs485SensorData& ms2 = rs485_get_ms2();
    bool  ok   = ms2_klima_ok(ms2);
    float soll = heizSollAktuell();
    bool  want = heizOutputOn;
    if (!ok)                                                  want = false;
    else if (ms2.temp_c >= soll)                              want = false;
    else if (ms2.temp_c <= soll - heizConfig.hyst / 10.0f)    want = true;
    // sonst: Zustand halten (Hysterese-Band)

    heizWarten = false;
    if (want && !heizOutputOn && heizLastOff != 0 && millis() - heizLastOff < HEIZ_MIN_AUS_MS) {
        want = false;
        heizWarten = true;
    }
    if (want != heizOutputOn) {
        heizOutputOn = want;
        if (!want) heizLastOff = millis();
        if (ok) dbgPrintf("[HEIZ] -> %s (Zelt %.1f °C, Soll %.1f °C)\n", want ? "EIN" : "AUS", ms2.temp_c, soll);
        else    dbgPrintln("[HEIZ] -> AUS (keine gueltige Zelttemperatur)");
    }
    heizSchalte(heizConfig.target_node_id, heizConfig.target_relay_bit, heizOutputOn);
}

// ========== Entfeuchter (entfctrl.h) ==========
// Automatik: vpdState.dehumDemand (VPD-Regelung) mit Mindest-An-/Auszeit fuer den Kompressor;
// Manuell: Vorgaben aus der Konfiguration. Der Befehl geht bei Aenderung sofort und sonst alle
// ENTF_CMD_MS als Lebenszeichen an den Node (ohne ihn schaltet der Node nach 10 min in den Notbetrieb).
static bool     entfOutputOn   = false;   // Vorgabe der Steuerung (Automatik)
static uint32_t entfSwitchMs   = 0;       // letzte Umschaltung der Vorgabe
static bool     entfWarten     = false;   // Bedarf da, Mindestzeit laeuft noch (Anzeige)
static uint32_t entfOnSinceMs  = 0;       // laeuft laut Geraet seit ...
static bool     entfForceSend  = false;

static bool entfNodeOnline() { return entfConfig.node_id && espnow_node_online(entfConfig.node_id); }
static bool entfStatusFrisch() { return entfStatus.has && millis() - entfStatus.last_ms < 60000UL; }
bool entfLaeuft() { return entfStatusFrisch() && (entfStatus.flags & DEHUM_F_ON); }
uint32_t entfLaufzeitS() { return entfLaeuft() && entfOnSinceMs ? (millis() - entfOnSinceMs) / 1000 : 0; }
bool entfAutoVerfuegbar() {
    return entfConfig.modus == ENTF_MODUS_AUTO && entfNodeOnline() && entfStatusFrisch() &&
           (entfStatus.flags & DEHUM_F_UART_OK);
}
// Vorlauf-Fenster: vorlauf_min vor Beginn des Sonnenuntergangs bis nachlauf_min nach dessen Ende
bool entfVorlaufJetzt() {
    if (!schedConfig.enabled || !rtcOK || entfConfig.vorlauf_min + entfConfig.nachlauf_min == 0) return false;
    DateTime t = rtc.now();
    int now = t.hour() * 60 + t.minute();
    int a = ((int)schedConfig.dusk_start - entfConfig.vorlauf_min + 1440) % 1440;
    int b = ((int)schedConfig.dusk_end + entfConfig.nachlauf_min) % 1440;
    return a <= b ? (now >= a && now < b) : (now >= a || now < b);
}

void loopEntfCtrl() {
    static uint32_t lastSend = 0;
    static bool     lastOnFlag = false;
    // Laufzeit am Stueck (fuer "Abluft erst nach 10 min Entfeuchter")
    bool on = entfLaeuft();
    if (on && !lastOnFlag) entfOnSinceMs = millis();
    if (!on) entfOnSinceMs = 0;
    lastOnFlag = on;

    if (!entfConfig.node_id) { entfOutputOn = false; entfWarten = false; return; }
    if (entfConfig.modus == ENTF_MODUS_AUS) {
        entfOutputOn = false; entfWarten = false;
        // Node freigeben (kein Notbetrieb), gelegentlich wiederholen falls er neu gestartet ist
        if ((entfForceSend || millis() - lastSend >= 5 * ENTF_CMD_MS) && entfNodeOnline()) {
            uint8_t p[DEHUM_CMD_LEN] = { CMD_DEHUM_SET, DEHUM_CMD_FREIGABE, 0, 0, 0 };
            if (espnow_send_command(entfConfig.node_id, p, sizeof(p))) { lastSend = millis(); entfForceSend = false; }
        }
        return;
    }

    bool    wantOn;
    uint8_t mode, soll;
    if (entfConfig.modus == ENTF_MODUS_MANUELL) {
        wantOn = entfConfig.man_on; mode = entfConfig.man_mode; soll = entfConfig.man_soll;
        entfWarten = false;
        entfOutputOn = wantOn;
    } else {
        // Automatik -- ohne VPD-Regelung kein Bedarf (Entfeuchter bleibt aus)
        bool demand = vpdConfig.enabled && vpdState.dehumDemand;
        uint32_t since = millis() - entfSwitchMs;
        bool firstSwitch = entfSwitchMs == 0;
        entfWarten = false;
        if (demand && !entfOutputOn) {
            if (firstSwitch || since >= (uint32_t)entfConfig.min_aus_min * 60000UL) {
                entfOutputOn = true; entfSwitchMs = millis();
                dbgPrintf("[ENTF] -> EIN (Blatt-VPD %.2f, Soll %.2f-%.2f%s)\n", vpdState.vpdLeaf, vpdState.sollMin,
                          vpdState.sollMax, (vpdState.reasons & VPD_R_PRE_DUSK) ? ", Vorlauf Licht-aus" : "");
                entfForceSend = true;
            } else entfWarten = true;
        } else if (!demand && entfOutputOn) {
            if (since >= (uint32_t)entfConfig.min_an_min * 60000UL) {
                entfOutputOn = false; entfSwitchMs = millis();
                dbgPrintf("[ENTF] -> AUS (Blatt-VPD %.2f, Soll %.2f-%.2f)\n", vpdState.vpdLeaf, vpdState.sollMin, vpdState.sollMax);
                entfForceSend = true;
            } else entfWarten = true;
        }
        wantOn = entfOutputOn; mode = DEHUM_MODE_DAUER; soll = ENTF_AUTO_SOLL;
    }

    if (!entfForceSend && millis() - lastSend < ENTF_CMD_MS) return;
    if (!entfNodeOnline()) return;
    uint8_t p[DEHUM_CMD_LEN] = { CMD_DEHUM_SET, (uint8_t)(wantOn ? 1 : 0), mode, entfConfig.fan, soll };
    if (espnow_send_command(entfConfig.node_id, p, sizeof(p))) {
        lastSend = millis();
        entfForceSend = false;
    }
}

void handleApiEntfGet() {
    JsonDocument doc;
    doc["modus"]        = entfConfig.modus;
    doc["node_id"]      = entfConfig.node_id;
    doc["fan"]          = entfConfig.fan;
    doc["vorlauf_min"]  = entfConfig.vorlauf_min;
    doc["nachlauf_min"] = entfConfig.nachlauf_min;
    doc["min_aus_min"]  = entfConfig.min_aus_min;
    doc["min_an_min"]   = entfConfig.min_an_min;
    doc["man_on"]       = (bool)entfConfig.man_on;
    doc["man_mode"]     = entfConfig.man_mode;
    doc["man_soll"]     = entfConfig.man_soll;
    doc["vpd_enabled"]  = vpdConfig.enabled;
    doc["want_on"]      = entfConfig.modus == ENTF_MODUS_MANUELL ? (bool)entfConfig.man_on : entfOutputOn;
    doc["demand"]       = vpdState.dehumDemand;
    doc["warten"]       = entfWarten;
    doc["vorlauf"]      = entfVorlaufJetzt();
    doc["online"]       = entfNodeOnline();
    doc["has"]          = entfStatusFrisch();
    if (entfStatusFrisch()) {
        doc["on"]       = (entfStatus.flags & DEHUM_F_ON) != 0;
        doc["uart_ok"]  = (entfStatus.flags & DEHUM_F_UART_OK) != 0;
        doc["fallback"] = (entfStatus.flags & DEHUM_F_FALLBACK) != 0;
        doc["mode"]     = entfStatus.mode;
        doc["dev_fan"]  = entfStatus.fan;
        doc["dev_soll"] = entfStatus.soll;
        doc["dev_hum"]  = entfStatus.ist;
        doc["dev_temp"] = serialized(String(entfStatus.temp, 1));
        doc["err"]      = entfStatus.err;
        doc["lauf_s"]   = entfLaufzeitS();
        doc["age_s"]    = (millis() - entfStatus.last_ms) / 1000;
    }
    JsonArray nodes = doc["nodes"].to<JsonArray>();   // gekoppelte Entfeuchter-Nodes zur Auswahl
    for (int i = 0; i < ESPNOW_MAX_NODES; i++)
        if (espnow_nodes[i].registered && espnow_nodes[i].node_type == NODE_TYPE_DEHUM) nodes.add(espnow_nodes[i].node_id);
    String response;
    serializeJson(doc, response);
    server.send(200, "application/json", response);
}

void handleApiEntfSave() {
    JsonDocument doc;
    if (deserializeJson(doc, server.arg("plain"))) { server.send(400, "application/json", "{\"success\":false}"); return; }
    if (doc["modus"].is<int>())        entfConfig.modus        = constrain((int)doc["modus"], 0, 2);
    if (doc["node_id"].is<int>())      entfConfig.node_id      = constrain((int)doc["node_id"], 0, 254);
    if (doc["fan"].is<int>())        { int f = doc["fan"]; entfConfig.fan = f <= 40 ? 40 : f <= 60 ? 60 : 80; }
    if (doc["vorlauf_min"].is<int>())  entfConfig.vorlauf_min  = constrain((int)doc["vorlauf_min"], 0, 120);
    if (doc["nachlauf_min"].is<int>()) entfConfig.nachlauf_min = constrain((int)doc["nachlauf_min"], 0, 120);
    if (doc["min_aus_min"].is<int>())  entfConfig.min_aus_min  = constrain((int)doc["min_aus_min"], 1, 30);
    if (doc["min_an_min"].is<int>())   entfConfig.min_an_min   = constrain((int)doc["min_an_min"], 1, 30);
    if (doc["man_on"].is<bool>())      entfConfig.man_on       = doc["man_on"] ? 1 : 0;
    if (doc["man_mode"].is<int>())     entfConfig.man_mode     = constrain((int)doc["man_mode"], 1, 4);
    if (doc["man_soll"].is<int>())     entfConfig.man_soll     = constrain((int)doc["man_soll"], 35, 85);
    saveEntfConfig();
    entfForceSend = true;
    server.send(200, "application/json", "{\"success\":true}");
}

void handleApiHeizGet() {
    JsonDocument doc;
    bool gedeckelt = false;
    float soll = heizSollAktuell(&gedeckelt);
    doc["enabled"]          = heizConfig.enabled;
    doc["target_node_id"]   = heizConfig.target_node_id;
    doc["target_relay_bit"] = heizConfig.target_relay_bit;
    doc["soll_tag"]         = heizConfig.soll_tag;     // Zehntel °C
    doc["soll_nacht"]       = heizConfig.soll_nacht;
    doc["hyst"]             = heizConfig.hyst;
    doc["output_on"]        = heizOutputOn;
    doc["warten"]           = heizWarten;
    doc["node_state"]       = steckdoseRelais(heizConfig.target_node_id, heizConfig.target_relay_bit);   // -1 = offline
    const Rs485SensorData& ms2 = rs485_get_ms2();
    doc["temp_online"]      = ms2_klima_ok(ms2);
    if (ms2_klima_ok(ms2)) doc["temp_now"] = serialized(String(ms2.temp_c, 1));
    doc["light_on"]         = lichtAnCached;
    doc["soll"]             = serialized(String(soll, 1));
    doc["gedeckelt"]        = gedeckelt;
    doc["temp_max"]         = serialized(String(vpdConfig.temp_max, 1));   // VPD "Temperatur max"
    doc["abstand"]          = serialized(String(HEIZ_ABSTAND_MAX_10 / 10.0f, 1));
    String response;
    serializeJson(doc, response);
    server.send(200, "application/json", response);
}

void handleApiHeizSave() {
    if (server.method() != HTTP_POST) { server.send(405); return; }
    JsonDocument doc;
    deserializeJson(doc, server.arg("plain"));
    uint8_t oldNode = heizConfig.target_node_id, oldBit = heizConfig.target_relay_bit;
    if (doc["enabled"].is<bool>())          heizConfig.enabled          = doc["enabled"];
    if (doc["target_node_id"].is<int>())    heizConfig.target_node_id   = constrain((int)doc["target_node_id"],   0, 254);
    if (doc["target_relay_bit"].is<int>())  heizConfig.target_relay_bit = constrain((int)doc["target_relay_bit"], 0, 3);
    if (doc["soll_tag"].is<int>())          heizConfig.soll_tag         = constrain((int)doc["soll_tag"],   50, 350);
    if (doc["soll_nacht"].is<int>())        heizConfig.soll_nacht       = constrain((int)doc["soll_nacht"], 50, 350);
    if (doc["hyst"].is<int>())              heizConfig.hyst             = constrain((int)doc["hyst"], 1, 50);
    // Ausgang gewechselt, waehrend die Heizung lief -> alten Ausgang ausschalten
    if (heizOutputOn && (oldNode != heizConfig.target_node_id || oldBit != heizConfig.target_relay_bit)) {
        heizSchalte(oldNode, oldBit, false);
        heizOutputOn = false;
        heizLastOff  = millis();
    }
    saveHeizConfig();
    heizForceCheck = true;
    server.send(200, "application/json", "{\"success\":true}");
}

// ========== Raumlicht (manueller Schalter, kein Automatik/Zeitplan) ==========
// Zeigt/schaltet nur einen Ausgang eines ESP-NOW-Steckdosen-Nodes -- kein eigener Ist-Zustand
// im RAM/EEPROM, der echte Zustand kommt live aus nodeData[].relay_mask (siehe handleApiRaumlichtGet).

void handleApiRaumlichtGet() {
    JsonDocument doc;
    doc["target_node_id"]   = raumlichtConfig.target_node_id;
    doc["target_relay_bit"] = raumlichtConfig.target_relay_bit;
    int idx = findNodeIndex(raumlichtConfig.target_node_id);
    if (idx >= 0 && espnow_nodes[idx].online) {
        uint8_t bit = raumlichtConfig.target_relay_bit & 0x03;
        doc["online"]    = true;
        doc["output_on"] = (nodeData[idx].relay_mask & (1 << bit)) != 0;
    } else {
        doc["online"]    = false;
        doc["output_on"] = false;
    }
    String response;
    serializeJson(doc, response);
    server.send(200, "application/json", response);
}

void handleApiRaumlichtSave() {
    if (server.method() != HTTP_POST) { server.send(405); return; }
    JsonDocument doc;
    deserializeJson(doc, server.arg("plain"));
    if (doc["target_node_id"].is<int>())   raumlichtConfig.target_node_id   = constrain((int)doc["target_node_id"],   0, 254);
    if (doc["target_relay_bit"].is<int>()) raumlichtConfig.target_relay_bit = constrain((int)doc["target_relay_bit"], 0, 3);
    saveRaumlichtConfig();
    server.send(200, "application/json", "{\"success\":true}");
}

void handleApiRaumlichtToggle() {
    if (server.method() != HTTP_POST) { server.send(405); return; }
    int idx = findNodeIndex(raumlichtConfig.target_node_id);
    if (idx < 0 || !espnow_nodes[idx].online) {
        server.send(400, "application/json", "{\"error\":\"Node offline\"}");
        return;
    }
    uint8_t bit  = raumlichtConfig.target_relay_bit & 0x03;
    uint8_t mask = nodeData[idx].relay_mask;
    uint8_t want = mask ^ (1 << bit);  // umschalten
    bool ok = espnow_send_relay_mask(raumlichtConfig.target_node_id, want);
    JsonDocument doc;
    doc["success"]   = ok;
    doc["output_on"] = (want & (1 << bit)) != 0;
    String response;
    serializeJson(doc, response);
    server.send(200, "application/json", response);
}

// ========== Gehaeuseluefter (An/Aus mit Hysterese ueber Innen-DS18B20) ==========
// Kein PWM — dieser Luefter kommt mit Drosselung nicht klar, daher reines Schalten mit
// Hysterese (an ab temp_max, aus ab/unter temp_min), damit er nicht dauernd taktet.
static bool gehaeuseFanOn = false;  // aktueller Ist-Zustand fuer die Statusanzeige

void loopGehaeuseFan() {
    static uint32_t last_check = 0;
    if (millis() - last_check < 5000) return;
    last_check = millis();

    if (!gehaeuseFanConfig.enabled || tempInnen < -100) {
        gehaeuseFanOn = false;
    } else if (tempInnen >= gehaeuseFanConfig.temp_max) {
        gehaeuseFanOn = true;
    } else if (tempInnen <= gehaeuseFanConfig.temp_min) {
        gehaeuseFanOn = false;
    }
    // dazwischen: gehaeuseFanOn unveraendert lassen (Hysterese)

    digitalWrite(GEHAEUSE_FAN_PIN, gehaeuseFanOn ? HIGH : LOW);
}

void handleApiGehaeuseGet() {
    JsonDocument doc;
    doc["sensor_available"] = (tempInnen > -100);
    if (tempInnen > -100) doc["temp_innen"] = serialized(String(tempInnen, 1));
    doc["fan_available"] = true;
    doc["enabled"]    = gehaeuseFanConfig.enabled;
    doc["temp_min"]   = gehaeuseFanConfig.temp_min;
    doc["temp_max"]   = gehaeuseFanConfig.temp_max;
    doc["on"]         = gehaeuseFanOn;
    String response;
    serializeJson(doc, response);
    server.send(200, "application/json", response);
}

void handleApiGehaeuseSave() {
    if (server.method() != HTTP_POST) { server.send(405); return; }
    JsonDocument doc;
    deserializeJson(doc, server.arg("plain"));
    if (doc["enabled"].is<bool>())   gehaeuseFanConfig.enabled   = doc["enabled"];
    if (doc["temp_min"].is<int>())   gehaeuseFanConfig.temp_min  = constrain((int)doc["temp_min"],  0, 80);
    if (doc["temp_max"].is<int>())   gehaeuseFanConfig.temp_max  = constrain((int)doc["temp_max"],  0, 80);
    saveGehaeuseFanConfig();
    server.send(200, "application/json", "{\"success\":true}");
}

// ========== Lueftermodul (Zeltluefter, RS485 0x51, siehe lueftmodul.h) ==========
// Schreibt die Sollwerte nur bei Aenderung auf den Bus (kein staendiges Neuschreiben
// derselben Werte). Die Drehzahlueberwachung selbst laeuft in loopNotify().
static uint8_t lueftLastSent[RS485_LUEFT_COUNT] = {0xFF, 0xFF, 0xFF, 0xFF};  // erzwingt Erstsync

void loopLueftmodul() {
    static uint32_t lastCheck = 0;
    if (millis() - lastCheck < 2000) return;
    lastCheck = millis();

    for (uint8_t i = 0; i < RS485_LUEFT_COUNT; i++) {
        uint8_t target = lueftmodulConfig.enabled
            ? (lueftmodulConfig.gleiche_werte ? lueftmodulConfig.percent[0] : lueftmodulConfig.percent[i])
            : 0;
        if (target != lueftLastSent[i]) {
            rs485_set_lueft_percent(i, target);
            lueftLastSent[i] = target;
        }
    }
}

void handleApiLueftmodulGet() {
    JsonDocument doc;
    doc["enabled"]         = lueftmodulConfig.enabled;
    doc["gleiche_werte"]   = lueftmodulConfig.gleiche_werte;
    JsonArray pct = doc["percent"].to<JsonArray>();
    for (uint8_t i = 0; i < RS485_LUEFT_COUNT; i++) pct.add(lueftmodulConfig.percent[i]);
    doc["monitor_enabled"]  = lueftmodulConfig.monitor_enabled;
    doc["monitor_tol_pct"]  = lueftmodulConfig.monitor_tol_pct;

    const Rs485LueftData& lft = rs485_get_lueft();
    doc["online"] = lft.online;
    if (lft.online) {
        JsonArray rpm = doc["rpm"].to<JsonArray>();
        for (uint8_t i = 0; i < RS485_LUEFT_COUNT; i++) rpm.add(lft.rpm[i]);
    }
    String response;
    serializeJson(doc, response);
    server.send(200, "application/json", response);
}

void handleApiLueftmodulSave() {
    if (server.method() != HTTP_POST) { server.send(405); return; }
    JsonDocument doc;
    deserializeJson(doc, server.arg("plain"));
    if (doc["enabled"].is<bool>())        lueftmodulConfig.enabled       = doc["enabled"];
    if (doc["gleiche_werte"].is<bool>())  lueftmodulConfig.gleiche_werte = doc["gleiche_werte"];
    if (doc["percent"].is<JsonArray>()) {
        JsonArray pct = doc["percent"].as<JsonArray>();
        for (uint8_t i = 0; i < RS485_LUEFT_COUNT && i < pct.size(); i++) {
            int v = pct[i].as<int>();
            lueftmodulConfig.percent[i] = (uint8_t)constrain(v, 0, 100);
        }
    }
    if (doc["monitor_enabled"].is<bool>())  lueftmodulConfig.monitor_enabled  = doc["monitor_enabled"];
    if (doc["monitor_tol_pct"].is<int>())   lueftmodulConfig.monitor_tol_pct  = constrain((int)doc["monitor_tol_pct"], 5, 100);
    saveLueftmodulConfig();
    server.send(200, "application/json", "{\"success\":true}");
}

// ========== Benachrichtigungen (WhatsApp/Telegram/E-Mail, siehe notify.h) ==========
// Zustandswechsel-basiert: sendet eine Nachricht, sobald ein Alarm neu auftritt, danach in
// festem Abstand eine Erinnerung solange er anhaelt, und eine Entwarnung sobald er sich
// wieder loest. sendNotification() faechert auf alle aktivierten Kanaele auf und hat je Kanal
// zusaetzlich ein knappes Rate-Limit (siehe notify.cpp).
#define NOTIFY_REMINDER_MS (30UL * 60000UL)   // Erinnerung alle 30 Minuten, solange ein Alarm aktiv bleibt

#define NOTIFY_LUEFT_DELAY_MS (3UL * 60000UL) // Zeltluefter: Anlauf nach Sollwertwechsel/Modul-Neustart abwarten

#define NOTIFY_NODE_DELAY_MS (2UL * 60000UL)  // ESP-NOW-Node: so lange offline, bevor gemeldet wird

struct NotifyAlertState { bool aktiv = false; unsigned long lastSentMs = 0; bool problem = false; unsigned long problemSinceMs = 0; };
static NotifyAlertState alertNetz, alertSensor, alertFeuchte, alertTemperatur, alertTank, alertLueft, alertNodes, alertVpd, alertBus, alertEntf;

// Alarm "Verbindung" (WLAN-Ausfall, ESP-NOW-Node offline). Eigener NVS-Eintrag statt
// NotifyConfig, weil dessen EEPROM-Block keinen Platz mehr fuer ein weiteres Feld hat.
static bool notifyVerbindungEnabled = true;
#define NOTIFY_VERB_NVS_NS "notify3"

static void loadNotifyVerbindung() {
    Preferences p;
    p.begin(NOTIFY_VERB_NVS_NS, true);
    notifyVerbindungEnabled = p.getBool("verb", true);
    p.end();
}

static void saveNotifyVerbindung() {
    Preferences p;
    p.begin(NOTIFY_VERB_NVS_NS, false);
    p.putBool("verb", notifyVerbindungEnabled);
    p.end();
}

static const char* nodeTypName(uint8_t type) {
    switch (type) {
        case NODE_TYPE_LIGHT:     return "Licht";
        case NODE_TYPE_SENSOR:    return "Multisensor";
        case NODE_TYPE_SOCKET:    return "Steckdose";
        case NODE_TYPE_LIGHT_SSR: return "Licht-SSR";
        case NODE_TYPE_EC_METER:  return "EC-Meter";
        case NODE_TYPE_DEHUM:     return "Entfeuchter";
        default:                  return "Node";
    }
}

// delayMs: Problem muss so lange ununterbrochen anstehen, bevor die erste Meldung rausgeht
static void checkAlert(NotifyAlertState& st, bool enabled, bool problemNow, const String& onMsg, const String& offMsg,
                       unsigned long delayMs = 0) {
    if (!notifyConfig.global_enabled || !enabled) { st.aktiv = false; st.problem = false; return; }
    unsigned long now = millis();
    if (problemNow && !st.problem) { st.problem = true; st.problemSinceMs = now; }
    if (!problemNow) st.problem = false;
    if (problemNow && !st.aktiv && now - st.problemSinceMs < delayMs) return;
    if (problemNow) {
        if (!st.aktiv || (now - st.lastSentMs >= NOTIFY_REMINDER_MS)) {
            st.aktiv      = true;
            st.lastSentMs = now;
            sendNotification(onMsg);
        }
    } else if (st.aktiv) {
        st.aktiv = false;
        sendNotification(offMsg);
    }
}

void loopNotify() {
    static uint32_t lastCheck = 0;
    if (millis() - lastCheck < 10000) return;  // Alarme sind nicht zeitkritisch, alle 10s reicht
    lastCheck = millis();

    checkAlert(alertNetz, notifyConfig.netzausfall_enabled, !netzOk,
               "🔌 Netzausfall! Die Steuerung läuft auf USV-Betrieb.",
               "✅ Netzspannung wieder vorhanden.");

    String sensorProblem = "";
    if (!aht21Ok)             sensorProblem += "AHT21 (Zelt-Klima)\n";
    if (!rtcOK)               sensorProblem += "RTC (Uhrzeit)\n";
    // Sind DS18B20-Rollen zugewiesen, gilt eine nicht zugewiesene Rolle als "nicht verbaut"
    // (z. B. Aufzucht-Steuerung nur mit dem Fuehler auf der Platine) -- kein Ausfall-Alarm
    const bool dsRollen = ds18b20Config.vorrat_set || ds18b20Config.pflanze_set || ds18b20Config.innen_set;
    if (tempVorrat  <= -100 && (!dsRollen || ds18b20Config.vorrat_set))   sensorProblem += "DS18B20 Vorrat\n";
    if (tempPflanze <= -100 && (!dsRollen || ds18b20Config.pflanze_set))  sensorProblem += "DS18B20 Pflanze\n";
    {
        const Rs485SensorData& ms2 = rs485_get_ms2();
        if (ms2.online && !(ms2.status & 0x01)) sensorProblem += "Multisensor Klima (SCD41/AHT21)\n";
        if (ms2.online && !(ms2.status & 0x02)) sensorProblem += "Multisensor Licht (AS7341)\n";
    }
    checkAlert(alertSensor, notifyConfig.sensorausfall_enabled, sensorProblem.length() > 0,
               "⚠️ Sensor-Ausfall:\n" + sensorProblem,
               "✅ Alle Sensoren wieder erreichbar.");

    const Rs485SensorData& ms2 = rs485_get_ms2();
    if (ms2_klima_ok(ms2)) {
        char fmsg[100];
        snprintf(fmsg, sizeof(fmsg), "💧 Luftfeuchte außerhalb des Bereichs: %.0f%% (Soll %d–%d%%)",
                 ms2.hum_pct, notifyConfig.feuchte_min, notifyConfig.feuchte_max);
        checkAlert(alertFeuchte, notifyConfig.feuchte_enabled,
                   ms2.hum_pct < notifyConfig.feuchte_min || ms2.hum_pct > notifyConfig.feuchte_max,
                   fmsg, "✅ Luftfeuchte wieder im Normalbereich.");

        char tmsg[100];
        snprintf(tmsg, sizeof(tmsg), "🌡️ Temperatur außerhalb des Bereichs: %.1f°C (Soll %d–%d°C)",
                 ms2.temp_c, notifyConfig.temperatur_min, notifyConfig.temperatur_max);
        checkAlert(alertTemperatur, notifyConfig.temperatur_enabled,
                   ms2.temp_c < notifyConfig.temperatur_min || ms2.temp_c > notifyConfig.temperatur_max,
                   tmsg, "✅ Temperatur wieder im Normalbereich.");
    }

    if (distanzMM > 0) {  // erst nach der ersten gueltigen Ultraschall-Messung bewerten
        char tkmsg[100];
        snprintf(tkmsg, sizeof(tkmsg), "🪣 Vorratsbehälter fast leer: %d%% (Grenze %d%%)",
                 fuellstandProzent, notifyConfig.tank_min_prozent);
        checkAlert(alertTank, notifyConfig.tank_enabled, fuellstandProzent < notifyConfig.tank_min_prozent,
                   tkmsg, "✅ Vorratsbehälter wieder ausreichend gefüllt.");
    }

    // VPD-Regelung: Zielbereich seit alarm_min Minuten verfehlt (meist: Grenze der Raumluft
    // erreicht -- Luefter am Anschlag, Raumluft zu feucht, Befeuchter schafft es nicht)
    {
        const uint16_t r = vpdState.reasons;
        String why;
        if (r & VPD_R_FAN_MAX)    why += " Lüfter am Anschlag.";
        if (r & VPD_R_ROOM_WET)   why += " Raumluft ist nicht trockener als die Zeltluft.";
        if (r & VPD_R_CO2)        why += " CO2-Dosierung bremst den Lüfter.";
        if (r & VPD_R_COLD)       why += " Zelt an der Mindesttemperatur, Abluft wird nicht erhöht.";
        if (r & VPD_R_TEMP_LIMIT) why += " Temperaturgrenze hat Vorrang.";
        if (r & VPD_R_HUM_LIMIT)  why += " Feuchtegrenze hat Vorrang.";
        if ((r & VPD_R_TOO_DRY) && vpdState.humidDemand) why += " Befeuchter läuft, schafft es aber nicht.";
        char vmsg[220];
        snprintf(vmsg, sizeof(vmsg), "🌿 VPD %s: %.2f kPa (Soll %.2f–%.2f kPa) seit %u min.%s",
                 (r & VPD_R_TOO_HUMID) ? "zu niedrig (zu feucht)" : "zu hoch (zu trocken)",
                 vpdState.vpdLeaf, vpdState.sollMin, vpdState.sollMax, vpdConfig.alarm_min, why.c_str());
        checkAlert(alertVpd, vpdConfig.enabled && vpdConfig.alarm_min > 0,
                   vpdState.valid && vpdState.outOfBand, vmsg,
                   "✅ VPD wieder im Zielbereich.", (unsigned long)vpdConfig.alarm_min * 60000UL);
    }

    {
        // Gekoppelte ESP-NOW-Nodes offline -- mit Hinweis, welche Regelung dadurch nicht mehr
        // schalten kann (die CSV-Spalte HumidAusgang zeigt sonst weiter den Wunsch "EIN")
        String nodeProblem = "";
        for (int i = 0; i < ESPNOW_MAX_NODES; i++) {
            const espnow_node_t& n = espnow_nodes[i];
            if (!n.registered || n.online) continue;
            if (n.node_type == NODE_TYPE_EC_METER) continue;   // Handgeraet, meist ausgeschaltet
            // Entfeuchter auf "nicht vorhanden": Node darf weg sein (abgesteckt, ausgebaut)
            if (n.node_type == NODE_TYPE_DEHUM && entfConfig.modus == ENTF_MODUS_AUS) continue;
            if (!nodeNotifyEnabled(n.node_id)) continue;        // Meldung fuer diesen Node abgeschaltet
            nodeProblem += String(nodeTypName(n.node_type)) + " (Node " + String(n.node_id) + ")";
            if (humidConfig.enabled && humidConfig.target_node_id == n.node_id)         nodeProblem += ", Befeuchter";
            if (heizConfig.enabled && heizConfig.target_node_id == n.node_id)           nodeProblem += ", Heizung";
            if (entfConfig.modus != ENTF_MODUS_AUS && entfConfig.node_id == n.node_id)  nodeProblem += ", Entfeuchter";
            if (co2Config.enabled && co2Config.target_node_id == n.node_id)             nodeProblem += ", CO2";
            if (raumlichtConfig.target_node_id == n.node_id)                            nodeProblem += ", Raumlicht";
            if (lichtIstSteckdose() && lichtSteckdoseConfig.node_id == n.node_id)        nodeProblem += ", Licht";
            nodeProblem += "\n";
        }
        checkAlert(alertNodes, notifyVerbindungEnabled, nodeProblem.length() > 0,
                   "📡 Funk-Gerät nicht erreichbar, Schaltbefehle kommen nicht an:\n" + nodeProblem,
                   "✅ Alle Funk-Geräte wieder erreichbar.", NOTIFY_NODE_DELAY_MS);
    }

    {
        // Entfeuchter meldet einen Fehler (38 = Wasser voll -- bei Schlauchablauf: Schlauch
        // verstopft/geknickt) oder sein Node bekommt keine Antwort vom Geraet (Kabel, Stromausfall)
        String m = "";
        // Haken "Telegram-Meldungen" an der Node-Karte aus -> auch keine Geraetefehler (seit 1.29.3)
        if (entfConfig.modus != ENTF_MODUS_AUS && entfStatus.has && espnow_node_online(entfConfig.node_id) &&
            nodeNotifyEnabled(entfConfig.node_id)) {
            if (!(entfStatus.flags & DEHUM_F_UART_OK))
                m = "Node bekommt keine Antwort vom Gerät (Kabel/Stecker, Gerät ohne Strom?)";
            else if (entfStatus.err == 38)
                m = "Wasser voll / Tank fehlt (Fehler 38) – Ablaufschlauch prüfen";
            else if (entfStatus.err != 0)
                m = "Gerätefehler " + String(entfStatus.err);
        }
        checkAlert(alertEntf, notifyVerbindungEnabled, m.length() > 0,
                   "💧 Entfeuchter: " + m, "✅ Entfeuchter wieder in Ordnung.", 60000UL);
    }

    // RS485-Module antworten nicht (29.11.2026: das Multimodul hing 2,5 h, ohne dass eine Meldung
    // kam). Erwartet wird ein Modul, wenn es gepollt wird UND laut Konfiguration vorhanden ist oder
    // seit dem Start schon einmal geantwortet hat -- so gibt es keinen Dauer-Alarm fuer Hardware,
    // die es gar nicht gibt (MS2/Lueftermodul werden immer gepollt). Eine einzige Antwort setzt die
    // Wartezeit zurueck. Waehrend eines Modul-Updates ruht die Pruefung (Polling pausiert).
    if (!rs485_ota_busy()) {
        static bool seen[5] = {false, false, false, false, false};
        struct BusDev { uint8_t addr; bool online; bool configured; const char* name; };
        const BusDev devs[5] = {
            {RS485_ADDR_MS2,    rs485_get_ms2().online,    false,                   "Zeltsensor (MS2, 0x20)"},
            {RS485_ADDR_LUEFT,  rs485_get_lueft().online,  lueftmodulConfig.enabled, "Zeltlüfter-Modul (0x51)"},
            {RS485_ADDR_LICHT,  rs485_get_licht().online,  true,                    "Lichtx4 (0x40)"},
            {RS485_ADDR_FAN,    rs485_get_fan().online,    true,                    "Abluftlüfter MARS (Adresse 6)"},
            {RS485_ADDR_ANALOG, rs485_get_analog().online, true,                    "Analogmodul (0x50)"},
        };
        String busProblem = "";
        for (uint8_t i = 0; i < 5; i++) {
            if (devs[i].online) seen[i] = true;
            if (!rs485_is_polled(devs[i].addr) || devs[i].online) continue;
            if (devs[i].configured || seen[i]) busProblem += String(devs[i].name) + "\n";
        }
        checkAlert(alertBus, notifyVerbindungEnabled, busProblem.length() > 0,
                   "🔌 RS485-Modul antwortet seit über 2 min nicht:\n" + busProblem +
                   "Hilft ein Neustart der Steuerung nicht, das Modul kurz stromlos machen.",
                   "✅ Alle RS485-Module antworten wieder.", NOTIFY_NODE_DELAY_MS);
    }

    if (lueftmodulConfig.enabled && lueftmodulConfig.monitor_enabled) {
        const Rs485LueftData& lft = rs485_get_lueft();
        if (lft.online) {
            String lueftProblem = "";
            for (uint8_t i = 0; i < RS485_LUEFT_COUNT; i++) {
                uint8_t  target   = lueftmodulConfig.gleiche_werte ? lueftmodulConfig.percent[0] : lueftmodulConfig.percent[i];
                uint16_t expected = lueftmodulErwarteteRpm(target);
                uint16_t tol      = (uint16_t)((uint32_t)expected * lueftmodulConfig.monitor_tol_pct / 100);
                if (tol < 200) tol = 200;  // grosszuegige Mindesttoleranz, auch nahe 0 U/min
                int diff = (int)lft.rpm[i] - (int)expected;
                if (diff < 0) diff = -diff;
                if (diff > tol) {
                    char line[64];
                    snprintf(line, sizeof(line), "Kanal %u: %u U/min (erwartet ~%u)\n", i + 1, lft.rpm[i], expected);
                    lueftProblem += line;
                }
            }
            checkAlert(alertLueft, notifyConfig.lueftmodul_enabled, lueftProblem.length() > 0,
                       "🌀 Zeltlüfter-Drehzahl auffällig:\n" + lueftProblem,
                       "✅ Zeltlüfter-Drehzahl wieder im Normalbereich.", NOTIFY_LUEFT_DELAY_MS);
        } else {
            alertLueft.problem = false;  // Modul offline: Wartezeit nach Wiederkehr neu beginnen
        }
    }
}

void handleApiNotifyGet() {
    JsonDocument doc;
    doc["global_enabled"]       = notifyConfig.global_enabled;
    doc["phone"]                = notifyConfig.phone;
    doc["has_apikey"]           = strlen(notifyConfig.apikey) > 0;
    doc["netzausfall_enabled"]  = notifyConfig.netzausfall_enabled;
    doc["sensorausfall_enabled"] = notifyConfig.sensorausfall_enabled;
    doc["feuchte_enabled"]      = notifyConfig.feuchte_enabled;
    doc["feuchte_min"]          = notifyConfig.feuchte_min;
    doc["feuchte_max"]          = notifyConfig.feuchte_max;
    doc["temperatur_enabled"]   = notifyConfig.temperatur_enabled;
    doc["temperatur_min"]       = notifyConfig.temperatur_min;
    doc["temperatur_max"]       = notifyConfig.temperatur_max;
    doc["tank_enabled"]         = notifyConfig.tank_enabled;
    doc["tank_min_prozent"]     = notifyConfig.tank_min_prozent;
    doc["lueftmodul_enabled"]   = notifyConfig.lueftmodul_enabled;
    doc["verbindung_enabled"]   = notifyVerbindungEnabled;
    doc["ms2_online"]           = rs485_get_ms2().online;

    doc["whatsapp_enabled"]     = notifyExtra.whatsapp_enabled;
    doc["telegram_enabled"]     = notifyExtra.telegram_enabled;
    doc["telegram_chat_id"]     = notifyExtra.telegram_chat_id;
    doc["has_telegram_token"]   = strlen(notifyExtra.telegram_token) > 0;
    doc["email_enabled"]        = notifyExtra.email_enabled;
    doc["smtp_host"]            = notifyExtra.smtp_host;
    doc["smtp_port"]            = notifyExtra.smtp_port;
    doc["smtp_user"]            = notifyExtra.smtp_user;
    doc["email_to"]             = notifyExtra.email_to;
    doc["has_smtp_pass"]        = strlen(notifyExtra.smtp_pass) > 0;

    String response;
    serializeJson(doc, response);
    server.send(200, "application/json", response);
}

void handleApiNotifySave() {
    if (server.method() != HTTP_POST) { server.send(405); return; }
    JsonDocument doc;
    deserializeJson(doc, server.arg("plain"));
    if (doc["global_enabled"].is<bool>())        notifyConfig.global_enabled       = doc["global_enabled"];
    if (doc["phone"].is<const char*>()) {
        strncpy(notifyConfig.phone, doc["phone"] | "", sizeof(notifyConfig.phone) - 1);
        notifyConfig.phone[sizeof(notifyConfig.phone) - 1] = '\0';
    }
    // API-Key nur ueberschreiben, wenn einer mitgeschickt wurde (leer = vorhandenen behalten)
    const char* apikey = doc["apikey"] | "";
    if (strlen(apikey) > 0) {
        strncpy(notifyConfig.apikey, apikey, sizeof(notifyConfig.apikey) - 1);
        notifyConfig.apikey[sizeof(notifyConfig.apikey) - 1] = '\0';
    }
    if (doc["netzausfall_enabled"].is<bool>())   notifyConfig.netzausfall_enabled   = doc["netzausfall_enabled"];
    if (doc["sensorausfall_enabled"].is<bool>()) notifyConfig.sensorausfall_enabled = doc["sensorausfall_enabled"];
    if (doc["feuchte_enabled"].is<bool>())       notifyConfig.feuchte_enabled       = doc["feuchte_enabled"];
    if (doc["feuchte_min"].is<int>())            notifyConfig.feuchte_min           = constrain((int)doc["feuchte_min"], 0, 100);
    if (doc["feuchte_max"].is<int>())            notifyConfig.feuchte_max           = constrain((int)doc["feuchte_max"], 0, 100);
    if (doc["temperatur_enabled"].is<bool>())    notifyConfig.temperatur_enabled    = doc["temperatur_enabled"];
    if (doc["temperatur_min"].is<int>())         notifyConfig.temperatur_min        = constrain((int)doc["temperatur_min"], 0, 80);
    if (doc["temperatur_max"].is<int>())         notifyConfig.temperatur_max        = constrain((int)doc["temperatur_max"], 0, 80);
    if (doc["tank_enabled"].is<bool>())          notifyConfig.tank_enabled          = doc["tank_enabled"];
    if (doc["tank_min_prozent"].is<int>())       notifyConfig.tank_min_prozent      = constrain((int)doc["tank_min_prozent"], 0, 100);
    if (doc["lueftmodul_enabled"].is<bool>())    notifyConfig.lueftmodul_enabled    = doc["lueftmodul_enabled"];
    if (doc["verbindung_enabled"].is<bool>()) {
        notifyVerbindungEnabled = doc["verbindung_enabled"];
        saveNotifyVerbindung();
    }
    saveNotifyConfig();

    if (doc["whatsapp_enabled"].is<bool>()) notifyExtra.whatsapp_enabled = doc["whatsapp_enabled"];
    if (doc["telegram_enabled"].is<bool>()) notifyExtra.telegram_enabled = doc["telegram_enabled"];
    if (doc["telegram_chat_id"].is<const char*>()) {
        strncpy(notifyExtra.telegram_chat_id, doc["telegram_chat_id"] | "", sizeof(notifyExtra.telegram_chat_id) - 1);
        notifyExtra.telegram_chat_id[sizeof(notifyExtra.telegram_chat_id) - 1] = '\0';
    }
    // Token/Passwort nur ueberschreiben, wenn mitgeschickt (leer = vorhandenes behalten) — gleiches
    // Muster wie beim CallMeBot-API-Key oben.
    const char* telegramToken = doc["telegram_token"] | "";
    if (strlen(telegramToken) > 0) {
        strncpy(notifyExtra.telegram_token, telegramToken, sizeof(notifyExtra.telegram_token) - 1);
        notifyExtra.telegram_token[sizeof(notifyExtra.telegram_token) - 1] = '\0';
    }
    if (doc["email_enabled"].is<bool>()) notifyExtra.email_enabled = doc["email_enabled"];
    if (doc["smtp_host"].is<const char*>()) {
        strncpy(notifyExtra.smtp_host, doc["smtp_host"] | "", sizeof(notifyExtra.smtp_host) - 1);
        notifyExtra.smtp_host[sizeof(notifyExtra.smtp_host) - 1] = '\0';
    }
    if (doc["smtp_port"].is<int>()) notifyExtra.smtp_port = (uint16_t)constrain((int)doc["smtp_port"], 1, 65535);
    if (doc["smtp_user"].is<const char*>()) {
        strncpy(notifyExtra.smtp_user, doc["smtp_user"] | "", sizeof(notifyExtra.smtp_user) - 1);
        notifyExtra.smtp_user[sizeof(notifyExtra.smtp_user) - 1] = '\0';
    }
    if (doc["email_to"].is<const char*>()) {
        strncpy(notifyExtra.email_to, doc["email_to"] | "", sizeof(notifyExtra.email_to) - 1);
        notifyExtra.email_to[sizeof(notifyExtra.email_to) - 1] = '\0';
    }
    const char* smtpPass = doc["smtp_pass"] | "";
    if (strlen(smtpPass) > 0) {
        strncpy(notifyExtra.smtp_pass, smtpPass, sizeof(notifyExtra.smtp_pass) - 1);
        notifyExtra.smtp_pass[sizeof(notifyExtra.smtp_pass) - 1] = '\0';
    }
    saveNotifyExtraConfig();

    server.send(200, "application/json", "{\"success\":true}");
}

void handleApiNotifyTest() {
    if (server.method() != HTTP_POST) { server.send(405); return; }
    notifyTestWhatsApp("✅ Testnachricht vom Grow Center — WhatsApp-Benachrichtigung funktioniert!");
    server.send(200, "application/json", "{\"success\":true}");
}

void handleApiNotifyTestTelegram() {
    if (server.method() != HTTP_POST) { server.send(405); return; }
    notifyTestTelegram("✅ Testnachricht vom Grow Center — Telegram-Benachrichtigung funktioniert!");
    server.send(200, "application/json", "{\"success\":true}");
}

void handleApiNotifyTestEmail() {
    if (server.method() != HTTP_POST) { server.send(405); return; }
    notifyTestEmail("✅ Testnachricht vom Grow Center — E-Mail-Benachrichtigung funktioniert!");
    server.send(200, "application/json", "{\"success\":true}");
}

// ========== DS18B20 API (Rollenzuordnung ueber ROM-Adresse statt Bus-Index) ==========

static String ds18b20AddrToHex(const uint8_t* addr) {
    char buf[17];
    for (int i = 0; i < 8; i++) snprintf(buf + i * 2, 3, "%02X", addr[i]);
    return String(buf);
}

static bool ds18b20HexToAddr(const String& hex, uint8_t* addr) {
    if (hex.length() != 16) return false;
    for (int i = 0; i < 8; i++) {
        char byteStr[3] = { hex[i * 2], hex[i * 2 + 1], '\0' };
        addr[i] = (uint8_t)strtol(byteStr, nullptr, 16);
    }
    return true;
}

// Listet alle am 1-Wire-Bus gefundenen Sensoren mit Adresse, aktuellem Messwert (zum
// Identifizieren — Sensor anfassen/erwaermen und beobachten, welcher sich aendert) und
// ggf. bereits zugewiesener Rolle.
void handleApiDs18b20Scan() {
    JsonDocument doc;
    // Live-Suche auf dem Bus statt sensors.getDeviceCount(): der Zaehler wird nur einmal in
    // sensors.begin() beim Booten ermittelt. Antworten die Sensoren da noch nicht (Spannung
    // noch nicht stabil), bleibt er bis zum naechsten Neustart 0 -- die Messwerte laufen
    // trotzdem weiter, weil sie ueber die gespeicherten ROM-Adressen gelesen werden.
    uint8_t count = 0;
    JsonArray arr = doc["devices"].to<JsonArray>();
    DeviceAddress addr;
    oneWire.reset_search();
    while (count < 16 && oneWire.search(addr)) {
        if (OneWire::crc8(addr, 7) != addr[7]) continue;  // gestoerte Suche verwerfen
        if (!sensors.validFamily(addr)) continue;
        count++;
        JsonObject o = arr.add<JsonObject>();
        o["addr"] = ds18b20AddrToHex(addr);
        float t = sensors.getTempC(addr);
        if (t > -100) o["temp"] = serialized(String(t, 1));
        if (ds18b20Config.vorrat_set && memcmp(addr, ds18b20Config.vorrat_addr, 8) == 0)
            o["role"] = "vorrat";
        else if (ds18b20Config.pflanze_set && memcmp(addr, ds18b20Config.pflanze_addr, 8) == 0)
            o["role"] = "pflanze";
        else if (ds18b20Config.innen_set && memcmp(addr, ds18b20Config.innen_addr, 8) == 0)
            o["role"] = "innen";
    }
    doc["count"] = count;
    String response;
    serializeJson(doc, response);
    server.send(200, "application/json", response);
}

void handleApiDs18b20Assign() {
    if (server.method() != HTTP_POST) { server.send(405); return; }
    JsonDocument doc;
    deserializeJson(doc, server.arg("plain"));

    if (!doc["role"].is<const char*>()) { server.send(400, "application/json", "{\"success\":false}"); return; }
    String role  = (const char*)doc["role"];
    bool   clear = doc["clear"].is<bool>() ? (bool)doc["clear"] : false;

    bool*    setFlag;
    uint8_t* addrBuf;
    if      (role == "vorrat")  { setFlag = &ds18b20Config.vorrat_set;  addrBuf = ds18b20Config.vorrat_addr; }
    else if (role == "pflanze") { setFlag = &ds18b20Config.pflanze_set; addrBuf = ds18b20Config.pflanze_addr; }
    else if (role == "innen")   { setFlag = &ds18b20Config.innen_set;   addrBuf = ds18b20Config.innen_addr; }
    else { server.send(400, "application/json", "{\"success\":false}"); return; }

    if (clear || !doc["addr"].is<const char*>()) {
        *setFlag = false;
    } else {
        uint8_t addr[8];
        if (!ds18b20HexToAddr(String((const char*)doc["addr"]), addr)) {
            server.send(400, "application/json", "{\"success\":false}");
            return;
        }
        memcpy(addrBuf, addr, 8);
        *setFlag = true;
    }
    saveDs18b20Config();
    server.send(200, "application/json", "{\"success\":true}");
}

// ========== Abluftluefter-Steuerung (MARS Hydro, RS485-Adresse 6) ==========
// Manuell: fester %-Wert. Automodi: linearer Ramp zwischen Mindestdrehzahl (bei/unter Min)
// und Hoechstdrehzahl (bei/ueber Max), Quelle Luftfeuchte bzw. Temperatur vom RS485-Multisensor (MS2).
// enabled=false: keine eigenen Schreibbefehle, iControl behaelt die Kontrolle.

static uint8_t fanRampPercent(float value, float minVal, float maxVal, uint8_t minSpeed) {
    if (maxVal <= minVal) return minSpeed;  // Schutz gegen ungueltige Konfiguration
    uint8_t maxSpeed = fanMaxSpeed < minSpeed ? minSpeed : fanMaxSpeed;
    float t = (value - minVal) / (maxVal - minVal);
    t = constrain(t, 0.0f, 1.0f);
    return minSpeed + (uint8_t)roundf(t * (maxSpeed - minSpeed));
}

// Zuletzt berechnete Luefter-Ziel-Leistung (fuer Statusanzeige bei Ausgaengen ohne
// Ruecklesewert wie GP8403). -1 = noch kein Wert.
static int gFanTargetPct = -1;
static bool gFanPulsed   = false;   // Sollwert unter der MARS-Mindestdrehzahl -> Taktbetrieb

// Der MARS-Luefter (iControl) laeuft bei jedem Wert > 0 mit seiner Mindestdrehzahl (~900 RPM,
// meldet unter 25 % dann 25 %), darunter kennt er nur "aus". Gemessen 04.12.2026 (Handreihe +
// 1.27.4 manuell direkt): 1-28 % = 900 U/min, ab 29 % regelt er (29: 980, 30: 1140, 31: 1260,
// 32: 1360, 33: 1460, 35: 1620). Sollwerte unter 28 % werden deshalb im Takt umgesetzt: in einem
// 10-min-Raster laeuft er target/28 der Zeit mit Minimum, sonst aus -- im Mittel also wirklich
// weniger Luftaustausch, und 25-27 % sind kein toter Bereich mehr (frueher Grenze 25: dort lief er
// gleich wie bei 28 %, die VPD-Regelung kroch ohne Wirkung hindurch). Die Mindestdrehzahl der
// Abluftsteuerung wird damit zur Grundlueftung (z. B. 5 % = knapp 2 von 10 min).
#define FAN_MARS_FLOOR_PCT   28
#define FAN_PULSE_PERIOD_S   600UL
#define FAN_PULSE_MIN_ON_S   60UL

static uint8_t gFanLastSent = 0xFF;   // zuletzt bestaetigt gesendeter Wert, 0xFF = unbekannt (erzwingt Send)

// ========== MARS-Kennlinie messen (seit 1.27.4) ==========
// Faehrt den MARS-Luefter von FT_START_PCT in 1-%-Schritten bis zur Hoechstdrehzahl (mind. 35 %)
// hoch, je Stufe FT_STEP_MS warten und dann die Rueckmeldung des Luefters (Prozent + Drehzahl)
// festhalten -- direkt gesendet, ohne Taktbetrieb. Klaert, ab welchem Wert er wirklich anlaeuft
// und ab wann er tatsaechlich regelt. Die normale Lueftersteuerung ruht solange.
#define FT_START_PCT  15
#define FT_STEP_MS    20000UL
#define FT_MAX_STEPS  86
struct FanTestStep { uint8_t pct, fbPct; uint16_t rpm; bool fresh; };
static bool        ftActive = false;
static uint8_t     ftPct = 0, ftEnd = 0, ftCount = 0;
static uint32_t    ftStepMs = 0;
static FanTestStep ftRes[FT_MAX_STEPS];
static const char* ftEndMsg = "";

static void fanTestFinish(const char* msg) {
    ftActive = false;
    ftEndMsg = msg;
    gFanLastSent = 0xFF;   // normale Steuerung sendet ihren Wert beim naechsten Durchlauf neu
    dbgPrintf("[FanTest] %s (%u Stufen)\n", msg, ftCount);
}

// true = Test laeuft, normale Lueftersteuerung aussetzen
static bool loopFanTest() {
    if (!ftActive) return false;
    if (outputConfig.fan_output != FAN_OUTPUT_MARS) { fanTestFinish("Abgebrochen: Ausgang ist nicht der MARS"); return false; }
    uint32_t now = millis();
    if (now - ftStepMs < FT_STEP_MS) return true;
    if (ftCount < FT_MAX_STEPS) {
        // Stufe auswerten: Rueckmeldung muss nach dem Setzen gekommen sein
        const Rs485FanData& fan = rs485_get_fan();
        FanTestStep& r = ftRes[ftCount++];
        r.pct   = ftPct;
        r.fresh = fan.online && (int32_t)(fan.last_update_ms - ftStepMs) > 5000;
        r.fbPct = fan.percent;
        r.rpm   = fan.rpm;
        dbgPrintf("[FanTest] %u%% -> Luefter meldet %u%%, %u U/min%s\n", r.pct, r.fbPct, r.rpm,
                  r.fresh ? "" : " (keine frische Rueckmeldung)");
        if (ftPct >= ftEnd) { fanTestFinish("Fertig"); return false; }
        ftPct++;
    }
    if (rs485_set_fan_percent(ftPct)) gFanLastSent = ftPct;
    dbgPrintf("[FanTest] setze %u%%\n", ftPct);
    ftStepMs = now;
    return true;
}

void handleApiFanTestStart() {
    if (outputConfig.fan_output != FAN_OUTPUT_MARS) {
        server.send(400, "application/json", "{\"ok\":false,\"error\":\"Ausgang ist nicht der MARS\"}");
        return;
    }
    if (!rs485_get_fan().online) {
        server.send(400, "application/json", "{\"ok\":false,\"error\":\"MARS antwortet nicht\"}");
        return;
    }
    ftEnd    = (uint8_t)constrain((int)(fanMaxSpeed < 35 ? 35 : fanMaxSpeed), FT_START_PCT, 100);
    ftPct    = FT_START_PCT;
    ftCount  = 0;
    ftStepMs = 0;
    ftEndMsg = "";
    ftActive = true;
    dbgPrintf("[FanTest] Start: %u%% bis %u%%, %lus je Stufe\n", FT_START_PCT, ftEnd, FT_STEP_MS / 1000);
    // erste Stufe sofort setzen (ftStepMs=0 -> keine Auswertung)
    if (rs485_set_fan_percent(ftPct)) gFanLastSent = ftPct;
    ftStepMs = millis();
    server.send(200, "application/json", "{\"ok\":true}");
}

void handleApiFanTestAbort() {
    if (ftActive) fanTestFinish("Abgebrochen");
    server.send(200, "application/json", "{\"ok\":true}");
}

void handleApiFanTestGet() {
    JsonDocument doc;
    doc["active"] = ftActive;
    doc["pct"]    = ftPct;
    doc["start"]  = FT_START_PCT;
    doc["end"]    = ftEnd;
    doc["step_s"] = FT_STEP_MS / 1000;
    doc["msg"]    = ftEndMsg;
    JsonArray a = doc["steps"].to<JsonArray>();
    for (uint8_t i = 0; i < ftCount; i++) {
        JsonArray s = a.add<JsonArray>();
        s.add(ftRes[i].pct); s.add(ftRes[i].fbPct); s.add(ftRes[i].rpm); s.add(ftRes[i].fresh);
    }
    String out;
    serializeJson(doc, out);
    server.send(200, "application/json", out);
}

void loopFanCtrl() {
    static uint32_t last_check = 0;
    if (millis() - last_check < 5000) return;
    last_check = millis();
    if (loopFanTest()) return;
    if (!fanConfig.enabled) return;

    uint8_t& last_sent = gFanLastSent;
    uint8_t target;

    if (vpdConfig.enabled && vpdConfig.use_fan) {
        // VPD-Regelung fuehrt (inkl. Temperatur-/Feuchtegrenzen), -1 = Wert halten
        if (vpdState.fanPct < 0) return;
        target = (uint8_t)constrain(vpdState.fanPct, 0, 100);
    } else if (fanConfig.mode == FAN_MODE_MANUAL) {
        target = fanConfig.manual_percent;
    } else {
        const Rs485SensorData& ms2 = rs485_get_ms2();
        if (!ms2_klima_ok(ms2)) return;  // keine verlaessliche Feuchte-/Temperaturmessung
        if (fanConfig.mode == FAN_MODE_AUTO_HUMIDITY) {
            target = fanRampPercent(ms2.hum_pct, fanConfig.hum_min, fanConfig.hum_max, fanConfig.min_speed);
        } else if (fanConfig.temp_mode == FAN_TEMP_MODE_DIFF) {
            // Reine Differenz-Rampe: bringt der Raum kaum Kuehlung (Zelt~Raum-Temp),
            // ist Volllast sinnlos — Min/Max beziehen sich hier auf die Differenz selbst.
            if (!aht21Ok) return;  // Raumtemperatur noetig, Zustand halten bis wieder verfuegbar
            float diff = ms2.temp_c - aht21Temp;
            target = fanRampPercent(diff, fanTempMinC(), fanTempMaxC(), fanConfig.min_speed);
        } else {
            // Absolute Zelttemperatur-Rampe, optional gedeckelt durch die Differenz-Bremse
            target = fanRampPercent(ms2.temp_c, fanTempMinC(), fanTempMaxC(), fanConfig.min_speed);
            if (fanTempCapDiffC() > 0.0f && aht21Ok) {
                float diff = ms2.temp_c - aht21Temp;
                if (diff < fanTempCapDiffC()) target = fanConfig.min_speed;
            }
        }
    }

    gFanTargetPct = target;
    uint8_t send = target;
    gFanPulsed = false;
    // Manuell (ohne VPD-Regelung): Wert direkt senden, kein Taktbetrieb -- sonst ist nicht
    // erkennbar, was der Luefter bei einem bestimmten Wert wirklich macht (seit 1.27.4)
    const bool manualDirect = !(vpdConfig.enabled && vpdConfig.use_fan) && fanConfig.mode == FAN_MODE_MANUAL;
    if (outputConfig.fan_output == FAN_OUTPUT_MARS && !manualDirect && target > 0 && target < FAN_MARS_FLOOR_PCT) {
        uint32_t onS = (uint32_t)target * FAN_PULSE_PERIOD_S / FAN_MARS_FLOOR_PCT;
        if (onS < FAN_PULSE_MIN_ON_S) onS = FAN_PULSE_MIN_ON_S;   // kurze Anlaeufe vermeiden
        uint32_t phase = (millis() / 1000UL) % FAN_PULSE_PERIOD_S;
        send = phase < onS ? FAN_MARS_FLOOR_PCT : 0;
        gFanPulsed = true;
    }
    if (send != last_sent) {
        target = send;
        uint16_t raw = (uint16_t)roundf(target / 100.0f * 4095);
        bool sent;
        const char* out;
        if (outputConfig.fan_output == FAN_OUTPUT_GP8403) {
            sent = gp8403_set_channel(0, raw);  out = "GP8403";
        } else if (outputConfig.fan_output == FAN_OUTPUT_ANALOG) {
            sent = rs485_set_analog_ch1(raw);   out = "Analog";
        } else {
            sent = rs485_set_fan_percent(target); out = "MARS";
        }
        if (sent) {
            last_sent = target;
            dbgPrintf("[Fan] Ziel-Leistung=%u%% (Modus=%d, Ausgang=%s)\n", target, fanConfig.mode, out);
        }
    }
}

// ========== VPD-Regelung (vpdctrl.cpp) ==========
// Berechnet alle 5 s die Vorgaben fuer Befeuchter und Abluftluefter; loopHumidCtrl() und
// loopFanCtrl() uebernehmen sie, wenn use_humid bzw. use_fan gesetzt ist.
void loopVpdCtrl() {
    static uint32_t last_check = 0;
    // Nach dem Start erst den echten Lichtstatus abwarten -- sonst startet der Zielbereich mit dem
    // Default "Licht an" (Tagband) und wandert nachts erst 30 min lang herunter (ohne RTC nach 30 s)
    if (!lichtStatusBekannt && millis() < 30000) return;
    if (millis() - last_check < 5000) return;
    last_check = millis();
    const Rs485SensorData& ms2 = rs485_get_ms2();
    VpdInputs in;
    in.klimaOk    = ms2_klima_ok(ms2);
    in.tempC      = ms2.temp_c;
    in.humPct     = ms2.hum_pct;
    in.roomOk     = aht21Ok;
    in.roomTempC  = aht21Temp;
    in.roomHumPct = aht21Hum;
    in.lightOn    = lichtAnCached;
    in.co2Dosing  = co2Config.enabled && co2OutputOn;
    in.fanMin     = fanConfig.min_speed;
    in.fanMax     = fanMaxSpeed;
    in.fanNow     = gFanTargetPct;
    in.humidAvail = humidConfig.enabled && vpdConfig.use_humid;
    in.dehumAvail = entfAutoVerfuegbar();
    in.dehumPre   = entfVorlaufJetzt();
    in.dehumOn    = entfLaeuft();
    in.dehumOnS   = entfLaufzeitS();
    vpdUpdate(in);
}

void handleApiVpdGet() {
    JsonDocument doc;
    doc["enabled"]     = vpdConfig.enabled;
    doc["phase"]       = vpdConfig.phase;
    doc["day_min"]     = vpdConfig.day_min;
    doc["day_max"]     = vpdConfig.day_max;
    doc["night_min"]   = vpdConfig.night_min;
    doc["night_max"]   = vpdConfig.night_max;
    doc["leaf_offset"] = vpdConfig.leaf_offset;
    doc["use_humid"]   = vpdConfig.use_humid;
    doc["use_fan"]     = vpdConfig.use_fan;
    doc["temp_max"]    = serialized(String(vpdConfig.temp_max, 1));
    doc["hum_max"]     = vpdConfig.hum_max;
    doc["alarm_min"]   = vpdConfig.alarm_min;
    doc["temp_min"]    = serialized(String(vpdConfig.temp_min, 1));
    // Richtwerte aller Phasen fuer die Anzeige (kPa*100: Tag min/max, Nacht min/max)
    JsonArray ph = doc["phases"].to<JsonArray>();
    for (uint8_t p = 0; p < VPD_PHASE_COUNT; p++) {
        float a, b, c, d;
        vpdPhaseBand(p, true, a, b); vpdPhaseBand(p, false, c, d);
        JsonArray row = ph.add<JsonArray>();
        row.add((int)roundf(a * 100)); row.add((int)roundf(b * 100));
        row.add((int)roundf(c * 100)); row.add((int)roundf(d * 100));
    }
    // Zustand
    doc["valid"]      = vpdState.valid;
    doc["light_on"]   = lichtAnCached;
    doc["reasons"]    = vpdState.reasons;
    doc["humid_want"] = vpdState.humidWant;
    doc["humid_demand"] = vpdState.humidDemand;
    doc["fan_pct"]    = vpdState.fanPct;
    doc["humid_dev"]  = humidConfig.enabled;
    doc["fan_dev"]    = fanConfig.enabled;
    if (vpdState.valid) {
        doc["vpd_air"]   = serialized(String(vpdState.vpdAir, 2));
        doc["vpd_leaf"]  = serialized(String(vpdState.vpdLeaf, 2));
        doc["soll_min"]  = serialized(String(vpdState.sollMin, 2));
        doc["soll_max"]  = serialized(String(vpdState.sollMax, 2));
        doc["ah_tent"]   = serialized(String(vpdState.tentAbsHum, 1));
        if (aht21Ok) doc["ah_room"] = serialized(String(vpdState.roomAbsHum, 1));
    }
    String response;
    serializeJson(doc, response);
    server.send(200, "application/json", response);
}

void handleApiVpdSave() {
    if (server.method() != HTTP_POST) { server.send(405); return; }
    JsonDocument doc;
    deserializeJson(doc, server.arg("plain"));
    if (doc["enabled"].is<bool>())     vpdConfig.enabled     = doc["enabled"];
    if (doc["phase"].is<int>())        vpdConfig.phase       = constrain((int)doc["phase"], 0, VPD_PHASE_COUNT - 1);
    if (doc["day_min"].is<int>())      vpdConfig.day_min     = constrain((int)doc["day_min"],   10, 250);
    if (doc["day_max"].is<int>())      vpdConfig.day_max     = constrain((int)doc["day_max"],   10, 250);
    if (doc["night_min"].is<int>())    vpdConfig.night_min   = constrain((int)doc["night_min"], 10, 250);
    if (doc["night_max"].is<int>())    vpdConfig.night_max   = constrain((int)doc["night_max"], 10, 250);
    if (doc["leaf_offset"].is<int>())  vpdConfig.leaf_offset = constrain((int)doc["leaf_offset"], -50, 30);
    if (doc["use_humid"].is<bool>())   vpdConfig.use_humid   = doc["use_humid"];
    if (doc["use_fan"].is<bool>())     vpdConfig.use_fan     = doc["use_fan"];
    if (doc["temp_max"].is<float>())   vpdConfig.temp_max    = roundf(constrain((float)doc["temp_max"], 18.0f, 40.0f) * 10.0f) / 10.0f;
    if (doc["hum_max"].is<int>())      vpdConfig.hum_max     = constrain((int)doc["hum_max"],  40, 95);
    if (doc["alarm_min"].is<int>())    vpdConfig.alarm_min   = constrain((int)doc["alarm_min"], 0, 240);
    if (doc["temp_min"].is<float>())   vpdConfig.temp_min    = roundf(constrain((float)doc["temp_min"], 5.0f, 30.0f) * 10.0f) / 10.0f;
    saveVpdConfig();
    vpdReset();
    server.send(200, "application/json", "{\"success\":true}");
}

// ========== Fan API ==========

void handleApiFanGet() {
    JsonDocument doc;
    doc["mode"]            = fanConfig.mode;
    doc["manual_percent"]  = fanConfig.manual_percent;
    doc["min_speed"]       = fanConfig.min_speed;
    doc["max_speed"]       = fanMaxSpeed;
    doc["hum_min"]         = fanConfig.hum_min;
    doc["hum_max"]         = fanConfig.hum_max;
    doc["temp_min"]        = serialized(String(fanTempMinC(), 1));
    doc["temp_max"]        = serialized(String(fanTempMaxC(), 1));
    doc["enabled"]         = fanConfig.enabled;
    doc["temp_mode"]       = fanConfig.temp_mode;
    doc["temp_cap_diff"]   = serialized(String(fanTempCapDiffC(), 1));
    doc["vpd"]             = vpdConfig.enabled && vpdConfig.use_fan;      // Modus ruht dann
    if (vpdConfig.enabled && vpdConfig.use_fan && vpdState.valid) {        // Startseite: Ist/Ziel (Blatt-VPD)
        doc["vpd_leaf"] = serialized(String(vpdState.vpdLeaf, 2));
        doc["soll_min"] = serialized(String(vpdState.sollMin, 2));
        doc["soll_max"] = serialized(String(vpdState.sollMax, 2));
    }
    doc["room_ok"]         = aht21Ok;
    if (aht21Ok) doc["room_temp"] = serialized(String(aht21Temp, 1));

    // Status/Ist-Werte kommen vom tatsaechlich aktiven Ausgang — beim jeweils anderen
    // Geraet ist das Pollen ja bewusst abgeschaltet (siehe outputctrl.h) und wuerde immer
    // "offline" liefern.
    if (outputConfig.fan_output == FAN_OUTPUT_GP8403) {
        // GP8403 hat keinen Ruecklesewert — Online = letzter I2C-ACK, Prozent = Sollwert.
        doc["online"] = gp8403_online();
        if (gFanTargetPct >= 0) doc["percent"] = gFanTargetPct;
    } else if (outputConfig.fan_output == FAN_OUTPUT_ANALOG) {
        const Rs485AnalogData& analog = rs485_get_analog();
        doc["online"] = analog.online;
        if (analog.online) doc["percent"] = (int)roundf(analog.ch1_raw / 4095.0f * 100.0f);
    } else {
        const Rs485FanData& fan = rs485_get_fan();
        doc["online"] = fan.online;
        if (fan.online) {
            doc["percent"] = fan.percent;
            doc["rpm"]     = fan.rpm;
        }
        if (fanConfig.enabled && gFanTargetPct >= 0) doc["target"] = gFanTargetPct;
        doc["pulsed"] = fanConfig.enabled && gFanPulsed;
    }
    String response;
    serializeJson(doc, response);
    server.send(200, "application/json", response);
}

// ========== Firmware-Update eines RS485-Slaves (Multimodul / Lichtx4) ==========
// Upload landet komplett im PSRAM, danach uebertraegt loopRS485() das Image blockweise (siehe
// rs485_ota_*() in rs485.cpp, Protokoll in Multimodul/src/fw_update.h). Der Puffer muss bis zum
// Ende des Updates gueltig bleiben -- ein zweiter Upload waehrend eines laufenden Updates wird
// deshalb verworfen statt den Puffer zu ueberschreiben.
#define RS485_OTA_BUF_MAX  (1024UL * 1024)
static uint8_t* rs485OtaBuf    = nullptr;
static size_t   rs485OtaLen    = 0;
static bool     rs485OtaTooBig = false;
static bool     rs485OtaReject = false;

// Ziel aus ?target=lichtx4|multimodul (Default Multimodul).
static uint8_t rs485OtaTargetArg() {
    return server.arg("target") == "lichtx4" ? RS485_ADDR_LICHT : RS485_ADDR_LUEFT;
}

void handleApiRs485OtaUpload() {
    HTTPUpload& u = server.upload();
    if (u.status == UPLOAD_FILE_START) {
        rs485OtaReject = rs485_ota_busy();
        if (rs485OtaReject) return;
        if (!rs485OtaBuf)
            rs485OtaBuf = (uint8_t*)heap_caps_malloc(RS485_OTA_BUF_MAX, MALLOC_CAP_SPIRAM);
        rs485OtaLen    = 0;
        rs485OtaTooBig = false;
        dbgPrintf("[RS485-OTA] Upload Start: %s\n", u.filename.c_str());
    } else if (u.status == UPLOAD_FILE_WRITE) {
        esp_task_wdt_reset();
        if (rs485OtaReject || !rs485OtaBuf) return;
        if (rs485OtaLen + u.currentSize > RS485_OTA_BUF_MAX) { rs485OtaTooBig = true; return; }
        memcpy(rs485OtaBuf + rs485OtaLen, u.buf, u.currentSize);
        rs485OtaLen += u.currentSize;
    }
}

static void sendRs485OtaError(const char* msg) {
    JsonDocument doc;
    doc["ok"]    = false;
    doc["error"] = msg;
    String r;
    serializeJson(doc, r);
    server.send(400, "application/json", r);
}

void handleApiRs485OtaUploadDone() {
    if (rs485OtaReject || rs485_ota_busy()) { sendRs485OtaError("Es laeuft bereits ein Update"); return; }
    if (!rs485OtaBuf)                       { sendRs485OtaError("Kein Speicher (PSRAM) fuer die Firmware"); return; }
    if (rs485OtaTooBig)                     { sendRs485OtaError("Datei zu gross"); return; }
    if (rs485OtaLen < 1024)                 { sendRs485OtaError("Datei zu klein / leer"); return; }
    // Haeufige Verwechslungen gleich hier abfangen -- der Slave prueft zusaetzlich selbst
    // (Multimodul: boot2-Block, Lichtx4: ESP-Image-Header mit Chip-ID).
    uint8_t target = rs485OtaTargetArg();
    if (target == RS485_ADDR_LICHT) {
        if (rs485OtaBuf[0] != 0xE9) {
            sendRs485OtaError("Keine ESP32-Firmware -- benoetigt wird die firmware.bin aus Lichtx4/.pio/build");
            return;
        }
    } else {
        if (rs485OtaBuf[0] == 0xE9) {
            sendRs485OtaError("Das ist eine ESP32-Firmware -- benoetigt wird die firmware.bin aus Multimodul/.pio/build");
            return;
        }
        if (memcmp(rs485OtaBuf, "UF2\n", 4) == 0) {
            sendRs485OtaError("Das ist eine .uf2-Datei -- benoetigt wird die firmware.bin (gleicher Ordner)");
            return;
        }
    }
    MD5Builder md5;
    md5.begin();
    md5.add(rs485OtaBuf, rs485OtaLen);
    md5.calculate();
    uint8_t digest[16];
    md5.getBytes(digest);
    if (!rs485_ota_start(target, rs485OtaBuf, rs485OtaLen, digest)) {
        sendRs485OtaError("Update konnte nicht gestartet werden");
        return;
    }
    dbgPrintf("[RS485-OTA] Upload fertig: %u Bytes, MD5 %s\n", (unsigned)rs485OtaLen, md5.toString().c_str());
    char resp[64];
    snprintf(resp, sizeof(resp), "{\"ok\":true,\"size\":%u}", (unsigned)rs485OtaLen);
    server.send(200, "application/json", resp);
}

void handleApiRs485OtaStatus() {
    static const char* STATE_NAMES[] = {"idle", "version", "info", "begin", "data", "end",
                                        "reboot", "done", "error"};
    const Rs485OtaStatus& st = rs485_ota_status();
    JsonDocument doc;
    doc["state"] = STATE_NAMES[st.state];
    doc["target"] = st.addr == RS485_ADDR_LICHT ? "lichtx4" : "multimodul";
    doc["busy"]  = rs485_ota_busy();
    doc["sent"]  = st.sent;
    doc["total"] = st.total;
    char v[16];
    if (st.version_valid) {
        snprintf(v, sizeof(v), "%u.%u.%u", (unsigned)(st.version >> 16),
                 (unsigned)((st.version >> 8) & 0xFF), (unsigned)(st.version & 0xFF));
        doc["version"] = v;
    }
    if (st.version_before) {
        snprintf(v, sizeof(v), "%u.%u.%u", (unsigned)(st.version_before >> 16),
                 (unsigned)((st.version_before >> 8) & 0xFF), (unsigned)(st.version_before & 0xFF));
        doc["version_before"] = v;
    }
    if (st.error[0]) doc["error"] = st.error;
    String r;
    serializeJson(doc, r);
    server.send(200, "application/json", r);
}

void handleApiRs485OtaVersion() {
    rs485_ota_query_version(rs485OtaTargetArg());
    server.send(200, "application/json", "{\"ok\":true}");
}

void handleApiRs485OtaAbort() {
    rs485_ota_abort();
    server.send(200, "application/json", "{\"ok\":true}");
}

// Diagnose bei Verdacht auf eine verschobene/zurueckgesetzte MARS-Hydro-Adresse (Standard 6,
// siehe rs485.h): probiert FC03 auf Register 11 (RPM) nacheinander fuer jede Adresse im Bereich
// durch und meldet, welche antworten. Bekannte eigene Adressen (MS2 0x20, Lichtx4 0x40, Analog
// 0x50, Lueftermodul 0x51) antworten im Scan ebenfalls -- das ist normal, interessant sind nur
// zusaetzliche/unerwartete Treffer.
void handleApiRs485ScanFan() {
    if (server.method() != HTTP_POST) { server.send(405); return; }
    JsonDocument doc;
    deserializeJson(doc, server.arg("plain"));
    int addrFrom = constrain((int)(doc["from"] | 1),   1, 247);
    int addrTo   = constrain((int)(doc["to"]   | 20),  addrFrom, 247);

    dbgPrintf("[RS485] Scan Adressen %d-%d (FC03, Reg %d, Count %d) ...\n",
                  addrFrom, addrTo, RS485_FAN_REG_RPM, RS485_FAN_READ_COUNT);

    JsonDocument resp;
    JsonArray found = resp["found"].to<JsonArray>();
    uint8_t buf[48];  // genug fuer eigenes Sende-Echo (8 Byte) + volle Antwort (max. 17 Byte bei Count=6)
    for (int a = addrFrom; a <= addrTo; a++) {
        esp_task_wdt_reset();
        uint8_t len = rs485_probe_fc03((uint8_t)a, RS485_FAN_REG_RPM, RS485_FAN_READ_COUNT, buf, sizeof(buf));
        if (len > 0) {
            char hex[sizeof(buf) * 3 + 1] = {0};
            for (uint8_t i = 0; i < len; i++) sprintf(hex + i * 3, "%02X ", buf[i]);
            dbgPrintf("[RS485] Scan Adresse %d: %u Bytes: %s\n", a, len, hex);
            JsonObject o = found.add<JsonObject>();
            o["addr"]  = a;
            o["bytes"] = len;
            o["hex"]   = hex;
        }
    }
    dbgPrintln("[RS485] Scan fertig");
    resp["success"] = true;
    String scanResponse;
    serializeJson(resp, scanResponse);
    server.send(200, "application/json", scanResponse);
}

void handleApiFanSave() {
    if (server.method() != HTTP_POST) { server.send(405); return; }
    JsonDocument doc;
    deserializeJson(doc, server.arg("plain"));
    if (doc["mode"].is<int>())            fanConfig.mode           = constrain((int)doc["mode"], 0, 2);
    if (doc["manual_percent"].is<int>())  fanConfig.manual_percent = constrain((int)doc["manual_percent"], 0, 100);
    if (doc["min_speed"].is<int>())       fanConfig.min_speed      = constrain((int)doc["min_speed"], 0, 100);
    if (doc["max_speed"].is<int>())       fanMaxSpeed              = constrain((int)doc["max_speed"], 0, 100);
    if (doc["hum_min"].is<int>())         fanConfig.hum_min        = constrain((int)doc["hum_min"], 0, 100);
    if (doc["hum_max"].is<int>())         fanConfig.hum_max        = constrain((int)doc["hum_max"], 0, 100);
    {
        float tMin = fanTempMinC(), tMax = fanTempMaxC(), cap = fanTempCapDiffC();
        if (doc["temp_min"].is<float>())      tMin = constrain((float)doc["temp_min"], 0.0f, 60.0f);
        if (doc["temp_max"].is<float>())      tMax = constrain((float)doc["temp_max"], 0.0f, 60.0f);
        if (doc["temp_cap_diff"].is<float>()) cap  = constrain((float)doc["temp_cap_diff"], 0.0f, 30.0f);
        fanSetTemps(tMin, tMax, cap);
    }
    if (doc["temp_mode"].is<int>())       fanConfig.temp_mode      = constrain((int)doc["temp_mode"], 0, 1);
    saveFanConfig();
    server.send(200, "application/json", "{\"success\":true}");
}

// ========== Ausgangs-Konfiguration (Licht/Luefter: Lichtx4/MARS vs. Analogmodul) ==========
// Setup-Entscheidung statt Laufzeit-Umschaltung: legt fest, welches RS485-Geraet
// ueberhaupt gepollt wird (siehe rs485_set_*_polling) und welches Geraet die
// Steuerbefehle aus loopScheduler()/loopFanCtrl() bekommt.

static void applyOutputPollingFlags() {
    rs485_set_licht_polling(lichtHatLichtx4());
    rs485_set_fan_polling(outputConfig.fan_output == FAN_OUTPUT_MARS);
    rs485_set_analog_polling(outputConfig.fan_output   == FAN_OUTPUT_ANALOG ||
                              lichtAnalogModul());
}

void handleApiOutputGet() {
    JsonDocument doc;
    doc["fan_output"]   = outputConfig.fan_output;
    doc["light_output"] = outputConfig.light_output;
    doc["light_node"]   = lichtSteckdoseConfig.node_id;
    doc["light_sel"]    = lichtSteckdoseConfig.relay_sel;
    doc["light_node_online"] = lichtSdIstStufen() >= 0;
    const Rs485AnalogData& a = rs485_get_analog();
    doc["analog_online"] = a.online;
    if (a.online) {
        doc["analog_ch1_raw"] = a.ch1_raw;
        doc["analog_ch2_raw"] = a.ch2_raw;
    }
    doc["gp8403_online"] = gp8403_online();
    String response;
    serializeJson(doc, response);
    server.send(200, "application/json", response);
}

void handleApiOutputSave() {
    if (server.method() != HTTP_POST) { server.send(405); return; }
    JsonDocument doc;
    deserializeJson(doc, server.arg("plain"));
    if (doc["fan_output"].is<int>())   outputConfig.fan_output   = constrain((int)doc["fan_output"],   0, 2);
    bool hatteLichtx4 = lichtHatLichtx4();
    const bool hatteSd = lichtIstSteckdose();
    const LichtSteckdoseConfig altSd = lichtSteckdoseConfig;
    if (doc["light_output"].is<int>()) outputConfig.light_output = constrain((int)doc["light_output"], 0, LIGHT_OUTPUT_MAX);
    if (doc["light_node"].is<int>())   lichtSteckdoseConfig.node_id   = constrain((int)doc["light_node"], 0, 254);
    if (doc["light_sel"].is<int>())    lichtSteckdoseConfig.relay_sel = (int)doc["light_sel"] & 0x0F;
    if (lichtSteckdoseConfig.relay_sel == 0) lichtSteckdoseConfig.relay_sel = 0x01;
    saveLichtSteckdoseConfig();
    // Lichtx4 faellt weg (z. B. Kombi -> nur 0-10V): Relais aus, sonst bleiben die Zusatz-
    // kanaele an, weil das Modul danach weder beschrieben noch abgefragt wird.
    if (hatteLichtx4 && !lichtHatLichtx4()) rs485_set_licht_mask(0x00);
    // Dasselbe fuer die Steckdose: nicht mehr benutzte Licht-Ausgaenge ausschalten
    if (hatteSd) {
        uint8_t frei = altSd.relay_sel;
        if (lichtIstSteckdose() && altSd.node_id == lichtSteckdoseConfig.node_id) frei &= ~lichtSteckdoseConfig.relay_sel;
        if (frei) lichtSdSchalte(altSd.node_id, frei, 0x00);
    }
    if (lichtIstSteckdose() && schedConfig.num_ssr != lichtSdKanaele()) {
        schedConfig.num_ssr = lichtSdKanaele();
        saveScheduleConfig();
    }
    saveOutputConfig();
    applyOutputPollingFlags();
    sched_force_check = true;   // neuen Ausgang sofort beschreiben
    sched_force_write = true;
    server.send(200, "application/json", "{\"success\":true}");
}

// ========== System ==========

static bool wifiRestartPending = false;
static uint32_t wifiRestartAtMs = 0;

// Manueller Neustart-Knopf (Konfigurationsseite) — nutzt denselben verzoegerten Restart wie
// die WLAN-Speicherung, damit die HTTP-Antwort noch beim Browser ankommt bevor der ESP32
// tatsaechlich neu startet.
// ========== Geraetename (Browser-Titel, Ueberschrift, Meldungen; seit 1.30.0) ==========
// Leer = Standard ("Grow Center" in der Ueberschrift, "Aeroponik Steuerung" als Titel, keine
// Kennung in den Meldungen). Die Seite selbst ist statisch (ETag-Cache) -- der Name wird per JS
// aus /api/devname eingesetzt.
#define DEVNAME_MAX 32
static String deviceName;

static void loadDeviceName() {
    Preferences p;
    p.begin("devname", true);
    deviceName = p.getString("name", "");
    p.end();
    notifySetDeviceName(deviceName);
}

void handleApiDevnameGet() {
    JsonDocument doc;
    doc["name"] = deviceName;
    String response;
    serializeJson(doc, response);
    server.send(200, "application/json", response);
}

void handleApiDevnameSave() {
    if (server.method() != HTTP_POST) { server.send(405); return; }
    JsonDocument doc;
    deserializeJson(doc, server.arg("plain"));
    String n = doc["name"] | "";
    n.trim();
    if (n.length() > DEVNAME_MAX) n = n.substring(0, DEVNAME_MAX);
    deviceName = n;
    Preferences p;
    p.begin("devname", false);
    p.putString("name", deviceName);
    p.end();
    notifySetDeviceName(deviceName);
    server.send(200, "application/json", "{\"success\":true}");
}

void handleApiSystemRestart() {
    if (server.method() != HTTP_POST) { server.send(405); return; }
    server.send(200, "application/json", "{\"success\":true,\"restarting\":true}");
    wifiRestartPending = true;
    wifiRestartAtMs = millis() + 1500;
}

// Serielle Debug-Aufzeichnung (siehe dbg.h): schreibt fuer 60s alle Serial-Ausgaben
// zusaetzlich in eine Datei auf der SD-Karte, abrufbar ueber die bestehende
// Log-Download-UI (Konfiguration -> Daten-Log). Fuers Debuggen ohne Live-Monitor,
// z.B. wenn das Board schon fest verbaut ist.
void handleApiDebugCapture() {
    if (server.method() != HTTP_POST) { server.send(405); return; }
    if (!storage_is_ok()) {
        server.send(400, "application/json", "{\"success\":false,\"error\":\"keine SD-Karte\"}");
        return;
    }
    dbgStartCapture(60000);
    server.send(200, "application/json", "{\"success\":true}");
}

// RS485-Dauermitschnitt (siehe rs485log.h): GET liefert den Zustand, POST {"enabled":true|false}
// schaltet ihn (bleibt ueber Neustarts erhalten).
void handleApiRs485Log() {
    if (server.method() == HTTP_POST) {
        JsonDocument in;
        deserializeJson(in, server.arg("plain"));
        bool on = in["enabled"] | false;
        if (on && !storage_is_ok()) {
            server.send(400, "application/json", "{\"success\":false,\"error\":\"keine SD-Karte\"}");
            return;
        }
        rs485log_set_enabled(on);
    }
    JsonDocument doc;
    doc["success"] = true;
    doc["enabled"] = rs485log_enabled();
    doc["file"]    = rs485log_current_file();
    String out;
    serializeJson(doc, out);
    server.send(200, "application/json", out);
}

// ========== WLAN-Konfiguration ==========

void handleApiWifiGet() {
    JsonDocument doc;
    doc["ssid"]         = wifiConfig.ssid;
    doc["has_password"] = strlen(wifiConfig.password) > 0;
    doc["ap_active"]    = (WiFi.getMode() == WIFI_AP || WiFi.getMode() == WIFI_AP_STA);
    doc["connected"]    = (WiFi.status() == WL_CONNECTED);
    if (WiFi.status() == WL_CONNECTED) doc["ip"] = WiFi.localIP().toString();
    doc["ap_ssid"] = AP_SSID;
    doc["ap_ip"]   = WiFi.softAPIP().toString();
    String response;
    serializeJson(doc, response);
    server.send(200, "application/json", response);
}

void handleApiWifiSave() {
    if (server.method() != HTTP_POST) { server.send(405); return; }
    JsonDocument doc;
    deserializeJson(doc, server.arg("plain"));
    if (!doc["ssid"].is<const char*>()) { server.send(400, "application/json", "{\"success\":false}"); return; }
    strncpy(wifiConfig.ssid, doc["ssid"] | "", sizeof(wifiConfig.ssid) - 1);
    wifiConfig.ssid[sizeof(wifiConfig.ssid) - 1] = '\0';
    // Passwort nur ueberschreiben, wenn eines mitgeschickt wurde (leer = vorhandenes behalten)
    const char* pw = doc["password"] | "";
    if (strlen(pw) > 0) {
        strncpy(wifiConfig.password, pw, sizeof(wifiConfig.password) - 1);
        wifiConfig.password[sizeof(wifiConfig.password) - 1] = '\0';
    }
    saveWifiConfig();
    server.send(200, "application/json", "{\"success\":true,\"restarting\":true}");
    wifiRestartPending = true;
    wifiRestartAtMs = millis() + 1500;
}

// ========== SETUP ==========

void setup() {
  // Serial = nativer USB-Port (USB-Serial-JTAG, ARDUINO_USB_CDC_ON_BOOT=1). Haengt dort ein
  // Logger, der gerade nicht liest (Tablet ausgelastet, Prozess haengt), wartet jede Ausgabe
  // standardmaessig bis zu 20 x 100 ms -- das koennte loop() selbst in den Watchdog treiben.
  // Daher: Timeout 0 (Ausgabe wird notfalls verworfen statt zu blockieren) und ein groesserer
  // Puffer, der auch die Bootmeldungen haelt, bis der Logger nach dem Reset wieder verbunden ist.
  Serial.setTxBufferSize(8192);
  Serial.setTxTimeoutMs(0);
  Serial.begin(115200);
  dbgPrintln("\n\nESP32 Aeroponik");
  dbgPrintf("Firmware-Version: %s\n", FW_VERSION);

  bootResetReasonText = resetReasonToText(esp_reset_reason());
  dbgPrintf("Letzter Neustart: %s\n", bootResetReasonText.c_str());
  httpBootReport();

  EEPROM.begin(EEPROM_SIZE);

  // I2C + RTC + Ventile so frueh wie moeglich, VOR SPI/Ethernet/SD/WiFi: die Ventil-/Pumpen-/
  // Umwälzpumpen-GPIO haben bis zum ersten pinMode()/digitalWrite() einen undefinierten
  // Power-on-Zustand — je frueher setupVentile() laeuft, desto kuerzer dieser ungewollte
  // Zustand. Vorher konnte das durch SPI/ETH/SD-Init und vor allem den bis zu 30s langen
  // WiFi-Verbindungsversuch mehrere Sekunden dauern.
  Wire.begin(I2C_SDA, I2C_SCL);
  if (rtc.begin()) {
    rtcOK = true;
    if (rtc.lostPower()) {
      dbgPrintln("RTC: Strom weg gewesen — Uhrzeit prüfen!");
    } else {
      DateTime now = rtc.now();
      dbgPrintf("RTC: %02d.%02d.%04d %02d:%02d:%02d\n",
                    now.day(), now.month(), now.year(),
                    now.hour(), now.minute(), now.second());
    }
  } else {
    dbgPrintln("DS1307 nicht gefunden!");
  }
  setupVentile();

  gp8403_init();  // I2C-DAC (Haupt-Bus) auf 0-10V setzen — falls nicht verbaut, NACKt es nur

  loadTankConfig();
  loadScheduleConfig();
  loadCo2Config();
  loadFlowMonitorConfig();
  loadHumidConfig();
  loadHeizConfig();
  loadEntfConfig();
  loadNodeNotify();
  loadVpdConfig();
  loadRaumlichtConfig();
  loadDruckSensorConfig();
  loadDs18b20Config();
  loadGehaeuseFanConfig();
  loadFanConfig();
  loadLueftmodulConfig();
  loadNotifyConfig();
  loadNotifyExtraConfig();
  loadWifiConfig();
  loadOutputConfig();
  if (lichtIstSteckdose()) schedConfig.num_ssr = lichtSdKanaele();   // Kanaele = gewaehlte Ausgaenge
  applyOutputPollingFlags();

  // SPI + W5500 Ethernet (vor WiFi, damit lwIP beide Interfaces kennt)
  WiFi.onEvent(onNetworkEvent);
  pinMode(SPI_CS_W5500, OUTPUT); digitalWrite(SPI_CS_W5500, HIGH);
  pinMode(SPI_CS_SD, OUTPUT);    digitalWrite(SPI_CS_SD, HIGH);  // waehrend der Sonde deselektiert halten
  BUS.begin(SPI_SCK, SPI_MISO, SPI_MOSI, -1);
  delay(200);  // W5500 auf ESP32-S3: IPC-Task braucht Zeit zur Initialisierung
  ethPresent = w5500_present();
  if (ethPresent) {
    ETH.begin(ETH_PHY_W5500, 1, SPI_CS_W5500, WSINT, -1, BUS);
    dbgPrintln("[ETH] W5500 erkannt, Ethernet wird initialisiert");
  } else {
    dbgPrintln("[ETH] W5500 nicht gefunden — Ethernet uebersprungen (kein LAN-Modul verbaut?)");
  }

  // MicroSD (gleicher physischer Bus, anderer CS)
  storage_init(BUS);
  rs485log_init();
  {
    DateTime now;
    if (rtcOK && rtcNowValid(now)) rs485log_set_time(now.unixtime());   // schon ab dem ersten Telegramm
  }

  // AHT21B haengt am Haupt-I2C-Bus (Wire), zusammen mit RTC (und optional GP8403).
  TwoWire& ahtBus = Wire;
  aht21Ok = aht21.begin(&ahtBus);
  if (aht21Ok) {
    // Adafruit_AHTX0 nutzt CMD_CALIBRATE=0xE1 (AHT10-Befehl), AHT20/AHT21(B)
    // erwarten stattdessen 0xBE — bekannter Library-Bug (siehe
    // github.com/adafruit/Adafruit_CircuitPython_AHTx0 Issue #17). Mit dem
    // korrekten Befehl nachkalibrieren, sonst kann z.B. der Feuchtekanal
    // falsche/gesaettigte Werte liefern, obwohl die Temperatur stimmt.
    ahtBus.beginTransmission(AHTX0_I2CADDR_DEFAULT);
    ahtBus.write(0xBE);
    ahtBus.write(0x08);
    ahtBus.write(0x00);
    ahtBus.endTransmission();
    while (aht21.getStatus() & AHTX0_STATUS_BUSY) delay(10);
  }
  dbgPrintln(aht21Ok ? "AHT21B gefunden" : "AHT21B nicht gefunden!");

  // ENS160 (optional): begin() gibt 0 bei Erfolg zurueck.
  ens160Ok = (ens160.begin() == 0);
  dbgPrintln(ens160Ok ? "ENS160 gefunden" : "ENS160 nicht gefunden");

  // WiFi
  bool startFallbackAP = USE_ACCESS_POINT;
  if (!USE_ACCESS_POINT) {
    if (strlen(wifiConfig.ssid) == 0) {
      // Kein WLAN konfiguriert (Erststart) — direkt in den Fallback-AP,
      // ohne erst 30s auf eine leere SSID zu warten.
      dbgPrintln("Kein WLAN konfiguriert, starte Fallback-AP");
      startFallbackAP = true;
    } else {
      WiFi.persistent(false);
      WiFi.mode(WIFI_OFF);
      delay(500);

      WiFi.setHostname("Grow-Center");  // muss vor WiFi.mode(WIFI_STA) gesetzt werden, sonst
                                       // uebernimmt der Router weiter den Auto-Namen
      WiFi.mode(WIFI_STA);
      delay(500);

      WiFi.begin(wifiConfig.ssid, wifiConfig.password);
      int attempts = 0;
      while (WiFi.status() != WL_CONNECTED && attempts < 30) {
        delay(1000);
        dbgPrint(".");
        attempts++;
      }
      if (WiFi.status() == WL_CONNECTED) {
        esp_wifi_set_ps(WIFI_PS_NONE);  // nach Verbindung: Power-Saving aus (sonst ESP-NOW Broadcasts verpasst)
        wifi_mode_t mode; esp_wifi_get_mode(&mode);
        uint8_t ch = 0; wifi_second_chan_t sec; esp_wifi_get_channel(&ch, &sec);
        dbgPrintf("\nWiFi verbunden: %s  Mode=%d  Kanal=%d\n",
                      WiFi.localIP().toString().c_str(), (int)mode, ch);
      } else {
        dbgPrintln("\nWiFi Fehler, Fallback AP");
        startFallbackAP = true;
      }
    }
  }
  if (startFallbackAP) {
    // Sauberer Reset vor dem AP-Start: nach einem gescheiterten STA-Verbindungsversuch
    // kann der WiFi-Treiber sonst in einem Zwischenzustand haengen bleiben, in dem der
    // AP zwar sichtbar ist (Beacons werden gesendet), der WPA2-Handshake aber fehlschlaegt.
    WiFi.mode(WIFI_OFF);
    delay(300);
    WiFi.mode(WIFI_AP);
    delay(300);
    bool apCfgOk = WiFi.softAPConfig(AP_IP, AP_GATEWAY, AP_SUBNET);
    bool apOk    = WiFi.softAP(AP_SSID, AP_PASSWORD, ESPNOW_DEFAULT_CHANNEL);
    dbgPrintf("AP: %s  Kanal %d  (Config=%s, Start=%s)\n",
                  WiFi.softAPIP().toString().c_str(), ESPNOW_DEFAULT_CHANNEL,
                  apCfgOk ? "OK" : "FEHLER", apOk ? "OK" : "FEHLER");
  }

  // Durchflussmesser (Test — nur Impulse zaehlen, Ausgabe auf Serial siehe loop())
  pinMode(FLOW_SENSOR_PIN, INPUT);
  attachInterrupt(digitalPinToInterrupt(FLOW_SENSOR_PIN), flowSensorISR, RISING);
  dbgPrintln("Durchflussmesser-Test bereit (GPIO3)");

  // Tank-Fuellstandssensor: Ultraschall (Interrupt-Echo) ODER Drucksensor (HX710B,
  // Bit-Banging) auf denselben zwei GPIOs — je nach tankSensorConfig.sensor_type.
  loadTankSensorConfig();
  if (tankSensorConfig.sensor_type == TANK_SENSOR_ULTRASCHALL) {
    pinMode(ULTRASONIC_TRIG, OUTPUT);
    pinMode(ULTRASONIC_ECHO, INPUT);
    digitalWrite(ULTRASONIC_TRIG, LOW);
    attachInterrupt(digitalPinToInterrupt(ULTRASONIC_ECHO), ultraEchoISR, CHANGE);
    dbgPrintln("Tanksensor: Ultraschall bereit");
  } else {
    pinMode(HX710_SCK, OUTPUT);
    pinMode(HX710_DOUT, INPUT);
    digitalWrite(HX710_SCK, LOW);
    dbgPrintln("Tanksensor: Drucksensor (HX710B) bereit");
  }

  // RS485
  setupRS485();

  // Drucksensor
  analogSetAttenuation(ADC_11db);  // Eingangsbereich 0–3.3V
  pinMode(PRESSURE_PIN, INPUT);

  // DS18B20
  sensors.begin();
  dbgPrintf("DS18B20 gefunden: %d Sensor(en)\n", sensors.getDeviceCount());
  sensors.setResolution(12);
  sensors.setWaitForConversion(false);  // requestTemperatures() nicht mehr blockierend (sonst bis 750ms)
  tempConversionDelayMs = sensors.millisToWaitForConversion(12);

  // Gehaeuseluefter (An/Aus, kein PWM) — geregelt in loopGehaeuseFan()
  pinMode(GEHAEUSE_FAN_PIN, OUTPUT);
  digitalWrite(GEHAEUSE_FAN_PIN, LOW);

  // Netzspannungsueberwachung (HIGH = Netz vorhanden, LOW = USV-Betrieb)
  pinMode(NETZ_OK_PIN, INPUT);
  attachInterrupt(digitalPinToInterrupt(NETZ_OK_PIN), onNetzOkChange, CHANGE);

  // Webserver
  server.on("/",         handleRoot);
  server.on("/api/data",         handleApiData);
  server.on("/api/espnow",            handleApiEspNow);
  server.on("/api/espnow/relay",     HTTP_POST, handleApiRelaySet);
  server.on("/api/espnow/pwm",      HTTP_POST, handleApiPwmSet);
  server.on("/api/espnow/pair",     HTTP_POST, handleApiEspNowPair);
  server.on("/api/espnow/unpair",   HTTP_POST, handleApiEspNowUnpair);
  server.on("/api/espnow/notify",   HTTP_POST, handleApiEspNowNotify);
  server.on("/api/ventile",         handleApiVentilStatus);
  server.on("/api/output/test",     HTTP_POST, handleApiOutputTest);
  server.on("/api/output/test",     HTTP_GET,  handleApiOutputTestStatus);
  server.on("/api/flowmon",         HTTP_GET,  handleApiFlowMonGet);
  server.on("/api/flowmon/save",    HTTP_POST, handleApiFlowMonSave);
  server.on("/api/rs485",           handleApiRs485);
  server.on("/api/logs",            HTTP_GET,  handleApiLogsList);
  server.on("/api/logs/download",   HTTP_GET,  handleApiLogsDownload);
  server.on("/api/logs/delete",     HTTP_POST, handleApiLogsDelete);
  server.on("/api/logs/upload-ec",  HTTP_POST, handleApiEcUploadDone, handleApiEcUpload);
  server.on("/api/ruecklauf",       HTTP_POST, handleApiRuecklauf);
  server.on("/api/logs/delete-all", HTTP_POST, handleApiLogsDeleteAll);
  server.on("/api/ventile/config",  HTTP_POST, handleApiVentilConfig);
  server.on("/api/ventile/dose/status", HTTP_GET,  handleApiManualDoseStatus);
  server.on("/api/ventile/dose/start",  HTTP_POST, handleApiManualDoseStart);
  server.on("/api/ventile/pumpe/jetzt", HTTP_POST, handleApiNurPumpeJetzt);
  server.on("/api/ventile/dose/cancel", HTTP_POST, handleApiManualDoseCancel);
  server.on("/api/umwaelz",          HTTP_GET,  handleApiUmwaelzGet);
  server.on("/api/umwaelz/save",     HTTP_POST, handleApiUmwaelzSave);
  server.on("/api/umwaelz/manuell",  HTTP_POST, handleApiUmwaelzManuell);
  server.on("/api/scheduler",       HTTP_GET,  handleApiSchedulerGet);
  server.on("/api/scheduler/save",  HTTP_POST, handleApiSchedulerSave);
  server.on("/api/lichtkal",        HTTP_GET,  handleApiLichtKalib);
  server.on("/api/lichtkal/start",  HTTP_POST, handleApiLichtKalibStart);
  server.on("/api/lichtkal/abort",  HTTP_POST, handleApiLichtKalibAbort);
  server.on("/api/lichtkal/apply",  HTTP_POST, handleApiLichtKalibApply);
  server.on("/api/co2",             HTTP_GET,  handleApiCo2Get);
  server.on("/api/co2/save",        HTTP_POST, handleApiCo2Save);
  server.on("/api/humid",           HTTP_GET,  handleApiHumidGet);
  server.on("/api/humid/save",      HTTP_POST, handleApiHumidSave);
  server.on("/api/heiz",            HTTP_GET,  handleApiHeizGet);
  server.on("/api/heiz/save",       HTTP_POST, handleApiHeizSave);
  server.on("/api/entf",            HTTP_GET,  handleApiEntfGet);
  server.on("/api/entf/save",       HTTP_POST, handleApiEntfSave);
  server.on("/api/vpd",             HTTP_GET,  handleApiVpdGet);
  server.on("/api/vpd/save",        HTTP_POST, handleApiVpdSave);
  server.on("/api/raumlicht",        HTTP_GET,  handleApiRaumlichtGet);
  server.on("/api/raumlicht/save",   HTTP_POST, handleApiRaumlichtSave);
  server.on("/api/raumlicht/toggle", HTTP_POST, handleApiRaumlichtToggle);
  server.on("/api/drucksensor",      HTTP_GET,  handleApiDruckSensorGet);
  server.on("/api/drucksensor/save", HTTP_POST, handleApiDruckSensorSave);
  server.on("/api/gehaeuse",        HTTP_GET,  handleApiGehaeuseGet);
  server.on("/api/gehaeuse/save",   HTTP_POST, handleApiGehaeuseSave);
  server.on("/api/lueftmodul",      HTTP_GET,  handleApiLueftmodulGet);
  server.on("/api/lueftmodul/save", HTTP_POST, handleApiLueftmodulSave);
  server.on("/api/notify",          HTTP_GET,  handleApiNotifyGet);
  server.on("/api/notify/save",     HTTP_POST, handleApiNotifySave);
  server.on("/api/notify/test",     HTTP_POST, handleApiNotifyTest);
  server.on("/api/notify/test-telegram", HTTP_POST, handleApiNotifyTestTelegram);
  server.on("/api/notify/test-email",    HTTP_POST, handleApiNotifyTestEmail);
  server.on("/api/ds18b20/scan",    HTTP_GET,  handleApiDs18b20Scan);
  server.on("/api/ds18b20/assign",  HTTP_POST, handleApiDs18b20Assign);
  server.on("/api/fan",             HTTP_GET,  handleApiFanGet);
  server.on("/api/rs485/scanfan",   HTTP_POST, handleApiRs485ScanFan);
  server.on("/api/rs485/ota/upload",  HTTP_POST, handleApiRs485OtaUploadDone, handleApiRs485OtaUpload);
  server.on("/api/rs485/ota/status",  HTTP_GET,  handleApiRs485OtaStatus);
  server.on("/api/rs485/ota/version", HTTP_POST, handleApiRs485OtaVersion);
  server.on("/api/rs485/ota/abort",   HTTP_POST, handleApiRs485OtaAbort);
  server.on("/api/fan/save",        HTTP_POST, handleApiFanSave);
  server.on("/api/fan/test",        HTTP_GET,  handleApiFanTestGet);
  server.on("/api/fan/test/start",  HTTP_POST, handleApiFanTestStart);
  server.on("/api/fan/test/abort",  HTTP_POST, handleApiFanTestAbort);
  server.on("/api/output",          HTTP_GET,  handleApiOutputGet);
  server.on("/api/output/save",     HTTP_POST, handleApiOutputSave);
  server.on("/api/wifi",            HTTP_GET,  handleApiWifiGet);
  server.on("/api/wifi/save",       HTTP_POST, handleApiWifiSave);
  server.on("/api/system/restart",  HTTP_POST, handleApiSystemRestart);
  server.on("/api/devname",         HTTP_GET,  handleApiDevnameGet);
  server.on("/api/devname/save",    HTTP_POST, handleApiDevnameSave);
  server.on("/api/debug/capture",   HTTP_POST, handleApiDebugCapture);
  server.on("/api/rs485log",        handleApiRs485Log);
  server.on("/api/tank",            handleApiTankConfig);
  server.on("/api/tank/config",     HTTP_POST, handleApiTankConfigSave);
  server.on("/update", HTTP_GET, []() {
    server.sendHeader("Connection", "close");
    server.send(200, "text/html",
      "<form method='POST' action='/update' enctype='multipart/form-data'>"
      "<input type='file' name='update' accept='.bin'>"
      "<input type='submit' value='Update'>"
      "</form>");
  });
  server.on("/update", HTTP_POST, handleOTAResult, handleOTAUpdate);
  server.on("/api/ota/upload", HTTP_POST, handleNodeOtaUploadDone, handleNodeOtaUpload);
  server.on("/api/ota/flash",  HTTP_POST, handleNodeOtaFlash);
  server.on("/ota.bin",        HTTP_GET,  handleNodeOtaBin);
  static const char* collectHdrs[] = { "If-None-Match" };   // fuer den ETag der Seite (handleRoot)
  server.collectHeaders(collectHdrs, 1);
  server.addMiddleware(httpLogMiddleware);
  server.begin();
  dbgPrintln("Webserver gestartet");

  // NTP-Sync erst nach server.begin() — verhindert LWIP-Mutex-Konflikt
  if (WiFi.status() == WL_CONNECTED) {
    syncRtcMitNtp();
  }

  // ESP-NOW (nach WiFi-Init)
  memset(nodeData, 0, sizeof(nodeData));
  setupEspNow();
  espnow_set_sensor_callback(onEspNowSensor);

  notify_begin();            // Sende-Task fuer Benachrichtigungen (vor dem ersten sendNotification())
  loadDeviceName();          // Geraetename als Praefix der Meldungen
  loadNotifyVerbindung();
  wifiWatchdogBootCheck();   // Meldung von einem Neustart durch die WLAN-Ueberwachung nachreichen

  // Watchdog erst jetzt aktivieren, NACH den teils laengeren blockierenden Schritten oben
  // (WiFi-Verbindungsversuch bis 30s, SD/ETH-Init) — sonst wuerden die versehentlich einen
  // Watchdog-Reset ausloesen. Ab hier wird bei jedem loop()-Durchlauf "gefuettert"
  // (esp_task_wdt_reset()) — bleibt loop() laenger als WDT_TIMEOUT_S haengen (z.B. durch
  // einen blockierenden Fehler in einer Bibliothek), startet der ESP32 automatisch neu,
  // statt fuer immer unerreichbar zu bleiben.
  esp_task_wdt_config_t wdtConfig = {
      .timeout_ms    = WDT_TIMEOUT_S * 1000,
      .idle_core_mask = 0,
      .trigger_panic  = true,
  };
  // Der Arduino-Core startet den TWDT bereits selbst (CONFIG_ESP_TASK_WDT_INIT, 5 s) --
  // esp_task_wdt_init() scheiterte daher mit "TWDT already initialized", und es galten bis
  // FW 1.21.6 unbemerkt 5 s statt WDT_TIMEOUT_S. Deshalb umkonfigurieren statt initialisieren.
  esp_err_t wdtErr = esp_task_wdt_reconfigure(&wdtConfig);
  if (wdtErr == ESP_ERR_INVALID_STATE) wdtErr = esp_task_wdt_init(&wdtConfig);
  esp_task_wdt_add(NULL);
  dbgPrintf("[WDT] Timeout %d s (%s)\n", WDT_TIMEOUT_S, esp_err_to_name(wdtErr));
}

// ========== LOOP ==========

void loadDruckSensorConfig() {
    if (EEPROM.read(EEPROM_DRUCKSENSOR_MAGIC_ADDR) == EEPROM_DRUCKSENSOR_MAGIC_BYTE) {
        druckSensorEnabled = EEPROM.read(EEPROM_DRUCKSENSOR_BASE) != 0;
    } else {
        druckSensorEnabled = true;
        saveDruckSensorConfig();
    }
}

void saveDruckSensorConfig() {
    EEPROM.write(EEPROM_DRUCKSENSOR_BASE, druckSensorEnabled ? 1 : 0);
    EEPROM.write(EEPROM_DRUCKSENSOR_MAGIC_ADDR, EEPROM_DRUCKSENSOR_MAGIC_BYTE);
    EEPROM.commit();
}

void handleApiDruckSensorGet() {
    JsonDocument doc;
    doc["enabled"] = druckSensorEnabled;
    String response;
    serializeJson(doc, response);
    server.send(200, "application/json", response);
}

void handleApiDruckSensorSave() {
    if (server.method() != HTTP_POST) { server.send(405); return; }
    JsonDocument doc;
    deserializeJson(doc, server.arg("plain"));
    if (doc["enabled"].is<bool>()) druckSensorEnabled = doc["enabled"];
    saveDruckSensorConfig();
    if (!druckSensorEnabled) druckBar = 0.0f;
    server.send(200, "application/json", "{\"success\":true}");
}

// Nicht-blockierend: ein Sample pro loopDruck()-Aufruf statt delay(2) in einer Schleife.
// starteDruckMessung() startet einen neuen 8-Sample-Mittelwert, loopDruck() treibt ihn voran.
static bool     druckSampling     = false;
static int      druckIdx          = 0;
static long     druckSumme        = 0;
static uint32_t druckLastSampleMs = 0;

void starteDruckMessung() {
  druckSampling     = true;
  druckIdx          = 0;
  druckSumme        = 0;
  druckLastSampleMs = millis() - 2;  // erste Probe sofort im naechsten loopDruck()
}

void loopDruck() {
  if (!druckSampling) return;
  uint32_t now = millis();
  if (now - druckLastSampleMs < 2) return;
  druckLastSampleMs = now;

  druckSumme += analogReadMilliVolts(PRESSURE_PIN);
  druckIdx++;
  if (druckIdx < DRUCK_ADC_SAMPLES) return;

  druckSampling = false;
  int mV = druckSumme / DRUCK_ADC_SAMPLES;

  // Spannung → PSI (linear)
  float psi = (float)(mV - DRUCK_MV_MIN) / (DRUCK_MV_MAX - DRUCK_MV_MIN) * DRUCK_PSI_MAX;
  druckPSI = constrain(psi, 0.0f, (float)DRUCK_PSI_MAX);
  druckBar = druckPSI / 14.5038f;

#ifdef DEBUG_DRUCK
  dbgPrintf("Druck: %.1f PSI / %.2f bar (%d mV)\n", druckPSI, druckBar, mV);
#endif
}

// Volumen eines Kegelstumpfs von Boden bis Wasserhöhe h
float berechneVolumen(int h_mm) {
  if (h_mm <= 0) return 0.0;
  float h  = (float)h_mm;
  float H  = (float)tankConfig.hoehe_mm;
  float r1 = (float)tankConfig.radius_unten_mm;
  float r2 = (float)tankConfig.radius_oben_mm;
  float rh = r1 + (r2 - r1) * h / H;
  float vol_mm3 = (float)M_PI * h / 3.0f * (r1*r1 + r1*rh + rh*rh);
  return vol_mm3 / 1000000.0f;
}

// VPD (Vapor Pressure Deficit) nach Tetens-Formel — Server-seitiges Pendant zur JS-Berechnung im UI
float computeVpd(float tempC, float humPct) {
  float svp = 0.6108f * expf((17.27f * tempC) / (tempC + 237.3f));
  return svp * (1.0f - humPct / 100.0f);
}

void triggerUltraschall() {
  digitalWrite(ULTRASONIC_TRIG, LOW);
  delayMicroseconds(2);
  digitalWrite(ULTRASONIC_TRIG, HIGH);
  delayMicroseconds(10);
  digitalWrite(ULTRASONIC_TRIG, LOW);
}

// Liest einen 24-Bit-Messwert vom HX710B (2-Draht Bit-Banging, kein I2C) — nur aufrufen,
// wenn DOUT bereits LOW ist (Daten bereit), siehe Aufrufer in loop(). Die eigentliche
// Taktfolge dauert nur ~60us und blockiert daher unkritisch, im Gegensatz zum Warten auf
// DOUT=LOW, das bis zu 100ms dauern kann und deshalb nicht-blockierend gepollt wird.
int32_t hx710Read() {
  uint32_t value = 0;
  for (int i = 0; i < 24; i++) {
    digitalWrite(HX710_SCK, HIGH);
    delayMicroseconds(1);
    value = (value << 1) | digitalRead(HX710_DOUT);
    digitalWrite(HX710_SCK, LOW);
    delayMicroseconds(1);
  }
  // 25. Puls: waehlt Modus fuer die naechste Konvertierung (Default-Kanal) und
  // setzt DOUT wieder auf HIGH, bis der naechste Messwert bereit ist.
  digitalWrite(HX710_SCK, HIGH);
  delayMicroseconds(1);
  digitalWrite(HX710_SCK, LOW);
  delayMicroseconds(1);

  if (value & 0x800000) value |= 0xFF000000UL;  // 24-Bit Zweierkomplement vorzeichenrichtig auf 32 Bit erweitern
  return (int32_t)value;
}

// Liest einen DS18B20 ueber seine zugewiesene ROM-Adresse, falls vorhanden — sonst als
// Fallback ueber die alte Bus-Scan-Reihenfolge (fuer Bestandsinstallationen ohne
// Rollenzuordnung). DEVICE_DISCONNECTED_C (-127), wenn der Sensor nicht gefunden wird.
// Der Fallback gilt nur, solange noch GAR KEINE Rolle zugewiesen ist: sonst wurde z. B. der
// einzige Fuehler (Innentemperatur auf der Platine) ueber Index 0 zusaetzlich als "Vorrat"
// angezeigt (seit 1.30.0). Sind Rollen vergeben, ist eine nicht zugewiesene Rolle "nicht da".
static float readDs18b20Raw(bool addrSet, const uint8_t* addr, uint8_t fallbackIndex) {
  if (addrSet) return sensors.getTempC(addr);
  if (ds18b20Config.vorrat_set || ds18b20Config.pflanze_set || ds18b20Config.innen_set)
    return DEVICE_DISCONNECTED_C;
  return sensors.getTempCByIndex(fallbackIndex);
}

// Einzelne Fehllesungen (CRC-Fehler auf dem 1-Wire-Bus -> -127, oder 85.0 = Power-on-Wert nach
// einem kurzen Spannungseinbruch am Fuehler) kamen seit Dez. 2026 etwa einmal am Tag vor und
// loesten sofort "Sensor-Ausfall" + 30 s spaeter "wieder erreichbar" aus. Deshalb: den letzten
// guten Wert halten, erst nach DS18B20_MAX_FAILS Fehllesungen in Folge (3 s Takt, also 60 s) gilt der
// Fuehler als weg (-127).
#define DS18B20_MAX_FAILS 20   // = 60 s; die beobachteten Aussetzer dauerten bis ~30 s
static float readDs18b20(bool addrSet, const uint8_t* addr, uint8_t fallbackIndex, float last, uint8_t& fails) {
  float v = readDs18b20Raw(addrSet, addr, fallbackIndex);
  if (v > -100.0f && v != 85.0f) { fails = 0; return v; }
  if (fails < 255) fails++;
  if (fails < DS18B20_MAX_FAILS && last > -100.0f) return last;
  return DEVICE_DISCONNECTED_C;
}

// ========== WLAN-Ueberwachung ==========
// Der eingebaute Auto-Reconnect des ESP32 kann haengen bleiben -- dann sind Webinterface und
// ESP-NOW (gleiches Funkmodul, Steckdosen schalten nicht mehr) weg, waehrend der Rest
// weiterlaeuft (so am 04.11.2026 ab 17:43). Ablauf: nach 30 s ohne Verbindung einmal selbst neu
// verbinden, klappt das 60 s lang nicht, Neustart. Die Meldung dazu geht nach dem
// Wiederverbinden bzw. nach dem Neustart raus (vorher gibt es kein Internet).
#define WIFI_RECONNECT_AFTER_MS 30000UL
#define WIFI_RESTART_AFTER_MS   60000UL   // nach dem eigenen Reconnect-Versuch
#define WIFI_WD_NVS_NS          "wifiwd"

// Gateway-Ping: Am 18.11.2026 ab ~21:00 konnte das Funkmodul nicht mehr senden (weder WLAN noch
// ESP-NOW, PC bekam keine ARP-Antwort), empfing aber weiter -- WiFi.status() blieb WL_CONNECTED,
// es kam kein Disconnect-Event und die Ueberwachung oben griff nicht. Deshalb zusaetzlich alle
// 30 s den Router anpingen; antwortet er PING_DEAD_AFTER_MS lang gar nicht, gilt das WLAN als
// verloren (gleicher Ablauf: neu verbinden, dann Neustart). Nur aktiv, nachdem der Router seit
// dem Start mindestens einmal geantwortet hat -- ein Router ohne Ping-Antwort loest so keine
// Neustarts aus. Der Ping laeuft asynchron im lwIP-Ping-Task, loop() blockiert nicht.
// FW 1.21.11 hatte 3 Fehlschlaege im 5-s-Takt -- der Router laesst aber zeitweise einzelne
// Pings des Masters unbeantwortet, waehrend der Funk normal laeuft (19.11. 14:23, ESP-NOW blieb
// online); der eigene Reconnect hat dann erst einen echten Ausfall verursacht.
#define PING_INTERVAL_OK_MS    30000UL
#define PING_INTERVAL_FAIL_MS  10000UL   // nach einem Fehlschlag oefter nachpruefen
#define PING_TIMEOUT_MS         2000
#define PING_DEAD_AFTER_MS    180000UL   // so lange gar keine Antwort -> Funk gilt als tot

static volatile uint8_t  gwPingFails  = 0;
static volatile bool     gwPingBusy   = false;
static volatile bool     gwPingEverOk = false;
static volatile uint32_t gwPingLastOkMs = 0;

static void gwPingOnSuccess(esp_ping_handle_t, void*) { gwPingFails = 0; gwPingEverOk = true; gwPingLastOkMs = millis(); }
static void gwPingOnTimeout(esp_ping_handle_t, void*) { if (gwPingFails < 255) gwPingFails++; }
static void gwPingOnEnd(esp_ping_handle_t h, void*)   { esp_ping_delete_session(h); gwPingBusy = false; }

static void gwPingStart() {
  IPAddress gw = WiFi.gatewayIP();
  if (gw == IPAddress(0, 0, 0, 0)) return;
  esp_ping_config_t cfg = ESP_PING_DEFAULT_CONFIG();
  IP_ADDR4(&cfg.target_addr, gw[0], gw[1], gw[2], gw[3]);
  cfg.count      = 1;
  cfg.timeout_ms = PING_TIMEOUT_MS;
  esp_ping_callbacks_t cbs = {};
  cbs.on_ping_success = gwPingOnSuccess;
  cbs.on_ping_timeout = gwPingOnTimeout;
  cbs.on_ping_end     = gwPingOnEnd;
  esp_ping_handle_t h;
  if (esp_ping_new_session(&cfg, &cbs, &h) != ESP_OK) return;
  gwPingBusy = true;
  if (esp_ping_start(h) != ESP_OK) { esp_ping_delete_session(h); gwPingBusy = false; }
}

static String wifiReasonText(uint8_t r) {
  const char* hint = "";
  switch (r) {
    case WIFI_REASON_BEACON_TIMEOUT:          hint = ", Router nicht mehr empfangen"; break;
    case WIFI_REASON_NO_AP_FOUND:             hint = ", Router nicht gefunden"; break;
    case WIFI_REASON_AUTH_EXPIRE:
    case WIFI_REASON_ASSOC_EXPIRE:
    case WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_HANDSHAKE_TIMEOUT:
    case WIFI_REASON_AUTH_FAIL:
    case WIFI_REASON_ASSOC_FAIL:              hint = ", Anmeldung am Router fehlgeschlagen"; break;
    case WIFI_REASON_AUTH_LEAVE:
    case WIFI_REASON_ASSOC_LEAVE:             hint = ", vom Router getrennt"; break;
    default: break;
  }
  return String(r) + " " + WiFi.disconnectReasonName((wifi_err_reason_t)r) + hint;
}

static String minSecText(uint32_t ms) {
  uint32_t s = ms / 1000;
  char b[24];
  if (s >= 60) snprintf(b, sizeof(b), "%lu min %lu s", (unsigned long)(s / 60), (unsigned long)(s % 60));
  else         snprintf(b, sizeof(b), "%lu s", (unsigned long)s);
  return String(b);
}

// Nach einem Neustart durch die WLAN-Ueberwachung: gespeicherte Meldung einreihen
static void wifiWatchdogBootCheck() {
  Preferences p;
  if (!p.begin(WIFI_WD_NVS_NS, false)) return;
  String msg = p.getString("msg", "");
  if (msg.length()) {
    p.remove("msg");
    dbgPrintf("[WLAN] %s\n", msg.c_str());
    if (notifyVerbindungEnabled) sendNotification(msg);
  }
  p.end();
}

void loopWifiWatchdog() {
  static uint32_t lastCheck = 0;
  if (millis() - lastCheck < 1000) return;
  lastCheck = millis();

  static bool     lost = false, reconnectTried = false;
  static uint32_t lostSinceMs = 0, reconnectAtMs = 0;
  static uint8_t  lostReason = 0;
  static bool     lostByPing = false;
  static uint32_t lastPingMs = 0, lastPingLogMs = 0;
  static uint8_t  lastPingFailsLogged = 0;
  static bool     wasConnected = false;

  wifi_mode_t mode = WiFi.getMode();
  if (USE_ACCESS_POINT || strlen(wifiConfig.ssid) == 0) return;
  if (mode != WIFI_STA && mode != WIFI_AP_STA) return;     // Fallback-Hotspot
  if (wifiRestartPending || otaInProgress || ota_ap_active) return;

  uint32_t now = millis();
  bool connected = WiFi.status() == WL_CONNECTED && WiFi.gatewayIP() != IPAddress(0, 0, 0, 0);

  // Nach jedem (Wieder-)Verbinden neu zaehlen -- Fehlschlaege waehrend eines echten Abbruchs
  // oder von vor dem Reconnect sollen nicht mitzaehlen.
  if (connected && !wasConnected) {
    gwPingFails = 0;
    gwPingLastOkMs = now;
    lastPingMs = now;   // erster Ping erst nach PING_INTERVAL_OK_MS, DHCP/ARP erst setzen lassen
  }
  wasConnected = connected;

  if (connected && !gwPingBusy &&
      now - lastPingMs >= (gwPingFails ? PING_INTERVAL_FAIL_MS : PING_INTERVAL_OK_MS)) {
    lastPingMs = now;
    gwPingStart();
  }
  uint8_t  fails  = gwPingFails;
  uint32_t ohneOk = now - gwPingLastOkMs;
  if (gwPingEverOk && connected) {
    if (fails == 0 && lastPingFailsLogged > 0) {
      dbgPrintf("[WLAN] Router antwortet wieder auf Ping (nach %u Fehlversuchen)\n", lastPingFailsLogged);
    } else if (fails > 0 && (lastPingFailsLogged == 0 || now - lastPingLogMs >= 60000UL)) {
      dbgPrintf("[WLAN] Router %s antwortet nicht auf Ping (seit %s, Grenze %s)\n",
                WiFi.gatewayIP().toString().c_str(), minSecText(ohneOk).c_str(),
                minSecText(PING_DEAD_AFTER_MS).c_str());
      lastPingLogMs = now;
    }
  }
  lastPingFailsLogged = fails;
  bool pingDead = connected && gwPingEverOk && fails > 0 && ohneOk >= PING_DEAD_AFTER_MS;
  auto grundText = [&](uint8_t r) -> String {
    return lostByPing ? String("Router antwortet nicht, obwohl WLAN verbunden gemeldet -- Funk sendet nicht")
                      : wifiReasonText(r);
  };

  if (connected && !pingDead) {
    if (lost) {
      lost = false;
      uint32_t dauer = now - lostSinceMs;
      String msg = "📶 WLAN war " + minSecText(dauer) + " weg (Grund " + grundText(lostReason) + ")" +
                   (reconnectTried ? ", erst nach erneutem Verbinden wieder da." : ", wieder verbunden.");
      dbgPrintf("[WLAN] %s\n", msg.c_str());
      rs485log_note(msg.c_str());
      if (dauer >= WIFI_RECONNECT_AFTER_MS && notifyVerbindungEnabled) sendNotification(msg);
    }
    reconnectTried = false;
    lostByPing     = false;
    return;
  }

  if (!lost) {
    lost        = true;
    lostSinceMs = now;
    lostReason  = wifiLastReason;
    lostByPing  = pingDead;
    dbgPrintf("[WLAN] Verbindung verloren (Grund %s)\n", grundText(lostReason).c_str());
    return;
  }
  if (!reconnectTried && now - lostSinceMs >= WIFI_RECONNECT_AFTER_MS) {
    reconnectTried = true;
    reconnectAtMs  = now;
    dbgPrintf("[WLAN] Seit %s keine Verbindung (letzter Grund %s) -- verbinde selbst neu\n",
              minSecText(now - lostSinceMs).c_str(), grundText(wifiLastReason).c_str());
    WiFi.disconnect();
    WiFi.begin(wifiConfig.ssid, wifiConfig.password);   // nicht-blockierend
    return;
  }
  if (reconnectTried && now - reconnectAtMs >= WIFI_RESTART_AFTER_MS) {
    String msg = "📶 WLAN-Verbindung " + minSecText(now - lostSinceMs) +
                 " lang verloren, erneutes Verbinden erfolglos (Grund " + grundText(wifiLastReason) +
                 ") -- Steuerung wurde neu gestartet.";
    dbgPrintf("[WLAN] %s\n", msg.c_str());
    rs485log_note(msg.c_str());
    Preferences p;
    p.begin(WIFI_WD_NVS_NS, false);
    p.putString("msg", msg);
    p.end();
    rs485log_loop();   // Mitschnitt-Puffer noch auf die SD-Karte
    delay(200);
    ESP.restart();
  }
}

void loop() {
  esp_task_wdt_reset();  // Watchdog "fuettern" — siehe Kommentar bei esp_task_wdt_init() in setup()
  httpBootReportRepeat();

  if (wifiRestartPending && millis() >= wifiRestartAtMs) {
    ESP.restart();
  }

  if (ethJustConnected) {
    ethJustConnected = false;
    if (!phyConfigured) {
      phyConfigured = true;
      w5500_force_phy_100fd();
    }
  }

  server.handleClient();

  // Lichtstatus fuer die Bewaesserung (Licht-/Dunkelphase-Zeiten, siehe LPA-Betriebsprotokoll
  // Punkt 2/3) — RTC-Abfrage gedrosselt, eine Aktualisierung alle paar Sekunden reicht fuer
  // Bewaesserungsintervalle im Minutenbereich locker aus. lichtAnCached ist file-scope (siehe
  // oben), damit auch handleApiVentilStatus() den Wert fuer die Statusanzeige lesen kann.
  static uint32_t lastLichtCheckMs = 0;
  if (millis() - lastLichtCheckMs >= 5000) {
    lastLichtCheckMs = millis();
    DateTime now;
    if (rtcOK && rtcNowValid(now)) {
      lichtAnCached = schedLichtIstAn(now.hour() * 60 + now.minute());
      lichtStatusBekannt = true;
      rs485log_set_time(now.unixtime());   // Zeitstempel fuer den RS485-Mitschnitt
    }
  }

  // Netzspannungsueberwachung — kurz entprellt (siehe netzOk oben).
  {
    bool raw = digitalRead(NETZ_OK_PIN);
    if (raw != netzOkRaw) {
      netzOkRaw       = raw;
      netzOkChangedMs = millis();
    } else if (raw != netzOk && millis() - netzOkChangedMs >= NETZ_OK_DEBOUNCE_MS) {
      netzOk = raw;
      dbgPrintln(netzOk ? "Netzspannung: wieder vorhanden" : "Netzspannung: AUSGEFALLEN (USV-Betrieb)");
    }
    if (netzDropPending) {
      netzDropPending = false;
      char t[64];
      snprintf(t, sizeof(t), "Netzaussetzer: %lu ms (USV hat uebernommen)", (unsigned long)netzDropLastMs);
      dbgPrintf("[NETZ] %s\n", t);
      rs485log_note(t);
    }
  }

  loopVentile(lichtAnCached);
  loopManualDose();
  loopFlowMonitor();
  loopRS485();
  loopEspNow();
  loopLichtKalib();
  loopScheduler();
  loopCo2Ctrl();
  loopVpdCtrl();     // vor Befeuchter/Luefter: liefert deren Vorgaben bei aktiver VPD-Regelung
  loopHumidCtrl();
  loopHeizCtrl();
  loopEntfCtrl();
  loopGehaeuseFan();
  loopFanCtrl();
  loopDruck();
  loopLueftmodul();
  loopNotify();
  loopWifiWatchdog();
  dbgLoop();
  rs485log_loop();

  if (ota_ap_active && millis() - ota_ap_start > OTA_AP_TIMEOUT) {
    WiFi.softAPdisconnect(true);
    ota_ap_active = false;
    dbgPrintln("[NODE-OTA] AP Timeout - gestoppt");
  }

  unsigned long now = millis();

  if (!rtcOK && now - lastRtcRetryMs >= RTC_RETRY_INTERVAL_MS) {
    lastRtcRetryMs = now;
    if (rtc.begin()) {
      rtcOK = true;
      dbgPrintln("RTC: jetzt erkannt (fehlgeschlagener Init-Versuch beim Boot hat sich erholt)");
    }
  }

  if (now - lastNtpSync >= NTP_SYNC_INTERVAL) {
    syncRtcMitNtp();
  }

  if (now - lastTempRead >= MEASUREMENT_INTERVAL) {
    lastTempRead = now;
    sensors.requestTemperatures();  // nicht-blockierend, siehe setWaitForConversion(false)
    tempConversionStartMs = now;
    tempConversionPending = true;
    if (druckSensorEnabled) starteDruckMessung();

    if (aht21Ok) {
      sensors_event_t humEvt, tempEvt;
      aht21.getEvent(&humEvt, &tempEvt);
      aht21Temp = tempEvt.temperature;
      aht21Hum  = humEvt.relative_humidity;
      dbgPrintf("[AHT21] %.1f°C  %.1f%% rH\n", aht21Temp, aht21Hum);

      if (ens160Ok) {
        ens160.setTempAndHum(aht21Temp, aht21Hum);  // Kompensation braucht aktuelle Werte
        ens160Eco2 = ens160.getECO2();
        dbgPrintf("[ENS160] %u ppm eCO2\n", ens160Eco2);
      }
    }
  }

  if (tempConversionPending && (now - tempConversionStartMs >= tempConversionDelayMs)) {
    tempConversionPending = false;
    static uint8_t failVorrat = 0, failPflanze = 0, failInnen = 0;
    tempVorrat  = readDs18b20(ds18b20Config.vorrat_set,  ds18b20Config.vorrat_addr,  0, tempVorrat,  failVorrat);
    tempPflanze = readDs18b20(ds18b20Config.pflanze_set, ds18b20Config.pflanze_addr, 1, tempPflanze, failPflanze);
    tempInnen   = readDs18b20(ds18b20Config.innen_set,   ds18b20Config.innen_addr,   2, tempInnen,   failInnen);  // optional
    if (failVorrat == 1 || failPflanze == 1 || failInnen == 1)
      dbgPrintf("[DS18B20] Fehllesung: Vorrat %u, Pflanze %u, Innen %u in Folge\n", failVorrat, failPflanze, failInnen);

    if (rtcOK && storage_is_ok() && now - lastLogMs >= LOG_INTERVAL_MS) {
      lastLogMs = now;
      LogEntry e{};
      e.tempVorrat        = tempVorrat;
      e.tempPflanze       = tempPflanze;
      e.druckBar          = druckBar;
      e.fuellstandProzent = fuellstandProzent;
      e.volumenLiter      = volumenLiter;
      e.raumOk            = aht21Ok;
      e.raumTemp          = aht21Temp;
      e.raumFeuchte       = aht21Hum;
      const Rs485SensorData& ms2 = rs485_get_ms2();
      e.zeltOk      = ms2_klima_ok(ms2);
      e.zeltCo2Ok   = ms2_co2_ok(ms2);
      e.zeltTemp    = ms2.temp_c;
      e.zeltFeuchte = ms2.hum_pct;
      e.zeltCo2     = ms2.co2_ppm;
      e.zeltVpd     = ms2.online ? computeVpd(ms2.temp_c, ms2.hum_pct) : 0.0f;
      e.ppfdOk      = ms2.online && (ms2.status & 0x02);   // Bit1 = AS7341 ok
      e.zeltPpfd    = ms2.ppfd;
      if (lichtIstSteckdose()) { int ist = lichtSdIstStufen(); e.lichtMaske = ist >= 0 ? ist : lichtSdStufen; }
      else                       e.lichtMaske = rs485_get_licht().mask;
      const Rs485FanData& fan = rs485_get_fan();
      e.fanOk       = fan.online;
      e.fanPercent  = fan.percent;
      e.fanRpm      = fan.rpm;
      e.co2Ausgang    = co2OutputOn;
      e.humidAusgang  = humidOutputOn;
      e.heizAusgang   = heizConfig.enabled && heizOutputOn;
      e.heizSteckdose = heizConfig.enabled ? steckdoseRelais(heizConfig.target_node_id, heizConfig.target_relay_bit) : -1;
      {
        bool vorh  = entfConfig.modus != ENTF_MODUS_AUS && entfConfig.node_id;
        bool frisch = vorh && entfStatusFrisch() && (entfStatus.flags & DEHUM_F_UART_OK);
        e.entfAusgang = !vorh ? -1 : (entfConfig.modus == ENTF_MODUS_MANUELL ? entfConfig.man_on : entfOutputOn) ? 1 : 0;
        e.entfLaeuft  = frisch ? ((entfStatus.flags & DEHUM_F_ON) ? 1 : 0) : -1;
        e.entfFeuchte = frisch ? entfStatus.ist : -1;
      }
      for (uint8_t i = 0; i < BEHAELTER_ANZAHL; i++) {
        e.flowValid[i]   = flowMonitorState.log_pending[i];
        e.flowImpulse[i] = flowMonitorState.last_cycle_pulses[i];
        e.flowDauerS[i]  = flowMonitorState.last_cycle_s[i];
        flowMonitorState.log_pending[i] = false;   // jeder Sprühvorgang nur in einer Zeile
      }
      e.laufzeitMin   = millis() / 60000UL;
      e.neustartGrund = bootResetReasonText.c_str();
      const Rs485LichtData& lx = rs485_get_licht();
      e.lichtDiagOk   = lx.diag_ok;
      e.lichtStarts   = lx.boots;
      e.lichtGrund    = resetReasonToText((esp_reset_reason_t)lx.reset_reason);
      noInterrupts();
      e.netzAussetzer      = netzDropCount;
      e.netzAussetzerMaxMs = netzDropMaxMs;
      netzDropCount = 0;
      netzDropMaxMs = 0;
      interrupts();
      e.co2Steckdose   = co2Config.enabled   ? steckdoseRelais(co2Config.target_node_id,   co2Config.target_relay_bit)   : -1;
      e.humidSteckdose = humidConfig.enabled ? steckdoseRelais(humidConfig.target_node_id, humidConfig.target_relay_bit) : -1;
      e.wlanOk        = WiFi.status() == WL_CONNECTED;
      e.wlanDbm       = e.wlanOk ? (int8_t)WiFi.RSSI() : 0;
      e.wlanAbbrueche = wifiDisconnectCnt;
      wifiDisconnectCnt = 0;
      e.espnowOnline = e.espnowGekoppelt = 0;
      for (int i = 0; i < ESPNOW_MAX_NODES; i++) {
        if (!espnow_nodes[i].registered) continue;
        if (espnow_nodes[i].node_type == NODE_TYPE_EC_METER) continue;   // Handgeraet zaehlt nicht mit
        e.espnowGekoppelt++;
        if (espnow_nodes[i].online) e.espnowOnline++;
      }
      e.heapMinKb = ESP.getMinFreeHeap() / 1024;
      rs485_take_ms2_stats(e.ms2Abfragen, e.ms2Timeouts);
      e.vpdOk      = vpdConfig.enabled && vpdState.valid;
      e.vpdBlatt   = vpdState.vpdLeaf;
      e.vpdSollMin = vpdState.sollMin;
      e.vpdSollMax = vpdState.sollMax;
      for (uint8_t k = 0; k < EC_KAT_ANZAHL; k++) {
        e.ecValid[k]  = ecMessung[k].pending;
        e.ecUs[k]     = ecMessung[k].ec25;
        e.ecTempOk[k] = ecMessung[k].tempOk;
        e.ecTemp[k]   = ecMessung[k].temp;
        e.ecPhOk[k]   = ecMessung[k].phOk;
        e.ecPh[k]     = ecMessung[k].ph;
        ecMessung[k].pending = false;   // jede Messung nur in einer Zeile
      }
      storage_log(rtc.now().unixtime(), e);
    }
    #ifdef DEBUG_DISTANZ
    dbgPrintf("Vorrat: %.1f°C  Pflanze: %.1f°C\n", tempVorrat, tempPflanze);
    #endif
  }

  if (tankSensorConfig.sensor_type == TANK_SENSOR_ULTRASCHALL) {
    if (now - lastUltraRead >= 2000) {  // an das Poll-Intervall der Weboberfläche angeglichen (page.h)
      lastUltraRead    = now;
      ultraEchoReady   = false;
      ultraWaitingEcho = true;
      ultraTriggerMs   = now;
      triggerUltraschall();
    }

    if (ultraWaitingEcho && ultraEchoReady) {
      portENTER_CRITICAL(&ultraMux);
      uint32_t durUs = ultraEchoDurationUs;
      ultraEchoReady = false;
      portEXIT_CRITICAL(&ultraMux);
      ultraWaitingEcho = false;

      int distCm = (int)(durUs * 0.03557f / 2);
      if (distCm > 0) {
        int rohmmGemessen = distCm * 10 + tankConfig.offset_mm;
        int rohmm = ultraFilterMedian(rohmmGemessen);

        if (rohmm < tankConfig.min_mm) {
          distanzMM         = tankConfig.min_mm;
          wasserHoeheMM     = tankConfig.hoehe_mm;
          fuellstandProzent = 100;
          volumenLiter      = berechneVolumen(tankConfig.hoehe_mm);
        } else if (rohmm > tankConfig.max_mm) {
          // ungültiger Wert, ignorieren
        } else {
          distanzMM         = rohmm;
          wasserHoeheMM     = constrain((int)tankConfig.leer_abstand_mm - distanzMM, 0, (int)tankConfig.hoehe_mm);
          fuellstandProzent = wasserHoeheMM * 100 / tankConfig.hoehe_mm;
          volumenLiter      = berechneVolumen(wasserHoeheMM);
        }

#ifdef DEBUG_DISTANZ
        dbgPrintf("Distanz: %d mm  Wasser: %d mm  Füllstand: %d%%  Volumen: %.1f L\n",
                      distanzMM, wasserHoeheMM, fuellstandProzent, volumenLiter);
#endif
      }
    } else if (ultraWaitingEcho && (now - ultraTriggerMs > ULTRA_ECHO_TIMEOUT_MS)) {
      ultraWaitingEcho = false;  // kein Echo erhalten - naechster Versuch in 500ms
    }
  } else {
    // Drucksensor (HX710B): DOUT wird nicht-blockierend gepollt (kann bis zu ~100ms bis
    // "bereit" brauchen), erst wenn LOW ansteht wird die kurze Taktfolge ausgeloest.
    static bool druckWaitingReady = false;
    if (!druckWaitingReady && now - lastUltraRead >= 2000) {
      lastUltraRead      = now;
      druckWaitingReady  = true;
    }
    if (druckWaitingReady && digitalRead(HX710_DOUT) == LOW) {
      druckWaitingReady = false;
      tankDruckRoh      = hx710Read();

      int h = (int)lroundf((tankDruckRoh - tankSensorConfig.druck_null_raw) / tankSensorConfig.druck_counts_pro_mm);
      wasserHoeheMM     = constrain(h, 0, (int)tankConfig.hoehe_mm);
      fuellstandProzent = wasserHoeheMM * 100 / tankConfig.hoehe_mm;
      volumenLiter      = berechneVolumen(wasserHoeheMM);

#ifdef DEBUG_DISTANZ
      dbgPrintf("Druck-Rohwert: %ld  Wasser: %d mm  Füllstand: %d%%  Volumen: %.1f L\n",
                    (long)tankDruckRoh, wasserHoeheMM, fuellstandProzent, volumenLiter);
#endif
    }
  }
}
