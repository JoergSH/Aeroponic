#include "input.h"
#include "pinout.h"
#include "config.h"

#define SAMPLE_MS     50
#define STABLE_MS     2000     // so lange muss ein neuer Zustand anstehen
#define ANALOG_ON_MV  1000     // 0-10 V: ab 1 V an ...
#define ANALOG_OFF_MV 700      // ... unter 0,7 V aus
#define FAN_HYST_MV   300

static float    avgMv = 0;     // Eingangsspannung (nach Teiler) gemittelt
static uint32_t lastSample = 0;
static InputWish wish = { false, MODE_DAUER, 60, 50 };
static InputWish pending = wish;
static uint32_t pendingSince = 0;

void input_begin() {
    // Erst den ADC-Kanal anlegen (erste Messung), dann die Daempfung -- umgekehrt meldet der Core
    // "Pin is not configured as analog channel". 11 dB = bis ~2,9 V am Pin (ohnehin Standard).
    // Unbeschaltet (ohne Spannungsteiler) schwebt der Eingang und zeigt Phantasiewerte -- nur von
    // Belang mit Steuerquelle "Steuereingang", dann gehoert der Teiler (12 k nach GND) ohnehin dran.
    analogReadMilliVolts(INPUT_ADC_PIN);
    analogSetPinAttenuation(INPUT_ADC_PIN, ADC_11db);
}

uint32_t input_mv() { return (uint32_t)(avgMv + 0.5f); }

static bool sameWish(const InputWish& a, const InputWish& b) {
    return a.on == b.on && (!a.on || (a.mode == b.mode && a.fan == b.fan && a.soll == b.soll));
}

// Rohvorgabe aus der aktuellen Spannung -- mit Hysterese bezogen auf den gueltigen Zustand
static InputWish compute(uint32_t mv) {
    InputWish w = wish;
    if (settings.in_mode == IN_SWITCH) {
        if (mv >= settings.in_on_mv)       w.on = true;
        else if (mv <= settings.in_off_mv) w.on = false;
        w.mode = settings.in_dev_mode;
        w.fan  = settings.in_fan;
        w.soll = settings.in_soll;
        return w;
    }
    // 0-10 V
    if (mv >= ANALOG_ON_MV)       w.on = true;
    else if (mv <= ANALOG_OFF_MV) w.on = false;
    if (!w.on) return w;
    uint32_t v = constrain(mv, (uint32_t)ANALOG_ON_MV, 10000UL);
    if (settings.in_target == AT_HUMIDITY) {
        // 1 V -> in_soll_1v, 10 V -> in_soll_10v, in 5-%-Schritten (das Geraet kann nur ganze Prozent,
        // die Stufen verhindern staendiges Nachstellen bei leicht schwankender Spannung)
        float f = (v - ANALOG_ON_MV) / 9000.0f;
        float s = settings.in_soll_1v + f * ((int)settings.in_soll_10v - (int)settings.in_soll_1v);
        int soll = (int)(s / 5.0f + 0.5f) * 5;
        // Hysterese: nur wechseln, wenn die neue Stufe deutlich (> halbe Stufe + 1 %) abweicht
        if (abs((int)(s + 0.5f) - (int)wish.soll) >= 4 || !wish.on) w.soll = constrain(soll, 35, 85);
        w.mode = MODE_SOLL;
        w.fan  = settings.in_fan;
    } else {
        // 1-4 V niedrig, 4-7 V mittel, 7-10 V hoch -- mit Hysterese um die Grenzen
        uint8_t cur = wish.on ? wish.fan : 0;
        uint8_t fan;
        if (v < 4000)      fan = 40;
        else if (v < 7000) fan = 60;
        else               fan = 80;
        if (cur && fan != cur) {
            uint32_t lo = cur == 40 ? 0 : cur == 60 ? 4000 : 7000;
            uint32_t hi = cur == 40 ? 4000 : cur == 60 ? 7000 : 20000;
            if (v + FAN_HYST_MV >= lo && v <= hi + FAN_HYST_MV) fan = cur;
        }
        w.fan  = fan;
        w.mode = MODE_DAUER;
        w.soll = 50;
    }
    return w;
}

void input_loop() {
    uint32_t now = millis();
    if (now - lastSample < SAMPLE_MS) return;
    lastSample = now;
    uint32_t pinMv = analogReadMilliVolts(INPUT_ADC_PIN);
    float mv = pinMv * (settings.in_scale_x1000 / 1000.0f);
    avgMv += (mv - avgMv) * 0.1f;

    InputWish w = compute(input_mv());
    if (sameWish(w, wish)) { pending = wish; pendingSince = now; return; }
    if (!sameWish(w, pending)) { pending = w; pendingSince = now; return; }
    if (now - pendingSince >= STABLE_MS) {
        wish = w;
        Serial.printf("[EINGANG] %.2f V -> %s | %s | Luefter %u | Soll %u %%\n", avgMv / 1000.0f,
                      wish.on ? "AN" : "AUS", modeName(wish.mode), wish.fan, wish.soll);
    }
}

InputWish input_wish() {
    // Einstellungen koennen sich geaendert haben (Schaltsignal: Modus/Luefter/Soll) -- dann sofort uebernehmen
    if (settings.in_mode == IN_SWITCH && wish.on) {
        wish.mode = settings.in_dev_mode; wish.fan = settings.in_fan; wish.soll = settings.in_soll;
    }
    return wish;
}
