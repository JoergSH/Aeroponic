# Füllstand

Abpump-Steuerung auf einem **ESP32-C3 Super Mini**: zwei Schwimmerschalter (Reed), Pumpe über einen **DRV8871** mit Sanftanlauf, Weboberfläche, Laufzeit-/Zyklusstatistik und Telegram-Benachrichtigungen.

## Verdrahtung

| GPIO | Funktion |
|---|---|
| `4` | Schwimmer unten (MIN) — Reed-Kontakt gegen GND (interner Pull-up) |
| `5` | Schwimmer oben (MAX) — Reed-Kontakt gegen GND |
| `3` | DRV8871 IN1 (PWM 20 kHz) |
| `10` | DRV8871 IN2 (fest LOW) |
| `8` | Onboard-LED: an, solange die Pumpe läuft |

Der DRV8871 braucht seine eigene Motorversorgung (VM) und gemeinsame Masse mit dem ESP32.

> **Nicht GPIO4–7 für die Pumpe:** Das sind die JTAG-Pins des ESP32-C3 mit Pull-ups nach dem Reset — auf der ursprünglichen Belegung GPIO6/7 lief die Pumpe bei jedem Neustart kurz an. GPIO3/10 bleiben beim Booten ruhig; die Firmware setzt sie zusätzlich so früh wie möglich auf LOW (globaler Konstruktor vor `setup()`). Wer ganz sicher gehen will: je 10 kΩ von IN1 und IN2 nach GND.

Ob „Kontakt geschlossen“ Wasser bedeutet, hängt von der Einbaulage des Schwimmers ab — in der Weboberfläche je Schwimmer invertierbar. Standard für den verbauten Aufbau: **oben** geschlossen = Wasser erreicht, **unten** geschlossen = Füllstand auf MIN gefallen (trocken), also invertiert.

## Ablauf

1. Oberer Schwimmer (MAX) meldet Wasser → Pumpe läuft an (PWM-Rampe).
2. Pumpe läuft, bis der untere Schwimmer (MIN) frei wird.
3. Danach noch die **Nachlaufzeit**, dann sanft aus. Steigt das Wasser währenddessen wieder über MIN, läuft der Zyklus weiter.

Die Schwimmersignale sind 200 ms entprellt (Kontaktprellen der Reed-Schalter). Ein Zyklus startet nur, wenn beide Schwimmer nass melden.

## Benachrichtigungen (Telegram)

- **Alle x Pumpzyklen** mit Gesamtzyklen und Gesamtlaufzeit (0 = aus).
- **MIN nach x Minuten nicht erreicht** (Pumpe trocken, verstopft oder Zulauf zu stark). Optional wird die Pumpe dann abgeschaltet und bleibt gesperrt, bis in der Weboberfläche quittiert wird (Trockenlaufschutz).
- **Schwimmer unplausibel**: MAX nass, MIN trocken für 2 s. Die Automatik pausiert dann, bis die Schwimmer wieder plausibel sind.
- Start des Geräts.

Gesendet wird in einer eigenen Task, damit ein langsamer HTTPS-Aufbau die Pumpensteuerung nicht aufhält. Ohne WLAN bleiben bis zu 6 Nachrichten in der Warteschlange.

## Zyklus-Log und Meldung an die Steuerung

Jeder Pumpzyklus landet als Zeile im Log auf dem Modul (LittleFS, Download in der Weboberfläche): `Start;Dauer_s;BisMIN_s;Art;Volumen_ml`.

- **Art:** `auto`, `manuell`, `stopp` (von Hand abgebrochen) oder `alarm` (per Laufzeitalarm abgeschaltet).
- **BisMIN_s:** Pumpzeit, bis der untere Schwimmer frei war (ohne Nachlauf).
- **Volumen_ml:** das in der Weboberfläche eingestellte Volumen zwischen MIN und MAX. Es zählt bei automatischen Zyklen, seit FW 1.2.1 auch bei `alarm` (nach so langer Pumpzeit ist der Behälter praktisch leer, meist meldet nur der MIN-Schwimmer nicht). Manuelle Starts beginnen evtl. nicht bei MAX und bleiben bei 0.

Ist in der Weboberfläche die **Adresse der Aeroponik-Steuerung** eingetragen, meldet das Modul jeden Zyklus per `POST /api/ruecklauf` an sie. Die Steuerung schreibt daraus `Ruecklauf.csv` und zeigt sie unter Auswertung → Rücklauf (Liter pro Tag, Zyklen, Zeit bis MIN). Gemeldet wird nur, während die Pumpe steht; ohne Verbindung warten bis zu 16 Meldungen und werden jede Minute erneut versucht.

Eine eigene Voreinstellung für die Adresse kann in `src/local_config.h` stehen (`#define MASTER_HOST_DEFAULT "…"`). Die Datei ist nicht im Repo.

## Einrichtung

1. Per USB flashen (`pio run -t upload`).
2. Ohne gespeichertes WLAN öffnet das Gerät den Hotspot **`Fuellstand-Setup`** (Passwort `12345678`) → `http://192.168.4.1` → WLAN eintragen, Gerät startet neu.
3. Danach erreichbar unter `http://fuellstand.local` bzw. der IP vom Router.
4. Adresse der Aeroponik-Steuerung und Volumen zwischen MIN und MAX eintragen.
5. Telegram: Bot bei @BotFather anlegen, Token und Chat-ID (z. B. über @userinfobot) eintragen, „Testnachricht“.

**Sendeleistung dynamisch:** Die Antenne des ESP32-C3 Super Mini verzerrt bei voller Leistung oft so stark, dass gar keine Verbindung zustande kommt; zu wenig Leistung reicht dagegen bei größerem Abstand nicht. Das Gerät beginnt deshalb mit der zuletzt erfolgreichen Stufe (anfangs 8,5 dBm) und geht bei jedem gescheiterten Versuch (12 s) eine Stufe höher: 8,5 → 11 → 13 → 15 → 17 → 19,5 dBm. Die erfolgreiche Stufe wird gespeichert; die aktuelle Leistung steht in der Weboberfläche unter WLAN.

Der WLAN-Aufbau blockiert nie — die Pumpensteuerung läuft ab dem Einschalten unabhängig vom WLAN. Findet das Gerät den Router nicht (20 s beim Start bzw. 60 s nach einem Verbindungsverlust), geht der Hotspot an und die Router-Suche ruht; nur alle 5 min gibt es einen kurzen Versuch, und zwar nur, wenn gerade niemand mit dem Hotspot verbunden ist (der ESP32 hat nur ein Funkteil — eine dauernde Suche würde den Hotspot unbrauchbar machen). Weitere Firmware-Updates über die Weboberfläche (`.pio/build/nologo_esp32c3_super_mini/firmware.bin`).

Einstellungen und Statistik liegen im Flash (`Preferences`) und überleben Neustarts und Updates.
