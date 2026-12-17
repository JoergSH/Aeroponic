#include "web.h"
#include "page.h"
#include "config.h"
#include "pump.h"
#include "notify.h"
#include "cyclelog.h"
#include "masterlink.h"
#include <WiFi.h>
#include <LittleFS.h>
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

static void handleStatus() {
    JsonDocument doc;
    doc["state"]   = pump_state_name();
    doc["min_wet"] = float_min_wet();
    doc["max_wet"] = float_max_wet();
    doc["fault"]   = float_fault();
    doc["min_closed"] = float_min_closed();
    doc["max_closed"] = float_max_closed();
    doc["duty"]    = pump_duty_pct();
    doc["cycle_s"] = pump_cycle_runtime_s();
    doc["fw"]      = FW_VERSION;
    doc["time_ok"] = cyclelog_time_valid();
    doc["log_bytes"] = cyclelog_size();
    doc["master_status"]  = masterlink_status();
    doc["master_pending"] = masterlink_pending();
    JsonObject s = doc["stats"].to<JsonObject>();
    s["cycles"]       = stats.total_cycles;
    s["runtime_s"]    = stats.total_runtime_s;
    s["last_s"]       = stats.last_cycle_s;
    s["since_notify"] = stats.cycles_since_notify;
    s["alarms"]       = stats.alarm_count;
    if (WiFi.status() == WL_CONNECTED)
        // getTxPower() liefert 0,25-dBm-Schritte; Stufe wird in main.cpp dynamisch gewaehlt
        doc["wifi"] = String(WiFi.SSID()) + " · " + WiFi.localIP().toString() + " · Empfang " +
                      WiFi.RSSI() + " dBm · Sendeleistung " + String((int)WiFi.getTxPower() / 4.0f, 1) + " dBm";
    else
        doc["wifi"] = String("nicht verbunden · Hotspot ") + AP_SSID + " (" + WiFi.softAPIP().toString() + ")";
    sendJson(doc);
}

static void handleGetSettings() {
    JsonDocument doc;
    doc["auto_enabled"]       = settings.auto_enabled;
    doc["nachlauf_s"]         = settings.nachlauf_s;
    doc["alarm_min"]          = settings.alarm_min;
    doc["stop_on_alarm"]      = settings.stop_on_alarm;
    doc["notify_cycles"]      = settings.notify_cycles;
    doc["pump_power_pct"]     = settings.pump_power_pct;
    doc["ramp_ms"]            = settings.ramp_ms;
    doc["invert_min"]         = settings.invert_min;
    doc["invert_max"]         = settings.invert_max;
    doc["telegram_enabled"]   = settings.telegram_enabled;
    doc["telegram_token_set"] = strlen(settings.telegram_token) > 0;   // Token selbst nie zuruecksenden
    doc["telegram_chat_id"]   = settings.telegram_chat_id;
    doc["wifi_ssid"]          = wifiCreds.ssid;
    doc["volume_ml"]          = cyclelog_volume_ml();
    doc["master_host"]        = masterlink_host();
    sendJson(doc);
}

static void handleSaveSettings() {
    JsonDocument doc;
    if (!parseBody(doc)) { sendError("Ungültiges JSON"); return; }
    if (doc["auto_enabled"].is<bool>())     settings.auto_enabled   = doc["auto_enabled"];
    if (doc["nachlauf_s"].is<int>())        settings.nachlauf_s     = constrain((int)doc["nachlauf_s"], 0, 3600);
    if (doc["alarm_min"].is<int>())         settings.alarm_min      = constrain((int)doc["alarm_min"], 0, 1440);
    if (doc["stop_on_alarm"].is<bool>())    settings.stop_on_alarm  = doc["stop_on_alarm"];
    if (doc["notify_cycles"].is<int>())     settings.notify_cycles  = constrain((int)doc["notify_cycles"], 0, 10000);
    if (doc["pump_power_pct"].is<int>())    settings.pump_power_pct = constrain((int)doc["pump_power_pct"], 30, 100);
    if (doc["ramp_ms"].is<int>())           settings.ramp_ms        = constrain((int)doc["ramp_ms"], 0, 10000);
    if (doc["invert_min"].is<bool>())       settings.invert_min     = doc["invert_min"];
    if (doc["invert_max"].is<bool>())       settings.invert_max     = doc["invert_max"];
    if (doc["telegram_enabled"].is<bool>()) settings.telegram_enabled = doc["telegram_enabled"];
    if (doc["telegram_chat_id"].is<const char*>())
        strlcpy(settings.telegram_chat_id, doc["telegram_chat_id"], sizeof(settings.telegram_chat_id));
    if (doc["telegram_token"].is<const char*>())
        strlcpy(settings.telegram_token, doc["telegram_token"], sizeof(settings.telegram_token));
    if (doc["master_host"].is<const char*>()) {
        String h = doc["master_host"].as<String>();
        h.trim();
        masterlink_set_host(h.c_str());
    }
    if (doc["volume_ml"].is<int>())         cyclelog_set_volume_ml(constrain((int)doc["volume_ml"], 0, 100000));
    saveSettings();
    sendOk();
}

static void handlePump() {
    JsonDocument doc;
    if (!parseBody(doc)) { sendError("Ungültiges JSON"); return; }
    String a = doc["action"] | "";
    if      (a == "start") pump_manual_start();
    else if (a == "stop")  pump_manual_stop();
    else if (a == "ack")   pump_ack_alarm();
    else { sendError("Unbekannte Aktion"); return; }
    sendOk();
}

// Log als eine CSV: alte Datei (ohne Kopfzeile) + aktuelle -- chunked, ohne alles im RAM
static void handleLog() {
    server.setContentLength(CONTENT_LENGTH_UNKNOWN);
    if (server.hasArg("download"))
        server.sendHeader("Content-Disposition", "attachment; filename=\"fuellstand-log.csv\"");
    server.send(200, "text/csv; charset=utf-8", "");
    bool headerSent = false;
    for (const char* name : {cyclelog_old_file(), cyclelog_file()}) {
        File f = LittleFS.open(name, "r");
        if (!f) continue;
        String first = f.readStringUntil('\n');          // Kopfzeile nur einmal
        if (!headerSent) { server.sendContent(first + "\n"); headerSent = true; }
        uint8_t buf[512];
        size_t n;
        while ((n = f.read(buf, sizeof(buf))) > 0) server.sendContent((const char*)buf, n);
        f.close();
    }
    server.sendContent("");   // Ende
}

static void handleLogClear() {
    cyclelog_clear();
    sendOk();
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
    restartPending = true;
    restartAtMs    = millis() + 1500;
}

// ---------- Firmware-Update (ESP32-Update, zweite App-Partition) ----------
static void handleUpdateUpload() {
    HTTPUpload& u = server.upload();
    if (u.status == UPLOAD_FILE_START) {
        // Sofort aus: der Upload blockiert loop(), eine Auslauframpe wuerde dort nie fortschreiten
        pump_force_off();
        Serial.printf("[OTA] Start: %s\n", u.filename.c_str());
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
    if (ok) {
        restartPending = true;
        restartAtMs    = millis() + 1500;
    }
}

void web_begin() {
    server.on("/", HTTP_GET, []() { server.send_P(200, "text/html; charset=utf-8", PAGE_HTML); });
    server.on("/api/status",        HTTP_GET,  handleStatus);
    server.on("/api/settings",      HTTP_GET,  handleGetSettings);
    server.on("/api/settings",      HTTP_POST, handleSaveSettings);
    server.on("/api/pump",          HTTP_POST, handlePump);
    server.on("/api/stats/reset",   HTTP_POST, handleStatsReset);
    server.on("/api/log",           HTTP_GET,  handleLog);
    server.on("/api/log/clear",     HTTP_POST, handleLogClear);
    server.on("/api/telegram/test", HTTP_POST, handleTelegramTest);
    server.on("/api/wifi",          HTTP_POST, handleWifi);
    server.on("/update",            HTTP_POST, handleUpdateDone, handleUpdateUpload);
    server.onNotFound([]() { server.send(404, "text/plain", "Nicht gefunden"); });
    server.begin();
}

void web_loop() {
    server.handleClient();
    if (restartPending && (int32_t)(millis() - restartAtMs) >= 0) {
        Serial.println("[System] Neustart...");
        delay(100);
        ESP.restart();
    }
}
