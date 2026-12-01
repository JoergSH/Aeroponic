#include "cyclelog.h"
#include "masterlink.h"
#include <Arduino.h>
#include <LittleFS.h>
#include <Preferences.h>

#define LOG_FILE      "/log.csv"
#define LOG_OLD_FILE  "/log_alt.csv"
#define LOG_MAX_BYTES 40000UL     // min_spiffs: 128 KB Dateisystem -> 2 x 40 KB (je ~900 Zyklen)
#define LOG_HEADER    "Start;Dauer_s;BisMIN_s;Art;Volumen_ml"
#define TZ_EUROPE_BERLIN "CET-1CEST,M3.5.0,M10.5.0/3"

static bool     fsOk     = false;
static uint32_t volumeMl = 0;

void cyclelog_begin() {
    fsOk = LittleFS.begin(true);   // beim ersten Start formatieren
    if (!fsOk) Serial.println("[Log] LittleFS nicht verfuegbar -- kein Log");
    Preferences p;
    p.begin("fuellstand", true);
    volumeMl = p.getULong("vol_ml", 2400);   // gemessen: 2,4 l zwischen MIN und MAX
    p.end();
    // NTP laeuft im Hintergrund weiter und synchronisiert, sobald das WLAN steht
    configTzTime(TZ_EUROPE_BERLIN, "pool.ntp.org", "time.google.com");
}

bool cyclelog_time_valid() { return time(nullptr) > 1700000000; }   // nach Nov. 2023 = synchronisiert

time_t cyclelog_now() { return cyclelog_time_valid() ? time(nullptr) : 0; }

static void rotate_if_needed() {
    File f = LittleFS.open(LOG_FILE, "r");
    size_t sz = f ? f.size() : 0;
    if (f) f.close();
    if (sz < LOG_MAX_BYTES) return;
    LittleFS.remove(LOG_OLD_FILE);
    LittleFS.rename(LOG_FILE, LOG_OLD_FILE);
    Serial.println("[Log] Datei voll -- als log_alt.csv weitergefuehrt");
}

void cyclelog_add(time_t start, uint32_t dur_s, uint32_t to_min_s, const char* kind, uint32_t volume_ml) {
    if (!fsOk) return;
    rotate_if_needed();
    bool isNew = !LittleFS.exists(LOG_FILE);
    File f = LittleFS.open(LOG_FILE, "a");
    if (!f) { Serial.println("[Log] Schreiben fehlgeschlagen"); return; }
    if (isNew) f.println(LOG_HEADER);
    char ts[40];
    if (start > 0) {
        struct tm t;
        localtime_r(&start, &t);
        strftime(ts, sizeof(ts), "%Y-%m-%d %H:%M:%S", &t);
    } else {
        snprintf(ts, sizeof(ts), "unbekannt (Laufzeit %lus)", (unsigned long)(millis() / 1000));
    }
    char line[96];
    snprintf(line, sizeof(line), "%s;%lu;%lu;%s;%lu", ts, (unsigned long)dur_s, (unsigned long)to_min_s,
             kind, (unsigned long)volume_ml);
    f.println(line);
    f.close();
    Serial.printf("[Log] %s\n", line);
    masterlink_queue(start > 0 ? ts : "", dur_s, to_min_s, kind, volume_ml);   // an die Steuerung
}

void cyclelog_clear() {
    if (!fsOk) return;
    LittleFS.remove(LOG_FILE);
    LittleFS.remove(LOG_OLD_FILE);
}

size_t cyclelog_size() {
    if (!fsOk) return 0;
    size_t sz = 0;
    for (const char* n : {LOG_FILE, LOG_OLD_FILE}) {
        File f = LittleFS.open(n, "r");
        if (f) { sz += f.size(); f.close(); }
    }
    return sz;
}

const char* cyclelog_file()     { return LOG_FILE; }
const char* cyclelog_old_file() { return LOG_OLD_FILE; }

uint32_t cyclelog_volume_ml() { return volumeMl; }

void cyclelog_set_volume_ml(uint32_t ml) {
    volumeMl = ml;
    Preferences p;
    p.begin("fuellstand", false);
    p.putULong("vol_ml", ml);
    p.end();
}
