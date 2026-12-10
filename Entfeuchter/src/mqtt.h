#ifndef MQTT_H
#define MQTT_H

#include <Arduino.h>

// MQTT (PubSubClient). Basis-Topic <t> = settings.mqtt_topic:
//   <t>/availability     online / offline (retained, Last Will)
//   <t>/state            JSON: on, mode, mode_name, fan, soll, ist, temp, err, uart_ok, source, fallback (retained)
//   <t>/set              JSON: {"on":true,"mode":"dauer","fan":60,"soll":50} (einzelne Felder genuegen)
//   <t>/set/power        ON / OFF
//   <t>/set/mode         sollfeuchte / dauer / smart / trocknen (oder 1..4)
//   <t>/set/fan          niedrig / mittel / hoch (oder 40 / 60 / 80)
//   <t>/set/humidity     35..85
// Befehle wirken nur mit Steuerquelle "Hand / Netzwerk".
// Home Assistant: Autodiscovery unter homeassistant/... (Entfeuchter, Luefter-Auswahl,
// Temperatur, Feuchte, Wasser voll).

void        mqtt_begin();
void        mqtt_loop();
bool        mqtt_connected();
const char* mqtt_status();
void        mqtt_reconfigure();   // nach dem Speichern der Einstellungen neu verbinden

#endif
