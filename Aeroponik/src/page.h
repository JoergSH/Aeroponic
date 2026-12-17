// page.h - Web Interface für ESP32 Aeroponik
// HTML-Inhalt pro Tab liegt in eigenen Dateien (page_home.h, page_system.h, page_alarme.h,
// page_aeroponik.h, page_licht.h, page_klima.h) und wird hier per #include als fortlaufendes Raw-String-Literal
// zusammengesetzt -- Laufzeitverhalten (eine einzige Seite, kein Nachladen) bleibt unveraendert.
const char* htmlPage = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
    <meta charset="UTF-8">
    <meta name="viewport" content="width=device-width, initial-scale=1.0">
    <title>Aeroponik Steuerung</title>
    <style>
        body {
            font-family: Arial, sans-serif;
            max-width: 1200px;
            margin: 0 auto;
            padding: 20px;
            background-color: #f0f0f0;
        }
        .container {
            background-color: white;
            border-radius: 10px;
            padding: 20px;
            box-shadow: 0 4px 6px rgba(0, 0, 0, 0.1);
            margin-bottom: 20px;
        }
        h1 { text-align: center; color: #2c3e50; }
        h3 { color: #2c3e50; border-bottom: 2px solid #27ae60; padding-bottom: 5px; }
        .sensor-data {
            display: flex;
            justify-content: space-around;
            margin: 20px 0;
            flex-wrap: wrap;
        }
        /* Kompakte Aeroponik-Zeile auf der Startseite: Boxen teilen sich die Breite gleichmaessig */
        .aero-row > .sensor-box { flex: 1 1 0; min-width: 0; margin: 0; }
        /* Zweier-Kacheln in den Statuskarten (CO2, Abluft, Befeuchtung): min-width der .sensor-box
           wuerde die Spalten sonst ueber den Kartenrand druecken */
        .status-pair > .sensor-box { min-width: 0; margin: 0; overflow: hidden; }
        .sensor-box {
            text-align: center;
            background-color: #e8f8f0;
            padding: 15px;
            border-radius: 8px;
            min-width: 120px;
            margin: 5px;
        }
        .sensor-box.main {
            background-color: #d5f5e3;
            border: 2px solid #27ae60;
        }
        .sensor-value {
            font-size: 2em;
            font-weight: bold;
            color: #2c3e50;
        }
        .sensor-value.main {
            font-size: 2.5em;
            color: #27ae60;
        }
        .sensor-unit {
            font-size: 0.8em;
            color: #7f8c8d;
        }
        .control-section {
            margin: 30px 0;
            padding: 20px;
            background-color: #f8f9fa;
            border-radius: 8px;
        }
        .button {
            padding: 12px 24px;
            font-size: 1.1em;
            border: none;
            border-radius: 6px;
            cursor: pointer;
            margin: 5px;
            transition: background-color 0.3s;
        }
        .button-on     { background-color: #27ae60; color: white; }
        .button-off    { background-color: #e74c3c; color: white; }
        .button-update { background-color: #3498db; color: white; }
        .button:hover  { opacity: 0.8; }
        .status {
            text-align: center;
            padding: 10px;
            border-radius: 6px;
            margin: 10px 0;
        }
        .status-on  { background-color: #d4edda; color: #155724; border: 1px solid #c3e6cb; }
        .status-off { background-color: #f8d7da; color: #721c24; border: 1px solid #f5c6cb; }
        .tabs {
            display: flex;
            border-bottom: 2px solid #ddd;
            margin-bottom: 20px;
            flex-wrap: wrap;
        }
        .tab {
            padding: 12px 24px;
            cursor: pointer;
            border: none;
            background-color: #f8f9fa;
            border-bottom: 3px solid transparent;
            transition: all 0.3s;
        }
        .tab.active {
            background-color: white;
            border-bottom-color: #27ae60;
            font-weight: bold;
        }
        .tab-content         { display: none; }
        .tab-content.active  { display: block; }
        .status-grid {
            display: grid;
            grid-template-columns: repeat(auto-fit, minmax(180px, 1fr));
            gap: 15px;
            margin: 20px 0;
        }
        .status-box-info {
            background-color: #f8f9fa;
            padding: 15px;
            border-radius: 8px;
            border-left: 4px solid #27ae60;
        }
        .status-label {
            font-size: 0.85em;
            color: #6c757d;
            margin-bottom: 5px;
            font-weight: 500;
        }
        .system-info {
            margin-top: 20px;
            padding: 15px;
            background-color: #f8f9fa;
            border-radius: 8px;
            border-left: 4px solid #28a745;
        }
        .system-values {
            display: grid;
            grid-template-columns: 1fr 1fr;
            gap: 10px;
            font-size: 0.9em;
        }
        .system-value {
            background-color: white;
            padding: 8px;
            border-radius: 4px;
            text-align: center;
        }
        .sys-label {
            font-weight: bold;
            color: #495057;
        }
        .progress-bar {
            width: 100%;
            height: 30px;
            background-color: #e9ecef;
            border-radius: 15px;
            overflow: hidden;
            margin: 10px 0;
        }
        .progress-fill {
            height: 100%;
            background: linear-gradient(90deg, #28a745, #20c997);
            text-align: center;
            line-height: 30px;
            color: white;
            font-weight: bold;
            transition: width 0.3s ease;
        }
        .warning {
            background-color: #f8d7da;
            color: #721c24;
            padding: 10px;
            border-radius: 6px;
            margin: 10px 0;
            border-left: 4px solid #dc3545;
        }
        .file-input {
            margin: 10px 0;
            padding: 8px;
            border: 1px solid #ddd;
            border-radius: 4px;
            width: 100%;
        }
        .update-section {
            margin-top: 20px;
            padding: 20px;
            background-color: #fff3cd;
            border-radius: 8px;
            border-left: 4px solid #ffc107;
        }
        .pcf-btn {
            padding: 10px 4px;
            border: none;
            border-radius: 6px;
            cursor: pointer;
            background: #6c757d;
            color: white;
            font-size: 0.85em;
            line-height: 1.5;
            transition: background 0.2s;
        }
        .pcf-btn:hover { opacity: 0.85; }
        .section-heading {
            margin-top: 30px;
        }
        .section-heading:first-child { margin-top: 0; }
        .device-badge {
            color: white;
            padding: 2px 10px;
            border-radius: 10px;
            font-size: 0.85em;
            white-space: nowrap;
        }
        html:not([data-lang="en"]) .en { display: none; }
        html[data-lang="en"] .de { display: none; }
        .lang-toggle {
            display: flex; gap: 2px;
            background: #f8f9fa; border: 1px solid #ddd; border-radius: 5px;
            padding: 2px;
        }
        .lang-btn {
            font: inherit; font-size: 11px; font-weight: 700; letter-spacing: 0.04em;
            border: none; background: none; color: #6c757d;
            padding: 3px 9px; border-radius: 3px; cursor: pointer;
        }
        .lang-btn.active { background: #27ae60; color: #fff; }
        #wifiIcon { cursor: default; background: #d4edda; border-color: #28a745; }
        #wifiIcon.off { background: #f8d7da; border-color: #dc3545; }
        html[data-theme="dark"] #wifiIcon { background: #1f3d2a; border-color: #28a745; }
        html[data-theme="dark"] #wifiIcon.off { background: #4a1f24; border-color: #dc3545; }
        #raumlichtBtn { filter: grayscale(1); opacity: 0.7; }
        #raumlichtBtn.on { filter: none; opacity: 1; background: #ffe066; border-color: #f1c40f; box-shadow: 0 0 8px rgba(241,196,15,0.8); }
        #raumlichtBtn:disabled { opacity: 0.35; cursor: not-allowed; }
        .theme-btn {
            font: inherit; font-size: 14px; line-height: 1; cursor: pointer;
            background: #f8f9fa; border: 1px solid #ddd; border-radius: 5px; padding: 4px 8px;
        }
        html[data-theme="dark"] .theme-btn { background: #252a31; border-color: #3a4049; }

        /* ===== Dark Mode (Umschalter oben rechts, gespeichert im Browser) ===== */
        html[data-theme="dark"] { color-scheme: dark; }
        html[data-theme="dark"] body { background-color: #121417; color: #dfe3e8; }
        html[data-theme="dark"] .container { background-color: #1c1f24; box-shadow: 0 4px 10px rgba(0,0,0,0.5); }
        html[data-theme="dark"] h1, html[data-theme="dark"] h3 { color: #e8ecf0; }
        html[data-theme="dark"] .sensor-box { background-color: #1f3a2b; }
        html[data-theme="dark"] .sensor-box.main { background-color: #1d4430; }
        html[data-theme="dark"] .sensor-value { color: #e8ecf0; }
        html[data-theme="dark"] .sensor-value.main { color: #4cd787; }
        html[data-theme="dark"] .sensor-unit { color: #9aa3ac; }
        html[data-theme="dark"] .control-section,
        html[data-theme="dark"] .status-box-info,
        html[data-theme="dark"] .system-info { background-color: #252a31; }
        html[data-theme="dark"] .system-value { background-color: #2b3038; }
        html[data-theme="dark"] .status-label { color: #9aa3ac; }
        html[data-theme="dark"] .sys-label { color: #c3c9d1; }
        html[data-theme="dark"] .status-on  { background-color: #1f3a2b; color: #8fd19e; border-color: #2d5a3d; }
        html[data-theme="dark"] .status-off,
        html[data-theme="dark"] .warning    { background-color: #3d2226; color: #f1a7ae; }
        html[data-theme="dark"] .status-off { border-color: #6b2f36; }
        html[data-theme="dark"] .update-section { background-color: #3a3220; }
        html[data-theme="dark"] .progress-bar { background-color: #343a42; }
        html[data-theme="dark"] .tabs { border-bottom-color: #3a4049; }
        html[data-theme="dark"] .tab { background-color: #252a31; color: #c3c9d1; }
        html[data-theme="dark"] .tab.active { background-color: #1c1f24; color: #e8ecf0; }
        html[data-theme="dark"] .lang-toggle { background: #252a31; border-color: #3a4049; }
        html[data-theme="dark"] .lang-btn { color: #9aa3ac; }
        html[data-theme="dark"] .lang-btn.active { background: #27ae60; color: #fff; }
        html[data-theme="dark"] .file-input { border-color: #3a4049; }
        html[data-theme="dark"] input:not([type=checkbox]):not([type=radio]):not([type=range]):not([type=color]),
        html[data-theme="dark"] select, html[data-theme="dark"] textarea {
            background-color: #16191d !important; color: #dfe3e8 !important; border-color: #3a4049 !important;
        }
        html[data-theme="dark"] a { color: #6cb6ff; }
        html[data-theme="dark"] table td, html[data-theme="dark"] table th { border-color: #343a42; }
        /* Auswertung + VPD-Karte (eigene <style>-Bloecke in page_charts.h / page_klima.h) */
        html[data-theme="dark"] .ch-tgroup, html[data-theme="dark"] .ch-card { background: #252a31; }
        html[data-theme="dark"] .ch-panel { background: #1a1d22; border-color: #343a42; }
        html[data-theme="dark"] .ch-head .ch-title, html[data-theme="dark"] .ch-c-main,
        html[data-theme="dark"] .vpd-big { color: #e3e8ee; }
        html[data-theme="dark"] .ch-tg-title, html[data-theme="dark"] .ch-li,
        html[data-theme="dark"] .ch-c-title { color: #bfc5cc; }
        html[data-theme="dark"] .ch-c-sub, html[data-theme="dark"] .ch-hoverbar { color: #a9b0b9; }
        html[data-theme="dark"] .ch-bar, html[data-theme="dark"] .vpd-gauge { background: #343a42; }
        html[data-theme="dark"] .ch-days th { background: #2b3038; color: #bfc5cc; }
        html[data-theme="dark"] .ch-days td { border-bottom-color: #343a42; }
        html[data-theme="dark"] .ch-days tr[data-day]:hover td { background: #1f3a2b; }
        html[data-theme="dark"] .vpd-box { background: #2b3038; border-color: #3a4049; }
        /* Inline-Styles (style="...") und per JS gesetzte Farben, auch in der rgb()-Schreibweise,
           die der Browser nach einer Aenderung per element.style verwendet */
        html[data-theme="dark"] [style*="background:#fff" i],
        html[data-theme="dark"] [style*="background: #fff" i],
        html[data-theme="dark"] [style*="background-color:#fff" i],
        html[data-theme="dark"] [style*="background-color: #fff" i],
        html[data-theme="dark"] [style*="background:rgb(255, 255, 255)" i],
        html[data-theme="dark"] [style*="background: rgb(255, 255, 255)" i],
        html[data-theme="dark"] [style*="background-color:rgb(255, 255, 255)" i],
        html[data-theme="dark"] [style*="background-color: rgb(255, 255, 255)" i],
        html[data-theme="dark"] [style*="background:white" i],
        html[data-theme="dark"] [style*="background: white" i],
        html[data-theme="dark"] [style*="background-color:white" i],
        html[data-theme="dark"] [style*="background-color: white" i] { background: #2b3038 !important; }
        html[data-theme="dark"] [style*="background:#f8f9fa" i],
        html[data-theme="dark"] [style*="background: #f8f9fa" i],
        html[data-theme="dark"] [style*="background-color:#f8f9fa" i],
        html[data-theme="dark"] [style*="background-color: #f8f9fa" i],
        html[data-theme="dark"] [style*="background:rgb(248, 249, 250)" i],
        html[data-theme="dark"] [style*="background: rgb(248, 249, 250)" i],
        html[data-theme="dark"] [style*="background-color:rgb(248, 249, 250)" i],
        html[data-theme="dark"] [style*="background-color: rgb(248, 249, 250)" i],
        html[data-theme="dark"] [style*="background:#f0f0f0" i],
        html[data-theme="dark"] [style*="background: #f0f0f0" i],
        html[data-theme="dark"] [style*="background-color:#f0f0f0" i],
        html[data-theme="dark"] [style*="background-color: #f0f0f0" i],
        html[data-theme="dark"] [style*="background:rgb(240, 240, 240)" i],
        html[data-theme="dark"] [style*="background: rgb(240, 240, 240)" i],
        html[data-theme="dark"] [style*="background-color:rgb(240, 240, 240)" i],
        html[data-theme="dark"] [style*="background-color: rgb(240, 240, 240)" i],
        html[data-theme="dark"] [style*="background:#f1f3f5" i],
        html[data-theme="dark"] [style*="background: #f1f3f5" i],
        html[data-theme="dark"] [style*="background-color:#f1f3f5" i],
        html[data-theme="dark"] [style*="background-color: #f1f3f5" i],
        html[data-theme="dark"] [style*="background:rgb(241, 243, 245)" i],
        html[data-theme="dark"] [style*="background: rgb(241, 243, 245)" i],
        html[data-theme="dark"] [style*="background-color:rgb(241, 243, 245)" i],
        html[data-theme="dark"] [style*="background-color: rgb(241, 243, 245)" i] { background: #252a31 !important; }
        html[data-theme="dark"] [style*="background:#eee" i],
        html[data-theme="dark"] [style*="background: #eee" i],
        html[data-theme="dark"] [style*="background-color:#eee" i],
        html[data-theme="dark"] [style*="background-color: #eee" i],
        html[data-theme="dark"] [style*="background:rgb(238, 238, 238)" i],
        html[data-theme="dark"] [style*="background: rgb(238, 238, 238)" i],
        html[data-theme="dark"] [style*="background-color:rgb(238, 238, 238)" i],
        html[data-theme="dark"] [style*="background-color: rgb(238, 238, 238)" i],
        html[data-theme="dark"] [style*="background:#e9ecef" i],
        html[data-theme="dark"] [style*="background: #e9ecef" i],
        html[data-theme="dark"] [style*="background-color:#e9ecef" i],
        html[data-theme="dark"] [style*="background-color: #e9ecef" i],
        html[data-theme="dark"] [style*="background:rgb(233, 236, 239)" i],
        html[data-theme="dark"] [style*="background: rgb(233, 236, 239)" i],
        html[data-theme="dark"] [style*="background-color:rgb(233, 236, 239)" i],
        html[data-theme="dark"] [style*="background-color: rgb(233, 236, 239)" i] { background: #343a42 !important; }
        html[data-theme="dark"] [style*="background:#d4edda" i],
        html[data-theme="dark"] [style*="background: #d4edda" i],
        html[data-theme="dark"] [style*="background-color:#d4edda" i],
        html[data-theme="dark"] [style*="background-color: #d4edda" i],
        html[data-theme="dark"] [style*="background:rgb(212, 237, 218)" i],
        html[data-theme="dark"] [style*="background: rgb(212, 237, 218)" i],
        html[data-theme="dark"] [style*="background-color:rgb(212, 237, 218)" i],
        html[data-theme="dark"] [style*="background-color: rgb(212, 237, 218)" i],
        html[data-theme="dark"] [style*="background:#e8f8f0" i],
        html[data-theme="dark"] [style*="background: #e8f8f0" i],
        html[data-theme="dark"] [style*="background-color:#e8f8f0" i],
        html[data-theme="dark"] [style*="background-color: #e8f8f0" i],
        html[data-theme="dark"] [style*="background:rgb(232, 248, 240)" i],
        html[data-theme="dark"] [style*="background: rgb(232, 248, 240)" i],
        html[data-theme="dark"] [style*="background-color:rgb(232, 248, 240)" i],
        html[data-theme="dark"] [style*="background-color: rgb(232, 248, 240)" i],
        html[data-theme="dark"] [style*="background:#d5f5e3" i],
        html[data-theme="dark"] [style*="background: #d5f5e3" i],
        html[data-theme="dark"] [style*="background-color:#d5f5e3" i],
        html[data-theme="dark"] [style*="background-color: #d5f5e3" i],
        html[data-theme="dark"] [style*="background:rgb(213, 245, 227)" i],
        html[data-theme="dark"] [style*="background: rgb(213, 245, 227)" i],
        html[data-theme="dark"] [style*="background-color:rgb(213, 245, 227)" i],
        html[data-theme="dark"] [style*="background-color: rgb(213, 245, 227)" i],
        html[data-theme="dark"] [style*="background:#eef7f1" i],
        html[data-theme="dark"] [style*="background: #eef7f1" i],
        html[data-theme="dark"] [style*="background-color:#eef7f1" i],
        html[data-theme="dark"] [style*="background-color: #eef7f1" i],
        html[data-theme="dark"] [style*="background:rgb(238, 247, 241)" i],
        html[data-theme="dark"] [style*="background: rgb(238, 247, 241)" i],
        html[data-theme="dark"] [style*="background-color:rgb(238, 247, 241)" i],
        html[data-theme="dark"] [style*="background-color: rgb(238, 247, 241)" i] { background: #1f3a2b !important; }
        html[data-theme="dark"] [style*="background:#f8d7da" i],
        html[data-theme="dark"] [style*="background: #f8d7da" i],
        html[data-theme="dark"] [style*="background-color:#f8d7da" i],
        html[data-theme="dark"] [style*="background-color: #f8d7da" i],
        html[data-theme="dark"] [style*="background:rgb(248, 215, 218)" i],
        html[data-theme="dark"] [style*="background: rgb(248, 215, 218)" i],
        html[data-theme="dark"] [style*="background-color:rgb(248, 215, 218)" i],
        html[data-theme="dark"] [style*="background-color: rgb(248, 215, 218)" i],
        html[data-theme="dark"] [style*="background:#fde8e8" i],
        html[data-theme="dark"] [style*="background: #fde8e8" i],
        html[data-theme="dark"] [style*="background-color:#fde8e8" i],
        html[data-theme="dark"] [style*="background-color: #fde8e8" i],
        html[data-theme="dark"] [style*="background:rgb(253, 232, 232)" i],
        html[data-theme="dark"] [style*="background: rgb(253, 232, 232)" i],
        html[data-theme="dark"] [style*="background-color:rgb(253, 232, 232)" i],
        html[data-theme="dark"] [style*="background-color: rgb(253, 232, 232)" i] { background: #3d2226 !important; }
        html[data-theme="dark"] [style*="background:#fff3cd" i],
        html[data-theme="dark"] [style*="background: #fff3cd" i],
        html[data-theme="dark"] [style*="background-color:#fff3cd" i],
        html[data-theme="dark"] [style*="background-color: #fff3cd" i],
        html[data-theme="dark"] [style*="background:rgb(255, 243, 205)" i],
        html[data-theme="dark"] [style*="background: rgb(255, 243, 205)" i],
        html[data-theme="dark"] [style*="background-color:rgb(255, 243, 205)" i],
        html[data-theme="dark"] [style*="background-color: rgb(255, 243, 205)" i],
        html[data-theme="dark"] [style*="background:#fff8e1" i],
        html[data-theme="dark"] [style*="background: #fff8e1" i],
        html[data-theme="dark"] [style*="background-color:#fff8e1" i],
        html[data-theme="dark"] [style*="background-color: #fff8e1" i],
        html[data-theme="dark"] [style*="background:rgb(255, 248, 225)" i],
        html[data-theme="dark"] [style*="background: rgb(255, 248, 225)" i],
        html[data-theme="dark"] [style*="background-color:rgb(255, 248, 225)" i],
        html[data-theme="dark"] [style*="background-color: rgb(255, 248, 225)" i],
        html[data-theme="dark"] [style*="background:#fff3e0" i],
        html[data-theme="dark"] [style*="background: #fff3e0" i],
        html[data-theme="dark"] [style*="background-color:#fff3e0" i],
        html[data-theme="dark"] [style*="background-color: #fff3e0" i],
        html[data-theme="dark"] [style*="background:rgb(255, 243, 224)" i],
        html[data-theme="dark"] [style*="background: rgb(255, 243, 224)" i],
        html[data-theme="dark"] [style*="background-color:rgb(255, 243, 224)" i],
        html[data-theme="dark"] [style*="background-color: rgb(255, 243, 224)" i] { background: #3a3220 !important; }
        html[data-theme="dark"] [style*="background:#f0f8ff" i],
        html[data-theme="dark"] [style*="background: #f0f8ff" i],
        html[data-theme="dark"] [style*="background-color:#f0f8ff" i],
        html[data-theme="dark"] [style*="background-color: #f0f8ff" i],
        html[data-theme="dark"] [style*="background:rgb(240, 248, 255)" i],
        html[data-theme="dark"] [style*="background: rgb(240, 248, 255)" i],
        html[data-theme="dark"] [style*="background-color:rgb(240, 248, 255)" i],
        html[data-theme="dark"] [style*="background-color: rgb(240, 248, 255)" i],
        html[data-theme="dark"] [style*="background:#e8f4fd" i],
        html[data-theme="dark"] [style*="background: #e8f4fd" i],
        html[data-theme="dark"] [style*="background-color:#e8f4fd" i],
        html[data-theme="dark"] [style*="background-color: #e8f4fd" i],
        html[data-theme="dark"] [style*="background:rgb(232, 244, 253)" i],
        html[data-theme="dark"] [style*="background: rgb(232, 244, 253)" i],
        html[data-theme="dark"] [style*="background-color:rgb(232, 244, 253)" i],
        html[data-theme="dark"] [style*="background-color: rgb(232, 244, 253)" i],
        html[data-theme="dark"] [style*="background:#d1ecf1" i],
        html[data-theme="dark"] [style*="background: #d1ecf1" i],
        html[data-theme="dark"] [style*="background-color:#d1ecf1" i],
        html[data-theme="dark"] [style*="background-color: #d1ecf1" i],
        html[data-theme="dark"] [style*="background:rgb(209, 236, 241)" i],
        html[data-theme="dark"] [style*="background: rgb(209, 236, 241)" i],
        html[data-theme="dark"] [style*="background-color:rgb(209, 236, 241)" i],
        html[data-theme="dark"] [style*="background-color: rgb(209, 236, 241)" i] { background: #1d2f3d !important; }
        html[data-theme="dark"] [style^="color:#2c3e50" i],
        html[data-theme="dark"] [style*=";color:#2c3e50" i],
        html[data-theme="dark"] [style*="; color:#2c3e50" i],
        html[data-theme="dark"] [style^="color: #2c3e50" i],
        html[data-theme="dark"] [style*=";color: #2c3e50" i],
        html[data-theme="dark"] [style*="; color: #2c3e50" i],
        html[data-theme="dark"] [style^="color:rgb(44, 62, 80)" i],
        html[data-theme="dark"] [style*=";color:rgb(44, 62, 80)" i],
        html[data-theme="dark"] [style*="; color:rgb(44, 62, 80)" i],
        html[data-theme="dark"] [style^="color: rgb(44, 62, 80)" i],
        html[data-theme="dark"] [style*=";color: rgb(44, 62, 80)" i],
        html[data-theme="dark"] [style*="; color: rgb(44, 62, 80)" i] { color: #e3e8ee !important; }
        html[data-theme="dark"] [style^="color:#333" i],
        html[data-theme="dark"] [style*=";color:#333" i],
        html[data-theme="dark"] [style*="; color:#333" i],
        html[data-theme="dark"] [style^="color: #333" i],
        html[data-theme="dark"] [style*=";color: #333" i],
        html[data-theme="dark"] [style*="; color: #333" i],
        html[data-theme="dark"] [style^="color:rgb(51, 51, 51)" i],
        html[data-theme="dark"] [style*=";color:rgb(51, 51, 51)" i],
        html[data-theme="dark"] [style*="; color:rgb(51, 51, 51)" i],
        html[data-theme="dark"] [style^="color: rgb(51, 51, 51)" i],
        html[data-theme="dark"] [style*=";color: rgb(51, 51, 51)" i],
        html[data-theme="dark"] [style*="; color: rgb(51, 51, 51)" i] { color: #d6dbe1 !important; }
        html[data-theme="dark"] [style^="color:#495057" i],
        html[data-theme="dark"] [style*=";color:#495057" i],
        html[data-theme="dark"] [style*="; color:#495057" i],
        html[data-theme="dark"] [style^="color: #495057" i],
        html[data-theme="dark"] [style*=";color: #495057" i],
        html[data-theme="dark"] [style*="; color: #495057" i],
        html[data-theme="dark"] [style^="color:rgb(73, 80, 87)" i],
        html[data-theme="dark"] [style*=";color:rgb(73, 80, 87)" i],
        html[data-theme="dark"] [style*="; color:rgb(73, 80, 87)" i],
        html[data-theme="dark"] [style^="color: rgb(73, 80, 87)" i],
        html[data-theme="dark"] [style*=";color: rgb(73, 80, 87)" i],
        html[data-theme="dark"] [style*="; color: rgb(73, 80, 87)" i] { color: #c3c9d1 !important; }
        html[data-theme="dark"] [style^="color:#555" i],
        html[data-theme="dark"] [style*=";color:#555" i],
        html[data-theme="dark"] [style*="; color:#555" i],
        html[data-theme="dark"] [style^="color: #555" i],
        html[data-theme="dark"] [style*=";color: #555" i],
        html[data-theme="dark"] [style*="; color: #555" i],
        html[data-theme="dark"] [style^="color:rgb(85, 85, 85)" i],
        html[data-theme="dark"] [style*=";color:rgb(85, 85, 85)" i],
        html[data-theme="dark"] [style*="; color:rgb(85, 85, 85)" i],
        html[data-theme="dark"] [style^="color: rgb(85, 85, 85)" i],
        html[data-theme="dark"] [style*=";color: rgb(85, 85, 85)" i],
        html[data-theme="dark"] [style*="; color: rgb(85, 85, 85)" i] { color: #bfc5cc !important; }
        html[data-theme="dark"] [style^="color:#666" i],
        html[data-theme="dark"] [style*=";color:#666" i],
        html[data-theme="dark"] [style*="; color:#666" i],
        html[data-theme="dark"] [style^="color: #666" i],
        html[data-theme="dark"] [style*=";color: #666" i],
        html[data-theme="dark"] [style*="; color: #666" i],
        html[data-theme="dark"] [style^="color:rgb(102, 102, 102)" i],
        html[data-theme="dark"] [style*=";color:rgb(102, 102, 102)" i],
        html[data-theme="dark"] [style*="; color:rgb(102, 102, 102)" i],
        html[data-theme="dark"] [style^="color: rgb(102, 102, 102)" i],
        html[data-theme="dark"] [style*=";color: rgb(102, 102, 102)" i],
        html[data-theme="dark"] [style*="; color: rgb(102, 102, 102)" i] { color: #b3b9c1 !important; }
        html[data-theme="dark"] [style^="color:#6c757d" i],
        html[data-theme="dark"] [style*=";color:#6c757d" i],
        html[data-theme="dark"] [style*="; color:#6c757d" i],
        html[data-theme="dark"] [style^="color: #6c757d" i],
        html[data-theme="dark"] [style*=";color: #6c757d" i],
        html[data-theme="dark"] [style*="; color: #6c757d" i],
        html[data-theme="dark"] [style^="color:rgb(108, 117, 125)" i],
        html[data-theme="dark"] [style*=";color:rgb(108, 117, 125)" i],
        html[data-theme="dark"] [style*="; color:rgb(108, 117, 125)" i],
        html[data-theme="dark"] [style^="color: rgb(108, 117, 125)" i],
        html[data-theme="dark"] [style*=";color: rgb(108, 117, 125)" i],
        html[data-theme="dark"] [style*="; color: rgb(108, 117, 125)" i] { color: #9aa3ac !important; }
        html[data-theme="dark"] [style^="color:#155724" i],
        html[data-theme="dark"] [style*=";color:#155724" i],
        html[data-theme="dark"] [style*="; color:#155724" i],
        html[data-theme="dark"] [style^="color: #155724" i],
        html[data-theme="dark"] [style*=";color: #155724" i],
        html[data-theme="dark"] [style*="; color: #155724" i],
        html[data-theme="dark"] [style^="color:rgb(21, 87, 36)" i],
        html[data-theme="dark"] [style*=";color:rgb(21, 87, 36)" i],
        html[data-theme="dark"] [style*="; color:rgb(21, 87, 36)" i],
        html[data-theme="dark"] [style^="color: rgb(21, 87, 36)" i],
        html[data-theme="dark"] [style*=";color: rgb(21, 87, 36)" i],
        html[data-theme="dark"] [style*="; color: rgb(21, 87, 36)" i] { color: #8fd19e !important; }
        html[data-theme="dark"] [style^="color:#721c24" i],
        html[data-theme="dark"] [style*=";color:#721c24" i],
        html[data-theme="dark"] [style*="; color:#721c24" i],
        html[data-theme="dark"] [style^="color: #721c24" i],
        html[data-theme="dark"] [style*=";color: #721c24" i],
        html[data-theme="dark"] [style*="; color: #721c24" i],
        html[data-theme="dark"] [style^="color:rgb(114, 28, 36)" i],
        html[data-theme="dark"] [style*=";color:rgb(114, 28, 36)" i],
        html[data-theme="dark"] [style*="; color:rgb(114, 28, 36)" i],
        html[data-theme="dark"] [style^="color: rgb(114, 28, 36)" i],
        html[data-theme="dark"] [style*=";color: rgb(114, 28, 36)" i],
        html[data-theme="dark"] [style*="; color: rgb(114, 28, 36)" i] { color: #f1a7ae !important; }
        html[data-theme="dark"] [style^="color:#856404" i],
        html[data-theme="dark"] [style*=";color:#856404" i],
        html[data-theme="dark"] [style*="; color:#856404" i],
        html[data-theme="dark"] [style^="color: #856404" i],
        html[data-theme="dark"] [style*=";color: #856404" i],
        html[data-theme="dark"] [style*="; color: #856404" i],
        html[data-theme="dark"] [style^="color:rgb(133, 100, 4)" i],
        html[data-theme="dark"] [style*=";color:rgb(133, 100, 4)" i],
        html[data-theme="dark"] [style*="; color:rgb(133, 100, 4)" i],
        html[data-theme="dark"] [style^="color: rgb(133, 100, 4)" i],
        html[data-theme="dark"] [style*=";color: rgb(133, 100, 4)" i],
        html[data-theme="dark"] [style*="; color: rgb(133, 100, 4)" i] { color: #e6c46a !important; }
        html[data-theme="dark"] [style^="color:#c0392b" i],
        html[data-theme="dark"] [style*=";color:#c0392b" i],
        html[data-theme="dark"] [style*="; color:#c0392b" i],
        html[data-theme="dark"] [style^="color: #c0392b" i],
        html[data-theme="dark"] [style*=";color: #c0392b" i],
        html[data-theme="dark"] [style*="; color: #c0392b" i],
        html[data-theme="dark"] [style^="color:rgb(192, 57, 43)" i],
        html[data-theme="dark"] [style*=";color:rgb(192, 57, 43)" i],
        html[data-theme="dark"] [style*="; color:rgb(192, 57, 43)" i],
        html[data-theme="dark"] [style^="color: rgb(192, 57, 43)" i],
        html[data-theme="dark"] [style*=";color: rgb(192, 57, 43)" i],
        html[data-theme="dark"] [style*="; color: rgb(192, 57, 43)" i] { color: #ff8a7a !important; }
        html[data-theme="dark"] [style*="solid #ddd" i],
        html[data-theme="dark"] [style*="solid rgb(221, 221, 221)" i],
        html[data-theme="dark"] [style*="solid #eee" i],
        html[data-theme="dark"] [style*="solid rgb(238, 238, 238)" i],
        html[data-theme="dark"] [style*="solid #e3e6ea" i],
        html[data-theme="dark"] [style*="solid rgb(227, 230, 234)" i],
        html[data-theme="dark"] [style*="solid #c3e6cb" i],
        html[data-theme="dark"] [style*="solid rgb(195, 230, 203)" i],
        html[data-theme="dark"] [style*="solid #f5c6cb" i],
        html[data-theme="dark"] [style*="solid rgb(245, 198, 203)" i] { border-color: #3a4049 !important; }
        /* ===== Pink Mode (Spass-Stufe am Hell/Dunkel-Knopf) ===== */
        html[data-theme="pink"] body { background: linear-gradient(135deg, #ff3ea5 0%, #ff1493 45%, #c71585 100%) fixed; color: #3d0026; }
        html[data-theme="pink"] .container { background-color: #ffc2e2; box-shadow: 0 4px 14px rgba(120, 0, 60, 0.55); }
        html[data-theme="pink"] h1 { color: #d4006f; }
        html[data-theme="pink"] h1::after { content: " 💖"; }
        html[data-theme="pink"] h3 { color: #b0005c; border-bottom-color: #ff1493; }
        html[data-theme="pink"] .sensor-box { background-color: #ff9fd2; }
        html[data-theme="pink"] .sensor-box.main { background-color: #ff8ac8; border-color: #ff1493; }
        html[data-theme="pink"] .sensor-value { color: #4a0030; }
        html[data-theme="pink"] .sensor-value.main { color: #ff1493; }
        html[data-theme="pink"] .sensor-unit, html[data-theme="pink"] .status-label { color: #8a1e5c; }
        html[data-theme="pink"] .control-section,
        html[data-theme="pink"] .status-box-info,
        html[data-theme="pink"] .system-info { background-color: #ffb0da; border-left-color: #ff1493; }
        html[data-theme="pink"] .tab { background-color: #ff9fd2; }
        html[data-theme="pink"] .tab.active { background-color: #ffc2e2; border-bottom-color: #ff1493; color: #d4006f; }
        html[data-theme="pink"] .tabs { border-bottom-color: #ff1493; }
        html[data-theme="pink"] .button-on, html[data-theme="pink"] .lang-btn.active { background-color: #ff1493; }
        html[data-theme="pink"] .progress-fill { background: linear-gradient(90deg, #ff1493, #c400c4); }
        html[data-theme="pink"] .lang-toggle, html[data-theme="pink"] .theme-btn { background: #ff9fd2; border-color: #ff1493; }
        html[data-theme="pink"] .ch-card, html[data-theme="pink"] .ch-tgroup { background: #ffb0da; }
        html[data-theme="pink"] .ch-card { border-left-color: #ff1493; }
        html[data-theme="pink"] [style^="color:#888" i],
        html[data-theme="pink"] [style^="color: #888" i],
        html[data-theme="pink"] [style*=";color:#888" i],
        html[data-theme="pink"] [style*=";color: #888" i],
        html[data-theme="pink"] [style*="; color:#888" i],
        html[data-theme="pink"] [style*="; color: #888" i],
        html[data-theme="pink"] [style^="color:rgb(136, 136, 136)" i],
        html[data-theme="pink"] [style^="color: rgb(136, 136, 136)" i],
        html[data-theme="pink"] [style*=";color:rgb(136, 136, 136)" i],
        html[data-theme="pink"] [style*=";color: rgb(136, 136, 136)" i],
        html[data-theme="pink"] [style*="; color:rgb(136, 136, 136)" i],
        html[data-theme="pink"] [style*="; color: rgb(136, 136, 136)" i],
        html[data-theme="pink"] [style^="color:#999" i],
        html[data-theme="pink"] [style^="color: #999" i],
        html[data-theme="pink"] [style*=";color:#999" i],
        html[data-theme="pink"] [style*=";color: #999" i],
        html[data-theme="pink"] [style*="; color:#999" i],
        html[data-theme="pink"] [style*="; color: #999" i],
        html[data-theme="pink"] [style^="color:rgb(153, 153, 153)" i],
        html[data-theme="pink"] [style^="color: rgb(153, 153, 153)" i],
        html[data-theme="pink"] [style*=";color:rgb(153, 153, 153)" i],
        html[data-theme="pink"] [style*=";color: rgb(153, 153, 153)" i],
        html[data-theme="pink"] [style*="; color:rgb(153, 153, 153)" i],
        html[data-theme="pink"] [style*="; color: rgb(153, 153, 153)" i],
        html[data-theme="pink"] [style^="color:#aaa" i],
        html[data-theme="pink"] [style^="color: #aaa" i],
        html[data-theme="pink"] [style*=";color:#aaa" i],
        html[data-theme="pink"] [style*=";color: #aaa" i],
        html[data-theme="pink"] [style*="; color:#aaa" i],
        html[data-theme="pink"] [style*="; color: #aaa" i],
        html[data-theme="pink"] [style^="color:rgb(170, 170, 170)" i],
        html[data-theme="pink"] [style^="color: rgb(170, 170, 170)" i],
        html[data-theme="pink"] [style*=";color:rgb(170, 170, 170)" i],
        html[data-theme="pink"] [style*=";color: rgb(170, 170, 170)" i],
        html[data-theme="pink"] [style*="; color:rgb(170, 170, 170)" i],
        html[data-theme="pink"] [style*="; color: rgb(170, 170, 170)" i],
        html[data-theme="pink"] [style^="color:#7f8c8d" i],
        html[data-theme="pink"] [style^="color: #7f8c8d" i],
        html[data-theme="pink"] [style*=";color:#7f8c8d" i],
        html[data-theme="pink"] [style*=";color: #7f8c8d" i],
        html[data-theme="pink"] [style*="; color:#7f8c8d" i],
        html[data-theme="pink"] [style*="; color: #7f8c8d" i],
        html[data-theme="pink"] [style^="color:rgb(127, 140, 141)" i],
        html[data-theme="pink"] [style^="color: rgb(127, 140, 141)" i],
        html[data-theme="pink"] [style*=";color:rgb(127, 140, 141)" i],
        html[data-theme="pink"] [style*=";color: rgb(127, 140, 141)" i],
        html[data-theme="pink"] [style*="; color:rgb(127, 140, 141)" i],
        html[data-theme="pink"] [style*="; color: rgb(127, 140, 141)" i],
        html[data-theme="pink"] [style^="color:#6c757d" i],
        html[data-theme="pink"] [style^="color: #6c757d" i],
        html[data-theme="pink"] [style*=";color:#6c757d" i],
        html[data-theme="pink"] [style*=";color: #6c757d" i],
        html[data-theme="pink"] [style*="; color:#6c757d" i],
        html[data-theme="pink"] [style*="; color: #6c757d" i],
        html[data-theme="pink"] [style^="color:rgb(108, 117, 125)" i],
        html[data-theme="pink"] [style^="color: rgb(108, 117, 125)" i],
        html[data-theme="pink"] [style*=";color:rgb(108, 117, 125)" i],
        html[data-theme="pink"] [style*=";color: rgb(108, 117, 125)" i],
        html[data-theme="pink"] [style*="; color:rgb(108, 117, 125)" i],
        html[data-theme="pink"] [style*="; color: rgb(108, 117, 125)" i],
        html[data-theme="pink"] [style^="color:#777" i],
        html[data-theme="pink"] [style^="color: #777" i],
        html[data-theme="pink"] [style*=";color:#777" i],
        html[data-theme="pink"] [style*=";color: #777" i],
        html[data-theme="pink"] [style*="; color:#777" i],
        html[data-theme="pink"] [style*="; color: #777" i],
        html[data-theme="pink"] [style^="color:rgb(119, 119, 119)" i],
        html[data-theme="pink"] [style^="color: rgb(119, 119, 119)" i],
        html[data-theme="pink"] [style*=";color:rgb(119, 119, 119)" i],
        html[data-theme="pink"] [style*=";color: rgb(119, 119, 119)" i],
        html[data-theme="pink"] [style*="; color:rgb(119, 119, 119)" i],
        html[data-theme="pink"] [style*="; color: rgb(119, 119, 119)" i] { color: #8a1e5c !important; }
        html[data-theme="pink"] .ch-status, html[data-theme="pink"] .ch-hint, html[data-theme="pink"] .vpd-hint { color: #8a1e5c; }
        html[data-theme="pink"] [style*="background:#f8f9fa" i],
        html[data-theme="pink"] [style*="background: #f8f9fa" i],
        html[data-theme="pink"] [style*="background-color:#f8f9fa" i],
        html[data-theme="pink"] [style*="background-color: #f8f9fa" i],
        html[data-theme="pink"] [style*="background:rgb(248, 249, 250)" i],
        html[data-theme="pink"] [style*="background: rgb(248, 249, 250)" i],
        html[data-theme="pink"] [style*="background-color:rgb(248, 249, 250)" i],
        html[data-theme="pink"] [style*="background-color: rgb(248, 249, 250)" i] { background: #ffb0da !important; }
        html[data-theme="pink"] .ch-days tr[data-day]:hover td { background: #ff9fd2; }
        html[data-theme="pink"] input[type=checkbox], html[data-theme="pink"] input[type=range] { accent-color: #ff1493; }
        html[data-theme="pink"] [style*="background:#27ae60" i],
        html[data-theme="pink"] [style*="background: #27ae60" i],
        html[data-theme="pink"] [style*="background-color:#27ae60" i],
        html[data-theme="pink"] [style*="background-color: #27ae60" i],
        html[data-theme="pink"] [style*="background:rgb(39, 174, 96)" i],
        html[data-theme="pink"] [style*="background: rgb(39, 174, 96)" i],
        html[data-theme="pink"] [style*="background-color:rgb(39, 174, 96)" i],
        html[data-theme="pink"] [style*="background-color: rgb(39, 174, 96)" i] { background: #ff1493 !important; }
        html[data-theme="pink"] [style^="color:#27ae60" i],
        html[data-theme="pink"] [style^="color: #27ae60" i],
        html[data-theme="pink"] [style*=";color:#27ae60" i],
        html[data-theme="pink"] [style*=";color: #27ae60" i],
        html[data-theme="pink"] [style*="; color:#27ae60" i],
        html[data-theme="pink"] [style*="; color: #27ae60" i],
        html[data-theme="pink"] [style^="color:rgb(39, 174, 96)" i],
        html[data-theme="pink"] [style^="color: rgb(39, 174, 96)" i],
        html[data-theme="pink"] [style*=";color:rgb(39, 174, 96)" i],
        html[data-theme="pink"] [style*=";color: rgb(39, 174, 96)" i],
        html[data-theme="pink"] [style*="; color:rgb(39, 174, 96)" i],
        html[data-theme="pink"] [style*="; color: rgb(39, 174, 96)" i] { color: #ff1493 !important; }
    </style>
    <script>document.documentElement.setAttribute('data-lang', localStorage.getItem('aeroponik-ui-lang') || 'de');</script>
    <script>
        // Dark Mode: gespeicherte Wahl, sonst Systemeinstellung -- vor dem ersten Zeichnen setzen (kein Aufblitzen)
        (function () {
            let th = null;
            try { th = localStorage.getItem('aeroponik-ui-theme'); } catch (e) {}
            if (th !== 'dark' && th !== 'light' && th !== 'pink')
                th = (window.matchMedia && matchMedia('(prefers-color-scheme: dark)').matches) ? 'dark' : 'light';
            document.documentElement.setAttribute('data-theme', th);
            // Diagramme (Canvas) zeichnen ihre Gitter-/Beschriftungsfarben fest ein -- im Dark Mode
            // werden die hellen Neutraltoene beim Setzen auf dunkle Entsprechungen umgebogen.
            const M = { '#eef1f6': '#262b33', '#c5ccd4': '#4a525c', '#ececec': '#30353d', '#eee': '#30353d',
                        '#f1f1f1': '#2a2f36', '#d0d4d9': '#4a525c', '#555': '#c3c9d1', '#777': '#a9b0b9',
                        '#2c3e50': '#e3e8ee', '#fff': '#1a1d22', 'rgba(0,0,0,0.45)': 'rgba(255,255,255,0.45)' };
            const P = window.CanvasRenderingContext2D && CanvasRenderingContext2D.prototype;
            if (!P) return;
            ['fillStyle', 'strokeStyle'].forEach(k => {
                const d = Object.getOwnPropertyDescriptor(P, k);
                if (!d || !d.set) return;
                Object.defineProperty(P, k, { configurable: true, enumerable: d.enumerable, get: d.get,
                    set(v) {
                        if (typeof v === 'string' && document.documentElement.getAttribute('data-theme') === 'dark') {
                            const m = M[v.toLowerCase()];
                            if (m) v = m;
                        }
                        d.set.call(this, v);
                    } });
            });
        })();
    </script>
</head>
<body>
    <div class="container">
        <div style="display:flex;justify-content:space-between;align-items:baseline;flex-wrap:wrap;gap:14px;margin-bottom:10px;">
            <h1 style="margin:0;">🌿 <span id="devNameHeader">Grow Center</span></h1>
            <div style="display:flex;align-items:baseline;gap:14px;flex-wrap:wrap;">
                <div id="ahtRow" style="font-size:1em;color:#555;white-space:nowrap;display:none;">
                    🌡️ <span id="ahtTemp">--</span>°C &nbsp; 💧 <span id="ahtHum">--</span>%<span id="ens160Co2Wrap" style="display:none;"> &nbsp; 🫧 <span id="ens160Co2">--</span> ppm CO2</span>
                </div>
                <div id="netzRow" style="font-size:1em;white-space:nowrap;padding:3px 10px;border-radius:12px;background:#d4edda;color:#155724;">⚡ <span id="netzText"><span class="de">Netz OK</span><span class="en">Mains OK</span></span></div>
                <div style="font-size:1.1em;color:#555;white-space:nowrap;">🕐 <span id="datetime">--</span></div>
                <!-- WLAN (seit 1.31.0): gruen = verbunden, rot = getrennt/Hotspot/Steuerung nicht erreichbar -->
                <span class="theme-btn" id="wifiIcon" title="WLAN">📶</span>
                <button class="theme-btn" id="themeBtn" onclick="toggleTheme()" title="Hell / Dunkel / Pink – Light / Dark / Pink">🌙</button>
                <!-- Raumlicht (seit 1.31.0 statt Karte auf der Startseite): nur sichtbar, wenn im Reiter Licht
                     ein Ausgang gewaehlt ist; gelb hinterlegt = an, ausgegraut = aus, halbtransparent = Node offline -->
                <button class="theme-btn" id="raumlichtBtn" onclick="toggleRaumlicht()" style="display:none;" title="Raumlicht an/aus – Room light on/off">💡</button>
                <div class="lang-toggle">
                    <button class="lang-btn" data-lang-btn="de" onclick="setLang('de')">DE</button>
                    <button class="lang-btn" data-lang-btn="en" onclick="setLang('en')">EN</button>
                </div>
            </div>
        </div>

        <div class="tabs">
            <button class="tab active" onclick="showTab('startseite', this)">🏠 <span class="de">Startseite</span><span class="en">Home</span></button>
            <button class="tab"        onclick="showTab('licht',      this)">💡 <span class="de">Licht</span><span class="en">Light</span></button>
            <button class="tab"        onclick="showTab('klima',      this)">🌡️ <span class="de">Klima</span><span class="en">Climate</span></button>
            <button class="tab"        onclick="showTab('aeroponik',  this)">🚿 <span class="de">Aeroponik</span><span class="en">Aeroponics</span></button>
            <button class="tab"        onclick="showTab('alarme',     this)">🔔 <span class="de">Alarme</span><span class="en">Alarms</span></button>
            <button class="tab"        onclick="showTab('system',     this)">⚙️ <span class="de">System</span><span class="en">System</span></button>
            <button class="tab"        onclick="showTab('charts',     this)">📈 <span class="de">Auswertung</span><span class="en">Analysis</span></button>
        </div>

)rawliteral"
#include "page_home.h"
#include "page_system.h"
#include "page_alarme.h"
#include "page_aeroponik.h"
#include "page_licht.h"
#include "page_klima.h"
#include "page_charts.h"
R"rawliteral(

    </div>
)rawliteral"
#include "page_script.h"
R"rawliteral(
</body>
</html>
)rawliteral";
