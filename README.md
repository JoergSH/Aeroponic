# MasterAeroponik

**[Deutsch](#deutsch) | [English](#english)**

---

## Deutsch

Private Steuerung für ein Aeroponik-Growzelt auf Basis mehrerer ESP32-Firmwares. Ein zentraler Master (ESP32-S3) übernimmt Bewässerung, Beleuchtung, Klimaregelung und Datenlogging; fest verdrahtete RS485-Geräte und drahtlose ESP-NOW-Nodes liefern Sensordaten und schalten Aktoren.

![Startseite der Weboberfläche](Aeroponik/docs/webui-startseite.png)


Infos und Diskussion https://discord.gg/9mJS5AMgC

### Projekte

Multi-Root-Workspace, öffnen über `Aeroponik.code-workspace` (VSCode + [pioarduino](https://github.com/pioarduino)-Extension — Ersatz für die offizielle PlatformIO-Extension, da PlatformIO das aktuell genutzte ESP32-Arduino-Framework nicht unterstützt):

| Projekt | MCU | Anbindung | Funktion |
|---|---|---|---|
| `Aeroponik` | ESP32-S3 N16R8 | LAN (W5500) + WiFi | Master: Weboberfläche, Ventile, Scheduler, RS485-Bus-Master, ESP-NOW-Master |
| `Lichtx4` | ESP32 | RS485 | 4× Relais-Lichtsteuerung, vom Master über den Beleuchtungs-Scheduler angesteuert |
| `Multisensor` | ESP32-C3 | RS485 oder ESP-NOW | Zelt-Klima (SCD41: CO₂/Temp/Feuchte) + PPFD/Spektrum (AS7341) |
| `Steckdosen` | ESP32 | ESP-NOW | Allgemeine Relais-Nodes (u. a. Ziel der CO2-Steuerung) |
| `Multimodul` | RP2040-Zero | RS485 | 4× Zeltlüfter-PWM/Tacho + optional Zelt-Klima (SCD41/AS7341) und/oder 0-10V-Ausgang (GP8403) über einen zweiten I2C-Bus, Hardware-Erkennung beim Boot |
| `ProtoRS485` | ESP32-C3 | RS485 | Generischer Modbus-RTU-Slave-Simulator mit WS2812-Anzeige zum Testen ohne echte Hardware — aktuell das Analog-Ausgangsmodul emulierend, für andere Geräte anpassbar |
| `EC-PH-Meter` | ESP32 (LOLIN32 Lite) | ESP-NOW | Akku-Handmessgerät für EC und pH (TDS-Modul + DFRobot pH V2 über ADS1115, DS18B20-Temperaturkompensation, ST7789-Display); sendet Messungen auf Tastendruck an den Master (`EC-Messungen.csv`) |
| `Fuellstand` | ESP32-C3 Super Mini | WLAN | Abpump-Steuerung für den Rücklaufbehälter: 2 Schwimmerschalter, Pumpe über DRV8871 mit Sanftanlauf, Weboberfläche, Telegram; meldet jeden Pumpzyklus an den Master (`Ruecklauf.csv`) |
| `shared/espnow_common` | — | — | Gemeinsam genutzte ESP-NOW-Protokoll-Library für Master/Multisensor/Steckdosen |

### Funktionsübersicht

- **Bewässerung** — 3 unabhängige Ventilkreise (Öffnungszeit + Pausenintervall) plus optionaler Rücklauf-Vorlauf
- **Tanküberwachung** — Ultraschall- oder Druck-Füllstand (HX710B), Volumenberechnung über die konische Tankgeometrie
- **Beleuchtungs-Scheduler** — simuliertes Sonnenauf-/-untergang über bis zu 4 Kanäle, angesteuert über Lichtx4 (RS485)
- **Zeltklima** — CO₂, Temperatur, Luftfeuchte sowie PPFD/Spektrum über den RS485-Multisensor
- **Raumklima & VPD** — AHT21B als Referenzsensor außerhalb des Zelts, daraus berechneter VPD-Wert (Tetens-Formel)
- **CO2- und Luftbefeuchtung-Steuerung** — Hysterese-Regelung je eines Ausgangs auf einem ESP-NOW-Steckdosen-Node
- **Raumlicht & DWC-Timer** — manueller Schalter bzw. einfache Zeitschaltuhr für einen Steckdosen-Ausgang
- **Düsen-Überwachung** — Durchflussmesser mit Soll/Ist-Vergleich je Behälter (verstopfte Düse / Leck)
- **Benachrichtigungen** — WhatsApp (CallMeBot), Telegram und E-Mail parallel, u. a. bei Netzausfall, Sensor-Ausfall, Klima-Grenzwerten, leerem Behälter
- **Abluftlüfter-Steuerung** — MARS-Hydro-Lüfter über RS485, manuell oder automatisch (Luftfeuchte, Zelttemperatur absolut/differenz zur Raumtemperatur)
- **Wählbarer Analog-Ausgang (0-10V)** — Licht und/oder Lüfter alternativ über ein RS485-2-Kanal-Analogmodul statt Lichtx4/MARS Hydro ansteuerbar, Auswahl als Setup-Entscheidung (bestimmt auch, welche Geräte überhaupt gepollt werden)
- **SD-Karten-Log** — CSV pro Tag mit allen Sensor-/Steuerwerten, Download und Löschen direkt über die Weboberfläche
- **WLAN-Konfiguration** — SSID/Passwort werden über die Weboberfläche gesetzt und im Flash gespeichert (nicht im Quellcode); ohne erreichbares WLAN startet automatisch ein Fallback-Hotspot zur (Re-)Konfiguration
- **Ethernet + WiFi parallel** — Weboberfläche über LAN (W5500) und WiFi gleichzeitig erreichbar
- **OTA-Updates** — sowohl für den Master als auch für einzelne ESP-NOW-Nodes über die Weboberfläche
- **Node-Ökosystem** — ESP-NOW-Nodes registrieren sich automatisch beim Master, Online-/Offline-Status wird live erkannt

### Dokumentation

Ausführliche technische Dokumentation (Hardware/Pinouts, RS485- und ESP-NOW-Protokoll, Register, Konfigurationsparameter, Erststart, Serial-Kommandos) liegt unter [`Aeroponik/docs/dokumentation.md`](Aeroponik/docs/dokumentation.md). Auch die Weboberfläche des Masters selbst ist zweisprachig (DE/EN-Umschalter im Header).

### Ersteinrichtung

1. Firmware der gewünschten Projekte per pioarduino flashen.
2. Der Master startet ohne gespeichertes WLAN automatisch als Access Point (SSID `ESP32-Aeroponik`, Standardpasswort `12345678`) — verbinden und über die Weboberfläche unter *Konfiguration → WLAN* die Zugangsdaten des Heim-WLANs setzen. Der Master startet danach automatisch neu und verbindet sich.
3. Weitere Details siehe [Dokumentation](Aeroponik/docs/dokumentation.md).

---

## English

Private controller for an aeroponic grow tent, built on several ESP32 firmwares. A central master (ESP32-S3) handles irrigation, lighting, climate control, and data logging; hard-wired RS485 devices and wireless ESP-NOW nodes provide sensor data and switch actuators.

![Web interface home page](Aeroponik/docs/webui-startseite.png)

### Projects

Multi-root workspace, open via `Aeroponik.code-workspace` (VSCode + [pioarduino](https://github.com/pioarduino) extension — a drop-in replacement for the official PlatformIO extension, since PlatformIO doesn't support the ESP32 Arduino framework version used here):

| Project | MCU | Link | Function |
|---|---|---|---|
| `Aeroponik` | ESP32-S3 N16R8 | LAN (W5500) + WiFi | Master: web interface, valves, scheduler, RS485 bus master, ESP-NOW master |
| `Lichtx4` | ESP32 | RS485 | 4× relay light control, driven by the master's lighting scheduler |
| `Multisensor` | ESP32-C3 | RS485 or ESP-NOW | Tent climate (SCD41: CO₂/temp/humidity) + PPFD/spectrum (AS7341) |
| `Steckdosen` | ESP32 | ESP-NOW | General-purpose relay nodes (e.g. target of CO2 control) |
| `Multimodul` | RP2040-Zero | RS485 | 4× tent fan PWM/tacho + optional tent climate (SCD41/AS7341) and/or 0-10V output (GP8403) on a second I2C bus, hardware auto-detected at boot |
| `ProtoRS485` | ESP32-C3 | RS485 | Generic Modbus RTU slave simulator with a WS2812 display for testing without real hardware — currently emulates the analog output module, adaptable for other devices |
| `EC-PH-Meter` | ESP32 (LOLIN32 Lite) | ESP-NOW | Battery handheld meter for EC and pH (TDS module + DFRobot pH V2 via ADS1115, DS18B20 temperature compensation, ST7789 display); sends measurements to the master on a button press (`EC-Messungen.csv`) |
| `Fuellstand` | ESP32-C3 Super Mini | WiFi | Pump-out controller for the return-flow tank: 2 float switches, pump via DRV8871 with soft start, web interface, Telegram; reports every pump cycle to the master (`Ruecklauf.csv`) |
| `shared/espnow_common` | — | — | Shared ESP-NOW protocol library used by master/Multisensor/Steckdosen |

### Features

- **Irrigation** — 3 independent valve circuits (open time + pause interval) plus optional return pre-flush
- **Tank monitoring** — ultrasonic or pressure-based fill level (HX710B), volume calculation via the conical tank geometry
- **Lighting scheduler** — simulated sunrise/sunset over up to 4 channels, driven via Lichtx4 (RS485)
- **Tent climate** — CO₂, temperature, humidity, and PPFD/spectrum via the RS485 multisensor
- **Room climate & VPD** — AHT21B as a reference sensor outside the tent, VPD calculated from it (Tetens formula)
- **CO2 and humidity control** — hysteresis control of one output each on an ESP-NOW socket node
- **Room light & DWC timer** — manual switch or simple timer switch for a socket output
- **Nozzle monitoring** — flow meter with target/actual comparison per reservoir (clogged nozzle / leak)
- **Notifications** — WhatsApp (CallMeBot), Telegram, and email in parallel, e.g. on power outage, sensor failure, climate limits, empty reservoir
- **Exhaust fan control** — MARS Hydro fan over RS485, manual or automatic (humidity, tent temperature absolute/differential to room temperature)
- **Selectable analog output (0-10V)** — light and/or fan can alternatively be driven via an RS485 2-channel analog module instead of Lichtx4/MARS Hydro, selected as a setup-time decision (also determines which devices are polled at all)
- **SD card logging** — daily CSV with all sensor/control values, download and delete directly via the web interface
- **WiFi configuration** — SSID/password are set via the web interface and stored in flash (not in source code); a fallback hotspot starts automatically for (re-)configuration if no WiFi is reachable
- **Ethernet + WiFi in parallel** — web interface reachable over both LAN (W5500) and WiFi simultaneously
- **OTA updates** — for both the master and individual ESP-NOW nodes via the web interface
- **Node ecosystem** — ESP-NOW nodes register with the master automatically, online/offline status is detected live

### Documentation

Detailed technical documentation (hardware/pinouts, RS485 and ESP-NOW protocol, registers, configuration parameters, first boot, serial commands) lives at [`Aeroponik/docs/dokumentation.md`](Aeroponik/docs/dokumentation.md). The master's own web interface is bilingual too (DE/EN switch in the header).

### First-time setup

1. Flash the firmware of the desired projects via pioarduino.
2. Without a saved WiFi network, the master automatically starts as an access point (SSID `ESP32-Aeroponik`, default password `12345678`) — connect to it and set your home WiFi credentials via the web interface under *Configuration → WiFi*. The master then restarts automatically and connects.
3. See the [documentation](Aeroponik/docs/dokumentation.md) for further details.
