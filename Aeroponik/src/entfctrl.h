#ifndef ENTFCTRL_H
#define ENTFCTRL_H

#include <stdint.h>
#include <stdbool.h>

// Entfeuchter (seit FW 1.29.0): Comfee MDDF-20DEN7-WF ausserhalb des Zelts (Ansaug- und Abluft-
// schlauch ins Zelt), angebunden ueber einen eigenen ESP-NOW-Node (NODE_TYPE_DEHUM, Projekt
// Entfeuchter/) statt des Midea-WLAN-Dongles. Der Node spricht mit dem Geraet ueber dessen
// serielle Schnittstelle und meldet Status (an/aus, Geraetefeuchte, Temperatur, Fehler).
//
// Betriebsarten:
//   ENTF_MODUS_AUS      nicht vorhanden -- keine Schaltbefehle, keine Meldungen; ein gewaehlter
//                       Node bekommt DEHUM_CMD_FREIGABE (Geraet bleibt wie es ist, kein Notbetrieb)
//   ENTF_MODUS_AUTO     die VPD-Regelung schaltet (vpdState.dehumDemand), zusaetzlich Vorlauf vor
//                       dem Licht-aus; Mindest-An-/Auszeit schont den Kompressor
//   ENTF_MODUS_MANUELL  an/aus, Modus, Luefter, Sollfeuchte von Hand
#define ENTF_MODUS_AUS      0
#define ENTF_MODUS_AUTO     1
#define ENTF_MODUS_MANUELL  2

struct EntfConfig {          // 10 Byte, EEPROM_ENTF_BASE
    uint8_t modus;
    uint8_t node_id;         // 0 = keiner gewaehlt
    uint8_t fan;             // 40/60/80
    uint8_t vorlauf_min;     // so lange vor Beginn des Sonnenuntergangs schon einschalten (0 = aus)
    uint8_t nachlauf_min;    // ... und bis so lange nach Ende des Sonnenuntergangs laufen lassen
    uint8_t min_aus_min;     // Kompressorschutz: Mindest-Auszeit vor dem Wiedereinschalten
    uint8_t min_an_min;      // Mindestlaufzeit
    uint8_t man_on;          // Manuell: an/aus
    uint8_t man_mode;        // Manuell: Modus 1-4 (DEHUM_MODE_*)
    uint8_t man_soll;        // Manuell: Sollfeuchte % (wirkt im Modus 1)
};

struct EntfStatus {          // vom Node gemeldet
    bool     has;            // mind. ein Status empfangen
    uint32_t last_ms;
    uint8_t  flags;          // DEHUM_F_*
    uint8_t  mode, fan, soll, ist, err;
    float    temp;
};

#define ENTF_AUTO_SOLL      35   // Automatik: Geraet laeuft im Dauerbetrieb, Soll nur Rueckfall
#define ENTF_CMD_MS         30000UL   // Lebenszeichen an den Node

extern EntfConfig entfConfig;
extern EntfStatus entfStatus;

void loadEntfConfig();
void saveEntfConfig();
void entfOnStatus(const uint8_t* payload, uint8_t len);   // SUBTYPE_DEHUM_STATUS vom Node

#endif
