#include "mqtt.h"
#include "config.h"
#include "dehum.h"
#include "control.h"
#include "masterlink.h"
#include <WiFi.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>

#define RECONNECT_MS   15000
#define STATE_EVERY_MS 60000

static WiFiClient   net;
static PubSubClient client(net);
static uint32_t     lastTry = 0, lastState = 0, lastChanges = 0xFFFFFFFF;
static String       base, uid;
static String       status = "aus";
static bool         discoverySent = false;

static const char* FAN_NAMES[] = { "niedrig", "mittel", "hoch" };
static const char* MODE_IDS[]  = { "sollfeuchte", "dauer", "smart", "trocknen" };

static const char* fanName(uint8_t fan) { return fan <= 40 ? FAN_NAMES[0] : fan <= 60 ? FAN_NAMES[1] : FAN_NAMES[2]; }

static int parseMode(const String& v) {
    for (int i = 0; i < 4; i++) if (v.equalsIgnoreCase(MODE_IDS[i])) return i + 1;
    int n = v.toInt();
    return (n >= 1 && n <= 4) ? n : -1;
}

static int parseFan(const String& v) {
    for (int i = 0; i < 3; i++) if (v.equalsIgnoreCase(FAN_NAMES[i])) return 40 + 20 * i;
    if (v.equalsIgnoreCase("low")) return 40;
    if (v.equalsIgnoreCase("medium")) return 60;
    if (v.equalsIgnoreCase("high")) return 80;
    int n = v.toInt();
    return n > 0 ? normFan(n) : -1;
}

static void publishState() {
    const DehumState& s = dehum_state();
    JsonDocument doc;
    doc["on"]        = s.on;
    doc["power"]     = s.on ? "ON" : "OFF";
    doc["mode"]      = (s.mode >= 1 && s.mode <= 4) ? MODE_IDS[s.mode - 1] : "";
    doc["mode_name"] = modeName(s.mode);
    doc["fan"]       = fanName(s.fan);
    doc["soll"]      = s.soll;
    doc["ist"]       = s.ist;
    doc["temp"]      = s.temp;
    doc["err"]       = s.err;
    doc["full"]      = s.err == 38 ? "ON" : "OFF";
    doc["uart_ok"]   = s.uart_ok;
    doc["source"]    = sourceName(settings.source);
    doc["fallback"]  = masterlink_fallback();
    String out;
    serializeJson(doc, out);
    client.publish((base + "/state").c_str(), out.c_str(), true);
    lastState = millis();
}

static void addDevice(JsonDocument& d) {
    JsonObject dev = d["device"].to<JsonObject>();
    dev["identifiers"][0] = uid;
    dev["name"]           = settings.name;
    dev["manufacturer"]   = "Midea (ESP32-C3-Firmware)";
    dev["model"]          = "UART statt EU-SK105";
    dev["sw_version"]     = FW_VERSION;
    dev["configuration_url"] = "http://" + WiFi.localIP().toString();
    d["availability_topic"] = base + "/availability";
}

static void publishConfig(const String& topic, JsonDocument& d) {
    String out;
    serializeJson(d, out);
    client.publish(topic.c_str(), out.c_str(), true);
}

static void sendDiscovery() {
    const String st = base + "/state";
    {   // Entfeuchter
        JsonDocument d;
        d["name"]          = nullptr;   // = Geraetename
        d["unique_id"]     = uid;
        d["device_class"]  = "dehumidifier";
        d["state_topic"]   = st;
        d["state_value_template"] = "{{ value_json.power }}";
        d["command_topic"] = base + "/set/power";
        d["target_humidity_command_topic"] = base + "/set/humidity";
        d["target_humidity_state_topic"]   = st;
        d["target_humidity_state_template"] = "{{ value_json.soll }}";
        d["current_humidity_topic"]    = st;
        d["current_humidity_template"] = "{{ value_json.ist }}";
        d["mode_command_topic"]  = base + "/set/mode";
        d["mode_state_topic"]    = st;
        d["mode_state_template"] = "{{ value_json.mode }}";
        for (auto m : MODE_IDS) d["modes"].add(m);
        d["min_humidity"] = 35;
        d["max_humidity"] = 85;
        addDevice(d);
        publishConfig("homeassistant/humidifier/" + uid + "/config", d);
    }
    {   // Luefterstufe
        JsonDocument d;
        d["name"]           = "Lüfter";
        d["unique_id"]      = uid + "_fan";
        d["state_topic"]    = st;
        d["value_template"] = "{{ value_json.fan }}";
        d["command_topic"]  = base + "/set/fan";
        for (auto f : FAN_NAMES) d["options"].add(f);
        d["icon"] = "mdi:fan";
        addDevice(d);
        publishConfig("homeassistant/select/" + uid + "_fan/config", d);
    }
    {   // Temperatur
        JsonDocument d;
        d["name"] = "Temperatur"; d["unique_id"] = uid + "_temp";
        d["state_topic"] = st; d["value_template"] = "{{ value_json.temp }}";
        d["device_class"] = "temperature"; d["unit_of_measurement"] = "°C"; d["state_class"] = "measurement";
        addDevice(d);
        publishConfig("homeassistant/sensor/" + uid + "_temp/config", d);
    }
    {   // Feuchte
        JsonDocument d;
        d["name"] = "Feuchte"; d["unique_id"] = uid + "_hum";
        d["state_topic"] = st; d["value_template"] = "{{ value_json.ist }}";
        d["device_class"] = "humidity"; d["unit_of_measurement"] = "%"; d["state_class"] = "measurement";
        addDevice(d);
        publishConfig("homeassistant/sensor/" + uid + "_hum/config", d);
    }
    {   // Wasser voll
        JsonDocument d;
        d["name"] = "Wasser voll"; d["unique_id"] = uid + "_full";
        d["state_topic"] = st; d["value_template"] = "{{ value_json.full }}";
        d["device_class"] = "problem";
        addDevice(d);
        publishConfig("homeassistant/binary_sensor/" + uid + "_full/config", d);
    }
    discoverySent = true;
    Serial.println("[MQTT] Home-Assistant-Discovery gesendet");
}

static void onMessage(char* topic, byte* payload, unsigned int len) {
    String t(topic);
    String v;
    v.reserve(len);
    for (unsigned int i = 0; i < len; i++) v += (char)payload[i];
    v.trim();
    Serial.printf("[MQTT] %s = %s\n", topic, v.c_str());

    int on = -1, mode = -1, fan = -1, soll = -1;
    if (t == base + "/set") {
        JsonDocument d;
        if (deserializeJson(d, v)) return;
        if (d["on"].is<bool>()) on = d["on"] ? 1 : 0;
        if (d["power"].is<const char*>()) on = String((const char*)d["power"]).equalsIgnoreCase("ON") ? 1 : 0;
        if (!d["mode"].isNull()) mode = parseMode(d["mode"].as<String>());
        if (!d["fan"].isNull())  fan  = parseFan(d["fan"].as<String>());
        if (d["soll"].is<int>())     soll = d["soll"];
        if (d["humidity"].is<int>()) soll = d["humidity"];
    } else if (t == base + "/set/power") {
        on = v.equalsIgnoreCase("ON") || v == "1" || v.equalsIgnoreCase("true") ? 1 : 0;
    } else if (t == base + "/set/mode") {
        mode = parseMode(v);
        if (mode < 0) return;
    } else if (t == base + "/set/fan") {
        fan = parseFan(v);
        if (fan < 0) return;
    } else if (t == base + "/set/humidity") {
        soll = constrain((int)v.toFloat(), 35, 85);
        // HA schickt nur die Feuchte -- ohne Sollfeuchte-Modus haette sie keine Wirkung
        if (dehum_state().mode != MODE_SOLL) mode = MODE_SOLL;
    } else {
        return;
    }
    const char* err = control_hand(on, mode, fan, soll);
    if (err) Serial.printf("[MQTT] %s\n", err);
}

static void connect() {
    if (!settings.mqtt_enabled || !settings.mqtt_host[0]) { status = "aus"; return; }
    if (WiFi.status() != WL_CONNECTED) { status = "kein WLAN"; return; }
    base = settings.mqtt_topic[0] ? settings.mqtt_topic : "entfeuchter";
    client.setServer(settings.mqtt_host, settings.mqtt_port ? settings.mqtt_port : 1883);
    String willTopic = base + "/availability";
    bool ok = settings.mqtt_user[0]
        ? client.connect(uid.c_str(), settings.mqtt_user, settings.mqtt_pass, willTopic.c_str(), 0, true, "offline")
        : client.connect(uid.c_str(), willTopic.c_str(), 0, true, "offline");
    if (!ok) {
        status = "Verbindung fehlgeschlagen (" + String(client.state()) + ")";
        Serial.printf("[MQTT] %s:%u -- %s\n", settings.mqtt_host, settings.mqtt_port, status.c_str());
        return;
    }
    status = "verbunden";
    Serial.printf("[MQTT] verbunden mit %s:%u\n", settings.mqtt_host, settings.mqtt_port);
    client.publish(willTopic.c_str(), "online", true);
    client.subscribe((base + "/set").c_str());
    client.subscribe((base + "/set/#").c_str());
    discoverySent = false;
    lastChanges = 0xFFFFFFFF;   // Zustand gleich senden
}

void mqtt_begin() {
    uint8_t mac[6];
    WiFi.macAddress(mac);
    char buf[24];
    snprintf(buf, sizeof(buf), "entfeuchter_%02x%02x%02x", mac[3], mac[4], mac[5]);
    uid = buf;
    client.setBufferSize(1280);      // Discovery-Nachrichten sind gross
    client.setSocketTimeout(3);      // connect() blockiert sonst bis zu 15 s
    client.setKeepAlive(30);
    client.setCallback(onMessage);
}

void mqtt_reconfigure() {
    if (client.connected()) {
        client.publish((base + "/availability").c_str(), "offline", true);
        client.disconnect();
    }
    lastTry = 0;
    status = settings.mqtt_enabled ? "verbinde…" : "aus";
}

void mqtt_loop() {
    if (!settings.mqtt_enabled) { if (client.connected()) client.disconnect(); status = "aus"; return; }
    if (!client.connected()) {
        if (lastTry == 0 || millis() - lastTry >= RECONNECT_MS) { lastTry = millis(); connect(); }
        if (!client.connected()) return;
    }
    client.loop();
    if (settings.mqtt_ha && !discoverySent && dehum_state().valid) sendDiscovery();
    uint32_t ch = dehum_changes();
    if (ch != lastChanges || millis() - lastState >= STATE_EVERY_MS) {
        lastChanges = ch;
        if (dehum_state().valid) publishState();
    }
}

bool        mqtt_connected() { return client.connected(); }
const char* mqtt_status()    { return status.c_str(); }
