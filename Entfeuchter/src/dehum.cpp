#include "dehum.h"
#include "pinout.h"
#include "config.h"

#define DEHUM_BAUD      9600
#define QUERY_MS        5000
#define SWAP_AFTER      3          // Abfragen ohne gueltige Antwort, dann Pins tauschen
#define UART_TIMEOUT_MS 30000
#define ENFORCE_MS      15000

static HardwareSerial Dehum(1);
static bool     swapped   = false;   // false: RX=DEHUM_PIN_A, TX=DEHUM_PIN_B
static bool     pinsFound = false;
static uint8_t  noAnswer  = 0;
static bool     rawOn     = false;
static uint32_t lastQuery = 0, lastAnswer = 0, lastSetMs = 0;
static uint32_t changeCount = 0;

static DehumState st = {};

static bool    enforcing = false;
static bool    wantOn = false;
static uint8_t wantMode = MODE_DAUER, wantFan = 60, wantSoll = 50;

static uint8_t midea_crc8(const uint8_t* p, size_t n) {
    uint8_t c = 0;
    while (n--) {
        c ^= *p++;
        for (int i = 0; i < 8; i++) c = (c & 1) ? (c >> 1) ^ 0x8C : (c >> 1);
    }
    return c;
}

static void beginUart() {
    Dehum.end();
    int rx = swapped ? DEHUM_PIN_B : DEHUM_PIN_A;
    int tx = swapped ? DEHUM_PIN_A : DEHUM_PIN_B;
    Dehum.begin(DEHUM_BAUD, SERIAL_8N1, rx, tx);
    Serial.printf("[UART] RX=GPIO%d TX=GPIO%d\n", rx, tx);
}

static void hexDump(const char* tag, const uint8_t* p, size_t n) {
    Serial.printf("%s (%u):", tag, (unsigned)n);
    for (size_t i = 0; i < n; i++) Serial.printf(" %02X", p[i]);
    Serial.println();
}

static void sendFrame(uint8_t msgType, const uint8_t* payload, uint8_t plen) {
    uint8_t f[64];
    uint8_t n = 0;
    f[n++] = 0xAA;
    f[n++] = 10 + plen + 1;
    f[n++] = 0xA1;            // Geraetetyp Entfeuchter
    for (int i = 0; i < 5; i++) f[n++] = 0x00;
    f[n++] = 0x03;            // Protokollversion
    f[n++] = msgType;
    memcpy(f + n, payload, plen); n += plen;
    f[n] = midea_crc8(payload, plen); n++;
    uint8_t sum = 0;
    for (int i = 1; i < n; i++) sum += f[i];
    f[n++] = (uint8_t)(0 - sum);
    Dehum.write(f, n);
    if (rawOn) hexDump("TX", f, n);
}

static void queryStatus() {
    uint8_t p[21] = {0};
    p[0] = 0x41; p[1] = 0x81; p[3] = 0xFF; p[4] = 0x03; p[5] = 0xFF; p[7] = 0x02; p[20] = 0x03;
    sendFrame(0x03, p, sizeof(p));
}

void dehum_set(bool on, uint8_t mode, uint8_t fan, uint8_t soll) {
    uint8_t p[25] = {0};
    p[0] = 0x48;
    p[1] = on ? 0x01 : 0x00;
    p[2] = constrain(mode, 1, 4);
    p[3] = normFan(fan);
    p[7] = constrain(soll, 35, 85);
    Serial.printf("[SET] %s | %s | Luefter %u | Soll %u %%\n", on ? "AN" : "AUS", modeName(p[2]), p[3], p[7]);
    sendFrame(0x02, p, sizeof(p));
    lastSetMs = millis();
    lastQuery = millis() - QUERY_MS + 1500;   // gleich den neuen Zustand abfragen
}

static void handleFrame(const uint8_t* f, size_t n) {
    if (rawOn) hexDump("RX", f, n);
    if (n < 32 || f[10] != 0xC8) return;   // nur Statusantworten auswerten
    bool    on   = f[11] & 0x01;
    uint8_t mode = f[12] & 0x0F;
    uint8_t fan  = f[13] & 0x7F;
    uint8_t soll = f[17];
    uint8_t ist  = f[26];
    uint8_t err  = f[31];
    float   temp = ((int)f[27] - 50) / 2.0f;
    bool changed = !st.valid || on != st.on || mode != st.mode || fan != st.fan || soll != st.soll ||
                   err != st.err || ist != st.ist || temp != st.temp;
    bool big = !st.valid || on != st.on || mode != st.mode || fan != st.fan || soll != st.soll || err != st.err;
    st.valid = true; st.on = on; st.mode = mode; st.fan = fan; st.soll = soll; st.ist = ist; st.err = err; st.temp = temp;
    if (big || rawOn)
        Serial.printf("[STATUS] %s | %s | Luefter %u | Soll %u %% | Ist %u %% | %.1f C | Fehler %u\n",
                      on ? "AN" : "AUS", modeName(mode), fan, soll, ist, temp, err);
    if (changed) changeCount++;
}

static void pollUart() {
    static uint8_t buf[128];
    static size_t  len = 0;
    while (Dehum.available()) {
        uint8_t b = Dehum.read();
        if (len == 0 && b != 0xAA) continue;
        buf[len++] = b;
        if (len >= 2) {
            size_t total = (size_t)buf[1] + 1;
            if (total < 12 || total > sizeof(buf)) { len = 0; continue; }
            if (len == total) {
                uint8_t sum = 0;
                for (size_t i = 1; i < total; i++) sum += buf[i];
                if (sum == 0) {
                    if (!pinsFound) {
                        pinsFound = true;
                        Serial.printf("[UART] Entfeuchter antwortet -- RX=GPIO%d TX=GPIO%d\n",
                                      swapped ? DEHUM_PIN_B : DEHUM_PIN_A, swapped ? DEHUM_PIN_A : DEHUM_PIN_B);
                    }
                    noAnswer   = 0;
                    lastAnswer = millis();
                    handleFrame(buf, total);
                } else if (rawOn) {
                    hexDump("RX Pruefsumme falsch", buf, total);
                }
                len = 0;
            }
        }
    }
}

static void enforce() {
    if (!enforcing || !st.uart_ok) return;
    if (millis() - lastSetMs < ENFORCE_MS) return;
    bool diff = st.on != wantOn;
    if (wantOn && !diff) diff = st.mode != wantMode || st.fan != wantFan || (wantMode == MODE_SOLL && st.soll != wantSoll);
    if (diff) dehum_set(wantOn, wantMode, wantFan, wantSoll);
}

void dehum_want(bool on, uint8_t mode, uint8_t fan, uint8_t soll) {
    mode = constrain(mode, 1, 4); fan = normFan(fan); soll = constrain(soll, 35, 85);
    bool neu = !enforcing || on != wantOn || mode != wantMode || fan != wantFan || soll != wantSoll;
    enforcing = true;
    wantOn = on; wantMode = mode; wantFan = fan; wantSoll = soll;
    if (neu && st.uart_ok) dehum_set(wantOn, wantMode, wantFan, wantSoll);
}

void dehum_release()   { enforcing = false; }
bool dehum_enforcing() { return enforcing; }

void dehum_begin() { beginUart(); }

void dehum_loop() {
    pollUart();
    bool ok = st.valid && millis() - lastAnswer < UART_TIMEOUT_MS;
    if (ok != st.uart_ok) { st.uart_ok = ok; changeCount++; }
    if (millis() - lastQuery >= QUERY_MS) {
        lastQuery = millis();
        if (!pinsFound && ++noAnswer > SWAP_AFTER) {
            swapped  = !swapped;
            noAnswer = 0;
            Serial.println("[UART] keine Antwort -- tausche RX/TX");
            beginUart();
        }
        queryStatus();
    }
    enforce();
}

const DehumState& dehum_state() { return st; }
void     dehum_query_now()      { queryStatus(); lastQuery = millis(); }
void     dehum_set_raw(bool on) { rawOn = on; }
bool     dehum_raw()            { return rawOn; }
uint32_t dehum_changes()        { return changeCount; }
