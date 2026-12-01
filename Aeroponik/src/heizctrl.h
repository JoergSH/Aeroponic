#ifndef HEIZCTRL_H
#define HEIZCTRL_H

#include <stdint.h>
#include <stdbool.h>

// Zeltheizung (seit FW 1.27.0): schaltet einen Ausgang eines ESP-NOW-Steckdosen-Nodes nach der
// Zelttemperatur (RS485-Multisensor). Eigene Solltemperatur fuer Licht an / Licht aus; die
// Obergrenze ist "Temperatur max" der VPD-Regelung (vpdConfig.temp_max) -- ab dort faehrt die
// VPD-Regelung den Abluftluefter hoch, die Heizung bleibt daher immer HEIZ_ABSTAND_MAX_10 darunter.
//   Temperatur <= Soll - Hysterese -> EIN,  Temperatur >= Soll -> AUS,  dazwischen halten.
struct HeizConfig {
    bool     enabled;
    uint8_t  target_node_id;    // ESP-NOW Steckdosen-Node (0 = keiner ausgewählt)
    uint8_t  target_relay_bit;  // 0-3, Bit-Position in der Relaismaske des Ziel-Nodes
    int16_t  soll_tag;          // Zehntel °C, bei Licht an
    int16_t  soll_nacht;        // Zehntel °C, bei Licht aus
    uint8_t  hyst;              // Zehntel °C
};

#define HEIZ_SOLL_TAG_DEFAULT     220   // 22,0 °C
#define HEIZ_SOLL_NACHT_DEFAULT   190   // 19,0 °C
#define HEIZ_HYST_DEFAULT           5   // 0,5 °C
#define HEIZ_ABSTAND_MAX_10         5   // Soll hoechstens 0,5 °C unter VPD-"Temperatur max"
#define HEIZ_MIN_AUS_MS         60000UL // Mindest-Auszeit vor dem Wiedereinschalten (schont Relais/
                                        // Heizung); Abschalten geht immer sofort

extern HeizConfig heizConfig;

void loadHeizConfig();
void saveHeizConfig();

#endif
