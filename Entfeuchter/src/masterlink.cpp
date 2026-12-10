#include "masterlink.h"
#include "config.h"
#include "dehum.h"
#include "notify.h"
#include <WiFi.h>
#include <esp_wifi.h>
#include "espnow_protocol.h"
#include "espnow_slave.h"

#define STATUS_MS 10000

static bool     active   = false;
static bool     haveCmd  = false, fallback = false;
static bool     wantOn   = false;
static uint8_t  wantMode = MODE_DAUER, wantFan = 60, wantSoll = 50;
static uint32_t lastCmdMs = 0, lastStatusTx = 0;
static bool     sendNow  = false;
static uint32_t searchStart = 0;
static bool     searchStopped = false;

static void sendStatus() {
    if (!espnow_slave_is_online()) return;
    const DehumState& s = dehum_state();
    uint8_t p[DEHUM_STATUS_LEN];
    int16_t t10 = (int16_t)lroundf(s.temp * 10.0f);
    p[0] = SUBTYPE_DEHUM_STATUS;
    p[1] = (s.on ? DEHUM_F_ON : 0) | (s.uart_ok ? DEHUM_F_UART_OK : 0) | (fallback ? DEHUM_F_FALLBACK : 0);
    p[2] = s.mode; p[3] = s.fan; p[4] = s.soll; p[5] = s.ist;
    p[6] = (uint8_t)(t10 >> 8); p[7] = (uint8_t)t10;
    p[8] = s.err;
    espnow_slave_send_data(p, sizeof(p));
    lastStatusTx = millis();
}

static void on_command(const uint8_t* payload, uint8_t len) {
    if (len < DEHUM_CMD_LEN || payload[0] != CMD_DEHUM_SET) return;
    if (payload[1] == DEHUM_CMD_FREIGABE) {
        if (haveCmd || fallback) Serial.println("[MASTER] gibt den Entfeuchter frei (keine Steuerung, kein Notbetrieb)");
        haveCmd = false; fallback = false;
        dehum_release();
        return;
    }
    if (fallback) {
        Serial.println("[MASTER] wieder da -- Notbetrieb beendet");
        notify("Aeroponik-Steuerung wieder da, Notbetrieb beendet.");
    }
    haveCmd = true; fallback = false;
    wantOn   = payload[1] != 0;
    wantMode = constrain(payload[2], 1, 4);
    wantFan  = normFan(payload[3]);
    wantSoll = constrain(payload[4], 35, 85);
    lastCmdMs = millis();
    dehum_want(wantOn, wantMode, wantFan, wantSoll);
}

void masterlink_begin() {
    if (settings.source != SRC_MASTER) return;
    esp_wifi_set_ps(WIFI_PS_NONE);   // ESP-NOW braucht dauerhaft wache Funkeinheit
    // Sendeleistung verwaltet die WLAN-Logik in main.cpp -- hier keine eigenen Stufen
    espnow_slave_set_command_cb(on_command);
    espnow_slave_begin(NODE_TYPE_DEHUM, NODE_ID_UNASSIGNED);
    if (WiFi.status() == WL_CONNECTED) espnow_slave_set_channel(WiFi.channel());
    active = true;
    searchStart = millis();
    if (!espnow_slave_is_paired())
        Serial.printf("[MASTER] nicht gekoppelt -- suche %lu min nach einer Steuerung (dort unter 'Neu gefunden' koppeln)\n",
                      MASTERLINK_SEARCH_MS / 60000UL);
}

void masterlink_loop() {
    if (!active) return;
    if (searchStopped) return;   // ungekoppelt, Suche abgelaufen: keine Rundrufe mehr
    if (!espnow_slave_is_paired() && millis() - searchStart >= MASTERLINK_SEARCH_MS) {
        searchStopped = true;
        Serial.println("[MASTER] keine Kopplung -- Suche beendet (Weboberflaeche: 'Erneut suchen')");
        return;
    }
    espnow_slave_loop();

    static bool wasOnline = false;
    bool online = espnow_slave_is_online();
    if (online && !wasOnline) { Serial.println("[MASTER] angemeldet"); sendStatus(); }
    if (!online && wasOnline) Serial.println("[MASTER] Verbindung verloren");
    wasOnline = online;

    // Notbetrieb nur, wenn der Master schon gesteuert hat
    if (haveCmd && !fallback && millis() - lastCmdMs >= DEHUM_FALLBACK_MS) {
        fallback = true;
        Serial.printf("[MASTER] %lu min kein Befehl -- Notbetrieb: eigene Regelung auf %u %%\n",
                      (unsigned long)(DEHUM_FALLBACK_MS / 60000UL), settings.fb_soll);
        notify(String("Keine Befehle von der Aeroponik-Steuerung -- Notbetrieb, eigene Regelung auf ") +
               settings.fb_soll + " %.");
        dehum_want(true, MODE_SOLL, wantFan, settings.fb_soll);
    }

    if (sendNow || millis() - lastStatusTx >= STATUS_MS) { sendNow = false; sendStatus(); }
}

bool    masterlink_active()   { return active; }
bool    masterlink_online()   { return active && espnow_slave_is_online(); }
bool    masterlink_paired()   { return active && espnow_slave_is_paired(); }
bool    masterlink_fallback() { return fallback; }
bool    masterlink_has_cmd()  { return haveCmd; }
uint8_t masterlink_node_id()  { return active ? espnow_slave_get_node_id() : 0; }
uint8_t masterlink_channel()  { return active ? espnow_slave_get_channel() : 0; }
void    masterlink_unpair()   { if (active) { espnow_slave_unpair(); masterlink_search_again(); } }
void    masterlink_status_changed() { sendNow = true; }
bool    masterlink_search_stopped() { return searchStopped; }

void masterlink_search_again() {
    if (!active) return;
    searchStopped = false;
    searchStart   = millis();
    Serial.println("[MASTER] suche erneut nach einer Steuerung");
}

void masterlink_wifi_channel(uint8_t ch) {
    if (active && ch >= 1 && ch <= 13 && ch != espnow_slave_get_channel()) {
        Serial.printf("[MASTER] ESP-NOW auf WLAN-Kanal %u\n", ch);
        espnow_slave_set_channel(ch);
    }
}
