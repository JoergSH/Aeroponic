#ifndef INPUT_H
#define INPUT_H

#include <Arduino.h>

// Steuereingang: Spannung ueber Teiler an INPUT_ADC_PIN, gemittelt (~0,5 s).
// Wertet je nach Einstellung als Schaltsignal oder 0-10 V aus und liefert die Vorgabe fuer
// den Entfeuchter. Zustandswechsel muessen 2 s stabil anstehen.
struct InputWish {
    bool    on;
    uint8_t mode;
    uint8_t fan;
    uint8_t soll;
};

void      input_begin();
void      input_loop();
uint32_t  input_mv();          // gemittelte Eingangsspannung in mV (nach Teiler-Umrechnung)
InputWish input_wish();        // aktuelle Vorgabe laut Einstellungen

#endif
