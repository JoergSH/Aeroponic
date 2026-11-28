// EC/pH-Meter -- Leitfaehigkeit (EC) und pH mit Temperaturkompensation
//
// Hardware:
//   Wemos LOLIN32 Lite (ESP32, LiPo-Laderegler on board), ST7789 240x320 (SPI, Display vom
//   EC-Meter), Ein/Aus-Schalter in der Akkuleitung,
//   3 Taster gegen GND, DS18B20 (4,7 kOhm Pull-up nach 3,3 V).
//   TDS-Modul (Analogausgang 0..~2,3 V) und DFRobot Gravity pH V2 (0..3 V) haengen je an einem
//   High-Side-P-MOSFET (Gate-Pull-up nach 3,3 V, GPIO LOW = ein). Es ist immer nur ein Modul
//   versorgt -- die EC-Anregung im Wasser verfaelscht sonst die pH-Messung (gemeinsame Masse,
//   keine galvanische Trennung). Nach dem Umschalten werden die ersten Werte verworfen.
//   Akku: Spannungsteiler 2x 100 kOhm von Akku+ an AKKU_PIN (ohne Teiler: keine Anzeige).
//   ADS1115 (I2C, ADDR an GND = 0x48, VDD 3,3 V): A0 = EC, A1 = pH. Fehlt er, misst der interne
//   ADC an EC_PIN/PH_PIN weiter (Rueckfall, wird alle 5 s neu gesucht). Akku bleibt am internen ADC.
//
// Taster (am Gehaeuse links MODE, Mitte LOG, rechts HOLD):
//   HOLD kurz: Anzeige einfrieren/freigeben
//   MODE kurz: Hauptanzeige <-> Details        | lang (2 s): Kalibrier-Menue (EC, pH 6,86, pH 4,01)
//   LOG  kurz: Messwert lokal speichern        | lang (2 s, mit Funk): an die Steuerung senden
//   In Menues: MODE = +, LOG = -, HOLD = OK. Beim Kalibrieren: LOG = uebernehmen, HOLD = Abbruch.
//   Ein/Aus ueber den Schalter (kein Tiefschlaf: Display und Board ziehen auch "schlafend" zu
//   viel Strom).
//
// Funk: ESP-NOW-Node (NODE_TYPE_EC_METER). Kanal sucht die Bibliothek selbst, die Node-ID wird
// beim Koppeln im Webinterface der Steuerung vergeben ("Neu gefunden").
//
// Serielle Befehle (115200): siehe HELP.

#include <Arduino.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <SPI.h>
#include <Wire.h>
#include <LittleFS.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ST7789.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <Preferences.h>
#include "espnow_protocol.h"
#include "espnow_slave.h"

// === Pins ===
// Display (ST7789 240x320 vom EC-Meter): rechte Leiste am Stueck, direkt unter "3V" (VCC),
// GND an "G". SPI laeuft ueber die GPIO-Matrix, daher beliebige Pins.
#define TFT_SCLK     22          // Display: SCL  (rechts 2; Onboard-LED flackert dabei mit)
#define TFT_MOSI     19          // Display: SDA  (rechts 3)
#define TFT_RST      23          // Display: RES  (rechts 4)
#define TFT_DC       18          // Display: DC   (rechts 5)
#define TFT_CS        5          // Display: CS   (rechts 6; Modul ohne CS-Pin: einfach frei lassen)
#define TFT_BL       -1          // Beleuchtung: immer an (BLK offen oder an 3V); sonst GPIO -> HIGH
#define TFT_ROTATION 0           // 0 = normal, 2 = um 180 Grad gedreht

// Taster: linke Leiste am Stueck (8/9/10), gegen GND
#define BTN_MODE     27          // links 8
#define BTN_LOG      26          // links 9
#define BTN_HOLD     25          // links 10

#define EC_PIN       34          // links 4 -- ADC1 (ADC2 geht nicht zusammen mit Funk)
#define PH_PIN       35          // links 5 -- ADC1
#define AKKU_PIN     39          // links 2 (VN) -- ADC1, ueber Teiler
#define PWR_EC_PIN   32          // links 6 -- Gate P-MOSFET TDS-Modul
#define PWR_PH_PIN   33          // links 7 -- Gate P-MOSFET pH-Modul
#define DS18B20_PIN   13         // dauerhaft an 3,3 V (nicht ueber die TDS-Platine), 4,7 k Pull-up
#define I2C_SDA      16          // ADS1115 SDA
#define I2C_SCL       4          // ADS1115 SCL
#define ADS_ADDR   0x48          // ADDR an GND
#define PWR_ON       LOW
#define PWR_OFF      HIGH

// === Messung EC ===
// Kennlinie des TDS-Moduls (DFRobot-Gravity-Typ): EC [uS/cm] = 133.42 U^3 - 255.86 U^2 + 857.39 U,
// mal Kalibrierfaktor k. TDS = EC25 * 0.5. 2,7 %/°C aus der Messreihe vom 16.11.2026 (EC-Meter).
const float TEMP_COEFF        = 0.027f;
const float TDS_FACTOR        = 0.5f;
const float TEMP_FALLBACK_C   = 25.0f;
const float U_OVERRANGE_V     = 2.25f;
const float K_MIN = 0.5f, K_MAX = 2.0f;
const float EC_BAR_MAX_MS     = 2.5f;

// === Messung pH (DFRobot Gravity pH V2) ===
// Linear zwischen den Kalibrierpunkten (Puffer "neutral" und "sauer"), Steigung nach Nernst
// proportional zur absoluten Temperatur. Werkswerte aus der DFRobot-Bibliothek.
// Pufferloesungen: 6,86 (neutral) und 4,01 (sauer). Werks-Spannungen des DFRobot pH V2
// (1,500 V bei pH 7,00 / 2,0324 V bei pH 4,00, ~0,1775 V/pH) auf diese Puffer umgerechnet.
const float PH_BUF_N_DEFAULT = 6.86f;
const float PH_BUF_A_DEFAULT = 4.01f;
const float PH_VN_DEFAULT  = 1.525f;   // Spannung bei pH 6,86
const float PH_VA_DEFAULT  = 2.030f;   // Spannung bei pH 4,01
const float PH_U_MIN = 0.05f, PH_U_MAX = 3.0f;
const float PH_VN_MIN = 1.2f, PH_VN_MAX = 1.8f;              // plausible Spannung im Neutralpuffer
const float PH_DIFF_MIN = 0.30f, PH_DIFF_MAX = 0.80f;        // Va - Vn plausibel (Werk: 0,53 V)
const float PH_BAR_MIN = 4.0f, PH_BAR_MAX = 8.0f, PH_GOOD_LO = 5.5f, PH_GOOD_HI = 6.5f;

// === ADS1115 ===
// Single-Shot, PGA +-4,096 V (125 uV/LSB; Eingang darf trotzdem nicht ueber VDD = 3,3 V),
// 128 SPS (~8 ms je Wandlung, intern gemittelt), Komparator aus.
const uint16_t ADS_CFG_BASE = 0x8000 | (1 << 9) | (1 << 8) | (4 << 5) | 0x0003;
const uint16_t ADS_MUX_A0   = 0x4000;   // AIN0 gegen GND (EC)
const uint16_t ADS_MUX_A1   = 0x5000;   // AIN1 gegen GND (pH)
const float    ADS_LSB_V    = 4.096f / 32768.0f;
bool adsOk = false;

// === Messzyklus ===
const uint32_t EC_SETTLE_MS       = 1000;  // nach dem Einschalten verwerfen
const uint32_t PH_SETTLE_MS       = 1000;
const uint32_t SAMPLE_INTERVAL_MS = 20;
const int      SAMPLE_COUNT       = 32;    // Median ueber ~0,64 s
const uint32_t UPDATE_INTERVAL_MS = 1000;
const uint32_t LONG_PRESS_MS      = 2000;

// === Akku ===
const float    AKKU_TEILER        = 2.0f * 4.10f / 4.15f;  // kalibriert: Geraet 4,15 V / Multimeter 4,10 V
const float    AKKU_MIN_GUELTIG_V = 2.5f;  // darunter: kein Teiler angeschlossen
const float    AKKU_WARN_V        = 3.45f;
const float    AKKU_LEER_V        = 3.30f; // "AKKU LEER" -- Geraet ausschalten und laden

// === Objekte ===
Adafruit_ST7789 tft = Adafruit_ST7789(TFT_CS, TFT_DC, TFT_RST);
OneWire oneWire(DS18B20_PIN);
DallasTemperature ds(&oneWire);
Preferences prefs;

// Bildpuffer (~80 KB) erst in setup() anlegen: als globale Objekte belegen sie den Speicher noch
// vor dem Start von FreeRTOS, dann fehlt dem Timer-Task der Stack (Absturz beim Booten).
GFXcanvas16* pHdr = nullptr;
GFXcanvas16* pBig = nullptr;
GFXcanvas16* pRow = nullptr;
#define cvHdr (*pHdr)
#define cvBig (*pBig)
#define cvRow (*pRow)

// Farben
const uint16_t C_GREY   = 0x8410;
const uint16_t C_DGREY  = 0x4208;
const uint16_t C_BAR    = 0x2104;
const uint16_t C_DGREEN = 0x0320;

// === Kalibrierung / Einstellungen ===
float kValue      = 1.0f;
float calSolution = 1413.0f;
float phVn = PH_VN_DEFAULT, phVa = PH_VA_DEFAULT;
float phBufN = PH_BUF_N_DEFAULT, phBufA = PH_BUF_A_DEFAULT;   // Pufferwerte (PHBUF aenderbar)
float phTcal = 25.0f;
uint8_t phCalMask = 0;                  // Bit0 = neutral, Bit1 = sauer kalibriert
bool  phEnabled = true;
uint32_t bootNr = 0;

// === Messwerte ===
bool  tempOk = false;
float tempC  = TEMP_FALLBACK_C;
float ecU = 0, phU = 0;
bool  ecValid = false, phValid = false;
float akkuV = 0;
bool  akkuOk = false;

struct Messung {
    float u;        // EC-Modulspannung [V]
    float ecRaw;    // EC bei Messtemperatur [uS/cm]
    float ec25;     // EC auf 25 °C [uS/cm]
    float tds;      // ppm (500er-Skala)
    float temp;     // [°C]
    bool  tempOk;
    bool  over;     // EC-Modul am Anschlag
    float phU;      // pH-Modulspannung [V]
    float ph;
    bool  phOk;
};
Messung cur = {}, shown = {};

enum Ansicht { VIEW_MAIN, VIEW_DETAIL, VIEW_CALSEL, VIEW_CAL, VIEW_SEND };
Ansicht view = VIEW_MAIN, viewBefore = VIEW_MAIN;
bool    hold = false;
String  statusMsg;
uint16_t statusColor = ST77XX_GREEN;
uint32_t statusUntil = 0;

enum CalTyp { CAL_EC, CAL_PH7, CAL_PH4 };
CalTyp calTyp = CAL_EC;
uint8_t calSel = 0;
const uint8_t CALSEL_COUNT = 5;   // EC, pH 7, pH 4, pH ein/aus, Zurueck
uint32_t menuSince = 0;
const uint32_t MENU_TIMEOUT_MS = 20000;

// === Log (LittleFS, eine CSV-Zeile pro Messung) ===
const char* LOG_FILE    = "/log.csv";
const int   MAX_RECORDS = 5000;
bool fsOk = false;
int  logLines = 0;

// === Funk ===
const uint32_t SEND_RETRY_MS  = 400;
const uint8_t  SEND_MAX_TRIES = 6;
Messung sendSnap = {};
const uint8_t SEND_KATS[]    = {EC_KAT_ROHWASSER, EC_KAT_VE_WASSER, EC_KAT_CALMAG,
                                EC_KAT_NAEHRLOESUNG, EC_KAT_RUECKLAUF};
const char*   SEND_KAT_TXT[] = {"Rohwasser", "VE-Wasser", "Nur Cal-Mag", "Naehrloesung", "Ruecklauf"};
const uint8_t SEND_KAT_COUNT = sizeof(SEND_KATS) / sizeof(SEND_KATS[0]);
uint8_t sendSel = 3;

struct SendJob {
    bool     active;
    uint8_t  kat;
    uint8_t  measId;
    uint8_t  tries;
    uint32_t lastMs;
    uint8_t  seqs[SEND_MAX_TRIES];
    volatile bool acked;
};
SendJob job = {};
uint8_t nextMeasId = 0;

// === Taster (entprellt, kurz = beim Loslassen, lang = nach LONG_PRESS_MS) ===
enum BtnEvent { EV_NONE, EV_SHORT, EV_LONG };
struct Button {
    uint8_t  pin;
    bool     stable;
    bool     lastRaw;
    uint32_t changedMs;
    uint32_t downMs;
    bool     longDone;
};
Button btnHold = {BTN_HOLD, HIGH, HIGH, 0, 0, false};
Button btnMode = {BTN_MODE, HIGH, HIGH, 0, 0, false};
Button btnLog  = {BTN_LOG,  HIGH, HIGH, 0, 0, false};

BtnEvent pollButton(Button& b) {
    bool raw = digitalRead(b.pin);
    uint32_t now = millis();
    if (raw != b.lastRaw) { b.lastRaw = raw; b.changedMs = now; }
    if (now - b.changedMs >= 30 && raw != b.stable) {
        b.stable = raw;
        if (raw == LOW) { b.downMs = now; b.longDone = false; }
        else if (!b.longDone) return EV_SHORT;
    }
    if (b.stable == LOW && !b.longDone && now - b.downMs >= LONG_PRESS_MS) {
        b.longDone = true;
        return EV_LONG;
    }
    return EV_NONE;
}

// === Hilfsfunktionen ===
float median(float* s, int n) {
    for (int i = 1; i < n; i++) {
        float key = s[i];
        int j = i - 1;
        while (j >= 0 && s[j] > key) { s[j + 1] = s[j]; j--; }
        s[j + 1] = key;
    }
    return n ? s[n / 2] : 0;
}

float polyEc(float u) {
    if (u <= 0.0f) return 0.0f;
    return 133.42f * u * u * u - 255.86f * u * u + 857.39f * u;
}

float tempFactor(float t) { return 1.0f + TEMP_COEFF * (t - 25.0f); }

// Spannung pro pH-Einheit bei Temperatur t (aus den Kalibrierpunkten, Nernst-korrigiert)
float phSlope(float t) {
    return (phVa - phVn) / (phBufN - phBufA) * (t + 273.15f) / (phTcal + 273.15f);
}

float phFromU(float u, float t) { return phBufN - (u - phVn) / phSlope(t); }

// === ADS1115 (eigener Mini-Treiber) ===
bool adsWrite16(uint8_t reg, uint16_t v) {
    Wire.beginTransmission(ADS_ADDR);
    Wire.write(reg);
    Wire.write(v >> 8);
    Wire.write(v & 0xFF);
    return Wire.endTransmission() == 0;
}

bool adsRead16(uint8_t reg, int16_t& v) {
    Wire.beginTransmission(ADS_ADDR);
    Wire.write(reg);
    if (Wire.endTransmission() != 0) return false;
    if (Wire.requestFrom((uint8_t)ADS_ADDR, (uint8_t)2) != 2) return false;
    uint8_t hi = Wire.read(), lo = Wire.read();
    v = (int16_t)((hi << 8) | lo);
    return true;
}

bool adsDetect() {
    Wire.beginTransmission(ADS_ADDR);
    if (Wire.endTransmission() != 0) return false;
    int16_t cfg;
    return adsRead16(1, cfg);
}

// === Messzyklus: Module abwechselnd versorgen ===
enum Phase : uint8_t { P_EC_SETTLE, P_EC_SAMPLE, P_PH_SETTLE, P_PH_SAMPLE };
enum ZyklusModus : uint8_t { ZM_BEIDE, ZM_NUR_EC, ZM_NUR_PH };
Phase       phase = P_EC_SETTLE;
ZyklusModus zmodus = ZM_BEIDE;
uint32_t    phaseSince = 0;
float       sBuf[SAMPLE_COUNT];          // Spannungen [V]
int         nBuf = 0;
bool        adsPending = false;          // ADS-Wandlung laeuft

void setPower(bool ec, bool ph) {
    digitalWrite(PWR_EC_PIN, ec ? PWR_ON : PWR_OFF);
    digitalWrite(PWR_PH_PIN, ph ? PWR_ON : PWR_OFF);
}

void startPhase(Phase p) {
    phase = p;
    phaseSince = millis();
    nBuf = 0;
    adsPending = false;
    if (p == P_EC_SETTLE) setPower(true, false);
    if (p == P_PH_SETTLE) setPower(false, true);
}

void setZyklus(ZyklusModus m) {
    if (m == zmodus) return;
    zmodus = m;
    bool inPh = (phase == P_PH_SETTLE || phase == P_PH_SAMPLE);
    if (m == ZM_NUR_EC && inPh)  startPhase(P_EC_SETTLE);
    if (m == ZM_NUR_PH && !inPh) startPhase(P_PH_SETTLE);
}

ZyklusModus normalZyklus() { return phEnabled ? ZM_BEIDE : ZM_NUR_EC; }

void loopCycle() {
    uint32_t now = millis();
    switch (phase) {
        case P_EC_SETTLE:
            if (now - phaseSince >= EC_SETTLE_MS) startPhase(P_EC_SAMPLE);
            break;
        case P_PH_SETTLE:
            if (now - phaseSince >= PH_SETTLE_MS) startPhase(P_PH_SAMPLE);
            break;
        case P_EC_SAMPLE:
        case P_PH_SAMPLE: {
            static uint32_t lastS = 0;
            if (now - lastS < SAMPLE_INTERVAL_MS) break;
            lastS = now;
            bool isEc = (phase == P_EC_SAMPLE);
            if (adsOk) {
                // Ergebnis der vorigen Wandlung holen (seit 20 ms fertig), dann die naechste starten
                if (adsPending) {
                    int16_t raw;
                    if (!adsRead16(0, raw)) {
                        adsOk = false; adsPending = false; nBuf = 0;
                        Serial.println("[ADS] keine Antwort -- interner ADC");
                        break;
                    }
                    sBuf[nBuf++] = (raw < 0 ? 0 : raw) * ADS_LSB_V;
                    adsPending = false;
                }
                if (nBuf < SAMPLE_COUNT) {
                    if (!adsWrite16(1, ADS_CFG_BASE | (isEc ? ADS_MUX_A0 : ADS_MUX_A1))) {
                        adsOk = false; nBuf = 0;
                        Serial.println("[ADS] keine Antwort -- interner ADC");
                        break;
                    }
                    adsPending = true;
                    break;
                }
            } else {
                // Klassischer ESP32: unter ~0,1 V liefert der ADC Rohwert 0, die eFuse-Kalibrierkurve
                // macht daraus aber ~140 mV (ihr Achsenabschnitt) -> EC blieb bei ~0,12 mS haengen.
                // Rohwert 0 daher als 0 V werten (der ESP32-C3 im alten EC-Meter hatte das Problem nicht).
                const uint8_t pin = isEc ? EC_PIN : PH_PIN;
                sBuf[nBuf++] = analogRead(pin) == 0 ? 0.0f : analogReadMilliVolts(pin) / 1000.0f;
                if (nBuf < SAMPLE_COUNT) break;
            }
            float u = median(sBuf, nBuf);
            nBuf = 0;
            if (isEc) {
                ecU = u; ecValid = true;
                if (zmodus != ZM_NUR_EC) startPhase(P_PH_SETTLE);   // sonst weiter messen
            } else {
                phU = u; phValid = true;
                if (zmodus != ZM_NUR_PH) startPhase(P_EC_SETTLE);
            }
            break;
        }
    }
}

// ADS1115 fehlt oder ist ausgefallen: alle 5 s neu suchen
void loopAds() {
    static uint32_t last = 0;
    if (adsOk || millis() - last < 5000) return;
    last = millis();
    if (adsDetect()) {
        adsOk = true;
        nBuf = 0; adsPending = false;
        Serial.println("[ADS] ADS1115 gefunden -- Messung ueber ADS");
    }
}

// DS18B20 nicht-blockierend (wie EC-Meter)
void loopTemp() {
    static uint32_t last = 0;
    static bool requested = false;
    uint32_t now = millis();
    if (ds.getDeviceCount() == 0) {
        if (now - last >= 5000) {
            last = now;
            ds.begin();
            ds.setResolution(12);
            ds.setWaitForConversion(false);
            requested = false;
            tempOk = false;
        }
        return;
    }
    if (!requested) {
        ds.requestTemperatures();
        requested = true;
        last = now;
        return;
    }
    if (now - last < 1000) return;
    float t = ds.getTempCByIndex(0);
    if (t == DEVICE_DISCONNECTED_C || t < -20.0f || t > 70.0f || t == 85.0f) {
        tempOk = false;
        if (t == DEVICE_DISCONNECTED_C) ds.begin();
    } else {
        tempOk = true;
        tempC = t;
    }
    requested = false;
}

void measure() {
    cur.u      = ecU;
    cur.tempOk = tempOk;
    cur.temp   = tempOk ? tempC : TEMP_FALLBACK_C;
    cur.ecRaw  = polyEc(cur.u) * kValue;
    cur.ec25   = cur.ecRaw / tempFactor(cur.temp);
    cur.tds    = cur.ec25 * TDS_FACTOR;
    cur.over   = cur.u >= U_OVERRANGE_V;
    cur.phU    = phU;
    cur.phOk   = phEnabled && phValid && phU > PH_U_MIN && phU < PH_U_MAX;
    cur.ph     = cur.phOk ? phFromU(phU, cur.temp) : 0.0f;
}

bool calibrateEc(float solutionUs, float& kNew) {
    float p = polyEc(cur.u);
    if (p < 1.0f) return false;
    kNew = solutionUs * tempFactor(cur.temp) / p;
    return kNew >= K_MIN && kNew <= K_MAX;
}

bool phCalOk(CalTyp t, float u) {
    if (t == CAL_PH7) return u >= PH_VN_MIN && u <= PH_VN_MAX;
    float d = u - phVn;
    return d >= PH_DIFF_MIN && d <= PH_DIFF_MAX;
}

void saveCal() {
    prefs.begin("ecph", false);
    prefs.putFloat("k", kValue);
    prefs.putFloat("sol", calSolution);
    prefs.putFloat("vn", phVn);
    prefs.putFloat("va", phVa);
    prefs.putFloat("bn", phBufN);
    prefs.putFloat("ba", phBufA);
    prefs.putFloat("tcal", phTcal);
    prefs.putUChar("phcal", phCalMask);
    prefs.putBool("phon", phEnabled);
    prefs.end();
}

void loadCal() {
    prefs.begin("ecph", false);   // schreibend: legt den Namespace beim ersten Start an
    bool fresh = !prefs.isKey("k");
    prefs.end();
    if (fresh) saveCal();         // Werkswerte anlegen (sonst NOT_FOUND-Meldungen bei jedem Start)
    prefs.begin("ecph", true);
    kValue      = prefs.getFloat("k", 1.0f);
    calSolution = prefs.getFloat("sol", 1413.0f);
    phVn        = prefs.getFloat("vn", PH_VN_DEFAULT);
    phVa        = prefs.getFloat("va", PH_VA_DEFAULT);
    phBufN      = prefs.getFloat("bn", PH_BUF_N_DEFAULT);
    phBufA      = prefs.getFloat("ba", PH_BUF_A_DEFAULT);
    phTcal      = prefs.getFloat("tcal", 25.0f);
    phCalMask   = prefs.getUChar("phcal", 0);
    phEnabled   = prefs.getBool("phon", true);
    sendSel     = prefs.getUChar("katsel", 3);
    bootNr      = prefs.getULong("boot", 0);
    prefs.end();
    if (!(kValue >= K_MIN && kValue <= K_MAX)) kValue = 1.0f;
    if (!(phVa - phVn >= PH_DIFF_MIN && phVa - phVn <= PH_DIFF_MAX && phBufN - phBufA > 1.0f)) {
        phVn = PH_VN_DEFAULT; phVa = PH_VA_DEFAULT; phBufN = PH_BUF_N_DEFAULT; phBufA = PH_BUF_A_DEFAULT; phCalMask = 0;
    }
    // Alte Puffer-Vorgabe 7,00/4,00 einmalig auf 6,86/4,01 umstellen. Wurde schon kalibriert, sind
    // die gespeicherten Spannungen in den Loesungen 6,86/4,01 gemessen -- dann nur die Pufferwerte
    // korrigieren und die Spannungen behalten; ohne Kalibrierung die umgerechneten Werkswerte nehmen.
    if (fabsf(phBufN - 7.00f) < 0.001f && fabsf(phBufA - 4.00f) < 0.001f) {
        phBufN = PH_BUF_N_DEFAULT; phBufA = PH_BUF_A_DEFAULT;
        if (!(phCalMask & 1)) phVn = PH_VN_DEFAULT;
        if (!(phCalMask & 2)) phVa = PH_VA_DEFAULT;
        saveCal();
        Serial.println("pH-Puffer auf 6.86 / 4.01 umgestellt");
    }
    if (sendSel >= SEND_KAT_COUNT) sendSel = 3;
    prefs.begin("ecph", false);
    prefs.putULong("boot", ++bootNr);
    prefs.end();
}

// === Akku ===
uint8_t akkuProzent(float v) {
    // grobe LiPo-Entladekurve unter Last (~100 mA, ca. 50 mV unter Ruhespannung):
    // voll geladen misst der Akku im Betrieb ~4,10-4,15 V
    static const float V[] = {3.30f, 3.55f, 3.65f, 3.75f, 3.85f, 3.95f, 4.05f, 4.10f};
    static const float P[] = {0,     10,    30,    55,    70,    82,    92,    100};
    if (v <= V[0]) return 0;
    for (int i = 1; i < 8; i++)
        if (v <= V[i]) return (uint8_t)(P[i - 1] + (P[i] - P[i - 1]) * (v - V[i - 1]) / (V[i] - V[i - 1]));
    return 100;
}

void loopAkku() {
    static uint32_t last = 0;
    if (millis() - last < 2000) return;
    last = millis();
    uint32_t sum = 0;
    for (int i = 0; i < 16; i++) sum += analogReadMilliVolts(AKKU_PIN);
    akkuV  = sum / 16.0f / 1000.0f * AKKU_TEILER;
    akkuOk = akkuV >= AKKU_MIN_GUELTIG_V;
}

// === Log ===
void initLog() {
    fsOk = LittleFS.begin(true);
    if (!fsOk) { Serial.println("[LOG] LittleFS nicht verfuegbar"); return; }
    File f = LittleFS.open(LOG_FILE, FILE_READ);
    logLines = 0;
    if (f) {
        while (f.available()) if (f.read() == '\n') logLines++;
        f.close();
    }
}

bool logMeasurement(const Messung& m, uint8_t kat = 0, bool sent = false) {
    if (!fsOk || logLines >= MAX_RECORDS) return false;
    File f = LittleFS.open(LOG_FILE, FILE_APPEND);
    if (!f) return false;
    char line[140];
    snprintf(line, sizeof(line), "%lu;%lu;%.0f;%.0f;%.0f;%.2f;%d;%.3f;%.4f;%u;%d;%.2f;%.3f;%d",
             (unsigned long)bootNr, (unsigned long)(millis() / 1000), m.ec25, m.ecRaw, m.tds, m.temp,
             m.tempOk ? 1 : 0, m.u, kValue, kat, sent ? 1 : 0, m.ph, m.phU, m.phOk ? 1 : 0);
    f.println(line);
    f.close();
    logLines++;
    Serial.printf("Gespeichert %d/%d: %s\n", logLines, MAX_RECORDS, line);
    return true;
}

void transferData() {
    Serial.println("\n=== Datenuebertragung Start ===");
    Serial.printf("DATENSAETZE:%d\n", logLines);
    Serial.println("Boot;t_s;EC25_uS;ECroh_uS;TDS_ppm;Temp_C;TempOk;U_EC_V;k;Kat(0=lokal,1=Naehr,2=Rueck,3=CalMag,4=Roh,5=VE);Gesendet;pH;U_pH_V;pHOk");
    File f = fsOk ? LittleFS.open(LOG_FILE, FILE_READ) : File();
    if (f) {
        while (f.available()) Serial.write(f.read());
        f.close();
    }
    Serial.println("=== Datenuebertragung Ende ===\n");
}

void clearData() {
    if (fsOk) LittleFS.remove(LOG_FILE);
    logLines = 0;
    Serial.println("Alle Daten geloescht!");
}

void setStatus(const String& s, uint32_t ms = 3000, uint16_t color = ST77XX_GREEN) {
    statusMsg = s;
    statusColor = color;
    statusUntil = millis() + ms;
}

// === Funk ===
const char* katName(uint8_t kat) {
    switch (kat) {
        case EC_KAT_NAEHRLOESUNG: return "Naehrloesung";
        case EC_KAT_RUECKLAUF:    return "Ruecklauf";
        case EC_KAT_CALMAG:       return "Cal-Mag";
        case EC_KAT_ROHWASSER:    return "Rohwasser";
        case EC_KAT_VE_WASSER:    return "VE-Wasser";
        default:                  return "lokal";
    }
}

void onDataAck(uint8_t seq) {
    if (!job.active) return;
    for (uint8_t i = 0; i < job.tries; i++)
        if (job.seqs[i] == seq) { job.acked = true; return; }
}

void sendEcPacket() {
    const Messung& m = sendSnap;
    uint16_t ec  = (uint16_t)constrain((long)lroundf(m.ec25),  0L, 65535L);
    uint16_t raw = (uint16_t)constrain((long)lroundf(m.ecRaw), 0L, 65535L);
    int16_t  t   = (int16_t)constrain((long)lroundf(m.temp * 100.0f), -32768L, 32767L);
    uint16_t ph  = m.phOk ? (uint16_t)constrain((long)lroundf(m.ph * 100.0f), 0L, 1400L) : 0;
    uint8_t p[EC_MEAS_LEN_PH];
    p[0]  = SUBTYPE_EC_MEASUREMENT;
    p[1]  = job.kat;
    p[2]  = ec >> 8;  p[3] = ec & 0xFF;
    p[4]  = (uint16_t)t >> 8; p[5] = (uint16_t)t & 0xFF;
    p[6]  = (m.tempOk ? EC_FLAG_TEMP_OK : 0) | (m.over ? EC_FLAG_OVERRANGE : 0);
    p[7]  = raw >> 8; p[8] = raw & 0xFF;
    p[9]  = job.measId;
    p[10] = ph >> 8;  p[11] = ph & 0xFF;
    p[12] = (m.phOk ? EC_PHFLAG_OK : 0) | ((phCalMask & 3) == 3 ? EC_PHFLAG_CAL : 0);
    espnow_slave_send_data(p, EC_MEAS_LEN_PH);
    job.seqs[job.tries++] = espnow_slave_last_seq();
    job.lastMs = millis();
}

void startSend(uint8_t kat) {
    job = {};
    job.active = true;
    job.kat    = kat;
    job.measId = nextMeasId++;
    sendEcPacket();
    setStatus("Sende...", 5000, ST77XX_YELLOW);
}

bool loopSend() {
    if (!job.active) return false;
    if (job.acked) {
        job.active = false;
        logMeasurement(sendSnap, job.kat, true);
        Serial.printf("[FUNK] %s %.0f uS/cm pH %.2f gesendet (bestaetigt)\n", katName(job.kat), sendSnap.ec25, sendSnap.ph);
        setStatus("Gesendet", 3000, ST77XX_GREEN);
        return true;
    }
    if (millis() - job.lastMs < SEND_RETRY_MS) return false;
    if (job.tries >= SEND_MAX_TRIES || !espnow_slave_is_online()) {
        job.active = false;
        logMeasurement(sendSnap, job.kat, false);
        Serial.printf("[FUNK] %s: keine Bestaetigung -- nur lokal gespeichert\n", katName(job.kat));
        setStatus("Nicht bestaetigt", 5000, ST77XX_RED);
        return true;
    }
    sendEcPacket();
    return false;
}

bool loopRadio() {
    static bool    wasOnline = false;
    static uint8_t lastChan  = 0;
    espnow_slave_loop();
    bool    online = espnow_slave_is_online();
    uint8_t ch     = espnow_slave_get_channel();
    if (online == wasOnline && ch == lastChan) return false;
    if (online != wasOnline) {
        if (online) Serial.printf("[FUNK] Mit Steuerung verbunden (Kanal %u, Node-ID %u)\n",
                                  ch, espnow_slave_get_node_id());
        else        Serial.println("[FUNK] Verbindung zur Steuerung verloren -- suche");
    }
    wasOnline = online;
    lastChan  = ch;
    return true;
}

void funkText(char* buf, size_t len) {
    uint8_t ch = espnow_slave_get_channel();
    if (espnow_slave_is_online())       snprintf(buf, len, "Funk ok K%u ID%u", ch, espnow_slave_get_node_id());
    else if (espnow_slave_is_paired())  snprintf(buf, len, "Funk: suche K%u", ch);
    else                                snprintf(buf, len, "nicht gekoppelt K%u", ch);
}

// === Anzeige (ST7789 240x320 hochkant, wie EC-Meter) ===
//   0..29 Kopf | 30..129 EC | 130..209 pH | 210..247 Temp | 248..283 Status | 284..305 Tasten
//   (das Gehaeuse verdeckt die letzten Pixelzeilen)
void push(GFXcanvas16& c, int y, int h = -1) {
    tft.drawRGBBitmap(0, y, c.getBuffer(), c.width(), h < 0 ? c.height() : h);
}

void centerText(GFXcanvas16& c, const char* s, uint8_t size, int y, uint16_t color) {
    c.setTextSize(size);
    c.setTextColor(color);
    c.setCursor((c.width() - (int)strlen(s) * 6 * size) / 2, y);
    c.print(s);
}

void rightText(GFXcanvas16& c, const char* s, uint8_t size, int y, uint16_t color, int xr = 234) {
    c.setTextSize(size);
    c.setTextColor(color);
    c.setCursor(xr - (int)strlen(s) * 6 * size, y);
    c.print(s);
}

void drawHeader(const char* title, uint16_t color) {
    cvHdr.fillScreen(C_BAR);
    cvHdr.setTextSize(2);
    cvHdr.setTextColor(color);
    cvHdr.setCursor(6, 7);
    cvHdr.print(title);
    // Funk-Punkt: gruen = verbunden, gelb = sucht, grau = nicht gekoppelt
    uint16_t fc = espnow_slave_is_online() ? ST77XX_GREEN : (espnow_slave_is_paired() ? ST77XX_YELLOW : C_GREY);
    cvHdr.fillCircle(150, 14, 6, fc);
    if (akkuOk) {
        uint8_t pct = akkuProzent(akkuV);
        uint16_t ac = akkuV < AKKU_WARN_V ? ST77XX_RED : (pct < 30 ? ST77XX_YELLOW : ST77XX_GREEN);
        cvHdr.drawRect(204, 7, 30, 16, ST77XX_WHITE);
        cvHdr.fillRect(234, 11, 3, 8, ST77XX_WHITE);
        int w = pct * 28 / 100;
        if (w > 0) cvHdr.fillRect(205, 8, w, 14, ac);
        char b[6];
        snprintf(b, sizeof(b), "%u%%", pct);
        rightText(cvHdr, b, 2, 7, ac, 200);
    }
    push(cvHdr, 0);
}

void drawEc(const Messung& m) {
    cvBig.fillScreen(ST77XX_BLACK);
    cvBig.setTextSize(2);
    cvBig.setTextColor(ST77XX_CYAN);
    cvBig.setCursor(6, 4);
    cvBig.print("EC mS/cm");
    char b[16];
    snprintf(b, sizeof(b), "TDS %d", (int)(m.tds + 0.5f));
    rightText(cvBig, b, 2, 4, ST77XX_YELLOW);
    snprintf(b, sizeof(b), "%.2f", m.ec25 / 1000.0f);
    centerText(cvBig, b, 6, 26, m.over ? ST77XX_RED : ST77XX_WHITE);
    float frac = constrain(m.ec25 / 1000.0f / EC_BAR_MAX_MS, 0.0f, 1.0f);
    cvBig.drawRect(6, 82, 228, 14, ST77XX_CYAN);
    int w = (int)(frac * 226);
    if (w > 0) cvBig.fillRect(7, 83, w, 12, m.over ? ST77XX_RED : ST77XX_GREEN);
    push(cvBig, 30);
}

void drawPh(const Messung& m) {
    cvBig.fillScreen(ST77XX_BLACK);
    cvBig.setTextSize(2);
    cvBig.setTextColor(ST77XX_CYAN);
    cvBig.setCursor(6, 4);
    cvBig.print("pH");
    if (!phEnabled) {
        centerText(cvBig, "pH aus", 3, 32, C_GREY);
        push(cvBig, 130, 80);
        return;
    }
    if ((phCalMask & 3) != 3) rightText(cvBig, "unkalibriert", 2, 4, ST77XX_ORANGE);
    char b[12];
    if (m.phOk) snprintf(b, sizeof(b), "%.2f", m.ph);
    else        strlcpy(b, phValid ? "Sonde?" : "...", sizeof(b));
    centerText(cvBig, b, 5, 22, m.phOk ? ST77XX_WHITE : ST77XX_RED);
    // Skala 4..8, Zielbereich gruen, Wert als Strich
    const int x0 = 6, w = 228;
    auto px = [&](float ph) { return x0 + (int)((constrain(ph, PH_BAR_MIN, PH_BAR_MAX) - PH_BAR_MIN) / (PH_BAR_MAX - PH_BAR_MIN) * (w - 1)); };
    cvBig.drawRect(x0, 66, w, 12, ST77XX_CYAN);
    cvBig.fillRect(px(PH_GOOD_LO), 67, px(PH_GOOD_HI) - px(PH_GOOD_LO), 10, C_DGREEN);
    if (m.phOk) cvBig.fillRect(px(m.ph) - 2, 63, 5, 17, ST77XX_WHITE);
    push(cvBig, 130, 80);
}

void drawTemp(const Messung& m) {
    cvRow.fillScreen(ST77XX_BLACK);
    char b[12];
    if (m.tempOk) snprintf(b, sizeof(b), "%.1f C", m.temp);
    else          snprintf(b, sizeof(b), "--.- C");
    cvRow.setTextSize(3);
    cvRow.setTextColor(m.tempOk ? ST77XX_ORANGE : ST77XX_RED);
    cvRow.setCursor(6, 6);
    cvRow.print(b);
    rightText(cvRow, m.tempOk ? "kompens." : "kein T!", 2, 10, m.tempOk ? C_GREY : ST77XX_RED);
    push(cvRow, 210, 38);
}

void drawStatus(const Messung& m) {
    cvRow.fillScreen(ST77XX_BLACK);
    cvRow.setTextSize(2);
    cvRow.setCursor(6, 2);
    if (millis() < statusUntil && statusMsg.length()) {
        cvRow.setTextColor(statusColor);
        cvRow.print(statusMsg);
    } else if (m.over) {
        cvRow.setTextColor(ST77XX_RED);
        cvRow.print("EC Messbereich!");
    } else if (akkuOk && akkuV < AKKU_WARN_V) {
        cvRow.setTextColor(ST77XX_RED);
        cvRow.print(akkuV < AKKU_LEER_V ? "AKKU LEER!" : "Akku laden!");
    } else {
        cvRow.setTextColor(C_GREY);
        cvRow.printf("Log %d", logLines);
    }
    char funk[24];
    funkText(funk, sizeof(funk));
    cvRow.setTextSize(1);
    cvRow.setTextColor(espnow_slave_is_online() ? ST77XX_GREEN : C_GREY);
    cvRow.setCursor(6, 24);
    cvRow.print(funk);
    if (hold) {
        cvRow.fillRect(176, 2, 58, 20, ST77XX_YELLOW);
        cvRow.setTextSize(2);
        cvRow.setTextColor(ST77XX_BLACK);
        cvRow.setCursor(182, 5);
        cvRow.print("HOLD");
    }
    push(cvRow, 248, 36);
}

// Zwei Textzeilen (Groesse 2, max. 19 Zeichen) in einem 40-px-Streifen
void drawLines(int y, const char* l1, const char* l2, uint16_t c1, uint16_t c2 = 0xFFFF) {
    if (c2 == 0xFFFF) c2 = c1;
    cvRow.fillScreen(ST77XX_BLACK);
    cvRow.setTextSize(2);
    cvRow.setTextColor(c1);
    cvRow.setCursor(6, 3);
    cvRow.print(l1);
    cvRow.setTextColor(c2);
    cvRow.setCursor(6, 21);
    cvRow.print(l2);
    push(cvRow, y);
}

void drawDetails(const Messung& m) {
    char a[24], b[24];
    snprintf(a, sizeof(a), "EC U   %.3f V", m.u);
    snprintf(b, sizeof(b), "EC roh %.0f uS", m.ecRaw);
    drawLines(32, a, b, ST77XX_WHITE);
    snprintf(a, sizeof(a), "EC25   %.0f uS", m.ec25);
    snprintf(b, sizeof(b), "k %.4f (%.0f)", kValue, calSolution);
    drawLines(72, a, b, ST77XX_CYAN, ST77XX_YELLOW);
    if (m.tempOk) snprintf(a, sizeof(a), "T %.2f C", m.temp);
    else          snprintf(a, sizeof(a), "T fehlt (25 C)");
    snprintf(b, sizeof(b), "Faktor %.3f", tempFactor(m.temp));
    drawLines(112, a, b, m.tempOk ? ST77XX_ORANGE : ST77XX_RED);
    snprintf(a, sizeof(a), "pH U   %.3f V", m.phU);
    snprintf(b, sizeof(b), "%.1f mV/pH", phSlope(m.temp) * 1000.0f);
    drawLines(152, a, b, ST77XX_WHITE, (phCalMask & 3) == 3 ? ST77XX_YELLOW : ST77XX_ORANGE);
    snprintf(a, sizeof(a), "%.2f: %.3f V", phBufN, phVn);
    snprintf(b, sizeof(b), "%.2f: %.3f V", phBufA, phVa);
    drawLines(192, a, b, (phCalMask & 3) == 3 ? ST77XX_YELLOW : ST77XX_ORANGE);
    if (akkuOk) snprintf(a, sizeof(a), "Akku %.2fV %u%% %s", akkuV, akkuProzent(akkuV), adsOk ? "ADS" : "int");
    else        snprintf(a, sizeof(a), "Akku: -- %s", adsOk ? "ADS" : "int");
    char funk[24];
    funkText(funk, sizeof(funk));
    drawLines(232, a, funk, ST77XX_GREEN, espnow_slave_is_online() ? ST77XX_GREEN : C_GREY);
}

void drawMenuItem(int y, const char* txt, bool sel) {
    cvRow.fillScreen(ST77XX_BLACK);
    if (sel) cvRow.fillRoundRect(4, 2, 232, 36, 6, ST77XX_GREEN);
    else     cvRow.drawRoundRect(4, 2, 232, 36, 6, C_DGREY);
    cvRow.setTextSize(2);
    cvRow.setTextColor(sel ? ST77XX_BLACK : ST77XX_WHITE);
    cvRow.setCursor(14, 12);
    cvRow.print(sel ? "> " : "  ");
    cvRow.print(txt);
    push(cvRow, y);
}

uint32_t menuLeftS() {
    return (MENU_TIMEOUT_MS - min(MENU_TIMEOUT_MS, millis() - menuSince)) / 1000;
}

void drawSend() {
    char a[24], b[24];
    if (sendSnap.phOk) snprintf(a, sizeof(a), "%.2fmS  pH %.2f", sendSnap.ec25 / 1000.0f, sendSnap.ph);
    else               snprintf(a, sizeof(a), "%.2fmS  pH --", sendSnap.ec25 / 1000.0f);
    snprintf(b, sizeof(b), "Abbruch in %lu s", (unsigned long)menuLeftS());
    drawLines(32, a, b, sendSnap.over ? ST77XX_RED : ST77XX_WHITE, C_GREY);
    for (uint8_t i = 0; i < SEND_KAT_COUNT; i++) drawMenuItem(76 + i * 41, SEND_KAT_TXT[i], i == sendSel);
}

void drawCalSel() {
    char b[24];
    snprintf(b, sizeof(b), "Abbruch in %lu s", (unsigned long)menuLeftS());
    drawLines(32, "Was kalibrieren?", b, ST77XX_WHITE, C_GREY);
    char t0[24], t1[24], t2[24];
    snprintf(t0, sizeof(t0), "EC (%.0f uS)", calSolution);
    snprintf(t1, sizeof(t1), "pH %.2f Puffer", phBufN);
    snprintf(t2, sizeof(t2), "pH %.2f Puffer", phBufA);
    const char* items[CALSEL_COUNT] = {t0, t1, t2, phEnabled ? "pH-Messung: ein" : "pH-Messung: aus", "Zurueck"};
    for (uint8_t i = 0; i < CALSEL_COUNT; i++) drawMenuItem(76 + i * 41, items[i], i == calSel);
}

void drawCal() {
    char a[24], b[24];
    if (calTyp == CAL_EC) {
        snprintf(a, sizeof(a), "Sonde in %.0f uS", calSolution);
        drawLines(32, a, "Kalibrierloesung", ST77XX_WHITE);
        snprintf(a, sizeof(a), "U  %.3f V", cur.u);
    } else {
        snprintf(a, sizeof(a), "Sonde in pH %.2f", calTyp == CAL_PH7 ? phBufN : phBufA);
        drawLines(32, a, "vorher spuelen!", ST77XX_WHITE, C_GREY);
        snprintf(a, sizeof(a), "U  %.3f V", phU);
    }
    if (cur.tempOk) snprintf(b, sizeof(b), "T  %.1f C", cur.temp);
    else            snprintf(b, sizeof(b), "T  fehlt!");
    drawLines(72, a, b, ST77XX_CYAN, cur.tempOk ? ST77XX_CYAN : ST77XX_RED);
    bool ok;
    if (calTyp == CAL_EC) {
        float kNew;
        ok = calibrateEc(calSolution, kNew);
        snprintf(a, sizeof(a), "k alt %.4f", kValue);
        if (ok) snprintf(b, sizeof(b), "k neu %.4f", kNew);
        else    snprintf(b, sizeof(b), "k neu ungueltig");
    } else if (calTyp == CAL_PH7) {
        ok = phValid && phCalOk(CAL_PH7, phU);
        snprintf(a, sizeof(a), "alt %.3f V", phVn);
        if (ok) snprintf(b, sizeof(b), "neu %.3f V", phU);
        else    snprintf(b, sizeof(b), "neu ungueltig");
    } else {
        ok = phValid && phCalOk(CAL_PH4, phU);
        snprintf(a, sizeof(a), "alt %.3f V", phVa);
        if (ok) snprintf(b, sizeof(b), "neu %.3fV %.0fmV", phU, (phU - phVn) / (phBufN - phBufA) * 1000.0f);
        else    snprintf(b, sizeof(b), "neu ungueltig");
    }
    drawLines(112, a, b, ST77XX_WHITE, ok ? ST77XX_GREEN : ST77XX_RED);
    drawLines(152, "Wert ruhig werden", "lassen (~1 min)", C_GREY);
    drawLines(192, "LOG  = speichern", "HOLD = Abbruch", ST77XX_YELLOW);
    cvRow.fillScreen(ST77XX_BLACK);
    push(cvRow, 232);
}

// Tastenleiste unten, Spalten in der Reihenfolge der Tasten am Gehaeuse: MODE, LOG, HOLD
void drawKeyLegend() {
    const int y = 284, h = 22;
    tft.fillRect(0, y, 240, h, C_BAR);
    tft.drawFastVLine(80, y, h, C_DGREY);
    tft.drawFastVLine(160, y, h, C_DGREY);
    const char* names[3] = {"MODE", "LOG", "HOLD"};
    if (view == VIEW_SEND || view == VIEW_CALSEL) { names[0] = "+"; names[1] = "-"; names[2] = "OK"; }
    if (view == VIEW_CAL) { names[0] = ""; names[1] = "OK"; names[2] = "ESC"; }
    const uint16_t colors[3] = {ST77XX_CYAN, ST77XX_YELLOW, ST77XX_GREEN};
    tft.setTextSize(2);
    for (int i = 0; i < 3; i++) {
        tft.setTextColor(colors[i]);
        tft.setCursor(i * 80 + (80 - (int)strlen(names[i]) * 12) / 2, y + 4);
        tft.print(names[i]);
    }
}

const char* viewTitle() {
    switch (view) {
        case VIEW_SEND:   return "SENDEN";
        case VIEW_CALSEL: return "KALIBRIEREN";
        case VIEW_CAL:    return calTyp == CAL_EC ? "KAL. EC" : "KAL. pH";
        case VIEW_DETAIL: return "Details";
        default:          return "EC/pH";
    }
}

void redrawAll() {
    tft.fillScreen(ST77XX_BLACK);
    drawKeyLegend();
}

void drawView() {
    drawHeader(viewTitle(), view == VIEW_MAIN || view == VIEW_DETAIL ? ST77XX_CYAN : ST77XX_YELLOW);
    if (view == VIEW_SEND)   { drawSend(); return; }
    if (view == VIEW_CALSEL) { drawCalSel(); return; }
    if (view == VIEW_CAL)    { drawCal(); return; }
    if (!hold) shown = cur;
    if (view == VIEW_DETAIL) { drawDetails(shown); return; }
    drawEc(shown);
    drawPh(shown);
    drawTemp(shown);
    drawStatus(shown);
}

void setView(Ansicht v) {
    view = v;
    setZyklus(v != VIEW_CAL ? normalZyklus() : (calTyp == CAL_EC ? ZM_NUR_EC : ZM_NUR_PH));
    redrawAll();
}

// === Serielle Befehle ===
void printHelp() {
    Serial.println("\nLOG | CLEAR | STATS");
    Serial.println("CAL <uS/cm> | SOL <uS/cm> | KRESET            (EC)");
    Serial.println("PH7 | PH4 | PHBUF <neutral> <sauer> | PHRESET | PH ON|OFF");
    Serial.println("NODEINFO | UNPAIR | HELP\n");
}

void handleSerial() {
    if (!Serial.available()) return;
    String cmd = Serial.readStringUntil('\n');
    cmd.trim();
    String up = cmd;
    up.toUpperCase();
    if (up == "LOG") transferData();
    else if (up == "CLEAR") clearData();
    else if (up == "STATS") {
        Serial.printf("Log %d/%d, k=%.4f (Loesung %.0f uS/cm)\n", logLines, MAX_RECORDS, kValue, calSolution);
        Serial.printf("pH: %.2f=%.3f V, %.2f=%.3f V, Kal-T %.1f C, kalibriert=%s, Messung %s\n",
                      phBufN, phVn, phBufA, phVa, phTcal, (phCalMask & 3) == 3 ? "ja" : "nein",
                      phEnabled ? "ein" : "aus");
        Serial.printf("Akku %.2f V (%s), Boot %lu, ADC: %s\n", akkuV, akkuOk ? "ok" : "kein Teiler",
                      (unsigned long)bootNr, adsOk ? "ADS1115" : "intern (kein ADS1115)");
    } else if (up.startsWith("CAL ")) {
        float sol = cmd.substring(4).toFloat();
        float kNew;
        if (sol > 0 && calibrateEc(sol, kNew)) {
            kValue = kNew;
            saveCal();
            Serial.printf("Kalibriert: k=%.4f (Loesung %.0f uS/cm, T=%.2f C)\n", kValue, sol, cur.temp);
        } else {
            Serial.println("Kalibrierung abgelehnt (Sonde in Loesung? k ausserhalb 0.5..2.0)");
        }
    } else if (up.startsWith("SOL ")) {
        float sol = cmd.substring(4).toFloat();
        if (sol >= 50 && sol <= 3000) { calSolution = sol; saveCal(); Serial.printf("Kalibrierloesung: %.0f uS/cm\n", sol); }
        else Serial.println("SOL: 50..3000 uS/cm");
    } else if (up == "KRESET") {
        kValue = 1.0f;
        saveCal();
        Serial.println("k auf 1.0 zurueckgesetzt");
    } else if (up == "PH7" || up == "PH4") {
        CalTyp t = up == "PH7" ? CAL_PH7 : CAL_PH4;
        if (!phValid || !phCalOk(t, phU)) {
            Serial.printf("Abgelehnt: U=%.3f V passt nicht zum Puffer\n", phU);
        } else {
            if (t == CAL_PH7) { phVn = phU; phCalMask |= 1; } else { phVa = phU; phCalMask |= 2; }
            phTcal = cur.temp;
            saveCal();
            Serial.printf("pH-Punkt gespeichert: U=%.3f V, T=%.1f C\n", phU, phTcal);
        }
    } else if (up.startsWith("PHBUF ")) {
        float n = 0, a = 0;
        if (sscanf(cmd.c_str() + 6, "%f %f", &n, &a) == 2 && n > 5.5f && n < 8.0f && a > 2.0f && a < 5.0f) {
            phBufN = n; phBufA = a;
            saveCal();
            Serial.printf("Puffer: neutral %.2f, sauer %.2f\n", n, a);
        } else {
            Serial.println("PHBUF <neutral 5.5-8> <sauer 2-5>, z. B. PHBUF 6.86 4.01");
        }
    } else if (up == "PHRESET") {
        phVn = PH_VN_DEFAULT; phVa = PH_VA_DEFAULT; phTcal = 25.0f; phCalMask = 0;
        saveCal();
        Serial.println("pH-Kalibrierung auf Werkswerte zurueckgesetzt");
    } else if (up == "PH ON" || up == "PH OFF") {
        phEnabled = (up == "PH ON");
        saveCal();
        setZyklus(normalZyklus());
        Serial.printf("pH-Messung %s\n", phEnabled ? "ein" : "aus");
    } else if (up == "NODEINFO") {
        char funk[24];
        funkText(funk, sizeof(funk));
        Serial.printf("Node-ID %u, Typ EC-Meter (0x%02X), %s, gekoppelt=%s\n", espnow_slave_get_node_id(),
                      NODE_TYPE_EC_METER, funk, espnow_slave_is_paired() ? "ja" : "nein");
    } else if (up == "UNPAIR") {
        espnow_slave_unpair();
        Serial.println("Kopplung geloest -- im Webinterface der Steuerung neu koppeln");
    } else if (up == "HELP") {
        printHelp();
    }
}

// === Setup / Loop ===
void setup() {
    Serial.begin(115200);
    delay(300);
    Serial.println("\n[MAIN] EC/pH-Meter startet...");

    pinMode(PWR_EC_PIN, OUTPUT);
    pinMode(PWR_PH_PIN, OUTPUT);
    setPower(false, false);

    pinMode(BTN_HOLD, INPUT_PULLUP);
    pinMode(BTN_MODE, INPUT_PULLUP);
    pinMode(BTN_LOG,  INPUT_PULLUP);

    analogReadResolution(12);
    for (int pin : {EC_PIN, PH_PIN, AKKU_PIN}) {
        analogReadMilliVolts(pin);   // Pin erst als Analogkanal anlegen, sonst greift die Daempfung nicht
        analogSetPinAttenuation(pin, ADC_11db);
    }

    Wire.begin(I2C_SDA, I2C_SCL, 400000);
    adsOk = adsDetect();
    Serial.printf("ADS1115 (0x%02X): %s\n", ADS_ADDR, adsOk ? "gefunden" : "nicht gefunden -- interner ADC");

    ds.begin();
    ds.setResolution(12);
    ds.setWaitForConversion(false);
    Serial.printf("DS18B20: %d Sensor(en)\n", ds.getDeviceCount());

    loadCal();
    initLog();
    Serial.printf("k=%.4f, pH %.2f=%.3f V / %.2f=%.3f V, Log %d, Boot %lu\n",
                  kValue, phBufN, phVn, phBufA, phVa, logLines, (unsigned long)bootNr);

    // Funk: nicht blockierend, Kanalsuche in der Bibliothek
    WiFi.mode(WIFI_STA);
    esp_wifi_set_ps(WIFI_PS_NONE);
    nextMeasId = (uint8_t)esp_random();
    espnow_slave_set_data_ack_cb(onDataAck);
    espnow_slave_begin(NODE_TYPE_EC_METER, NODE_ID_UNASSIGNED);   // ID vergibt der Master beim Koppeln

    if (TFT_BL >= 0) { pinMode(TFT_BL, OUTPUT); digitalWrite(TFT_BL, HIGH); }
    pHdr = new GFXcanvas16(240, 30);
    pBig = new GFXcanvas16(240, 100);
    pRow = new GFXcanvas16(240, 40);
    if (!pHdr->getBuffer() || !pBig->getBuffer() || !pRow->getBuffer())
        Serial.println("[MAIN] FEHLER: zu wenig Speicher fuer die Bildpuffer");
    SPI.begin(TFT_SCLK, -1, TFT_MOSI, TFT_CS);
    tft.init(240, 320);
    tft.setRotation(TFT_ROTATION);
    tft.setTextWrap(false);
    zmodus = normalZyklus();
    startPhase(P_EC_SETTLE);
    redrawAll();
    printHelp();
}

void loop() {
    loopAds();
    loopCycle();
    loopTemp();
    loopAkku();
    handleSerial();
    bool redraw = loopRadio();
    if (loopSend()) redraw = true;

    BtnEvent eh = pollButton(btnHold);
    BtnEvent em = pollButton(btnMode);
    BtnEvent el = pollButton(btnLog);

    if (view == VIEW_SEND) {
        uint8_t kat = 0;
        if (em == EV_SHORT)      { sendSel = (sendSel + 1) % SEND_KAT_COUNT; menuSince = millis(); redraw = true; }
        else if (el == EV_SHORT) { sendSel = (sendSel + SEND_KAT_COUNT - 1) % SEND_KAT_COUNT; menuSince = millis(); redraw = true; }
        else if (eh == EV_SHORT) {
            kat = SEND_KATS[sendSel];
            prefs.begin("ecph", false);
            prefs.putUChar("katsel", sendSel);
            prefs.end();
        }
        if (kat) {
            setView(viewBefore);
            if (espnow_slave_is_online()) startSend(kat);
            else { logMeasurement(sendSnap, kat, false); setStatus("Funk weg - lokal", 5000, ST77XX_RED); }
            redraw = true;
        } else if (millis() - menuSince >= MENU_TIMEOUT_MS) {
            setView(viewBefore);
            setStatus("Abgebrochen", 3000, ST77XX_YELLOW);
            redraw = true;
        }
    } else if (view == VIEW_CALSEL) {
        if (em == EV_SHORT)      { calSel = (calSel + 1) % CALSEL_COUNT; menuSince = millis(); redraw = true; }
        else if (el == EV_SHORT) { calSel = (calSel + CALSEL_COUNT - 1) % CALSEL_COUNT; menuSince = millis(); redraw = true; }
        else if (eh == EV_SHORT) {
            menuSince = millis();
            if (calSel <= 2) {
                calTyp = (CalTyp)calSel;
                if (calTyp != CAL_EC && !phEnabled) { phEnabled = true; saveCal(); }
                setView(VIEW_CAL);
            } else if (calSel == 3) {
                phEnabled = !phEnabled;
                saveCal();
                setZyklus(normalZyklus());
            } else {
                setView(VIEW_MAIN);
            }
            redraw = true;
        } else if (millis() - menuSince >= MENU_TIMEOUT_MS) {
            setView(VIEW_MAIN);
            redraw = true;
        }
    } else if (view == VIEW_CAL) {
        if (eh == EV_SHORT) {
            setView(VIEW_MAIN);
            setStatus("Abgebrochen");
            redraw = true;
        } else if (el == EV_SHORT) {
            bool ok = false;
            if (calTyp == CAL_EC) {
                float kNew;
                if ((ok = calibrateEc(calSolution, kNew))) kValue = kNew;
            } else if (phValid && phCalOk(calTyp, phU)) {
                ok = true;
                if (calTyp == CAL_PH7) { phVn = phU; phCalMask |= 1; } else { phVa = phU; phCalMask |= 2; }
                phTcal = cur.temp;
            }
            if (ok) {
                saveCal();
                Serial.printf("Kalibriert (%s): k=%.4f Vn=%.3f Va=%.3f T=%.2f C\n",
                              calTyp == CAL_EC ? "EC" : "pH", kValue, phVn, phVa, cur.temp);
                setStatus(calTyp == CAL_PH7 && !(phCalMask & 2) ? "pH7 ok - jetzt pH4" : "Kalibriert");
                setView(VIEW_MAIN);
            } else {
                setStatus("Ungueltig", 3000, ST77XX_RED);
            }
            redraw = true;
        }
    } else {
        if (eh == EV_SHORT) { hold = !hold; redraw = true; }
        if (em == EV_LONG) {
            hold = false;
            calSel = 0;
            menuSince = millis();
            setView(VIEW_CALSEL);
            redraw = true;
        } else if (em == EV_SHORT) {
            setView(view == VIEW_MAIN ? VIEW_DETAIL : VIEW_MAIN);
            redraw = true;
        }
        if (el == EV_SHORT) {
            setStatus(logMeasurement(hold ? shown : cur) ? "Gespeichert" : "Speicher voll");
            redraw = true;
        } else if (el == EV_LONG) {
            if (job.active) {
                setStatus("Sendet noch...", 2000, ST77XX_YELLOW);
            } else if (espnow_slave_is_online()) {
                sendSnap   = hold ? shown : cur;
                menuSince  = millis();
                viewBefore = view;
                setView(VIEW_SEND);
            } else {
                setStatus("Kein Funk", 3000, ST77XX_RED);
            }
            redraw = true;
        }
    }

    static uint32_t lastUpdate = 0;
    if (millis() - lastUpdate >= UPDATE_INTERVAL_MS) {
        lastUpdate = millis();
        measure();
        Serial.printf("[MESS] EC U=%.3f V EC25=%.0f uS TDS=%.0f  pH U=%.3f V pH=%.2f%s  T=%.2f C%s  Akku %.2f V\n",
                      cur.u, cur.ec25, cur.tds, cur.phU, cur.ph, cur.phOk ? "" : " (ungueltig)",
                      cur.temp, cur.tempOk ? "" : " (kein Sensor)", akkuV);
        redraw = true;
    }
    if (redraw) drawView();
}
