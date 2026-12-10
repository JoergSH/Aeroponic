#ifndef CONFIG_H
#define CONFIG_H

#include <stdint.h>
#include <stdbool.h>

#define FW_VERSION "2.1.0"

// Hotspot zum Einrichten, wenn kein WLAN gespeichert ist oder der Router nicht erreichbar ist
#define AP_SSID      "Entfeuchter-Setup"
#define AP_PASSWORD  "12345678"
#define HOSTNAME     "entfeuchter"     // -> http://entfeuchter.local

// ========== Steuerquelle: wer sagt dem Entfeuchter, was er tun soll ==========
enum ControlSource : uint8_t {
    SRC_HAND   = 0,   // Weboberflaeche, HTTP-API, MQTT/Home Assistant, Tasten am Geraet
    SRC_MASTER = 1,   // Aeroponik-Steuerung per ESP-NOW
    SRC_INPUT  = 2,   // Steuereingang (Schaltsignal oder 0-10 V)
};

enum InputMode : uint8_t {
    IN_SWITCH = 0,    // Spannung da = an (USB-Netzteil an geschalteter Steckdose, 12/24 V, Kontakt)
    IN_ANALOG = 1,    // 0-10 V stufenlos
};

enum AnalogTarget : uint8_t {
    AT_HUMIDITY = 0,  // 1-10 V -> Sollfeuchte (Geraet regelt selbst)
    AT_FAN      = 1,  // 1-10 V -> Luefterstufe im Dauerbetrieb
};

// Geraetemodi (Midea): 1 Sollfeuchte, 2 Dauerbetrieb, 3 Smart, 4 Trocknen
#define MODE_SOLL   1
#define MODE_DAUER  2
#define MODE_SMART  3
#define MODE_DRY    4

// ========== Einstellungen (Weboberflaeche, im Flash gespeichert) ==========
struct Settings {
    uint8_t  source;               // ControlSource
    // Steuereingang
    uint8_t  in_mode;              // InputMode
    uint16_t in_on_mv;             // Schaltsignal: ab dieser Eingangsspannung an
    uint16_t in_off_mv;            // ... unter dieser wieder aus (Hysterese)
    uint8_t  in_dev_mode;          // Schaltsignal: Geraetemodus bei "an"
    uint8_t  in_soll;              // Schaltsignal: Sollfeuchte, falls Modus Sollfeuchte
    uint8_t  in_fan;               // Luefterstufe 40/60/80 (Schaltsignal, Analog->Sollfeuchte)
    uint8_t  in_target;            // AnalogTarget
    uint8_t  in_soll_10v;          // Analog: Sollfeuchte bei 10 V (trockenste Stufe)
    uint8_t  in_soll_1v;           // Analog: Sollfeuchte bei 1 V
    uint16_t in_scale_x1000;       // Teilerfaktor * 1000 (Eingangsspannung = ADC-Spannung * Faktor)
    // Aeroponik-Steuerung
    uint8_t  fb_soll;              // Notbetrieb ohne Master: eigene Regelung auf diese Feuchte
    // MQTT
    bool     mqtt_enabled;
    char     mqtt_host[64];
    uint16_t mqtt_port;
    char     mqtt_user[32];
    char     mqtt_pass[64];
    char     mqtt_topic[32];       // Basis-Topic
    bool     mqtt_ha;              // Home-Assistant-Autodiscovery
    // Telegram
    bool     telegram_enabled;
    char     telegram_token[64];
    char     telegram_chat_id[24];
    char     name[24];             // Geraetename in Meldungen / Home Assistant
};

// ========== Statistik (im Flash, bleibt ueber Neustarts erhalten) ==========
struct Stats {
    uint32_t runtime_s;            // Laufzeit gesamt (Geraet an)
    uint32_t full_count;           // wie oft "Wasser voll" (Fehler 38) gemeldet wurde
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

uint8_t loadTxLevel();
void    saveTxLevel(uint8_t level);

const char* modeName(uint8_t mode);
const char* sourceName(uint8_t src);
uint8_t     normFan(int fan);   // auf 40/60/80 runden

#endif
