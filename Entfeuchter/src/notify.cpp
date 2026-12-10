#include "notify.h"
#include "config.h"
#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>

#define QUEUE_LEN 6
#define NOTIFY_MAX_ATTEMPTS 5   // je Nachricht, danach verwerfen

static String            queue[QUEUE_LEN];
static uint8_t           qHead = 0, qCount = 0;
static SemaphoreHandle_t qMutex = nullptr;
static SemaphoreHandle_t sendMutex = nullptr;   // Task und Test-Button nicht gleichzeitig senden

// URL-Encoding fuer den Nachrichtentext (Telegram-API als HTTPS-GET, wie beim Aeroponik-Master).
static String urlEncode(const String& s) {
    String out;
    const char* hex = "0123456789ABCDEF";
    for (size_t i = 0; i < s.length(); i++) {
        uint8_t c = (uint8_t)s[i];
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out += (char)c;
        } else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 0x0F];
        }
    }
    return out;
}

int notify_send_now(const String& message) {
    if (strlen(settings.telegram_token) == 0 || strlen(settings.telegram_chat_id) == 0) return -100;
    if (WiFi.status() != WL_CONNECTED) return -101;

    xSemaphoreTake(sendMutex, portMAX_DELAY);
    WiFiClientSecure client;
    client.setInsecure();   // kein Zertifikats-Pinning, wie beim Aeroponik-Master
    HTTPClient http;
    String url = "https://api.telegram.org/bot" + String(settings.telegram_token) +
                 "/sendMessage?chat_id=" + String(settings.telegram_chat_id) +
                 "&text=" + urlEncode("💧 " + String(settings.name) + ": " + message);
    http.begin(client, url);
    http.setTimeout(8000);
    int code = http.GET();
    if (code != HTTP_CODE_OK)
        Serial.printf("[Telegram] Fehler %d: %s\n", code,
                      code > 0 ? http.getString().c_str() : http.errorToString(code).c_str());
    else
        Serial.printf("[Telegram] gesendet: %s\n", message.c_str());
    http.end();
    xSemaphoreGive(sendMutex);
    return code;
}

void notify(const String& message) {
    Serial.printf("[Notify] %s\n", message.c_str());
    if (!settings.telegram_enabled) return;
    xSemaphoreTake(qMutex, portMAX_DELAY);
    if (qCount == QUEUE_LEN) {        // voll: aelteste verwerfen
        qHead = (qHead + 1) % QUEUE_LEN;
        qCount--;
    }
    queue[(qHead + qCount) % QUEUE_LEN] = message;
    qCount++;
    xSemaphoreGive(qMutex);
}

static void notifyTask(void*) {
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000));
        if (WiFi.status() != WL_CONNECTED) continue;   // Nachrichten bleiben in der Warteschlange

        String msg;
        xSemaphoreTake(qMutex, portMAX_DELAY);
        if (qCount > 0) msg = queue[qHead];
        xSemaphoreGive(qMutex);
        if (msg.isEmpty()) continue;

        static uint8_t attempts = 0;
        int code = notify_send_now(msg);
        attempts++;
        // Verwerfen bei: Erfolg oder dauerhaftem Fehler (z.B. falscher Token -> 401/404, keine
        // Zugangsdaten); Fehler NACH dem Absenden (Verbindung waehrend der Antwort verloren,
        // Lese-Timeout) -- Telegram hat die Nachricht dann meist schon zugestellt, ein erneuter
        // Versuch schickt sie doppelt (so am 05.11.2026 stundenlang dieselbe Zyklus-Meldung);
        // und spaetestens nach NOTIFY_MAX_ATTEMPTS Versuchen. Sonst (keine Verbindung zum
        // Server) beim naechsten Durchlauf erneut versuchen.
        bool sentButNoAnswer = (code == HTTPC_ERROR_CONNECTION_LOST || code == HTTPC_ERROR_READ_TIMEOUT);
        if (code > 0 || code == -100 || sentButNoAnswer || attempts >= NOTIFY_MAX_ATTEMPTS) {
            if (code <= 0 && code != -100)
                Serial.printf("[Telegram] Nachricht nach %u Versuch(en) verworfen (Fehler %d)\n", attempts, code);
            attempts = 0;
            xSemaphoreTake(qMutex, portMAX_DELAY);
            if (qCount > 0 && queue[qHead] == msg) {   // nicht inzwischen per Ueberlauf verdraengt
                queue[qHead] = "";
                qHead = (qHead + 1) % QUEUE_LEN;
                qCount--;
            }
            xSemaphoreGive(qMutex);
        } else {
            vTaskDelay(pdMS_TO_TICKS(10000));
        }
    }
}

void notify_begin() {
    qMutex    = xSemaphoreCreateMutex();
    sendMutex = xSemaphoreCreateMutex();
    // HTTPS/TLS braucht reichlich Stack
    xTaskCreate(notifyTask, "notify", 8192, nullptr, 1, nullptr);
}
