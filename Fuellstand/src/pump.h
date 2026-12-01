#ifndef PUMP_H
#define PUMP_H

#include <stdint.h>
#include <stdbool.h>

// Ablauf (Abpumpen):
//   IDLE      -- Pumpe aus. Meldet der obere Schwimmer (MAX) Wasser und ist die Automatik an,
//                beginnt ein Zyklus.
//   PUMPING   -- Pumpe laeuft, bis der untere Schwimmer (MIN) kein Wasser mehr meldet.
//                Dauert das laenger als alarm_min -> Telegram (und optional Abschalten).
//   NACHLAUF  -- Pumpe laeuft noch nachlauf_s weiter, dann aus. Steigt das Wasser in der Zeit
//                wieder ueber MIN, geht es zurueck nach PUMPING (selber Zyklus).
//   LOCKED    -- nach Zeitueberschreitung abgeschaltet (stop_on_alarm), bis in der
//                Weboberflaeche quittiert wird -- verhindert wiederholten Trockenlauf.
enum PumpState { PS_IDLE = 0, PS_PUMPING, PS_NACHLAUF, PS_LOCKED };

void pump_begin();
void pump_loop();

void pump_manual_start();   // startet einen Zyklus auch bei ausgeschalteter Automatik
void pump_manual_stop();    // sofort aus (Zyklus zaehlt nicht als abgeschlossen)
void pump_ack_alarm();      // LOCKED -> IDLE
void pump_force_off();      // sofort aus, ohne Rampe (vor blockierenden Vorgaengen wie dem Firmware-Update)

PumpState   pump_state();
const char* pump_state_name();
bool        float_min_wet();       // entprellt: Wasser am unteren Schwimmer
bool        float_max_wet();       // entprellt: Wasser am oberen Schwimmer
bool        float_fault();         // MAX nass, MIN trocken -> Schwimmer/Verkabelung pruefen
bool        float_min_closed();    // roh, unentprellt, ohne Invertierung: Reed-Kontakt geschlossen
bool        float_max_closed();
uint8_t     pump_duty_pct();       // aktuelle PWM in %
uint32_t    pump_cycle_runtime_s(); // Laufzeit des laufenden Zyklus

#endif
