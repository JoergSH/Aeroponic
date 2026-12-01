#include "config.h"
#include <Preferences.h>
#include <string.h>

Settings  settings;
Stats     stats;
WifiCreds wifiCreds;

static Preferences prefs;

// Version der gespeicherten Struktur -- bei Aenderungen an Settings/Stats hochzaehlen, dann
// werden beim naechsten Start die Defaults geladen statt verschobener Bytes.
#define SETTINGS_VERSION 1
#define STATS_VERSION    1

static void defaultSettings() {
    memset(&settings, 0, sizeof(settings));
    settings.auto_enabled   = true;
    settings.nachlauf_s     = 10;
    settings.alarm_min      = 10;
    settings.stop_on_alarm  = false;
    settings.notify_cycles  = 0;
    settings.pump_power_pct = 100;
    settings.ramp_ms        = 1000;
    // Verbauter unterer Schwimmer: Kontakt geschlossen, wenn der Fuellstand auf MIN gefallen ist
    // (= trocken). Oberer: geschlossen = Wasser erreicht.
    settings.invert_min     = true;
    settings.invert_max     = false;
}

// Laedt einen Block nur, wenn Version und Groesse passen -- sonst false (Defaults verwenden).
static bool loadBlob(const char* key, uint8_t version, void* data, size_t len) {
    if (prefs.getUChar((String(key) + "_v").c_str(), 0) != version) return false;
    if (prefs.getBytesLength(key) != len) return false;
    return prefs.getBytes(key, data, len) == len;
}

static void saveBlob(const char* key, uint8_t version, const void* data, size_t len) {
    prefs.putBytes(key, data, len);
    prefs.putUChar((String(key) + "_v").c_str(), version);
}

void loadAll() {
    prefs.begin("fuellstand", false);
    if (!loadBlob("set", SETTINGS_VERSION, &settings, sizeof(settings))) {
        defaultSettings();
        saveSettings();
    }
    if (!loadBlob("stats", STATS_VERSION, &stats, sizeof(stats))) {
        memset(&stats, 0, sizeof(stats));
        saveStats();
    }
    if (!loadBlob("wifi", 1, &wifiCreds, sizeof(wifiCreds))) {
        memset(&wifiCreds, 0, sizeof(wifiCreds));
    }
}

void saveSettings() { saveBlob("set", SETTINGS_VERSION, &settings, sizeof(settings)); }
void saveStats()    { saveBlob("stats", STATS_VERSION, &stats, sizeof(stats)); }
void saveWifi()     { saveBlob("wifi", 1, &wifiCreds, sizeof(wifiCreds)); }

void resetStats() {
    memset(&stats, 0, sizeof(stats));
    saveStats();
}

uint8_t loadTxLevel()             { return prefs.getUChar("txlvl", 0); }
void    saveTxLevel(uint8_t level) { prefs.putUChar("txlvl", level); }
