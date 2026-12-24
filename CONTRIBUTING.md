# Mitwirken / Contributing

**[Deutsch](#deutsch) | [English](#english)**

---

## Deutsch

Schön, dass du mithelfen möchtest! Fehlerberichte, Ideen, Dokumentation und Code sind willkommen.

### Bevor du Code schreibst

- **Fehler oder Idee?** Lege zuerst ein [Issue](../../issues) an oder schreib im [Discord](https://discord.gg/9mJS5AMgC). So klären wir vorab, ob die Änderung passt, und niemand arbeitet umsonst.
- Kleine Korrekturen (Tippfehler, Doku) gehen auch direkt als Pull Request.

### Ablauf

1. Repo auf GitHub **forken**.
2. In deinem Fork einen **eigenen Branch** anlegen, z. B. `fix-ec-anzeige` oder `feature-co2-alarm`.
3. Änderungen committen. Ein Thema pro Pull Request, das macht die Prüfung einfacher.
4. **Pull Request** auf `main` stellen und kurz beschreiben:
   - was geändert wurde und warum,
   - welche Projekte betroffen sind (z. B. `Aeroponik`, `Steckdosen`),
   - wie du es getestet hast (auf echter Hardware? welche?).

Der Maintainer prüft, testet auf der eigenen Anlage und übernimmt die Änderung oder meldet sich mit Rückfragen. Da hier echte Pumpen, Ventile und Licht geschaltet werden, kann das etwas dauern.

### Entwicklungsumgebung

- VSCode mit der [pioarduino](https://github.com/pioarduino)-Extension (nicht die offizielle PlatformIO-Extension, siehe [README](README.md)).
- Workspace öffnen: `Aeroponik.code-workspace`.
- Jedes Unterprojekt (`Aeroponik`, `Anzucht`, `Steckdosen`, …) hat ein eigenes `platformio.ini` und wird einzeln gebaut.
- Bitte vor dem Pull Request **jedes betroffene Projekt einmal bauen**. Es muss ohne Fehler kompilieren.

### Wichtige Regeln

- **Keine Firmware-Dateien committen.** Der Build legt automatisch eine `.bin` in `firmware/` ab. Diese Dateien bitte **nicht** in den Pull Request aufnehmen, sie werden beim Übernehmen neu gebaut. Sonst gibt es ständig Konflikte.
- **Versionsnummern nicht ändern** (`FW_VERSION` in `src/config.h` bzw. im jeweiligen Projekt). Das macht der Maintainer beim Release.
- **Keine privaten Daten**: keine IP-Adressen, WLAN-Zugangsdaten, Telegram-Tokens, E-Mail-Adressen o. Ä. Persönliche Voreinstellungen gehören in `src/local_config.h`. Die Datei ist per `.gitignore` ausgeschlossen.
- **ESP-NOW-Protokoll** (`shared/espnow_common/`): Änderungen betreffen Master **und** Nodes. Bitte abwärtskompatibel bleiben (neue Felder hinten anfügen, bestehende nicht umdeuten) und im Pull Request erwähnen.
- **Sicherheit der Anlage**: Änderungen an Schaltlogik, Zeitplänen oder Alarmen müssen auch bei Funk- oder Busausfall in einen sicheren Zustand führen (z. B. Pumpe aus, Ventil zu).
- **Stil**: Am bestehenden Code orientieren. Kommentare und Oberfläche sind auf Deutsch, die Doku zweisprachig (DE/EN).
- **Doku**: Neue Funktionen, Pins oder Einstellungen bitte in `Aeroponik/docs/dokumentation.md` bzw. im README ergänzen.

### Lizenz

Das Projekt steht unter der [GPL-3.0](LICENSE). Mit einem Pull Request erklärst du dich einverstanden, dass dein Beitrag unter derselben Lizenz veröffentlicht wird.

---

## English

Thanks for wanting to help! Bug reports, ideas, documentation and code are all welcome.

### Before you write code

- **Bug or idea?** Please open an [issue](../../issues) first or post in [Discord](https://discord.gg/9mJS5AMgC). That way we agree on the change up front and nobody's work is wasted.
- Small fixes (typos, docs) can go straight to a pull request.

### Workflow

1. **Fork** the repository on GitHub.
2. Create a **branch** in your fork, e.g. `fix-ec-display` or `feature-co2-alarm`.
3. Commit your changes. One topic per pull request keeps the review simple.
4. Open a **pull request** against `main` and briefly describe:
   - what changed and why,
   - which projects are affected (e.g. `Aeroponik`, `Steckdosen`),
   - how you tested it (on real hardware? which?).

The maintainer reviews it, tests it on their own setup, and either merges it or follows up with questions. Since this controls real pumps, valves and lights, that may take a while.

### Development environment

- VSCode with the [pioarduino](https://github.com/pioarduino) extension (not the official PlatformIO extension, see the [README](README.md)).
- Open the workspace: `Aeroponik.code-workspace`.
- Each subproject (`Aeroponik`, `Anzucht`, `Steckdosen`, …) has its own `platformio.ini` and is built on its own.
- Please **build every affected project** before opening a pull request. It must compile without errors.

### Important rules

- **Do not commit firmware files.** The build automatically drops a `.bin` into `firmware/`. Please **leave these out** of your pull request; they are rebuilt on merge. Otherwise conflicts never end.
- **Do not change version numbers** (`FW_VERSION` in `src/config.h` or the respective project). The maintainer bumps them on release.
- **No private data**: no IP addresses, WiFi credentials, Telegram tokens, email addresses or similar. Personal defaults belong in `src/local_config.h`, which is excluded via `.gitignore`.
- **ESP-NOW protocol** (`shared/espnow_common/`): changes affect the master **and** the nodes. Please stay backward compatible (append new fields, don't reinterpret existing ones) and mention it in the pull request.
- **Plant safety**: changes to switching logic, schedules or alarms must fall back to a safe state when radio or bus communication fails (e.g. pump off, valve closed).
- **Style**: follow the existing code. Comments and the UI are in German; documentation is bilingual (DE/EN).
- **Docs**: please document new features, pins or settings in `Aeroponik/docs/dokumentation.md` or the README.

### License

This project is licensed under the [GPL-3.0](LICENSE). By opening a pull request you agree that your contribution is published under the same license.
