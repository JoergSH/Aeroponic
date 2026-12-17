#include "outputctrl.h"
#include "config.h"
#include <EEPROM.h>

OutputConfig outputConfig;
LichtSteckdoseConfig lichtSteckdoseConfig;

void loadOutputConfig() {
    if (EEPROM.read(EEPROM_OUTPUT_MAGIC_ADDR) == EEPROM_OUTPUT_MAGIC_BYTE) {
        EEPROM.get(EEPROM_OUTPUT_BASE, outputConfig);
        if (outputConfig.light_output > LIGHT_OUTPUT_MAX) outputConfig.light_output = LIGHT_OUTPUT_LICHTX4;
    } else {
        outputConfig.fan_output   = FAN_OUTPUT_MARS;
        outputConfig.light_output = LIGHT_OUTPUT_LICHTX4;
        saveOutputConfig();
    }
    if (EEPROM.read(EEPROM_LICHTSD_MAGIC_ADDR) == EEPROM_LICHTSD_MAGIC_BYTE) {
        EEPROM.get(EEPROM_LICHTSD_BASE, lichtSteckdoseConfig);
        lichtSteckdoseConfig.relay_sel &= 0x0F;
    } else {
        lichtSteckdoseConfig.node_id   = 0;
        lichtSteckdoseConfig.relay_sel = 0x01;
        saveLichtSteckdoseConfig();
    }
}

void saveLichtSteckdoseConfig() {
    EEPROM.put(EEPROM_LICHTSD_BASE, lichtSteckdoseConfig);
    EEPROM.write(EEPROM_LICHTSD_MAGIC_ADDR, EEPROM_LICHTSD_MAGIC_BYTE);
    EEPROM.commit();
}

void saveOutputConfig() {
    EEPROM.put(EEPROM_OUTPUT_BASE, outputConfig);
    EEPROM.write(EEPROM_OUTPUT_MAGIC_ADDR, EEPROM_OUTPUT_MAGIC_BYTE);
    EEPROM.commit();
}
