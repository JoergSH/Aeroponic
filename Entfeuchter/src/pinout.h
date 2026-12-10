#ifndef PINOUT_H
#define PINOUT_H

// ESP32-C3 Super Mini. Gemieden: GPIO2/8/9 (Strapping, 8 = Onboard-LED, 9 = BOOT-Taster),
// GPIO18/19 (USB), GPIO20/21 (UART0).

// ========== UART zum Entfeuchter (9600 8N1, 5-V-Pegel -> Pegelwandler) ==========
// Antwortet das Geraet nicht, tauscht die Firmware RX/TX probeweise -- die Reihenfolge ist also egal.
#define DEHUM_PIN_A      5   // Standard: RX  (Geraete-TX, Stick-Aufdruck "UART RX")
#define DEHUM_PIN_B      6   // Standard: TX  (Geraete-RX, Stick-Aufdruck "UART TX")

// ========== Steuereingang (Schaltsignal 5-24 V oder 0-10 V) ==========
// Spannungsteiler 100 k (vom Eingang) / 12 k (nach GND) -> 24 V ergeben 2,57 V am ADC.
// Den genauen Teilerfaktor stellt man in der Weboberflaeche ein (Kalibrierung).
#define INPUT_ADC_PIN    3

// ========== Sonstiges ==========
#define BOOT_BUTTON_PIN  9   // 3 s halten: ESP-NOW-Kopplung loesen
#define STATUS_LED_PIN   8   // Onboard, LOW-aktiv

#endif
