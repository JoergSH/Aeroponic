#ifndef CONFIG_H
#define CONFIG_H

#include <IPAddress.h>
#include "pinout.h"

// ========== Firmware-Version ==========
// Bei jeder Änderung hochzählen — wird im Webinterface unter System angezeigt,
// damit erkennbar ist ob ein Upload tatsächlich angekommen ist.
#define FW_VERSION "1.30.0"

// ========== WiFi Konfiguration ==========
// SSID/Passwort des Heim-WLANs liegen NICHT mehr im Quellcode — siehe wifictrl.h.
// Sie werden über das Webinterface (Konfiguration → WLAN) gesetzt und im EEPROM
// gespeichert. Bei leerem/falschem WLAN startet der Master automatisch als AP
// (siehe unten), über den die Zugangsdaten dann gesetzt werden können.

// Access Point Konfiguration
extern const char* AP_SSID;
extern const char* AP_PASSWORD;
extern const IPAddress AP_IP;
extern const IPAddress AP_GATEWAY;
extern const IPAddress AP_SUBNET;
extern bool USE_ACCESS_POINT;

// ========== Tank Geometrie (Kegelstumpf) ==========
#define TANK_HOEHE_MM          370   // Physikalische Gesamthöhe in mm
#define TANK_RADIUS_UNTEN_MM   160   // Radius Boden (Ø320 / 2)
#define TANK_RADIUS_OBEN_MM    180   // Radius oben (Ø360 / 2)

// ========== Ultraschall Sensor Kalibrierung ==========
#define SENSOR_LEER_ABSTAND_MM 420   // Abstand Sensor→Tankboden bei LEEREM Tank — nach Montage anpassen!
#define SENSOR_MIN_MM          50   // Mindestreichweite — Werte darunter = Tank voll
#define SENSOR_MAX_MM         2000   // Maximalreichweite — Werte darüber = ungültig
#define SENSOR_OFFSET_MM        20   // Kalibrierungsoffset (gemessen 23cm bei echten 25cm)

// ========== Ventilsteuerung Defaults ==========
#define VENTIL_OEFFNUNG_DEFAULT_S   5    // Öffnungszeit Düsen in Sekunden
#define VENTIL_PAUSE_DEFAULT_MIN    5    // Pausenzeit in Minuten

// ========== Umwälzpumpe Defaults (Vorratsbehälter-Zirkulation) ==========
#define UMWAELZ_AKTIV_DEFAULT       false
#define UMWAELZ_LAUFZEIT_DEFAULT_S      30   // Sekunden pro Lauf-Zyklus
#define UMWAELZ_PAUSE_DEFAULT_MIN       30   // Minuten Pause zwischen den Zyklen

// ========== Lueftermodul Defaults (Zeltluefter, Arctic PWM, 600-3000 U/min) ==========
#define LUEFTMODUL_MONITOR_TOL_DEFAULT   30   // % grosszuegige Toleranz um den Erwartungswert

// ========== WhatsApp-Benachrichtigung Defaults (CallMeBot) ==========
#define NOTIFY_FEUCHTE_MIN_DEFAULT       40   // %rH
#define NOTIFY_FEUCHTE_MAX_DEFAULT       80   // %rH
#define NOTIFY_TEMPERATUR_MIN_DEFAULT    15   // °C
#define NOTIFY_TEMPERATUR_MAX_DEFAULT    32   // °C
#define NOTIFY_TANK_MIN_PROZENT_DEFAULT  15   // %

// ========== EEPROM Konfiguration ==========
// Adressen:
//  0–3:   Magic Number (Ventilkonfig)
//  4–18:  Behälter 1–3 (je 5 Bytes: oeffnung_s + pause_min + aktiv + reserved×2)
//  19–20: frei (ehemals Ruecklauf-Vorlauf, entfallen 11/2026 -- Rueckleitung ist ein Kugelhahn)
//  21–23: frei
//  24–37: TankConfig (7 × 2 Bytes = 14 Bytes)
//  38:    Tank Magic Byte
//  54:    CO2-Steuerung Magic Byte
//  55–62: Co2Config (8 Bytes)
//  63:    Luefter-Steuerung Magic Byte
//  64–73: FanConfig (10 Bytes)
//  74:    WLAN-Konfiguration Magic Byte
//  75–172: WifiConfig (ssid[33] + password[65] = 98 Bytes)
//  173:    Ausgangs-Konfiguration Magic Byte
//  174–175: OutputConfig (2 Bytes)
//  176:    Licht-Steckdose Magic Byte (bis 1.29.x DWC-Timer, Magic 0x3A)
//  177–178: LichtSteckdoseConfig (2 Bytes)
//  179–186: frei (ehemals DWC-Timer)
//  187:    Ventil-"Gleiche Zeiten" Magic Byte
//  188:    Ventil-"Gleiche Zeiten" Wert (1 Byte)
//  189–190: frei (ehemals Zeltlüfter, entfallen mit dem SMD-Board)
//  191:    Gehäuselüfter Magic Byte
//  192–195: GehaeuseFanConfig (4 Bytes)
//  196:    DS18B20-Rollenzuordnung Magic Byte
//  197–223: Ds18b20Config (27 Bytes)
//  224:    Ventil-Dunkelphase Magic Byte (Werte selbst in den Behälter-Reserve-Bytes 3/4)
//  225:    Umwälzpumpe Magic Byte
//  226–228: UmwaelzConfig (3 Bytes: aktiv + laufzeit_s + pausenzeit_min)
//  229:    frei
//  230:    WhatsApp-Benachrichtigung Magic Byte
//  231–275: NotifyConfig (45 Bytes: global_enabled + phone[20] + apikey[12] + 6 Alarm-
//           Aktivierungen [inkl. Lueftermodul] + je min/max fuer Feuchte/Temperatur/Tank)
//  276:    Lueftermodul (Zeltluefter) Magic Byte
//  277–284: LueftmodulConfig (8 Bytes)
#define EEPROM_SIZE             640   // 570 -> 600 (11/2026): Behaelter 4; 600 -> 640 (1.23.0): Mengendosierung; vorhandene Daten bleiben erhalten
#define EEPROM_MAGIC_ADDR        0
#define EEPROM_MAGIC_NUMBER      0xAE4013AC
#define EEPROM_BEHAELTER_BASE    4    // je 5 Bytes pro Behälter (1-3; Behälter 4 siehe unten)
#define EEPROM_TANK_BASE        24
#define EEPROM_TANK_MAGIC_ADDR  38
#define EEPROM_TANK_MAGIC_BYTE  0xB7
//  39:    Scheduler Magic Byte
//  40–53: LightScheduleConfig (14 Bytes)
#define EEPROM_SCHED_MAGIC_ADDR 39
#define EEPROM_SCHED_MAGIC_BYTE 0xD5   // geändert: PWM→SSR Struct-Änderung
#define EEPROM_SCHED_BASE       40
#define EEPROM_CO2_MAGIC_ADDR   54
#define EEPROM_CO2_MAGIC_BYTE   0x7C
#define EEPROM_CO2_BASE         55
#define EEPROM_FAN_MAGIC_ADDR   63
#define EEPROM_FAN_MAGIC_BYTE   0x92   // geändert: temp_mode/temp_cap_diff ergänzt
#define EEPROM_FAN_BASE         64
#define EEPROM_WIFI_MAGIC_ADDR  74
#define EEPROM_WIFI_MAGIC_BYTE  0x4E
#define EEPROM_WIFI_BASE        75
//  173:    Ausgangs-Konfiguration Magic Byte (Licht/Luefter: Lichtx4/MARS vs. Analogmodul)
//  174–175: OutputConfig (2 Bytes), 176–178 Licht-Steckdose (siehe unten)
#define EEPROM_OUTPUT_MAGIC_ADDR 173
#define EEPROM_OUTPUT_MAGIC_BYTE 0x61
#define EEPROM_OUTPUT_BASE       174

// Lichtausgang Steckdosen-Node (Node + gewaehlte Ausgaenge), siehe outputctrl.h. Belegt den Platz
// des entfallenen DWC-Timers (bis 1.29.x, Magic 0x3A) -- neues Magic, alte Daten werden ignoriert.
#define EEPROM_LICHTSD_MAGIC_ADDR 176
#define EEPROM_LICHTSD_MAGIC_BYTE 0x7B
#define EEPROM_LICHTSD_BASE       177

// Ventile: "Gleiche Zeiten fuer alle" Batch-Modus — eigener Magic-Bereich, weil das Feld
// nachtraeglich zum urspruenglichen Ventilkonfig-Layout (Magic bei EEPROM_MAGIC_ADDR)
// dazukam und sonst bei Bestandsinstallationen ungueltige Alt-Daten gelesen wuerden.
#define EEPROM_VENTIL_GLEICH_MAGIC_ADDR 187
#define EEPROM_VENTIL_GLEICH_MAGIC_BYTE 0x5C
#define EEPROM_VENTIL_GLEICH_ADDR       188

// Ventile: Dunkelphase-Zeiten je Behaelter (oeffnungszeit_s_dunkel/pausenzeit_min_dunkel)
// -- liegen in den ohnehin reservierten Bytes 3/4 jedes 5-Byte-Behaelter-Blocks (siehe
// EEPROM_BEHAELTER_BASE), aber mit eigenem Magic-Byte, damit bei Bestandsinstallationen
// nicht versehentlich Alt-Reserve-Bytes als Zeiten interpretiert werden.
#define EEPROM_VENTIL_DUNKEL_MAGIC_ADDR 224
#define EEPROM_VENTIL_DUNKEL_MAGIC_BYTE 0x6F

// Umwälzpumpe (Vorratsbehälter-Zirkulation): automatischer Lauf-/Pausenzyklus, aktiv sobald
// irgendein Behälter aktiviert ist (siehe loopVentile() in valves.cpp). Ersetzt den
// fruexeren rein manuellen Zeltlüfter-Schalter auf demselben GPIO (siehe pinout.h) — eigener
// Adressbereich in bisher ungenutzten Reserve-Bytes, damit alte Zeltlüfter-Werte nicht
// versehentlich als neue Konfiguration gelesen werden.
#define EEPROM_UMWAELZ_MAGIC_ADDR       225
#define EEPROM_UMWAELZ_MAGIC_BYTE       0x2F
#define EEPROM_UMWAELZ_BASE             226   // 3 Bytes: aktiv + laufzeit_s + pausenzeit_min

// WhatsApp-Benachrichtigungen (CallMeBot) — Zugangsdaten + generelle und je Alarmtyp
// einzeln abschaltbare Aktivierung, siehe notify.h. Magic-Byte geaendert (0x9A -> 0x9B), da
// mit dem Lueftermodul-Alarm ein weiteres Aktivierungs-Bit dazugekommen ist.
#define EEPROM_NOTIFY_MAGIC_ADDR        230
#define EEPROM_NOTIFY_MAGIC_BYTE        0x9B
#define EEPROM_NOTIFY_BASE              231   // 45 Bytes, siehe NotifyConfig in notify.h

// Lueftermodul (Zeltluefter, RS485-Adresse 0x51): PWM-Sollwerte + Drehzahlueberwachung,
// siehe lueftmodul.h.
#define EEPROM_LUEFTMODUL_MAGIC_ADDR    276
#define EEPROM_LUEFTMODUL_MAGIC_BYTE    0x5E
#define EEPROM_LUEFTMODUL_BASE          277   // 8 Bytes, siehe LueftmodulConfig in lueftmodul.h

// Tanksensor-Typ (Ultraschall/Drucksensor) + Drucksensor-Kalibrierung, siehe TankSensorConfig
// in tank.h. Eigener Block ans Ende angehaengt statt in TankConfig integriert, damit die
// bestehenden Adressen ab EEPROM_SCHED_MAGIC_ADDR (39) nicht verschoben werden muessen.
#define EEPROM_TANKSENSOR_MAGIC_ADDR    285
#define EEPROM_TANKSENSOR_MAGIC_BYTE    0x9A
#define EEPROM_TANKSENSOR_BASE          286   // 9 Bytes, siehe TankSensorConfig in tank.h

// Luftbefeuchtung-Steuerung — eigener Block, gleiches Muster wie CO2 (siehe humidctrl.h/.cpp)
#define EEPROM_HUMID_MAGIC_ADDR         296
#define EEPROM_HUMID_MAGIC_BYTE         0x44
#define EEPROM_HUMID_BASE               297   // 8 Bytes, siehe HumidConfig in humidctrl.h

// Telegram + E-Mail (SMTP) — zusaetzliche Benachrichtigungskanaele neben WhatsApp/CallMeBot,
// eigener Block damit das bestehende NotifyConfig-Layout oben unveraendert bleibt.
#define EEPROM_NOTIFY2_MAGIC_ADDR       305
#define EEPROM_NOTIFY2_MAGIC_BYTE       0x71
#define EEPROM_NOTIFY2_BASE             306   // ~220 Bytes, siehe NotifyExtraConfig in notify.h

// 526-530: frei (ehemals Durchflussmesser-Kalibrierung Pulse/Liter, entfallen mit FW 1.19.0)

// Duesen-Ueberwachung (erwartete Impulse/s je Behaelter + Toleranz), siehe flowmonitor.h.
// Magic 0x8C -> 0x8D (FW 1.19.0): Sollwerte waren vorher ml/s, jetzt Impulse/s -- alte Werte
// verwerfen, sie werden aus dem naechsten Zyklus neu gelernt.
#define EEPROM_FLOWMON_MAGIC_ADDR       531
#define EEPROM_FLOWMON_MAGIC_BYTE       0x8D
#define EEPROM_FLOWMON_BASE             532   // 17 Bytes: enabled (532), Sollwert Beh. 1-3 als float
                                              // (536/540/544), Toleranz (548); Beh. 4 siehe unten

// Raumlicht: manueller Schalter fuer einen Ausgang eines ESP-NOW-Steckdosen-Nodes (keine
// Automatik/Zeitplan), siehe raumlichtctrl.h
#define EEPROM_RAUMLICHT_MAGIC_ADDR     550
#define EEPROM_RAUMLICHT_MAGIC_BYTE     0x3F
#define EEPROM_RAUMLICHT_BASE           551   // 2 Bytes, siehe RaumlichtConfig in raumlichtctrl.h

// Drucksensor (Pumpendruck, GPIO5, siehe druckBar) -- An/Aus, Anzeige auf der Startseite nur
// wenn aktiviert (Sensor ggf. nicht verbaut/defekt)
#define EEPROM_DRUCKSENSOR_MAGIC_ADDR   554
#define EEPROM_DRUCKSENSOR_MAGIC_BYTE   0x19
#define EEPROM_DRUCKSENSOR_BASE         555   // 1 Byte (bool enabled)

// Druckaufbau: Pumpe laeuft so lange vor dem Oeffnen des Duesenventils (siehe valves.cpp)
#define EEPROM_DRUCKAUFBAU_MAGIC_ADDR   556
#define EEPROM_DRUCKAUFBAU_MAGIC_BYTE   0x5D
#define EEPROM_DRUCKAUFBAU_BASE         557   // 1 Byte (Sekunden, 0 = aus)
#define VENTIL_DRUCKAUFBAU_DEFAULT_S    5

// Hoechstdrehzahl Abluftluefter fuer die Automodi -- eigener Block, damit FanConfig (64-73)
// nicht waechst und den WLAN-Block ab 74 ueberschreibt
#define EEPROM_FAN_MAX_MAGIC_ADDR       558
#define EEPROM_FAN_MAX_MAGIC_BYTE       0x6B
#define EEPROM_FAN_MAX_BASE             559   // 1 Byte (%)

// Behaelter 4 (Ventil 4, frueher Ruecklaufventil) -- gleicher 5-Byte-Block wie Behaelter 1-3
// (oeffnung_s, pause_min, aktiv, oeffnung_s_dunkel, pause_min_dunkel), eigenes Magic-Byte
#define EEPROM_BEHAELTER4_MAGIC_ADDR    560
#define EEPROM_BEHAELTER4_MAGIC_BYTE    0x4B
#define EEPROM_BEHAELTER4_BASE          561   // 5 Bytes (561-565)
// Duesen-Ueberwachung: Sollwert Behaelter 4 (float, Impulse/s) -- ungueltig/NaN = 0 (wird gelernt)
#define EEPROM_FLOWMON_SOLL4_ADDR       566   // 4 Bytes (566-569)

// VPD-Regelung (seit FW 1.21.0), feldweise gespeichert, siehe vpdctrl.cpp
#define EEPROM_VPD_MAGIC_ADDR           570
#define EEPROM_VPD_MAGIC_BYTE           0x56
#define EEPROM_VPD_BASE                 571   // 15 Bytes (571-585, temp_min seit 1.21.2, Zehntel der Temperaturgrenzen seit 1.21.13)
#define EEPROM_FAN_ZEHNTEL_BASE         586   // 3 Bytes (586-588): Zehntel zu Abluft temp_min/temp_max/temp_cap_diff
#define EEPROM_LICHTKOMBI_MAGIC_ADDR    589
#define EEPROM_LICHTKOMBI_MAGIC_BYTE    0x4B
#define EEPROM_LICHTKOMBI_BASE          590   // 2 Bytes (590-591): Kombi-Licht max % der Hauptlampe, Lichtx4-Kanalmaske; 592-599 frei
// Mengendosierung (1.23.0): Ventil schliesst nach einer Soll-Impulszahl statt nach Zeit
#define EEPROM_MENGE_MAGIC_ADDR         600
#define EEPROM_MENGE_MAGIC_BYTE         0x6D
#define EEPROM_MENGE_BASE               601   // 9 Bytes (601-609): nach_menge, Soll-Impulse Licht Beh. 1-4, Dunkel Beh. 1-4
// Zeltheizung (1.27.0), siehe heizctrl.h
#define EEPROM_HEIZ_MAGIC_ADDR          610
#define EEPROM_HEIZ_MAGIC_BYTE          0x48
#define EEPROM_HEIZ_BASE                611   // max. 12 Bytes (611-622)
// Nur-Pumpe-Modus (seit FW 1.28.0): alle Duesen haengen direkt an der Pumpe, keine Ventile
#define EEPROM_NURPUMPE_MAGIC_ADDR      623
#define EEPROM_NURPUMPE_MAGIC_BYTE      0xA7
#define EEPROM_NURPUMPE_BASE            624   // 5 Bytes (624-628): Modus, Spruehzeit s / Pause min Licht, dto. Dunkel
// Entfeuchter (seit FW 1.29.0), siehe EntfConfig in entfctrl.h
#define EEPROM_ENTF_MAGIC_ADDR          629
#define EEPROM_ENTF_MAGIC_BYTE          0xE7
#define EEPROM_ENTF_BASE                630   // 10 Bytes (630-639) -- EEPROM damit voll
#define EEPROM_ENTF_SIZE                10
#define EEPROM_HEIZ_SIZE                12
#define VENTIL_MENGE_DEFAULT_IMP        40    // Soll-Impulse je Spruehvorgang (Standard)
// Sicherheitslimit Ventil-offen-Zeit, falls die Sollmenge nicht erreicht wird (Duese zu,
// Durchflussmesser defekt): 2x die aus dem gelernten Sollwert (Imp/s) erwartete Laufzeit,
// mindestens VENTIL_MENGE_LIMIT_MIN_S; ohne gelernten Sollwert VENTIL_MENGE_LIMIT_UNGELERNT_S.
#define VENTIL_MENGE_LIMIT_MIN_S        5
#define VENTIL_MENGE_LIMIT_UNGELERNT_S  60
#define VENTIL_MENGE_LIMIT_MAX_S        120

// Gehaeuseluefter-Config: eigener Magic-Bereich. Magic-Byte geaendert (0x4D -> 0x51), da
// min_speed mit dem Wechsel von PWM auf reines An/Aus entfallen ist (dieser Lueftertyp
// kommt mit PWM-Drosselung nicht klar).
#define EEPROM_GEHFAN_MAGIC_ADDR        191
#define EEPROM_GEHFAN_MAGIC_BYTE        0x51
#define EEPROM_GEHFAN_BASE              192   // 3 Bytes (enabled, temp_min, temp_max)

// DS18B20-Rollenzuordnung (Vorrat/Pflanze/Innentemperatur) ueber ROM-Adresse statt
// Bus-Scan-Reihenfolge. Solange eine Rolle nicht zugewiesen ist,
// faellt main.cpp auf die alte Index-Reihenfolge zurueck (0/1/2).
#define EEPROM_DS18B20_MAGIC_ADDR       196
#define EEPROM_DS18B20_MAGIC_BYTE       0x2C
#define EEPROM_DS18B20_BASE             197   // 27 Bytes: 3x (1 Byte "gesetzt" + 8 Byte Adresse)

// ========== Lichtsteuerung Scheduler Defaults ==========
#define SCHED_DEFAULT_NODE        1
#define SCHED_DEFAULT_DAWN_START  360   //  6:00 Uhr
#define SCHED_DEFAULT_DAWN_END    480   //  8:00 Uhr
#define SCHED_DEFAULT_DUSK_START 1080   // 18:00 Uhr
#define SCHED_DEFAULT_DUSK_END   1200   // 20:00 Uhr
#define SCHED_DEFAULT_NUM_SSR     4     // Anzahl SSRs

// ========== CO2-Steuerung Defaults ==========
#define CO2_MIN_DEFAULT           800   // ppm — darunter: Ausgang EIN
#define CO2_MAX_DEFAULT          1200   // ppm — darüber: Ausgang AUS

// ========== Luftbefeuchtung-Steuerung Defaults ==========
// Gleiche Hysterese-Logik wie CO2 (siehe humidctrl.h/.cpp): Luftfeuchte <= Min -> Ausgang
// EIN (befeuchten), >= Max -> AUS. Werte in %*10 (ein Nachkommastelle ohne Float im EEPROM).
#define HUMID_MIN_DEFAULT         500   // 50.0% — darunter: Ausgang EIN
#define HUMID_MAX_DEFAULT         650   // 65.0% — darüber: Ausgang AUS

// ========== Abluftluefter-Steuerung Defaults ==========
#define FAN_MIN_SPEED_DEFAULT      30   // % — Mindestdrehzahl fuer beide Automodi
#define FAN_MAX_SPEED_DEFAULT     100   // % — Hoechstdrehzahl fuer beide Automodi
#define FAN_HUM_MIN_DEFAULT        50   // %rH — darunter: Mindestdrehzahl
#define FAN_HUM_MAX_DEFAULT        70   // %rH — darueber: 100%
#define FAN_TEMP_MIN_DEFAULT       24   // °C — darunter: Mindestdrehzahl
#define FAN_TEMP_MAX_DEFAULT       30   // °C — darueber: 100%

// ========== Drucksensor Kalibrierung ==========
// Sensor: 0–150 PSI / 0.5–4.5V (ratiometrisch)
// Arbeitsbereich: 0–75 PSI (0.5–2.5V)
#define DRUCK_MV_MIN     500   // mV bei 0 PSI
#define DRUCK_MV_MAX    2500   // mV bei 75 PSI
#define DRUCK_PSI_MAX     75   // PSI bei MV_MAX
#define DRUCK_ADC_SAMPLES  8   // Mittelwert über N Messungen

// ========== NTP / Zeitzone ==========
#define NTP_SERVER        "pool.ntp.org"
// POSIX-TZ-String für Mitteleuropa (Deutschland): CET=UTC+1 im Winter, CEST=UTC+2 im
// Sommer, automatischer Wechsel jeweils am letzten Sonntag im März/Oktober (EU-Regel).
// Im Gegensatz zu configTime(gmtOffset, dstOffset, ...) wird die Sommerzeit damit
// korrekt nur zeitweise angewendet statt ganzjährig fest addiert.
#define NTP_TZ             "CET-1CEST,M3.5.0,M10.5.0/3"
#define NTP_SYNC_INTERVAL  3600000UL  // RTC alle 1h mit NTP abgleichen (ms)
#define NTP_MAX_ABWEICHUNG 60         // RTC stellen wenn Abweichung > 60 Sekunden

// ========== Debug-Ausgaben ==========
// Auskommentieren zum Aktivieren der jeweiligen Sensor-Ausgaben
// #define DEBUG_DRUCK    // Drucksensor: Ausgabe bei jeder Messung (~alle 3s)
// #define DEBUG_DISTANZ  // Distanzsensor: Ausgabe alle 500ms

// ========== Timing Intervalle ==========
constexpr unsigned long MEASUREMENT_INTERVAL   = 3000;
constexpr unsigned long DISPLAY_UPDATE_INTERVAL = 1000;
constexpr unsigned long EEPROM_SAVE_INTERVAL   = 30000;

#endif
