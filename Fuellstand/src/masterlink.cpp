#include "masterlink.h"
#include <Arduino.h>
#include <WiFi.h>
#include <HTTPClient.h>
#include <Preferences.h>

#define QUEUE_LEN        16
#define RETRY_MS         60000UL
#define HTTP_TIMEOUT_MS  1500
// Adresse der Aeroponik-Steuerung, solange in der Weboberflaeche keine eingetragen ist.
// Eigene Voreinstellung optional in src/local_config.h (nicht im Repo); ohne sie bleibt das Feld
// leer und es wird nichts gemeldet, bis die Adresse eingetragen ist.
#if __has_include("local_config.h")
#include "local_config.h"
#endif
#ifndef MASTER_HOST_DEFAULT
#define MASTER_HOST_DEFAULT ""
#endif
#define HOST_DEFAULT     MASTER_HOST_DEFAULT

struct Meldung {
    char     start[20];    // "YYYY-MM-DD HH:MM:SS" oder "" (Modul hatte noch keine Uhrzeit)
    uint32_t dur_s, to_min_s, ml;
    char     kind[8];
};

static Meldung  queue[QUEUE_LEN];
static uint8_t  qHead = 0, qCount = 0;
static uint32_t lastTryMs = 0;
static bool     tryNow = false;
static char     host[64] = "";
static String   status = "noch nichts gesendet";

void masterlink_begin() {
    Preferences p;
    p.begin("fuellstand", true);
    String h = p.getString("master", HOST_DEFAULT);
    p.end();
    strlcpy(host, h.c_str(), sizeof(host));
}

const char* masterlink_host() { return host; }

void masterlink_set_host(const char* h) {
    strlcpy(host, h, sizeof(host));
    Preferences p;
    p.begin("fuellstand", false);
    p.putString("master", host);
    p.end();
    tryNow = true;
}

const char* masterlink_status() { return status.c_str(); }
uint8_t     masterlink_pending() { return qCount; }

void masterlink_queue(const char* start, uint32_t dur_s, uint32_t to_min_s, const char* kind, uint32_t volume_ml) {
    if (!host[0]) return;
    if (qCount == QUEUE_LEN) {               // voll: aelteste verwerfen
        qHead = (qHead + 1) % QUEUE_LEN;
        qCount--;
    }
    Meldung& m = queue[(qHead + qCount) % QUEUE_LEN];
    strlcpy(m.start, start, sizeof(m.start));
    strlcpy(m.kind, kind, sizeof(m.kind));
    m.dur_s = dur_s; m.to_min_s = to_min_s; m.ml = volume_ml;
    qCount++;
    tryNow = true;
}

static bool sendOne(const Meldung& m) {
    HTTPClient http;
    http.setConnectTimeout(HTTP_TIMEOUT_MS);
    http.setTimeout(HTTP_TIMEOUT_MS);
    if (!http.begin(String("http://") + host + "/api/ruecklauf")) { status = "Adresse ungueltig"; return false; }
    http.addHeader("Content-Type", "application/json");
    char body[160];
    snprintf(body, sizeof(body),
             "{\"start\":\"%s\",\"dauer_s\":%lu,\"bis_min_s\":%lu,\"art\":\"%s\",\"volumen_ml\":%lu}",
             m.start, (unsigned long)m.dur_s, (unsigned long)m.to_min_s, m.kind, (unsigned long)m.ml);
    int code = http.POST(body);
    http.end();
    if (code == 200) { status = "OK (" + String(m.start[0] ? m.start : "ohne Uhrzeit") + ")"; return true; }
    status = code > 0 ? "Steuerung meldet HTTP " + String(code) : "nicht erreichbar (" + String(code) + ")";
    return false;
}

void masterlink_loop(bool pumpIdle) {
    if (!qCount || !host[0] || !pumpIdle || WiFi.status() != WL_CONNECTED) return;
    if (!tryNow && millis() - lastTryMs < RETRY_MS) return;
    tryNow = false;
    lastTryMs = millis();
    // pro Durchgang hoechstens eine Meldung -- loop() soll nie lange haengen
    if (sendOne(queue[qHead])) {
        qHead = (qHead + 1) % QUEUE_LEN;
        qCount--;
        if (qCount) tryNow = true;           // Rest gleich hinterher
        Serial.printf("[Master] gemeldet, %u in der Warteschlange\n", qCount);
    } else {
        Serial.printf("[Master] %s -- %u Meldung(en) warten\n", status.c_str(), qCount);
    }
}
