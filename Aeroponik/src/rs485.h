#ifndef RS485_H
#define RS485_H

#include <stdint.h>
#include <stdbool.h>

// Adress-Raum RS485 Bus
// 0x01-0x0E  Mars Hydro Original (MH-AE=2, iHub4=5, iHub10=13, ...)
// 0x20-0x3F  Eigene Sensoren
// 0x40-0x5F  Eigene Aktoren (reserviert)

#define RS485_ADDR_MS2      0x20   // Multisensor2
#define RS485_MS2_REGS      14     // CO2, Temp, Humi, PPFD, 8×Kanal, Gain, Status

#define RS485_ADDR_LICHT    0x40   // Lichtx4 (4× Relais)
#define RS485_REG_MASK      0      // Relaismaske, Bit0-3 = Relais 1-4
#define RS485_LICHT_DIAG_REGS 4    // Maske + Startzaehler + Reset-Grund + Laufzeit (Lichtx4 >= 1.2.0)

#define RS485_ADDR_FAN       6     // MARS Hydro iControl Abluftluefter (fremdes Geraet, feste Adresse)
// Der Luefter-Controller selbst fragt laut verifizierter Original-Spec
// (CLAUDE_CODE_SPEC_RS485_MARS_FAN.md) IMMER Start=0, Count=17 ab (volles Register-Set) --
// andere Lesebereiche wurden nicht getestet/erwartet. RPM/Prozent liegen innerhalb dieses
// 17-Register-Blocks an fester Position.
#define RS485_FAN_REG_RPM    11    // 0-basiert, Ist-Drehzahl
#define RS485_FAN_REG_ENABLE 15    // 0-basiert, Enable/An-Bit -- muss vor einer Leistungsaenderung
                                    // auf 1 gesetzt werden, sonst wird der Leistungswert zwar im
                                    // Register uebernommen, aber nicht physisch ausgefuehrt
                                    // (siehe MARS_Hydro_RE_Notizen.md Abschnitt 5b, Fund 7)
#define RS485_FAN_REG_PERCENT 16   // 0-basiert, Leistung 0-100% (auch Schreibregister FC06)
#define RS485_FAN_READ_COUNT 17    // immer das volle Set ab Register 0 lesen

#define RS485_ADDR_ANALOG     0x50 // 2-Kanal RS485->0-10V Modul (ATO), einmalig per
                                    // Herstellersoftware auf diese Adresse + 9600 Baud
                                    // eingestellt (Werkseinstellung 0x01 / 4800 Baud)
#define RS485_REG_ANALOG_CH1  0    // Kanal 1 (Luefter), Wertebereich 0-4095 (12-bit)
#define RS485_REG_ANALOG_CH2  1    // Kanal 2 (Licht),   Wertebereich 0-4095 (12-bit)

#define RS485_ADDR_LUEFT      0x51 // Lueftermodul (RP2040-Zero, 4x PWM-Zeltluefter + Tacho)
#define RS485_LUEFT_COUNT     4
#define RS485_LUEFT_REG_PWM_BASE 0 // Reg 0-3, FC06 schreiben: PWM-Sollwert 0-100%
#define RS485_LUEFT_REG_RPM_BASE 4 // Reg 4-7, FC03 lesen: Ist-Drehzahl U/min
#define RS485_LUEFT_REG_BOOTID  8 // Reg 8, FC03 lesen: zufaellige Boot-ID -- aendert sie sich
                                  // gegenueber dem letzten Poll, hat der Slave neu gestartet und
                                  // seine PWM-Sollwerte verloren (siehe parse_lueft_read() in
                                  // rs485.cpp), auch wenn der Reset zu kurz war um als
                                  // Bus-Unterbrechung aufzufallen.

struct Rs485SensorData {
    bool     online;
    uint32_t last_update_ms;
    uint16_t co2_ppm;
    float    temp_c;
    float    hum_pct;
    float    ppfd;
    uint8_t  channels[8];
    uint8_t  gain;
    uint8_t  status;
};

// MS2-Status-Byte: Bit0 Klima (Temp/Feuchte) ok, Bit1 AS7341 ok, Bit2 CO2 ungueltig,
// Bit3 CO2 nur Schaetzwert (Multimodul mit AHT21+ENS160 statt SCD41; Bit2/3 setzt nur das
// Multimodul, beim Multisensor sind sie immer 0).
// Temp/Feuchte gueltig: online UND Bit0. Ein Multimodul ohne Klimasensor bedient 0x20 nur
// fuer den Lichtsensor und liefert dort 0 °C / 0 % / 0 ppm.
inline bool ms2_klima_ok(const Rs485SensorData& d) { return d.online && (d.status & 0x01); }
// CO2 gueltig: Klima ok und nicht als ungueltig markiert (AHT21 ohne ENS160, ENS160 waermt auf)
inline bool ms2_co2_ok(const Rs485SensorData& d)   { return ms2_klima_ok(d) && !(d.status & 0x04); }
inline bool ms2_co2_geschaetzt(const Rs485SensorData& d) { return (d.status & 0x08) != 0; }

struct Rs485LichtData {
    bool     online;
    uint8_t  mask;
    uint32_t last_update_ms;
    // Neustart-Diagnose (Register 1-3, ab Lichtx4-FW 1.2.0; diag_ok=false bei aelterer FW)
    bool     diag_ok;
    uint16_t boots;          // Startzaehler des Moduls
    uint16_t reset_reason;   // esp_reset_reason() des letzten Starts
    uint16_t uptime_min;
};

struct Rs485FanData {
    bool     online;
    uint16_t rpm;
    uint8_t  percent;
    uint32_t last_update_ms;
};

struct Rs485AnalogData {
    bool     online;
    uint16_t ch1_raw;   // 0-4095, zuletzt am Geraet bestaetigter Wert Kanal 1 (Luefter)
    uint16_t ch2_raw;   // 0-4095, Kanal 2 (Licht)
    uint32_t last_update_ms;
};

struct Rs485LueftData {
    bool     online;
    uint16_t rpm[RS485_LUEFT_COUNT];       // zuletzt gelesene Ist-Drehzahl je Kanal
    uint8_t  percent[RS485_LUEFT_COUNT];   // zuletzt bestaetigter PWM-Sollwert je Kanal
    uint32_t last_update_ms;
};

void setupRS485();
void loopRS485();

const Rs485SensorData& rs485_get_ms2();
// MS2 alle 5 s statt alle 15 s abfragen (Lampen-Kennlinie, siehe loopLichtKalib() in main.cpp)
void rs485_set_ms2_fast_poll(bool fast);
// Liefert MS2-Abfragen und davon unbeantwortete (Timeouts) seit dem letzten Aufruf und setzt
// beide Zaehler zurueck (eine Log-Zeile = ein Aufruf, siehe main.cpp).
void rs485_take_ms2_stats(uint16_t& polls, uint16_t& timeouts);

// Setzt die Relaismaske am Lichtx4 (nicht-blockierend, wird beim naechsten
// freien Bus-Slot per Modbus FC06 gesendet).
bool rs485_set_licht_mask(uint8_t mask);
const Rs485LichtData& rs485_get_licht();

// Setzt die Luefterleistung (0-100%) am MARS-Hydro-Luefter (Adresse 6, FC06
// Register 0x10). Nicht-blockierend, siehe rs485_set_licht_mask().
bool rs485_set_fan_percent(uint8_t percent);
const Rs485FanData& rs485_get_fan();

// Setzt Kanal 1/2 (0-4095) am Analog-Ausgangsmodul. Nicht-blockierend, siehe
// rs485_set_licht_mask().
bool rs485_set_analog_ch1(uint16_t value);
bool rs485_set_analog_ch2(uint16_t value);
const Rs485AnalogData& rs485_get_analog();

// Setzt den PWM-Sollwert (0-100%) eines Zeltluefter-Kanals (0-3) am Lueftermodul.
// Nicht-blockierend, siehe rs485_set_licht_mask().
bool rs485_set_lueft_percent(uint8_t channel, uint8_t percent);
const Rs485LueftData& rs485_get_lueft();

// Schaltet das Pollen einzelner RS485-Geraete ab/an (Standard: alle an). Wird von
// main.cpp anhand der Geraete-Auswahl (outputctrl.h) gesetzt, damit nicht angeschlossene
// Hardware nicht sinnlos abgefragt wird. Ausstehende Schreibbefehle sind davon unabhaengig.
void rs485_set_licht_polling(bool enabled);
void rs485_set_fan_polling(bool enabled);
void rs485_set_analog_polling(bool enabled);
void rs485_set_lueft_polling(bool enabled);
// Wird die Adresse aktuell gepollt? (MS2 0x20 und Lueftermodul 0x51 immer; fuer den Offline-Alarm)
bool rs485_is_polled(uint8_t addr);

// Diagnose: probiert eine einzelne Adresse direkt (FC03, blockierend, kurzer Timeout) --
// umgeht die normale Poll-Zustandsmaschine bewusst, fuer Adress-/Baudraten-Scans bei
// Verdacht auf eine verschobene/zurueckgesetzte Geraeteadresse (siehe handleApiRs485ScanFan()
// in main.cpp). Rueckgabe: Anzahl empfangener Bytes (0 = keine Antwort).
uint8_t rs485_probe_fc03(uint8_t addr, uint16_t start, uint16_t count, uint8_t* out_buf, uint8_t max_len);

// ========== Firmware-Update eines RS485-Slaves (Multimodul 0x51, Lichtx4 0x40) ==========
// Eigener Funktionscode 0x41, Protokoll siehe Multimodul/src/fw_update.h bzw.
// Lichtx4/src/fw_update.h (identisch). Waehrend eines
// Updates pausiert das normale Polling komplett (nur eine Anfrage gleichzeitig auf dem Bus);
// danach startet der Slave neu, der Master fragt die neue Version ab und synchronisiert die
// Sollwerte ueber die Boot-ID wie nach jedem Slave-Neustart.
enum Rs485OtaState {
    RS485_OTA_IDLE = 0,
    RS485_OTA_VERSION,      // nur Versionsabfrage (rs485_ota_query_version)
    RS485_OTA_INFO,         // Version vor dem Update abfragen
    RS485_OTA_BEGIN,
    RS485_OTA_DATA,
    RS485_OTA_END,
    RS485_OTA_REBOOT_WAIT,  // Slave startet neu, Bootloader kopiert das Image
    RS485_OTA_DONE,
    RS485_OTA_ERROR
};

struct Rs485OtaStatus {
    Rs485OtaState state;
    uint8_t  addr;            // Ziel-Slave des laufenden/letzten Vorgangs
    uint32_t sent;            // bestaetigte Bytes
    uint32_t total;
    bool     version_valid;
    uint32_t version;         // zuletzt gemeldete Version (major<<16 | minor<<8 | patch)
    uint32_t version_before;  // Version vor dem Update (0 = unbekannt)
    char     error[80];
};

// Startet das Update. `image` muss bis zum Ende (DONE/ERROR) gueltig bleiben. Rueckgabe false,
// wenn schon ein Update laeuft.
bool rs485_ota_start(uint8_t addr, const uint8_t* image, uint32_t size, const uint8_t md5[16]);
// Fragt nur die aktuelle Firmware-Version des Slaves ab (asynchron, Ergebnis in rs485_ota_status()).
void rs485_ota_query_version(uint8_t addr);
void rs485_ota_abort();
bool rs485_ota_busy();
const Rs485OtaStatus& rs485_ota_status();

#endif
