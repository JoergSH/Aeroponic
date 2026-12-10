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
    settings.source         = SRC_MASTER;   // ab Werk: an der Aeroponik-Steuerung koppeln
    settings.in_mode        = IN_SWITCH;
    settings.in_on_mv       = 3000;
    settings.in_off_mv      = 2000;
    settings.in_dev_mode    = MODE_DAUER;   // die Fremdsteuerung regelt, das Geraet laeuft durch
    settings.in_soll        = 50;
    settings.in_fan         = 60;
    settings.in_target      = AT_HUMIDITY;
    settings.in_soll_10v    = 35;
    settings.in_soll_1v     = 85;
    settings.in_scale_x1000 = 9333;         // (100 k + 12 k) / 12 k
    settings.fb_soll        = 60;
    settings.mqtt_port      = 1883;
    strcpy(settings.mqtt_topic, "entfeuchter");
    settings.mqtt_ha        = true;
    strcpy(settings.name, "Entfeuchter");
}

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
    prefs.begin("entfeuchter", false);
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

uint8_t loadTxLevel()              { return prefs.getUChar("txlvl", 0); }
void    saveTxLevel(uint8_t level) { prefs.putUChar("txlvl", level); }

const char* modeName(uint8_t mode) {
    switch (mode) {
    case MODE_SOLL:  return "Sollfeuchte";
    case MODE_DAUER: return "Dauerbetrieb";
    case MODE_SMART: return "Smart";
    case MODE_DRY:   return "Trocknen";
    default:         return "?";
    }
}

const char* sourceName(uint8_t src) {
    switch (src) {
    case SRC_HAND:   return "Hand / Netzwerk";
    case SRC_MASTER: return "Aeroponik-Steuerung";
    case SRC_INPUT:  return "Steuereingang";
    default:         return "?";
    }
}

uint8_t normFan(int fan) { return fan <= 40 ? 40 : fan <= 60 ? 60 : 80; }
