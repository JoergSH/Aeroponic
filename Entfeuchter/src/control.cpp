#include "control.h"
#include "config.h"
#include "dehum.h"
#include "input.h"
#include "masterlink.h"
#include "notify.h"

#define ALERT_DELAY_MS   60000UL     // Fehler muss so lange anstehen, bevor gemeldet wird
#define UART_ALERT_MS   120000UL     // so lange keine Antwort vom Geraet -> Meldung
#define STATS_SAVE_MS   600000UL     // Laufzeit alle 10 min sichern (Flash schonen)

static uint32_t lastSecond = 0, lastStatsSave = 0;
static uint32_t lastChanges = 0;

// ---------- Meldungen ----------
struct Alert { bool active; uint32_t since; };
static Alert aFull = {}, aErr = {}, aUart = {};

static void checkAlert(Alert& a, bool problem, uint32_t delayMs, const String& onMsg, const String& offMsg,
                       bool countFull = false) {
    uint32_t now = millis();
    if (!problem) {
        a.since = 0;
        if (a.active) { a.active = false; notify(offMsg); }
        return;
    }
    if (a.since == 0) a.since = now;
    if (!a.active && now - a.since >= delayMs) {
        a.active = true;
        notify(onMsg);
        if (countFull) { stats.full_count++; saveStats(); }
    }
}

void control_begin() {
    lastSecond = lastStatsSave = millis();
}

const char* control_hand(int on, int mode, int fan, int soll) {
    if (settings.source != SRC_HAND)
        return "Steuerquelle ist nicht \"Hand / Netzwerk\" -- Befehl ignoriert";
    const DehumState& s = dehum_state();
    if (!s.uart_ok) return "Entfeuchter antwortet nicht";
    dehum_set(on   >= 0 ? on != 0 : s.on,
              mode >= 1 ? mode    : s.mode,
              fan  >= 0 ? fan     : s.fan,
              soll >= 0 ? soll    : s.soll);
    return nullptr;
}

void control_loop() {
    uint32_t now = millis();
    const DehumState& s = dehum_state();

    switch (settings.source) {
    case SRC_HAND:
        if (dehum_enforcing()) dehum_release();
        break;
    case SRC_INPUT: {
        InputWish w = input_wish();
        dehum_want(w.on, w.mode, w.fan, w.soll);   // sendet nur bei Aenderung bzw. Abweichung
        break;
    }
    case SRC_MASTER:
        break;   // masterlink.cpp
    }

    // Laufzeit
    if (now - lastSecond >= 1000) {
        lastSecond += 1000;
        if (s.uart_ok && s.on) stats.runtime_s++;
    }
    if (now - lastStatsSave >= STATS_SAVE_MS) { lastStatsSave = now; saveStats(); }

    // Status an den Master sofort weitergeben, wenn sich am Geraet etwas aendert
    uint32_t ch = dehum_changes();
    if (ch != lastChanges) { lastChanges = ch; masterlink_status_changed(); }

    // Meldungen
    checkAlert(aFull, s.uart_ok && s.err == 38, ALERT_DELAY_MS,
               "Wasser voll / Tank fehlt (Fehler 38) -- Tank leeren bzw. Ablaufschlauch prüfen.",
               "Wasser-voll-Meldung ist weg, läuft wieder.", true);
    checkAlert(aErr, s.uart_ok && s.err != 0 && s.err != 38, ALERT_DELAY_MS,
               "Gerätefehler " + String(s.err) + ".", "Gerätefehler behoben.");
    checkAlert(aUart, !s.uart_ok, UART_ALERT_MS,
               "Gerät antwortet nicht (Kabel/Stecker, Gerät ohne Strom?).", "Gerät antwortet wieder.");
}
