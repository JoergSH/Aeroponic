#include "entfctrl.h"
#include "config.h"
#include "espnow_protocol.h"
#include <Arduino.h>
#include <EEPROM.h>

EntfConfig entfConfig;
EntfStatus entfStatus = {};

static_assert(sizeof(EntfConfig) <= EEPROM_ENTF_SIZE, "EntfConfig passt nicht in den EEPROM-Block");

static void entfDefaults() {
    entfConfig.modus        = ENTF_MODUS_AUS;
    entfConfig.node_id      = 0;
    entfConfig.fan          = 80;
    entfConfig.vorlauf_min  = 30;
    entfConfig.nachlauf_min = 30;
    entfConfig.min_aus_min  = 5;
    entfConfig.min_an_min   = 5;
    entfConfig.man_on       = 0;
    entfConfig.man_mode     = DEHUM_MODE_SOLL;
    entfConfig.man_soll     = 50;
}

void loadEntfConfig() {
    if (EEPROM.read(EEPROM_ENTF_MAGIC_ADDR) == EEPROM_ENTF_MAGIC_BYTE) {
        EEPROM.get(EEPROM_ENTF_BASE, entfConfig);
        bool bad = entfConfig.modus > ENTF_MODUS_MANUELL || (entfConfig.fan != 40 && entfConfig.fan != 60 && entfConfig.fan != 80) ||
                   entfConfig.vorlauf_min > 120 || entfConfig.nachlauf_min > 120 ||
                   entfConfig.min_aus_min < 1 || entfConfig.min_aus_min > 30 ||
                   entfConfig.min_an_min < 1 || entfConfig.min_an_min > 30 ||
                   entfConfig.man_mode < 1 || entfConfig.man_mode > 4 ||
                   entfConfig.man_soll < 35 || entfConfig.man_soll > 85;
        if (!bad) return;
    }
    entfDefaults();
    saveEntfConfig();
}

void saveEntfConfig() {
    EEPROM.put(EEPROM_ENTF_BASE, entfConfig);
    EEPROM.write(EEPROM_ENTF_MAGIC_ADDR, EEPROM_ENTF_MAGIC_BYTE);
    EEPROM.commit();
}

void entfOnStatus(const uint8_t* p, uint8_t len) {
    if (len < DEHUM_STATUS_LEN) return;
    EntfStatus& s = entfStatus;
    s.has     = true;
    s.last_ms = millis();
    s.flags   = p[1];
    s.mode    = p[2];
    s.fan     = p[3];
    s.soll    = p[4];
    s.ist     = p[5];
    s.temp    = (int16_t)((p[6] << 8) | p[7]) / 10.0f;
    s.err     = p[8];
}
