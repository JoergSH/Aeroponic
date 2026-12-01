#ifndef MASTERLINK_H
#define MASTERLINK_H

#include <stdint.h>

// Meldet jeden Pumpzyklus per WLAN an die Aeroponik-Steuerung (POST http://<master>/api/ruecklauf),
// die ihn in Ruecklauf.csv schreibt und in der Auswertung anzeigt. Nicht zugestellte Meldungen
// bleiben in einer kleinen Warteschlange (RAM) und werden jede Minute erneut versucht -- im
// eigenen Log des Moduls steht der Zyklus ohnehin.

void        masterlink_begin();
void        masterlink_loop(bool pumpIdle);    // sendet nur, wenn die Pumpe steht (HTTP blockiert kurz)
void        masterlink_queue(const char* start, uint32_t dur_s, uint32_t to_min_s, const char* kind, uint32_t volume_ml);
const char* masterlink_host();                 // "" = aus
void        masterlink_set_host(const char* host);
const char* masterlink_status();               // letzter Sendeversuch, fuer die Weboberflaeche
uint8_t     masterlink_pending();

#endif
