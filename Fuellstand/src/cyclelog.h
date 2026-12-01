#ifndef CYCLELOG_H
#define CYCLELOG_H

#include <stdint.h>
#include <time.h>

// Pumpzyklus-Log (LittleFS, CSV). Eine Zeile pro Zyklus:
//   Start (lokale Zeit);Dauer_s;BisMIN_s;Art;Volumen_ml
//   Art: auto | manuell | stopp (von Hand abgebrochen) | alarm (Zeitueberschreitung, abgeschaltet)
//   BisMIN_s: Pumpzeit, bis der untere Schwimmer frei war (ohne Nachlauf)
//   Volumen_ml: eingestelltes Volumen zwischen MIN und MAX (nur bei vollstaendigen Zyklen)
// Uhrzeit per NTP; ohne gueltige Uhrzeit steht "unbekannt (Laufzeit Xs)" in der Zeile.
// Ab LOG_MAX_BYTES wird die Datei zu /log_alt.csv (die vorige alte wird geloescht).

void        cyclelog_begin();            // LittleFS mounten, NTP konfigurieren
bool        cyclelog_time_valid();
time_t      cyclelog_now();              // 0, solange keine Uhrzeit
void        cyclelog_add(time_t start, uint32_t dur_s, uint32_t to_min_s, const char* kind, uint32_t volume_ml);
void        cyclelog_clear();
size_t      cyclelog_size();             // beide Dateien zusammen
const char* cyclelog_file();             // aktuelle Datei
const char* cyclelog_old_file();         // vorherige (kann fehlen)

uint32_t    cyclelog_volume_ml();        // Volumen zwischen MIN und MAX (0 = nicht eingestellt)
void        cyclelog_set_volume_ml(uint32_t ml);

#endif
