#ifndef DEHUM_H
#define DEHUM_H

#include <Arduino.h>

// Midea-Entfeuchter ueber UART (statt des WLAN-Dongles).
//   AA <len> A1 00 00 00 00 00 <proto> <msgType> <payload...> <crc8(payload)> <checksum>
//   len = Bytes nach AA, crc8 = Dallas/Maxim ueber die Payload, checksum = -(Summe ab <len>)
// Statusantwort (Befehl C8), Index im ganzen Rahmen ab AA:
//   [11] Bit0 = an      [12] Modus 1 Sollfeuchte, 2 Dauer, 3 Smart, 4 Trocknen
//   [13] Luefter 40 niedrig / 60 mittel / 80 hoch     [17] Sollfeuchte %
//   [26] Ist-Feuchte %  [27] Temperatur (x-50)/2 °C
//   [31] Fehlercode (38 = Wasser voll/Tank entnommen)
// Einen Kompressor-Status liefert die Antwort nicht (gemessen 07.12.2026).
// Schaltbefehl: Typ 0x02, Payload 25 Byte: [0]=0x48 [1]=an [2]=Modus [3]=Luefter [7]=Sollfeuchte

struct DehumState {
    bool    valid;      // mindestens eine Statusantwort erhalten
    bool    uart_ok;    // Geraet antwortet (letzte Antwort < 30 s)
    bool    on;
    uint8_t mode;
    uint8_t fan;
    uint8_t soll;
    uint8_t ist;        // Feuchte am Geraetesensor %
    float   temp;       // Temperatur am Geraetesensor °C
    uint8_t err;        // Fehlercode, 0 = ok
};

void              dehum_begin();
void              dehum_loop();
const DehumState& dehum_state();

// Sofort an das Geraet senden (Hand-Betrieb, einmalig -- Tasten am Geraet bleiben wirksam)
void dehum_set(bool on, uint8_t mode, uint8_t fan, uint8_t soll);

// Vorgabe setzen und durchsetzen: weicht das Geraet ab (Befehl verloren, jemand hat am Geraet
// gedrueckt), wird hoechstens alle 15 s nachgestellt. Ausgeschaltet zaehlen Modus/Luefter/Soll nicht.
void dehum_want(bool on, uint8_t mode, uint8_t fan, uint8_t soll);
void dehum_release();     // keine Vorgabe mehr durchsetzen
bool dehum_enforcing();

void dehum_query_now();
void dehum_set_raw(bool on);   // Rohdaten auf der seriellen Konsole
bool dehum_raw();
uint32_t dehum_changes();      // zaehlt bei jeder Zustandsaenderung hoch (fuer MQTT/Web)

#endif
