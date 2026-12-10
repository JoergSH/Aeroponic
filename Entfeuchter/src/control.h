#ifndef CONTROL_H
#define CONTROL_H

#include <Arduino.h>

// Verteilt die Steuerung je nach settings.source (Hand / Aeroponik-Steuerung / Steuereingang),
// zaehlt die Laufzeit und verschickt Stoermeldungen (Telegram).

void control_begin();
void control_loop();

// Handbefehl (Weboberflaeche, HTTP-API, MQTT). Felder < 0 bleiben, wie sie am Geraet sind.
// Rueckgabe: nullptr = ok, sonst Fehlertext (z. B. andere Steuerquelle aktiv).
const char* control_hand(int on, int mode, int fan, int soll);

#endif
