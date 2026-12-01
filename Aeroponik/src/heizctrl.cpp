#include "heizctrl.h"
#include "config.h"
#include <EEPROM.h>

HeizConfig heizConfig;

static_assert(sizeof(HeizConfig) <= EEPROM_HEIZ_SIZE, "HeizConfig passt nicht in den EEPROM-Block");

void loadHeizConfig() {
    if (EEPROM.read(EEPROM_HEIZ_MAGIC_ADDR) == EEPROM_HEIZ_MAGIC_BYTE) {
        EEPROM.get(EEPROM_HEIZ_BASE, heizConfig);
        bool bad = heizConfig.soll_tag < 50 || heizConfig.soll_tag > 350 ||
                   heizConfig.soll_nacht < 50 || heizConfig.soll_nacht > 350 ||
                   heizConfig.hyst < 1 || heizConfig.hyst > 50 || heizConfig.target_relay_bit > 3;
        if (!bad) return;
    }
    heizConfig.enabled          = false;
    heizConfig.target_node_id   = 0;
    heizConfig.target_relay_bit = 0;
    heizConfig.soll_tag         = HEIZ_SOLL_TAG_DEFAULT;
    heizConfig.soll_nacht       = HEIZ_SOLL_NACHT_DEFAULT;
    heizConfig.hyst             = HEIZ_HYST_DEFAULT;
    saveHeizConfig();
}

void saveHeizConfig() {
    EEPROM.put(EEPROM_HEIZ_BASE, heizConfig);
    EEPROM.write(EEPROM_HEIZ_MAGIC_ADDR, EEPROM_HEIZ_MAGIC_BYTE);
    EEPROM.commit();
}
