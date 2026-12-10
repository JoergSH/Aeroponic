# Entfeuchter – ESP32-C3 statt Midea-WLAN-Stick

Firmware für einen **ESP32-C3 Super Mini**, der den Midea-WLAN-Stick **EU-SK105** („Smart Kit“) eines Midea-basierten Luftentfeuchters ersetzt. Der Entfeuchter lässt sich damit **ohne Cloud und ohne App** steuern:

- **Weboberfläche** im eigenen WLAN (`http://entfeuchter.local`) mit Firmware-Update per Browser (OTA)
- **MQTT** mit **Home-Assistant-Autodiscovery**
- **HTTP-API** für eigene Skripte und Fremdsteuerungen
- **Steuereingang** für Fremdsteuerungen: Schaltsignal (5–24 V) oder **0–10 V**
- **ESP-NOW** zur [Aeroponik-Steuerung](../Aeroponik)
- **Telegram**-Meldungen (Wasser voll, Gerätefehler, Gerät antwortet nicht)

*English summary at the end.*

---

## Welche Entfeuchter?

**Getestet:** Comfee **MDDF-20DEN7-WF** (Version mit USB-Stick).

**Sehr wahrscheinlich ebenfalls**, weil sie dasselbe Midea-Protokoll über denselben Stick sprechen:

- Entfeuchter, die mit dem Midea-Stick **EU-SK105** (auch **US-SK105**, **SK-103**) ausgeliefert werden bzw. dafür vorbereitet sind – erkennbar an einer USB-A-Buchse am Gerät oder an einem Kabel mit USB-A-Buchse, und an der App *MSmartHome*, *Midea Air* oder *NetHome Plus*
- **Midea** Cube 20 / 35 / 50, Midea MAD22S1WWT
- **Comfee** MDDF-16DEN7-WF und weitere Comfee-Entfeuchter mit „-WF“ (= WLAN)
- **Inventor**-Entfeuchter mit WLAN-Stick
- Entfeuchter anderer Marken, die Midea fertigt (z. B. Qlima, Toshiba, Carrier) – sofern sie den USB-Stick haben

Grundlage sind die Projekte [Hypfer/esp8266-midea-dehumidifier](https://github.com/Hypfer/esp8266-midea-dehumidifier) und [Chreece/ESPHome-Dehumidifier](https://github.com/Chreece/ESPHome-Dehumidifier), die dieselben Geräte über dieselbe Schnittstelle steuern; deren Gerätelisten sind ein guter Anhaltspunkt.

**Nicht passend:** Midea-**Klimageräte** (anderer Gerätetyp im Protokoll) und Entfeuchter ohne USB-Buchse – bei Letzteren liegen die UART-Pins auf der Platine, das geht nur mit Löten.

> Ob ein Gerät funktioniert, sieht man nach dem Anschließen sofort: Die Weboberfläche zeigt Feuchte und Temperatur des Geräts, sobald es antwortet. Rückmeldungen zu weiteren Modellen gern als Issue.

---

## Hardware

| Teil | Hinweis |
|---|---|
| ESP32-C3 Super Mini | |
| Pegelwandler 5 V ↔ 3,3 V | üblicher 4-Kanal-BSS138-Wandler („Logic Level Converter“) |
| USB-A-Stecker | oder ein altes USB-Kabel aufschneiden |
| Für den Steuereingang | Widerstände 100 kΩ und 12 kΩ, optional 100 nF |

### Anschluss an den Entfeuchter

Die USB-A-Buchse am Entfeuchter ist **kein USB**, sondern eine serielle Schnittstelle (9600 Baud, 5-V-Pegel) mit 5-V-Versorgung. Die Belegung steht auf dem Original-Stick: **5V – UART RX – UART TX – GND**.

| Pegelwandler | Anschluss |
|---|---|
| HV | 5 V vom Entfeuchter |
| LV | 3V3-Pin des ESP32-C3 |
| GND (beide Seiten) | GND Entfeuchter + GND ESP32-C3 |
| HV1 ↔ LV1 | „UART RX“ ↔ GPIO 5 |
| HV2 ↔ LV2 | „UART TX“ ↔ GPIO 6 |

Der **5V-Pin des ESP32-C3** kommt direkt an die 5 V des Entfeuchters. RX/TX vertauscht? Egal – die Firmware probiert beide Richtungen durch.

> ⚠️ Solange der ESP32-C3 am Entfeuchter hängt, kein USB-Kabel mit 5-V-Leitung gleichzeitig anstecken (zwei 5-V-Quellen gegeneinander). Zum Flashen entweder vom Entfeuchter trennen oder ein USB-Kabel ohne 5-V-Ader verwenden. Später geht das Update ohnehin per Browser.

### Steuereingang (optional)

```
Eingang + ──[ 100 kΩ ]──┬── GPIO 3
                        │
                     [ 12 kΩ ]   (optional 100 nF parallel)
                        │
Eingang − ──────────────┴── GND
```

Damit verträgt der Eingang bis 24 V. Den genauen Teilerfaktor gleicht man in der Weboberfläche ab (bekannte Spannung anlegen, Faktor anpassen).

---

## Inbetriebnahme

1. Firmware mit [PlatformIO](https://platformio.org/) im Ordner `Entfeuchter/` bauen und per USB flashen: `pio run -t upload` (COM-Port in `platformio.ini` anpassen). Fertige Dateien liegen auch im Repo unter `firmware/Entfeuchter-<Version>.bin`.
2. Ab Werk ist die Steuerquelle **Aeroponik-Steuerung**: Der Entfeuchter sucht 2 Minuten lang nach einer Steuerung. Dort unter *Geräte → Neu gefunden* koppeln – fertig, ganz ohne WLAN-Einrichtung.
3. Klappt in den 2 Minuten keine Kopplung (keine Steuerung vorhanden), hört er mit der Suche auf und öffnet den Hotspot **Entfeuchter-Setup** (Passwort `12345678`). Verbinden, `http://192.168.4.1` öffnen, unter **WLAN** das eigene Netz eintragen und die gewünschte Steuerquelle wählen. Den Hotspot gibt es auch jederzeit per **kurzem Druck auf BOOT**.
4. Mit WLAN ist das Gerät unter `http://entfeuchter.local` bzw. seiner IP erreichbar. Weitere Updates: **Firmware-Update** in der Weboberfläche.

---

## Steuerquellen

In der Weboberfläche unter **Steuerquelle** wählbar – es steuert immer genau eine:

### Hand / Netzwerk

Bedienung über die Weboberfläche, die HTTP-API, MQTT/Home Assistant oder die Tasten am Gerät. Die Firmware stellt nichts zurück, was am Gerät verstellt wird.

### Steuereingang – für Fremdsteuerungen

**Schaltsignal:** Spannung da = Entfeuchter an (Schwellen einstellbar, Standard an ab 3 V, aus unter 2 V). Modus, Lüfter und ggf. Sollfeuchte für „an“ sind einstellbar; Standard ist *Dauerbetrieb*, weil die Fremdsteuerung selbst regelt.

- **Steuerungen, die eine Steckdose schalten** (Hygrostat, Grow-Controller, Zeitschaltuhr): ein beliebiges USB-Netzteil in diese Steckdose, seine 5 V auf den Eingang. Keine Arbeit an 230 V nötig.
- **SPS / Gebäudetechnik:** 12 V oder 24 V direkt.
- **Potentialfreier Kontakt:** schaltet die 5 V des Entfeuchters auf den Eingang.

**0–10 V:** unter 1 V aus, darüber wahlweise

- **Sollfeuchte** – 1 V und 10 V frei zuordenbar (Standard 85 % … 35 %, in 5-%-Schritten), das Gerät regelt selbst, oder
- **Lüfterstufe** im Dauerbetrieb – 1–4 V niedrig, 4–7 V mittel, 7–10 V hoch.

Zustandswechsel müssen 2 s anstehen; verstellt jemand das Gerät von Hand, stellt die Firmware die Vorgabe nach spätestens 15 s wieder her.

### Aeroponik-Steuerung (ESP-NOW, Standard)

Für die [Aeroponik-Steuerung](../Aeroponik): Der Entfeuchter meldet sich als Funk-Node, wird dort unter *Geräte → Neu gefunden* gekoppelt und unter *Klima → Entfeuchter* eingerichtet. Kommen 10 min lang keine Befehle, regelt das Gerät selbst auf die eingestellte Notbetrieb-Sollfeuchte. Steuerung und Entfeuchter müssen im selben WLAN sein (gleicher Funkkanal) – oder der Entfeuchter hat gar kein WLAN, dann sucht er den Kanal der Steuerung selbst. Ungekoppelt sucht er nur 2 Minuten (danach keine Funk-Rundrufe mehr); *Erneut suchen* in der Weboberfläche startet die Suche neu. Ein gekoppelter Entfeuchter sucht dagegen dauerhaft weiter, falls die Steuerung einmal weg ist. **BOOT 3 s halten** löst die Kopplung.

---

## HTTP-API

| Aufruf | Wirkung |
|---|---|
| `GET /api/status` | Zustand als JSON (an, Modus, Lüfter, Soll-/Ist-Feuchte, Temperatur, Fehler, Steuerquelle, Eingangsspannung …) |
| `POST /api/control` | z. B. `{"on":true,"mode":2,"fan":60,"soll":50}` – einzelne Felder genügen. Nur mit Steuerquelle *Hand / Netzwerk*. |

Modus: 1 Sollfeuchte, 2 Dauerbetrieb, 3 Smart, 4 Trocknen · Lüfter: 40 niedrig, 60 mittel, 80 hoch · Sollfeuchte 35–85 %.

```sh
curl -X POST http://entfeuchter.local/api/control -H 'Content-Type: application/json' -d '{"on":true,"mode":1,"soll":55}'
```

## MQTT

Basis-Topic einstellbar (Standard `entfeuchter`):

| Topic | Inhalt |
|---|---|
| `entfeuchter/availability` | `online` / `offline` (retained, Last Will) |
| `entfeuchter/state` | JSON: `power`, `mode`, `fan`, `soll`, `ist`, `temp`, `err`, `full`, … (retained) |
| `entfeuchter/set/power` | `ON` / `OFF` |
| `entfeuchter/set/mode` | `sollfeuchte`, `dauer`, `smart`, `trocknen` |
| `entfeuchter/set/fan` | `niedrig`, `mittel`, `hoch` |
| `entfeuchter/set/humidity` | 35–85 (schaltet in den Modus Sollfeuchte) |
| `entfeuchter/set` | JSON, z. B. `{"power":"ON","mode":"dauer","fan":"hoch"}` |

Mit **Home-Assistant-Autodiscovery** erscheint das Gerät automatisch als Entfeuchter (an/aus, Sollfeuchte, Modus, aktuelle Feuchte) mit Lüfterauswahl, Temperatur, Feuchte und „Wasser voll“.

---

## Protokoll

Midea-UART, 9600 8N1:

```
AA <len> A1 00 00 00 00 00 <proto> <msgType> <payload…> <crc8(payload)> <checksum>
```

`len` = Bytes nach `AA`, `crc8` = Dallas/Maxim über die Payload, `checksum` = −(Summe ab `len`).

- **Statusabfrage:** Typ `0x03`, Payload `41 81 00 FF 03 FF 00 02 00 … 03` (21 Byte)
- **Statusantwort `C8`** (Index im ganzen Rahmen): [11] Bit 0 an · [12] Modus · [13] Lüfter · [17] Sollfeuchte · [26] Feuchte · [27] Temperatur (x−50)/2 · [31] Fehler (38 = Wasser voll)
- **Schaltbefehl:** Typ `0x02`, 25 Byte: [0] `0x48` · [1] an · [2] Modus · [3] Lüfter · [7] Sollfeuchte

Einen Kompressor-Status enthält die Statusantwort nicht (gemessen am MDDF-20DEN7-WF).

BOOT-Taster: kurz = Hotspot, 3 s = Kopplung lösen.

Serielle Konsole (115200 Baud): `Q` abfragen, `R` Rohdaten an/aus, `AN`, `AUS`, `H55`, `F60`, `M2`, `INFO`.

---

## English summary

Firmware for an **ESP32-C3 Super Mini** that replaces the Midea **EU-SK105** Wi-Fi dongle of Midea-based dehumidifiers (tested: Comfee MDDF-20DEN7-WF; most likely also Midea Cube, Comfee "-WF", Inventor and other Midea-made units that use the USB dongle). The USB-A socket on the unit is a 5 V UART (9600 8N1) – connect it through a 5 V ↔ 3.3 V level shifter to GPIO 5/6.

Features: local web UI with OTA update, MQTT with Home Assistant autodiscovery, HTTP API (`GET /api/status`, `POST /api/control`), a control input for third-party controllers (switch signal 5–24 V – e.g. a USB charger plugged into a controller-switched outlet – or 0–10 V mapped to target humidity or fan speed), ESP-NOW link to the Aeroponic controller, and Telegram alerts. The web UI is in German.

## Lizenz

GPL-3.0, siehe [LICENSE](../LICENSE).
