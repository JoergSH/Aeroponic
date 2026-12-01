#include "pump.h"
#include "pinout.h"
#include "config.h"
#include "notify.h"
#include "cyclelog.h"
#include <Arduino.h>

#define PWM_FREQ_HZ     20000   // ueber dem Hoerbereich, DRV8871 kann bis 200 kHz
#define PWM_RES_BITS    10
#define PWM_MAX         ((1 << PWM_RES_BITS) - 1)
#define DEBOUNCE_MS     200     // Prellen des Reed-Kontakts beim Umschalten (Becken ist ruhig, kein Schwappen)
#define FAULT_DELAY_MS  2000    // MAX nass + MIN trocken so lange -> Schwimmer-Fehler melden

// ---------- Schwimmer (entprellt) ----------
struct FloatSwitch {
    uint8_t  pin;
    bool     stable;        // entprellter Zustand: true = nass
    bool     last_raw;
    uint32_t changed_ms;
};

static FloatSwitch fMin = {FLOAT_MIN_PIN, false, false, 0};
static FloatSwitch fMax = {FLOAT_MAX_PIN, false, false, 0};

static bool read_wet(uint8_t pin, bool invert) {
    bool closed = digitalRead(pin) == LOW;   // Reed gegen GND, interner Pull-up
    return invert ? !closed : closed;
}

static void update_float(FloatSwitch& f, bool invert, uint32_t now) {
    bool raw = read_wet(f.pin, invert);
    if (raw != f.last_raw) {
        f.last_raw   = raw;
        f.changed_ms = now;
    } else if (raw != f.stable && now - f.changed_ms >= DEBOUNCE_MS) {
        f.stable = raw;
        Serial.printf("[Float] %s -> %s\n", f.pin == FLOAT_MIN_PIN ? "MIN" : "MAX", raw ? "nass" : "trocken");
    }
}

// ---------- Motor (DRV8871, Sanftanlauf) ----------
static uint16_t duty_now    = 0;
static uint16_t duty_target = 0;
static uint32_t ramp_last_ms = 0;

static void motor_set_target(bool on) {
    duty_target = on ? (uint32_t)PWM_MAX * settings.pump_power_pct / 100 : 0;
}

static void motor_update(uint32_t now) {
    uint32_t dt = now - ramp_last_ms;
    ramp_last_ms = now;
    if (duty_now == duty_target) return;
    uint32_t step = settings.ramp_ms ? (uint32_t)PWM_MAX * dt / settings.ramp_ms : PWM_MAX;
    if (step == 0) step = 1;
    if (duty_now < duty_target) duty_now = min<uint32_t>(duty_target, duty_now + step);
    else                        duty_now = duty_now > duty_target + step ? duty_now - step : duty_target;
    ledcWrite(PUMP_IN1_PIN, duty_now);   // IN2 bleibt LOW: vorwaerts bzw. bei 0 Leerlauf
}

// ---------- Zustand ----------
static PumpState state          = PS_IDLE;
static uint32_t  cycle_start_ms = 0;
static uint32_t  nachlauf_ms    = 0;
static bool      alarm_sent     = false;
static uint32_t  fault_since_ms = 0;
static bool      fault_active   = false;
// fuers Log
static time_t    cycle_start_epoch = 0;
static bool      cycle_manual      = false;
static uint32_t  cycle_to_min_ms   = 0;   // Zeitpunkt, zu dem MIN (zuletzt) frei wurde

static String fmt_duration(uint32_t s) {
    char b[24];
    if (s >= 3600) snprintf(b, sizeof(b), "%luh %02lum", (unsigned long)(s / 3600), (unsigned long)(s / 60 % 60));
    else           snprintf(b, sizeof(b), "%lum %02lus", (unsigned long)(s / 60), (unsigned long)(s % 60));
    return String(b);
}

static void start_cycle(const char* why, bool manual = false) {
    cycle_start_ms = millis();
    cycle_start_epoch = cyclelog_now();
    cycle_manual      = manual;
    cycle_to_min_ms   = 0;
    alarm_sent     = false;
    state          = PS_PUMPING;
    motor_set_target(true);
    Serial.printf("[Pumpe] Start (%s)\n", why);
}

// Pumpe aus und Laufzeit verbuchen. completed = regulaer beendet (zaehlt als Zyklus).
static void stop_cycle(bool completed, PumpState next) {
    motor_set_target(false);
    uint32_t dur = (millis() - cycle_start_ms) / 1000;
    uint32_t to_min = cycle_to_min_ms ? (cycle_to_min_ms - cycle_start_ms) / 1000 : dur;
    const char* kind = completed ? (cycle_manual ? "manuell" : "auto")
                                 : (next == PS_LOCKED ? "alarm" : "stopp");
    // Volumen bei automatischen Zyklen (Start bei MAX): vollstaendig -> von MAX bis MIN abgepumpt.
    // Auch ein Zyklus, der wegen Laufzeitalarm abgeschaltet wurde (MIN nach alarm_min nicht frei),
    // zaehlt mit vollem Volumen -- nach so langer Pumpzeit ist der Behaelter in aller Regel leer,
    // meist meldet nur der MIN-Schwimmer nicht (Wunsch des Nutzers 29.11.2026). Manuelle Starts
    // beginnen evtl. nicht bei MAX und bleiben ohne Volumen.
    bool alarmCycle = !completed && next == PS_LOCKED;
    cyclelog_add(cycle_start_epoch, dur, to_min, kind,
                 (completed || alarmCycle) && !cycle_manual ? cyclelog_volume_ml() : 0);
    stats.total_runtime_s += dur;
    if (completed || alarmCycle) {
        stats.total_cycles++;
        stats.cycles_since_notify++;
        stats.last_cycle_s = dur;
        Serial.printf("[Pumpe] Zyklus %lu %s nach %lus\n", (unsigned long)stats.total_cycles,
                      alarmCycle ? "per Laufzeitalarm beendet" : "fertig", (unsigned long)dur);
        if (settings.notify_cycles > 0 && stats.cycles_since_notify >= settings.notify_cycles) {
            notify(String(stats.cycles_since_notify) + " Pumpzyklen abgeschlossen.\n" +
                   "Gesamt: " + stats.total_cycles + " Zyklen, Laufzeit " + fmt_duration(stats.total_runtime_s) +
                   "\nLetzter Zyklus: " + fmt_duration(dur));
            stats.cycles_since_notify = 0;
        }
    } else {
        Serial.printf("[Pumpe] Gestoppt nach %lus (kein vollstaendiger Zyklus)\n", (unsigned long)dur);
    }
    saveStats();
    state = next;
}

void pump_begin() {
    pinMode(FLOAT_MIN_PIN, INPUT_PULLUP);
    pinMode(FLOAT_MAX_PIN, INPUT_PULLUP);
    pinMode(PUMP_IN2_PIN, OUTPUT);
    digitalWrite(PUMP_IN2_PIN, LOW);
    pinMode(STATUS_LED_PIN, OUTPUT);
    digitalWrite(STATUS_LED_PIN, HIGH);   // aus (LOW-aktiv)
    ledcAttach(PUMP_IN1_PIN, PWM_FREQ_HZ, PWM_RES_BITS);
    ledcWrite(PUMP_IN1_PIN, 0);

    // Anfangszustand ohne Entprellwartezeit uebernehmen
    delay(20);
    fMin.stable = fMin.last_raw = read_wet(FLOAT_MIN_PIN, settings.invert_min);
    fMax.stable = fMax.last_raw = read_wet(FLOAT_MAX_PIN, settings.invert_max);
    ramp_last_ms = millis();
    Serial.printf("[Float] Start: MIN=%s MAX=%s\n", fMin.stable ? "nass" : "trocken", fMax.stable ? "nass" : "trocken");
}

void pump_loop() {
    uint32_t now = millis();
    update_float(fMin, settings.invert_min, now);
    update_float(fMax, settings.invert_max, now);

    // Plausibilitaet: oben nass, unten trocken geht physikalisch nicht
    bool implausible = fMax.stable && !fMin.stable;
    if (!implausible) {
        fault_since_ms = 0;
        fault_active   = false;
    } else if (fault_since_ms == 0) {
        fault_since_ms = now ? now : 1;
    } else if (!fault_active && now - fault_since_ms >= FAULT_DELAY_MS) {
        fault_active = true;
        notify("⚠️ Schwimmer unplausibel: MAX meldet Wasser, MIN nicht. Schwimmer/Verkabelung prüfen "
               "(oder Invertierung in den Einstellungen).");
    }

    switch (state) {
    case PS_IDLE:
        // Beide Schwimmer muessen nass sein: MAX nass + MIN trocken ist unplausibel und darf keinen
        // Zyklus ausloesen -- auch nicht in den FAULT_DELAY_MS, bevor die Meldung rausgeht (sonst
        // laeuft die Pumpe sofort in den Nachlauf und damit trocken).
        if (settings.auto_enabled && fMax.stable && fMin.stable) start_cycle("MAX erreicht");
        break;

    case PS_PUMPING: {
        if (!fMin.stable) {
            state       = PS_NACHLAUF;
            nachlauf_ms = now;
            cycle_to_min_ms = now;
            Serial.printf("[Pumpe] MIN frei -- Nachlauf %us\n", settings.nachlauf_s);
            break;
        }
        uint32_t run_s = (now - cycle_start_ms) / 1000;
        if (settings.alarm_min > 0 && !alarm_sent && run_s >= (uint32_t)settings.alarm_min * 60) {
            alarm_sent = true;
            stats.alarm_count++;
            if (settings.stop_on_alarm) {
                notify("🚨 MIN nach " + String(settings.alarm_min) + " min Pumpen nicht erreicht -- "
                       "Pumpe ABGESCHALTET. Bitte prüfen und in der Weboberfläche quittieren.");
                stop_cycle(false, PS_LOCKED);
            } else {
                notify("🚨 MIN nach " + String(settings.alarm_min) + " min Pumpen nicht erreicht -- "
                       "Pumpe läuft weiter (trocken? verstopft? starker Zulauf?).");
                saveStats();
            }
        }
        break;
    }

    case PS_NACHLAUF:
        if (fMin.stable) {
            state = PS_PUMPING;   // Wasser wieder ueber MIN (Zulauf) -- weiter im selben Zyklus
            Serial.println("[Pumpe] MIN wieder nass -- weiter pumpen");
        } else if (now - nachlauf_ms >= (uint32_t)settings.nachlauf_s * 1000) {
            stop_cycle(true, PS_IDLE);
        }
        break;

    case PS_LOCKED:
        break;
    }

    motor_update(now);
    digitalWrite(STATUS_LED_PIN, duty_now > 0 ? LOW : HIGH);   // Onboard-LED ist LOW-aktiv
}

void pump_manual_start() {
    if (state == PS_IDLE || state == PS_LOCKED) start_cycle("manuell", true);
}

void pump_manual_stop() {
    if (state == PS_PUMPING || state == PS_NACHLAUF) stop_cycle(false, PS_IDLE);
}

void pump_force_off() {
    pump_manual_stop();
    duty_now = duty_target = 0;
    ledcWrite(PUMP_IN1_PIN, 0);
    digitalWrite(STATUS_LED_PIN, HIGH);
}

void pump_ack_alarm() {
    if (state == PS_LOCKED) {
        state = PS_IDLE;
        Serial.println("[Pumpe] Alarm quittiert");
    }
}

PumpState pump_state() { return state; }

const char* pump_state_name() {
    switch (state) {
    case PS_IDLE:     return "idle";
    case PS_PUMPING:  return "pumping";
    case PS_NACHLAUF: return "nachlauf";
    case PS_LOCKED:   return "locked";
    }
    return "?";
}

bool     float_min_wet()  { return fMin.stable; }
bool     float_max_wet()  { return fMax.stable; }
bool     float_fault()    { return fault_active; }
bool     float_min_closed() { return digitalRead(FLOAT_MIN_PIN) == LOW; }
bool     float_max_closed() { return digitalRead(FLOAT_MAX_PIN) == LOW; }
uint8_t  pump_duty_pct()  { return (uint32_t)duty_now * 100 / PWM_MAX; }
uint32_t pump_cycle_runtime_s() {
    return (state == PS_PUMPING || state == PS_NACHLAUF) ? (millis() - cycle_start_ms) / 1000 : 0;
}
