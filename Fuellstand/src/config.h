#ifndef CONFIG_H
#define CONFIG_H

#include <stdint.h>
#include <stdbool.h>

#define FW_VERSION "1.2.1"

// Hotspot zum Einrichten, wenn kein WLAN gespeichert ist oder der Router nicht erreichbar ist
#define AP_SSID      "Fuellstand-Setup"
#define AP_PASSWORD  "12345678"
#define HOSTNAME     "fuellstand"     // -> http://fuellstand.local

// ========== Einstellungen (Weboberflaeche, im Flash gespeichert) ==========
struct Settings {
    bool     auto_enabled;          // Automatik an/aus (aus = Pumpe nur manuell)
    uint16_t nachlauf_s;            // Nachlaufzeit, nachdem MIN frei geworden ist
    uint16_t alarm_min;             // Alarm, wenn MIN nach so vielen Minuten Pumpen nicht erreicht ist (0 = aus)
    bool     stop_on_alarm;         // bei diesem Alarm die Pumpe abschalten (Trockenlaufschutz)
    uint16_t notify_cycles;         // Benachrichtigung alle x Pumpzyklen (0 = aus)
    uint8_t  pump_power_pct;        // PWM-Endwert 30-100 %
    uint16_t ramp_ms;               // Dauer der Anlauf-/Auslauframpe
    bool     invert_min;            // Schwimmer MIN: true = "Kontakt offen" bedeutet Wasser
    bool     invert_max;            // Schwimmer MAX: dito
    bool     telegram_enabled;
    char     telegram_token[64];
    char     telegram_chat_id[24];
};

// ========== Statistik (im Flash gespeichert, bleibt ueber Neustarts erhalten) ==========
struct Stats {
    uint32_t total_cycles;          // abgeschlossene Pumpzyklen gesamt
    uint32_t total_runtime_s;       // Pumpenlaufzeit gesamt
    uint32_t cycles_since_notify;   // Zaehler fuer die "alle x Zyklen"-Benachrichtigung
    uint32_t last_cycle_s;          // Dauer des letzten Zyklus (inkl. Nachlauf)
    uint32_t alarm_count;           // wie oft MIN nicht rechtzeitig erreicht wurde
};

struct WifiCreds {
    char ssid[33];
    char password[65];
};

extern Settings  settings;
extern Stats     stats;
extern WifiCreds wifiCreds;

void loadAll();
void saveSettings();
void saveStats();
void saveWifi();
void resetStats();

// Zuletzt erfolgreiche WLAN-Sendeleistungsstufe (Index in TX_LEVELS, siehe main.cpp)
uint8_t loadTxLevel();
void    saveTxLevel(uint8_t level);

#endif
