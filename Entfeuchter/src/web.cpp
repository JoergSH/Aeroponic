#include "web.h"
#include "page.h"
#include "config.h"
#include "dehum.h"
#include "input.h"
#include "control.h"
#include "masterlink.h"
#include "mqtt.h"
#include "notify.h"
#include <WiFi.h>
#include <WebServer.h>
#include <ArduinoJson.h>
#include <Update.h>

static WebServer server(80);
static bool      restartPending = false;
static uint32_t  restartAtMs    = 0;

static void sendJson(const JsonDocument& doc, int code = 200) {
    String out;
    serializeJson(doc, out);
    server.send(code, "application/json", out);
}

static void sendOk() { server.send(200, "application/json", "{\"ok\":true}"); }

static void sendError(const char* msg, int code = 400) {
    JsonDocument doc;
    doc["ok"]    = false;
    doc["error"] = msg;
    sendJson(doc, code);
}

static bool parseBody(JsonDocument& doc) {
    return deserializeJson(doc, server.arg("plain")) == DeserializationError::Ok;
}

static void restartSoon() {
    restartPending = true;
    restartAtMs    = millis() + 1500;
}

static void handleStatus() {
    const DehumState& s = dehum_state();
    JsonDocument doc;
    doc["fw"]       = FW_VERSION;
    doc["name"]     = settings.name;
    doc["valid"]    = s.valid;
    doc["uart_ok"]  = s.uart_ok;
    doc["on"]       = s.on;
    doc["mode"]     = s.mode;
    doc["mode_name"] = modeName(s.mode);
    doc["fan"]      = s.fan;
    doc["soll"]     = s.soll;
    doc["ist"]      = s.ist;
    doc["temp"]     = s.temp;
    doc["err"]      = s.err;
    doc["source"]   = settings.source;
    doc["source_name"] = sourceName(settings.source);
    doc["enforcing"] = dehum_enforcing();
    doc["input_mv"] = input_mv();
    InputWish w = input_wish();
    JsonObject iw = doc["input_wish"].to<JsonObject>();
    iw["on"] = w.on; iw["mode"] = w.mode; iw["fan"] = w.fan; iw["soll"] = w.soll;
    JsonObject m = doc["master"].to<JsonObject>();
    m["active"]   = masterlink_active();
    m["online"]   = masterlink_online();
    m["paired"]   = masterlink_paired();
    m["fallback"] = masterlink_fallback();
    m["has_cmd"]  = masterlink_has_cmd();
    m["node_id"]  = masterlink_node_id();
    m["channel"]  = masterlink_channel();
    m["search_stopped"] = masterlink_search_stopped();
    doc["mqtt"] = mqtt_status();
    JsonObject st = doc["stats"].to<JsonObject>();
    st["runtime_s"]  = stats.runtime_s;
    st["full_count"] = stats.full_count;
    doc["uptime_s"] = millis() / 1000;
    if (WiFi.status() == WL_CONNECTED)
        doc["wifi"] = String(WiFi.SSID()) + " · " + WiFi.localIP().toString() + " · Kanal " + WiFi.channel() +
                      " · Empfang " + WiFi.RSSI() + " dBm · Sendeleistung " + String((int)WiFi.getTxPower() / 4.0f, 1) + " dBm";
    else
        doc["wifi"] = String("nicht verbunden · Hotspot ") + AP_SSID + " (" + WiFi.softAPIP().toString() + ")";
    sendJson(doc);
}

static void handleGetSettings() {
    JsonDocument doc;
    doc["source"]         = settings.source;
    doc["name"]           = settings.name;
    doc["in_mode"]        = settings.in_mode;
    doc["in_on_mv"]       = settings.in_on_mv;
    doc["in_off_mv"]      = settings.in_off_mv;
    doc["in_dev_mode"]    = settings.in_dev_mode;
    doc["in_soll"]        = settings.in_soll;
    doc["in_fan"]         = settings.in_fan;
    doc["in_target"]      = settings.in_target;
    doc["in_soll_10v"]    = settings.in_soll_10v;
    doc["in_soll_1v"]     = settings.in_soll_1v;
    doc["in_scale"]       = settings.in_scale_x1000 / 1000.0f;
    doc["fb_soll"]        = settings.fb_soll;
    doc["mqtt_enabled"]   = settings.mqtt_enabled;
    doc["mqtt_host"]      = settings.mqtt_host;
    doc["mqtt_port"]      = settings.mqtt_port;
    doc["mqtt_user"]      = settings.mqtt_user;
    doc["mqtt_pass_set"]  = strlen(settings.mqtt_pass) > 0;   // Passwort selbst nie zuruecksenden
    doc["mqtt_topic"]     = settings.mqtt_topic;
    doc["mqtt_ha"]        = settings.mqtt_ha;
    doc["telegram_enabled"]   = settings.telegram_enabled;
    doc["telegram_token_set"] = strlen(settings.telegram_token) > 0;
    doc["telegram_chat_id"]   = settings.telegram_chat_id;
    doc["wifi_ssid"]      = wifiCreds.ssid;
    sendJson(doc);
}

static void copyStr(JsonDocument& doc, const char* key, char* dst, size_t len) {
    if (doc[key].is<const char*>()) {
        String v = doc[key].as<String>();
        v.trim();
        strlcpy(dst, v.c_str(), len);
    }
}

static void handleSaveSettings() {
    JsonDocument doc;
    if (!parseBody(doc)) { sendError("Ungültiges JSON"); return; }
    uint8_t oldSource = settings.source;
    if (doc["source"].is<int>())      settings.source      = constrain((int)doc["source"], 0, 2);
    copyStr(doc, "name", settings.name, sizeof(settings.name));
    if (!settings.name[0]) strcpy(settings.name, "Entfeuchter");
    if (doc["in_mode"].is<int>())     settings.in_mode     = constrain((int)doc["in_mode"], 0, 1);
    if (doc["in_on_mv"].is<int>())    settings.in_on_mv    = constrain((int)doc["in_on_mv"], 500, 30000);
    if (doc["in_off_mv"].is<int>())   settings.in_off_mv   = constrain((int)doc["in_off_mv"], 0, 30000);
    if (settings.in_off_mv >= settings.in_on_mv) settings.in_off_mv = settings.in_on_mv * 2 / 3;
    if (doc["in_dev_mode"].is<int>()) settings.in_dev_mode = constrain((int)doc["in_dev_mode"], 1, 4);
    if (doc["in_soll"].is<int>())     settings.in_soll     = constrain((int)doc["in_soll"], 35, 85);
    if (doc["in_fan"].is<int>())      settings.in_fan      = normFan(doc["in_fan"]);
    if (doc["in_target"].is<int>())   settings.in_target   = constrain((int)doc["in_target"], 0, 1);
    if (doc["in_soll_10v"].is<int>()) settings.in_soll_10v = constrain((int)doc["in_soll_10v"], 35, 85);
    if (doc["in_soll_1v"].is<int>())  settings.in_soll_1v  = constrain((int)doc["in_soll_1v"], 35, 85);
    if (doc["in_scale"].is<float>())  settings.in_scale_x1000 = constrain((int)((float)doc["in_scale"] * 1000 + 0.5f), 1000, 20000);
    if (doc["fb_soll"].is<int>())     settings.fb_soll     = constrain((int)doc["fb_soll"], 35, 85);
    if (doc["mqtt_enabled"].is<bool>()) settings.mqtt_enabled = doc["mqtt_enabled"];
    copyStr(doc, "mqtt_host", settings.mqtt_host, sizeof(settings.mqtt_host));
    if (doc["mqtt_port"].is<int>())   settings.mqtt_port   = constrain((int)doc["mqtt_port"], 1, 65535);
    copyStr(doc, "mqtt_user", settings.mqtt_user, sizeof(settings.mqtt_user));
    if (doc["mqtt_pass"].is<const char*>()) strlcpy(settings.mqtt_pass, doc["mqtt_pass"], sizeof(settings.mqtt_pass));
    copyStr(doc, "mqtt_topic", settings.mqtt_topic, sizeof(settings.mqtt_topic));
    if (!settings.mqtt_topic[0]) strcpy(settings.mqtt_topic, "entfeuchter");
    if (doc["mqtt_ha"].is<bool>())    settings.mqtt_ha     = doc["mqtt_ha"];
    if (doc["telegram_enabled"].is<bool>()) settings.telegram_enabled = doc["telegram_enabled"];
    copyStr(doc, "telegram_chat_id", settings.telegram_chat_id, sizeof(settings.telegram_chat_id));
    copyStr(doc, "telegram_token", settings.telegram_token, sizeof(settings.telegram_token));
    saveSettings();
    mqtt_reconfigure();
    // ESP-NOW laeuft nur mit Steuerquelle "Aeroponik-Steuerung" -- Wechsel von/zu ihr = Neustart
    bool restart = (oldSource == SRC_MASTER) != (settings.source == SRC_MASTER);
    JsonDocument res;
    res["ok"] = true;
    res["restart"] = restart;
    sendJson(res);
    if (restart) restartSoon();
}

// Hand-Bedienung / HTTP-API fuer Fremdsteuerungen:
//   POST /api/control {"on":true,"mode":2,"fan":60,"soll":50} -- einzelne Felder genuegen
static void handleControl() {
    JsonDocument doc;
    if (!parseBody(doc)) { sendError("Ungültiges JSON"); return; }
    int on   = doc["on"].is<bool>()  ? (doc["on"] ? 1 : 0) : -1;
    int mode = doc["mode"].is<int>() ? (int)doc["mode"] : -1;
    int fan  = doc["fan"].is<int>()  ? (int)doc["fan"]  : -1;
    int soll = doc["soll"].is<int>() ? (int)doc["soll"] : -1;
    const char* err = control_hand(on, mode, fan, soll);
    if (err) { sendError(err, 409); return; }
    sendOk();
}

static void handleUnpair() {
    if (!masterlink_active()) { sendError("ESP-NOW ist nicht aktiv (Steuerquelle)"); return; }
    masterlink_unpair();
    sendOk();
    restartSoon();   // Neustart: Suche laeuft dann sauber ohne Hotspot, der sonst mitspringen wuerde
}

// Ungekoppelt und Suche abgelaufen: neu starten = 2 min erneut suchen
static void handleSearch() {
    sendOk();
    restartSoon();
}

static void handleStatsReset() {
    resetStats();
    sendOk();
}

static void handleTelegramTest() {
    int code = notify_send_now("Testnachricht ✅");
    if (code == 200) { sendOk(); return; }
    String err = code == -100 ? String("Token/Chat-ID fehlt")
               : code == -101 ? String("Kein WLAN")
               : code > 0     ? "Telegram meldet HTTP " + String(code) + " (Token/Chat-ID prüfen)"
                              : "Verbindung fehlgeschlagen (" + String(code) + ")";
    sendError(err.c_str());
}

static void handleWifi() {
    JsonDocument doc;
    if (!parseBody(doc)) { sendError("Ungültiges JSON"); return; }
    strlcpy(wifiCreds.ssid,     doc["ssid"]     | "", sizeof(wifiCreds.ssid));
    strlcpy(wifiCreds.password, doc["password"] | "", sizeof(wifiCreds.password));
    saveWifi();
    sendOk();
    restartSoon();
}

static void handleRestart() {
    sendOk();
    restartSoon();
}

// ---------- Firmware-Update (zweite App-Partition) ----------
static void handleUpdateUpload() {
    HTTPUpload& u = server.upload();
    if (u.status == UPLOAD_FILE_START) {
        Serial.printf("[OTA] Start: %s\n", u.filename.c_str());
        saveStats();
        if (!Update.begin(UPDATE_SIZE_UNKNOWN)) Update.printError(Serial);
    } else if (u.status == UPLOAD_FILE_WRITE) {
        if (Update.write(u.buf, u.currentSize) != u.currentSize) Update.printError(Serial);
    } else if (u.status == UPLOAD_FILE_END) {
        if (Update.end(true)) Serial.printf("[OTA] OK: %u Bytes\n", u.totalSize);
        else                  Update.printError(Serial);
    }
}

static void handleUpdateDone() {
    bool ok = !Update.hasError();
    server.send(200, "text/plain", ok ? "OK" : Update.errorString());
    if (ok) restartSoon();
}

void web_begin() {
    server.on("/", HTTP_GET, []() { server.send_P(200, "text/html; charset=utf-8", PAGE_HTML); });
    server.on("/api/status",        HTTP_GET,  handleStatus);
    server.on("/api/settings",      HTTP_GET,  handleGetSettings);
    server.on("/api/settings",      HTTP_POST, handleSaveSettings);
    server.on("/api/control",       HTTP_POST, handleControl);
    server.on("/api/unpair",        HTTP_POST, handleUnpair);
    server.on("/api/master/search", HTTP_POST, handleSearch);
    server.on("/api/stats/reset",   HTTP_POST, handleStatsReset);
    server.on("/api/telegram/test", HTTP_POST, handleTelegramTest);
    server.on("/api/wifi",          HTTP_POST, handleWifi);
    server.on("/api/restart",       HTTP_POST, handleRestart);
    server.on("/update",            HTTP_POST, handleUpdateDone, handleUpdateUpload);
    server.onNotFound([]() { server.send(404, "text/plain", "Nicht gefunden"); });
    server.begin();
}

void web_loop() {
    server.handleClient();
    if (restartPending && (int32_t)(millis() - restartAtMs) >= 0) {
        Serial.println("[System] Neustart...");
        saveStats();
        delay(100);
        ESP.restart();
    }
}
