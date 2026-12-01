#ifndef PINOUT_H
#define PINOUT_H

// ESP32-C3 Super Mini. Gemieden: GPIO2/8/9 (Strapping, 8 = Onboard-LED), GPIO18/19 (USB),
// GPIO20/21 (UART0).

// ========== Schwimmerschalter (Reed-Kontakt gegen GND, interner Pull-up) ==========
// Ob "Kontakt geschlossen" Wasser oder kein Wasser bedeutet, haengt von der Einbaulage des
// Schwimmers ab -- deshalb in der Weboberflaeche je Schalter invertierbar.
#define FLOAT_MIN_PIN   4   // unterer Schwimmer: Pumpe laeuft, bis er frei wird
#define FLOAT_MAX_PIN   5   // oberer Schwimmer: startet das Abpumpen

// ========== DRV8871 (Pumpe, eine Drehrichtung) ==========
// IN1 = PWM (Sanftanlauf), IN2 = LOW -> vorwaerts; beide LOW = aus (Leerlauf/coast).
// Bewusst NICHT GPIO4-7: das sind die JTAG-Pins mit Pull-ups nach dem Reset -- die Pumpe lief
// beim Booten jedes Mal kurz an (urspruengliche Belegung 6/7). GPIO3/10 bleiben beim Booten ruhig.
#define PUMP_IN1_PIN    3
#define PUMP_IN2_PIN    10

// ========== Status-LED (Onboard, LOW-aktiv) ==========
#define STATUS_LED_PIN  8

#endif
