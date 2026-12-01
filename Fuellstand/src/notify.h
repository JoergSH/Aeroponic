#ifndef NOTIFY_H
#define NOTIFY_H

#include <Arduino.h>

// Startet die Sende-Task. Telegram laeuft bewusst in einer eigenen FreeRTOS-Task: ein HTTPS-
// Aufbau dauert gern mehrere Sekunden, und in der Zeit soll die Pumpensteuerung in loop()
// die Schwimmer weiter abfragen koennen.
void notify_begin();

// Reiht eine Telegram-Nachricht ein (nicht blockierend, aus loop() aufrufbar).
void notify(const String& message);

// Sendet sofort und blockierend (nur fuer den Test-Button). Rueckgabe: HTTP-Code bzw. negativ.
int  notify_send_now(const String& message);

#endif
