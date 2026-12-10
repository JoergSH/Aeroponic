#ifndef MASTERLINK_H
#define MASTERLINK_H

#include <Arduino.h>

// ESP-NOW-Verbindung zur Aeroponik-Steuerung (Node-Typ NODE_TYPE_DEHUM, lib/espnow_common).
// Nur aktiv, wenn die Steuerquelle "Aeroponik-Steuerung" ist (Wechsel = Neustart).
// Der Master schickt CMD_DEHUM_SET mindestens alle 30 s; bleibt er DEHUM_FALLBACK_MS aus,
// regelt der Entfeuchter selbst auf settings.fb_soll (Notbetrieb) -- aber nur, wenn der Master
// vorher schon gesteuert hat. DEHUM_CMD_FREIGABE = Master steuert nicht (Geraet bleibt, wie es ist).

void masterlink_begin();
void masterlink_loop();
bool masterlink_active();       // ESP-NOW laeuft
bool masterlink_online();       // beim Master angemeldet
bool masterlink_paired();
bool masterlink_fallback();     // Notbetrieb
bool masterlink_has_cmd();      // Master steuert gerade
uint8_t masterlink_node_id();
uint8_t masterlink_channel();
void masterlink_unpair();
void masterlink_wifi_channel(uint8_t ch);   // WLAN verbunden: ESP-NOW auf den Router-Kanal setzen
void masterlink_status_changed();           // Status sofort senden
// Ungekoppelt sucht der Node nur MASTERLINK_SEARCH_MS lang nach einer Steuerung (Rundrufe auf allen
// Kanaelen), danach ist Ruhe und ohne WLAN geht der Hotspot an. Ein gekoppelter Node sucht dagegen
// immer weiter (Steuerung kann nach einem Stromausfall spaeter hochfahren).
#define MASTERLINK_SEARCH_MS (2UL * 60UL * 1000UL)
bool masterlink_search_stopped();
void masterlink_search_again();

#endif
