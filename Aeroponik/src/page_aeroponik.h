R"rawliteral(
        <!-- ============================================================ -->
        <!-- AEROPONIK — Tank, Ventile, Düsen-Überwachung, Umwälzpumpe      -->
        <!-- ============================================================ -->
        <div id="aeroponikTab" class="tab-content">

            <!-- Live-Status: Messwerte, Behaelter, Pumpen (seit FW 1.31.0 hier statt auf der Startseite) -->
            <div style="display:grid;grid-template-columns:repeat(auto-fill,minmax(260px,1fr));gap:15px;margin-bottom:20px;">
                <div class="status-box-info">
                    <strong>📊 <span class="de">Messwerte</span><span class="en">Readings</span></strong>
                    <!-- Flex statt festem 4er-Raster: ist der Drucksensor abgeschaltet (Box versteckt),
                         teilen sich Vorrat/Pflanze/Fuellstand die Zeile ohne Luecke -->
                    <div style="display:flex;gap:6px;font-size:0.95em;margin-top:10px;" class="aero-row">
                        <div class="sensor-box" style="padding:6px;"><div class="sensor-value" style="font-size:1.2em;" id="tempVorrat">--</div><div class="sensor-unit">°C <span class="de">Vorrat</span><span class="en">Reservoir</span></div></div>
                        <div class="sensor-box" style="padding:6px;"><div class="sensor-value" style="font-size:1.2em;" id="tempPflanze">--</div><div class="sensor-unit">°C <span class="de">Pflanze</span><span class="en">Plant</span></div></div>
                        <div class="sensor-box" id="druckSensorBox" style="padding:6px;"><div class="sensor-value" style="font-size:1.2em;" id="druckBar">--</div><div class="sensor-unit">bar <span class="de">Druck</span><span class="en">Pressure</span></div></div>
                        <div class="sensor-box" style="padding:6px;"><div class="sensor-value" style="font-size:1.2em;" id="volumenLiter">--</div><div class="sensor-unit">L <span class="de">Füllstand</span><span class="en">Fill Level</span></div></div>
                    </div>
                </div>

                <!-- Ventile-Status: Box nur sichtbar wenn mind. ein Behälter aktiv ist -->
                <div class="status-box-info" id="behaelterStatusCard" style="display:none;">
                    <strong>🚿 <span class="de">Behälter</span><span class="en">Reservoirs</span></strong>
                    <div id="behaelterStatusCards"></div>
                </div>

                <!-- Pumpe & Umwälzpumpe (beide automatisch) -->
                <div class="status-box-info">
                    <strong>💧 <span class="de">Pumpe &amp; Umwälzpumpe</span><span class="en">Pump &amp; Circulation Pump</span></strong>
                    <div style="display:flex;justify-content:space-between;align-items:center;margin-top:10px;">
                        <span style="font-size:0.9em;"><span class="de">Pumpe</span><span class="en">Pump</span></span>
                        <span id="pumpeBadge" style="background:#6c757d;color:white;padding:2px 10px;border-radius:10px;font-size:0.85em;">--</span>
                    </div>
                    <div style="display:flex;justify-content:space-between;align-items:center;margin-top:8px;">
                        <span style="font-size:0.9em;"><span class="de">Umwälzpumpe</span><span class="en">Circulation pump</span></span>
                        <span style="display:flex;align-items:center;gap:8px;">
                            <span id="umwaelzManInfo" style="font-size:0.78em;color:#888;"></span>
                            <button id="umwaelzBadge" onclick="umwaelzToggle()" title="An/Aus (manuell, max. 30 min)"
                                style="background:#6c757d;color:white;padding:2px 10px;border:none;border-radius:10px;font-size:0.85em;cursor:pointer;">--</button>
                        </span>
                    </div>
                </div>

            </div>

            <!-- Tank-Konfiguration -->
            <h3 class="section-heading">🪣 <span class="de">Tank-Konfiguration</span><span class="en">Tank Configuration</span></h3>
            <div id="tankConfigSection">
                <h4><span class="de">Füllstandssensor</span><span class="en">Level Sensor</span></h4>
                <div style="margin-bottom:20px;">
                    <div class="status-label"><span class="de">Sensor-Typ</span><span class="en">Sensor Type</span></div>
                    <select id="tankSensorTyp" onchange="toggleTankSensorUI()" style="width:100%;max-width:300px;padding:7px;border:1px solid #ddd;border-radius:4px;">
                        <option value="0">Ultraschall (HC-SR04/JSN-SR04T)</option>
                        <option value="1">Drucksensor (HX710B)</option>
                    </select>
                    <div style="font-size:0.78em;color:#d9822b;margin-top:3px;">
                        <span class="de">⚠️ Nach Wechsel + Speichern ist ein Neustart nötig (Reiter System → Neustart).</span>
                        <span class="en">⚠️ Requires a restart after changing + saving (System tab → Restart).</span>
                    </div>
                </div>

                <h4><span class="de">Tank Geometrie</span><span class="en">Tank Geometry</span></h4>
                <div style="display:grid;grid-template-columns:repeat(auto-fit,minmax(200px,1fr));gap:14px;margin-bottom:24px;">
                    <div>
                        <div class="status-label"><span class="de">Tankhöhe (mm)</span><span class="en">Tank Height (mm)</span></div>
                        <input type="number" id="tankHoehe" min="50" max="2000" style="width:100%;padding:7px;border:1px solid #ddd;border-radius:4px;">
                        <div style="font-size:0.78em;color:#888;margin-top:3px;"><span class="de">Innenhöhe des Tanks</span><span class="en">Inner height of the tank</span></div>
                    </div>
                    <div>
                        <div class="status-label"><span class="de">Radius unten (mm)</span><span class="en">Radius Bottom (mm)</span></div>
                        <input type="number" id="tankRadiusUnten" min="10" max="1000" style="width:100%;padding:7px;border:1px solid #ddd;border-radius:4px;">
                        <div style="font-size:0.78em;color:#888;margin-top:3px;"><span class="de">Halbmesser am Boden</span><span class="en">Radius at the bottom</span></div>
                    </div>
                    <div>
                        <div class="status-label"><span class="de">Radius oben (mm)</span><span class="en">Radius Top (mm)</span></div>
                        <input type="number" id="tankRadiusOben" min="10" max="1000" style="width:100%;padding:7px;border:1px solid #ddd;border-radius:4px;">
                        <div style="font-size:0.78em;color:#888;margin-top:3px;"><span class="de">Halbmesser am Rand</span><span class="en">Radius at the rim</span></div>
                    </div>
                </div>

                <div id="ultraschallKalibrierung">
                    <h4><span class="de">Sensor Kalibrierung — Ultraschall</span><span class="en">Sensor Calibration — Ultrasonic</span></h4>
                    <div style="display:grid;grid-template-columns:repeat(auto-fit,minmax(200px,1fr));gap:14px;margin-bottom:24px;">
                        <div>
                            <div class="status-label"><span class="de">Leer-Abstand (mm)</span><span class="en">Empty Distance (mm)</span></div>
                            <input type="number" id="sensorLeer" min="50" max="5000" style="width:100%;padding:7px;border:1px solid #ddd;border-radius:4px;">
                            <div style="font-size:0.78em;color:#888;margin-top:3px;"><span class="de">Sensor → Boden bei leerem Tank</span><span class="en">Sensor → bottom when tank is empty</span></div>
                        </div>
                        <div>
                            <div class="status-label"><span class="de">Min-Reichweite (mm)</span><span class="en">Min Range (mm)</span></div>
                            <input type="number" id="sensorMin" min="20" max="500" style="width:100%;padding:7px;border:1px solid #ddd;border-radius:4px;">
                            <div style="font-size:0.78em;color:#888;margin-top:3px;"><span class="de">Darunter = Tank voll (100%)</span><span class="en">Below = tank full (100%)</span></div>
                        </div>
                        <div>
                            <div class="status-label"><span class="de">Max-Reichweite (mm)</span><span class="en">Max Range (mm)</span></div>
                            <input type="number" id="sensorMax" min="100" max="10000" style="width:100%;padding:7px;border:1px solid #ddd;border-radius:4px;">
                            <div style="font-size:0.78em;color:#888;margin-top:3px;"><span class="de">Darüber = Messfehler, ignorieren</span><span class="en">Above = measurement error, ignore</span></div>
                        </div>
                        <div>
                            <div class="status-label"><span class="de">Offset (mm)</span><span class="en">Offset (mm)</span></div>
                            <input type="number" id="sensorOffset" min="-200" max="200" style="width:100%;padding:7px;border:1px solid #ddd;border-radius:4px;">
                            <div style="font-size:0.78em;color:#888;margin-top:3px;"><span class="de">Korrektur (+ = weiter, - = näher)</span><span class="en">Correction (+ = farther, - = closer)</span></div>
                        </div>
                    </div>

                    <div style="background:#e8f4fd;border-radius:8px;padding:12px;margin-bottom:20px;font-size:0.88em;border-left:4px solid #17a2b8;">
                        <strong><span class="de">Tipp:</span><span class="en">Tip:</span></strong>
                        <span class="de">Leer-Abstand = Min-Reichweite + Tankhöhe (wenn Sensor direkt am Tankrand sitzt).</span>
                        <span class="en">Empty distance = min range + tank height (if the sensor sits directly at the tank rim).</span><br>
                        <span class="de">Aktuell gemessener Sensorabstand:</span><span class="en">Currently measured sensor distance:</span> <strong id="tankSensorLive">-- mm</strong>
                    </div>
                </div>

                <div id="druckKalibrierung" hidden>
                    <h4><span class="de">Sensor Kalibrierung — Drucksensor</span><span class="en">Sensor Calibration — Pressure</span></h4>
                    <div style="display:grid;grid-template-columns:repeat(auto-fit,minmax(200px,1fr));gap:14px;margin-bottom:24px;">
                        <div>
                            <div class="status-label"><span class="de">Null-Rohwert (leer)</span><span class="en">Zero Raw Value (empty)</span></div>
                            <input type="number" id="druckNull" step="1" style="width:100%;padding:7px;border:1px solid #ddd;border-radius:4px;">
                            <div style="font-size:0.78em;color:#888;margin-top:3px;"><span class="de">Rohwert bei leerem Tank (0mm)</span><span class="en">Raw value with tank empty (0mm)</span></div>
                        </div>
                        <div>
                            <div class="status-label"><span class="de">Rohwert pro mm</span><span class="en">Raw Value per mm</span></div>
                            <input type="number" id="druckProMm" step="0.001" style="width:100%;padding:7px;border:1px solid #ddd;border-radius:4px;">
                            <div style="font-size:0.78em;color:#888;margin-top:3px;"><span class="de">Änderung des Rohwerts pro mm Wasserhöhe</span><span class="en">Raw value change per mm of water height</span></div>
                        </div>
                    </div>

                    <div style="background:#e8f4fd;border-radius:8px;padding:12px;margin-bottom:20px;font-size:0.88em;border-left:4px solid #17a2b8;">
                        <strong><span class="de">Tipp:</span><span class="en">Tip:</span></strong>
                        <span class="de">Bei leerem Tank "Null-Rohwert" auf den unten angezeigten Live-Rohwert setzen. Danach mit bekannter Menge auffüllen und "Rohwert pro mm" = (neuer Rohwert − Null-Rohwert) / Wasserhöhe(mm) berechnen.</span>
                        <span class="en">With the tank empty, set "Zero Raw Value" to the live raw value shown below. Then fill with a known amount and compute "Raw Value per mm" = (new raw value − zero raw value) / water height(mm).</span><br>
                        <span class="de">Aktuell gemessener Roh-Druckwert:</span><span class="en">Currently measured raw pressure value:</span> <strong id="tankDruckLive">-- </strong>
                    </div>
                </div>

                <div style="text-align:center;">
                    <button class="button button-on" onclick="saveTankKonfig()">💾 <span class="de">Speichern</span><span class="en">Save</span></button>
                </div>
            </div>

            <!-- Ventile-Konfiguration -->
            <h3 class="section-heading">🚿 <span class="de">Ventile-Konfiguration</span><span class="en">Valve Configuration</span></h3>
            <!-- Betriebsart (seit FW 1.28.0): Ventilbetrieb wie bisher oder "Nur Pumpe" (alle Duesen
                 direkt an der Pumpe, Pumpe nach Spruehzeit an/aus, keine Ventile, keine Ueberwachung) -->
            <div style="margin-bottom:15px; padding:12px; background:#e8f5e9; border-radius:8px; border-left:4px solid #28a745;">
                <label><span class="de">Betriebsart</span><span class="en">Operating mode</span>:
                    <select id="bewModus" onchange="updateBewModus();saveVentilConfig()" style="padding:4px;">
                        <option value="0" class="i18n-opt" data-de="Ventile (Behälter einzeln, mit Überwachung)" data-en="Valves (reservoirs one by one, monitored)">Ventile (Behälter einzeln, mit Überwachung)</option>
                        <option value="1" class="i18n-opt" data-de="Nur Pumpe (alle Düsen gleichzeitig)" data-en="Pump only (all nozzles at once)">Nur Pumpe (alle Düsen gleichzeitig)</option>
                    </select>
                </label>
                <div id="nurPumpeFields" style="display:none;margin-top:10px;">
                    <div style="font-size:0.82em;color:#888;margin-bottom:4px;"><span class="de">☀ Lichtphase</span><span class="en">☀ Light phase</span></div>
                    <div style="display:grid;grid-template-columns:1fr 1fr;gap:12px;max-width:400px;margin-bottom:10px;">
                        <label style="font-size:0.9em;"><span class="de">Sprühzeit (s)</span><span class="en">Spray time (s)</span><br>
                            <input type="number" id="npSpray" min="1" max="120" style="width:100%;padding:4px;" onchange="saveVentilConfig()"></label>
                        <label style="font-size:0.9em;"><span class="de">Pausenzeit (min)</span><span class="en">Pause time (min)</span><br>
                            <input type="number" id="npPause" min="1" max="60" style="width:100%;padding:4px;" onchange="saveVentilConfig()"></label>
                    </div>
                    <div style="font-size:0.82em;color:#888;margin-bottom:4px;"><span class="de">🌙 Dunkelphase</span><span class="en">🌙 Dark phase</span></div>
                    <div style="display:grid;grid-template-columns:1fr 1fr;gap:12px;max-width:400px;margin-bottom:10px;">
                        <label style="font-size:0.9em;"><span class="de">Sprühzeit (s)</span><span class="en">Spray time (s)</span><br>
                            <input type="number" id="npSprayDunkel" min="1" max="120" style="width:100%;padding:4px;" onchange="saveVentilConfig()"></label>
                        <label style="font-size:0.9em;"><span class="de">Pausenzeit (min)</span><span class="en">Pause time (min)</span><br>
                            <input type="number" id="npPauseDunkel" min="1" max="60" style="width:100%;padding:4px;" onchange="saveVentilConfig()"></label>
                    </div>
                    <div style="display:flex;align-items:center;gap:10px;flex-wrap:wrap;">
                        <button id="npJetztBtn" onclick="nurPumpeJetzt()" style="background:#17a2b8;color:white;border:none;padding:6px 12px;border-radius:4px;cursor:pointer;font-size:0.85em;">💧 <span class="de">Jetzt sprühen</span><span class="en">Spray now</span></button>
                        <span id="npStatus" style="font-size:0.85em;color:#555;"></span>
                    </div>
                    <div style="font-size:0.78em;color:#888;margin-top:6px;">
                        <span class="de">Alle Düsen hängen direkt an der Pumpe: sie läuft die Sprühzeit lang, danach folgt die Pause. Die Ventile bleiben zu, Druckaufbau und Düsen-Überwachung sind aus. Die Einstellungen des Ventilbetriebs bleiben gespeichert.</span>
                        <span class="en">All nozzles are connected directly to the pump: it runs for the spray time, then pauses. The valves stay closed, pressure build-up and nozzle monitoring are off. The valve-mode settings are kept.</span>
                    </div>
                </div>
            </div>
            <div id="ventilModusFields">
            <div style="margin-bottom:15px; padding:12px; background:#f0f8ff; border-radius:8px; border-left:4px solid #17a2b8;">
                <div>
                    <label><span class="de">Druckaufbau (Vorlauf)</span><span class="en">Pressure build-up</span>: <input type="number" id="druckaufbau" min="0" max="30" style="width:55px;" onchange="saveVentilConfig()"> s</label>
                    <div style="font-size:0.8em;color:#6c757d;margin-top:2px;"><span class="de">Pumpe läuft so lange bei geschlossenem Düsenventil und füllt den Druckspeicher. Beim Öffnen geht sie aus — gesprüht wird aus dem Speicher, und das Anlaufen der Pumpe kann die Durchfluss-Impulse nicht verfälschen. Gezählt wird nur, solange das Ventil offen ist. 0 = kein Druckaufbau, Pumpe läuft dann während des Sprühens.</span><span class="en">Pump runs this long with the nozzle valve closed and fills the pressure accumulator. It switches off when the valve opens — spraying comes from the accumulator, so the pump starting cannot distort the flow pulses. Pulses are only counted while the valve is open. 0 = no build-up, the pump then runs while spraying.</span></div>
                </div>
                <div style="margin-top:12px;">
                    <label><span class="de">Dosierung</span><span class="en">Dosing</span>:
                        <select id="dosierModus" onchange="updateDosierModus();saveVentilConfig()" style="padding:4px;">
                            <option value="0" class="i18n-opt" data-de="nach Zeit (Öffnungszeit)" data-en="by time (opening time)">nach Zeit (Öffnungszeit)</option>
                            <option value="1" class="i18n-opt" data-de="nach Menge (Durchfluss-Impulse)" data-en="by amount (flow pulses)">nach Menge (Durchfluss-Impulse)</option>
                        </select>
                    </label>
                    <div style="font-size:0.8em;color:#6c757d;margin-top:2px;"><span class="de">Nach Menge: das Düsenventil schließt, sobald die eingestellte Impulszahl durch den Durchflussmesser gelaufen ist — alle Behälter bekommen so dieselbe Menge, egal wie stark die Düse sprüht. Die dafür gebrauchte Laufzeit überwacht die Düsen-Überwachung (länger = Düse setzt zu). Sicherheitslimit: doppelte erwartete Laufzeit (ohne gelernten Sollwert 60 s), dann schließt das Ventil und es kommt eine Meldung.</span><span class="en">By amount: the nozzle valve closes as soon as the set number of pulses has passed the flow meter — every reservoir gets the same amount regardless of nozzle throughput. The nozzle monitor watches the runtime this takes (longer = nozzle clogging). Safety limit: twice the expected runtime (60 s without a learned reference), then the valve closes and a notification is sent.</span></div>
                </div>
            </div>

            <!-- Sprühschema (LPA-Betriebsprotokoll Punkt 2/3): fertige Licht-/Dunkelphase-Profile
                 zum Vorbefüllen aller Zeitfelder — danach normal pruefen/anpassen und speichern. -->
            <div style="margin-bottom:15px; padding:12px; background:#fff8e1; border-radius:8px; border-left:4px solid #ffc107;">
                <div style="display:flex;align-items:center;gap:8px;flex-wrap:wrap;">
                    <span style="font-size:0.9em;"><span class="de">Sprühschema übernehmen</span><span class="en">Apply spray schema</span>:</span>
                    <select id="sprayScheme" style="padding:6px;border:1px solid #ddd;border-radius:4px;">
                        <option value="phase1" class="i18n-opt" data-de="Phase 1: Junge Pflanzen" data-en="Phase 1: Young plants">Phase 1: Junge Pflanzen</option>
                        <option value="phase2" class="i18n-opt" data-de="Phase 2: Große Pflanzen" data-en="Phase 2: Large plants">Phase 2: Große Pflanzen</option>
                    </select>
                    <button onclick="applySprayScheme()" style="background:#f39c12;color:white;border:none;padding:7px 16px;border-radius:5px;cursor:pointer;font-size:0.9em;">
                        <span class="de">Übernehmen</span><span class="en">Apply</span></button>
                </div>
                <div style="font-size:0.78em;color:#888;margin-top:6px;">
                    <span class="de">Füllt Licht- und Dunkelphase-Zeiten unten mit den Richtwerten aus dem LPA-Betriebsprotokoll — anschließend prüfen/anpassen und speichern.</span>
                    <span class="en">Fills in the light/dark-phase times below with the reference values from the LPA operating protocol — review/adjust and save afterward.</span>
                </div>
            </div>

            <div style="margin-bottom:15px; padding:12px; background:#f0f8ff; border-radius:8px; border-left:4px solid #17a2b8;">
                <div style="display:flex;justify-content:space-between;align-items:center;flex-wrap:wrap;gap:8px;">
                    <label><input type="checkbox" id="gleicheZeiten" onchange="onGleicheZeitenChange()"> <span class="de">Gleiche Zeiten für alle Behälter</span><span class="en">Same times for all reservoirs</span></label>
                    <span id="lichtStatusBadge" style="padding:2px 10px;border-radius:10px;font-size:0.8em;background:#6c757d;color:white;">--</span>
                </div>
                <div id="gleicheZeitenFields" style="display:none;margin-top:10px;">
                    <div style="font-size:0.82em;color:#888;margin-bottom:4px;"><span class="de">☀ Lichtphase</span><span class="en">☀ Light phase</span></div>
                    <div style="display:grid;grid-template-columns:1fr 1fr;gap:12px;max-width:400px;margin-bottom:10px;">
                        <label class="dos-zeit" style="font-size:0.9em;"><span class="de">Öffnungszeit (s)</span><span class="en">Opening time (s)</span><br>
                            <input type="number" id="oeffnungGemeinsam" min="1" max="60" style="width:100%;padding:4px;" onchange="applyGleicheZeiten()">
                        </label>
                        <label class="dos-menge" style="font-size:0.9em;display:none;"><span class="de">Menge (Impulse)</span><span class="en">Amount (pulses)</span><br>
                            <input type="number" id="mengeGemeinsam" min="1" max="255" style="width:100%;padding:4px;" onchange="applyGleicheZeiten()">
                        </label>
                        <label style="font-size:0.9em;"><span class="de">Pausenzeit (min)</span><span class="en">Pause time (min)</span><br>
                            <input type="number" id="pauseGemeinsam" min="1" max="60" style="width:100%;padding:4px;" onchange="applyGleicheZeiten()">
                        </label>
                    </div>
                    <div style="font-size:0.82em;color:#888;margin-bottom:4px;"><span class="de">🌙 Dunkelphase</span><span class="en">🌙 Dark phase</span></div>
                    <div style="display:grid;grid-template-columns:1fr 1fr;gap:12px;max-width:400px;">
                        <label class="dos-zeit" style="font-size:0.9em;"><span class="de">Öffnungszeit (s)</span><span class="en">Opening time (s)</span><br>
                            <input type="number" id="oeffnungGemeinsamDunkel" min="1" max="60" style="width:100%;padding:4px;" onchange="applyGleicheZeiten()">
                        </label>
                        <label class="dos-menge" style="font-size:0.9em;display:none;"><span class="de">Menge (Impulse)</span><span class="en">Amount (pulses)</span><br>
                            <input type="number" id="mengeGemeinsamDunkel" min="1" max="255" style="width:100%;padding:4px;" onchange="applyGleicheZeiten()">
                        </label>
                        <label style="font-size:0.9em;"><span class="de">Pausenzeit (min)</span><span class="en">Pause time (min)</span><br>
                            <input type="number" id="pauseGemeinsamDunkel" min="1" max="60" style="width:100%;padding:4px;" onchange="applyGleicheZeiten()">
                        </label>
                    </div>
                </div>
                <div style="font-size:0.78em;color:#888;margin-top:6px;">
                    <span class="de">Aktiv laufen alle aktiven Behälter direkt nacheinander in einem Durchlauf, danach folgt eine gemeinsame Pause.</span>
                    <span class="en">When active, all active reservoirs run back-to-back in one pass, followed by one shared pause.</span>
                </div>
            </div>

            <div id="behaelterCards" style="display:grid; grid-template-columns:repeat(auto-fit,minmax(280px,1fr)); gap:15px;"></div>
            </div><!-- /ventilModusFields -->

            <div style="text-align:center; margin-top:20px;">
                <button class="button button-on" onclick="saveVentilConfig()">💾 <span class="de">Speichern</span><span class="en">Save</span></button>
            </div>

            <div style="margin-top:24px;padding:16px;background:#fff8e1;border-radius:8px;border-left:4px solid #ffc107;">
                <div style="display:flex;justify-content:space-between;align-items:center;margin-bottom:12px;">
                    <h4 style="margin:0;">🔌 <span class="de">Ausgangstest</span><span class="en">Output Test</span></h4>
                    <button id="pcfTestToggle" onclick="togglePcfTest()"
                        style="background:#e74c3c;color:white;border:none;padding:8px 16px;border-radius:4px;cursor:pointer;font-size:0.9em;">
                        <span class="de">Test starten</span><span class="en">Start Test</span></button>
                </div>
                <div id="pcfTestWarning" style="display:none;margin-bottom:12px;padding:8px;background:#f8d7da;border-radius:4px;font-size:0.85em;color:#721c24;">
                    ⚠ <span class="de">Automatische Ventil-/Pumpensteuerung pausiert! Der Testmodus endet spätestens nach 30 Minuten automatisch (mit Benachrichtigung).</span><span class="en">Automatic valve/pump control paused! Test mode ends automatically after 30 minutes at the latest (with a notification).</span>
                </div>
                <div id="pcfTestPendingInfo" style="display:none;margin-bottom:12px;padding:8px;background:#fff3cd;border-radius:4px;font-size:0.85em;color:#856404;">
                    ⏳ <span class="de">Wird aktiviert, sobald der laufende Gießzyklus beendet ist …</span><span class="en">Activating once the current watering cycle finishes …</span>
                </div>
                <div id="pcfTestButtons" style="display:grid;grid-template-columns:repeat(3,1fr);gap:8px;opacity:0.4;pointer-events:none;">
                    <button id="pcf_btn_0" onclick="pcfToggle(0)" class="pcf-btn"><span>AUS</span><br><small><span class="de">Ventil 1 (Beh. 1)</span><span class="en">Valve 1 (Res. 1)</span></small></button>
                    <button id="pcf_btn_1" onclick="pcfToggle(1)" class="pcf-btn"><span>AUS</span><br><small><span class="de">Ventil 2 (Beh. 2)</span><span class="en">Valve 2 (Res. 2)</span></small></button>
                    <button id="pcf_btn_2" onclick="pcfToggle(2)" class="pcf-btn"><span>AUS</span><br><small><span class="de">Ventil 3 (Beh. 3)</span><span class="en">Valve 3 (Res. 3)</span></small></button>
                    <button id="pcf_btn_3" onclick="pcfToggle(3)" class="pcf-btn"><span>AUS</span><br><small><span class="de">Ventil 4 (Beh. 4)</span><span class="en">Valve 4 (Res. 4)</span></small></button>
                    <button id="pcf_btn_4" onclick="pcfToggle(4)" class="pcf-btn"><span>AUS</span><br><small><span class="de">Umwälzpumpe</span><span class="en">Circulation Pump</span></small></button>
                    <button id="pcf_btn_5" onclick="pcfToggle(5)" class="pcf-btn"><span>AUS</span><br><small><span class="de">Pumpe</span><span class="en">Pump</span></small></button>
                </div>
            </div>

            <!-- Drucksensor (Pumpendruck, GPIO5): nur An/Aus -- Anzeige auf der Startseite entfaellt
                 komplett, solange hier deaktiviert (Sensor evtl. nicht verbaut/defekt). -->
            <div style="margin-top:20px;padding:16px;background:#f0f8ff;border-radius:8px;border-left:4px solid #17a2b8;">
                <div style="display:flex;justify-content:space-between;align-items:center;">
                    <strong>📟 <span class="de">Drucksensor (Pumpendruck)</span><span class="en">Pressure Sensor (Pump)</span></strong>
                    <label style="display:flex;align-items:center;gap:8px;cursor:pointer;">
                        <span style="font-size:0.9em;"><span class="de">Aktiv</span><span class="en">Active</span></span>
                        <input type="checkbox" id="druckSensorEnabled" onchange="saveDruckSensorConfig()" style="width:18px;height:18px;">
                    </label>
                </div>
                <div style="font-size:0.78em;color:#888;margin-top:8px;">
                    <span class="de">Deaktivieren, falls der Sensor nicht verbaut oder defekt ist — die Druckanzeige verschwindet dann von der Startseite.</span>
                    <span class="en">Disable if the sensor isn't installed or is faulty — the pressure card then disappears from the home page.</span>
                </div>
                <span id="druckSensorSaveStatus" style="font-size:0.85em;color:#888;"></span>
            </div>

            <!-- Duesen-Ueberwachung: zaehlt pro Giesszyklus die Durchflussmesser-Impulse und
                 vergleicht die Rate (Impulse/s) optional gegen einen erwarteten Wert je Behaelter -- bei zu grosser Abweichung (verstopfte Duese oder Leck)
                 geht eine Benachrichtigung ueber die konfigurierten Kanaele raus. -->
            <div style="margin-top:20px;padding:16px;background:#fff3e0;border-radius:8px;border-left:4px solid #fb8c00;">
                <h4 style="margin:0 0 12px 0;">🚿 <span class="de">Düsen-Überwachung</span><span class="en">Nozzle Monitoring</span></h4>

                <div style="font-size:0.78em;color:#888;margin-bottom:12px;">
                    <span class="de">Zählt bei jedem Gießzyklus die Durchflussmesser-Impulse je Behälter (roh, ohne Umrechnung in ml — Mengen lassen sich bei Bedarf aus dem SD-Log ermitteln). Soll/Ist-Vergleich + Alarm sind optional.</span>
                    <span class="en">Counts the flow meter pulses per reservoir on every watering cycle (raw, not converted to ml — amounts can be derived from the SD log if needed). Target/actual comparison + alert are optional.</span>
                </div>

                <div style="display:grid;grid-template-columns:repeat(auto-fit,minmax(180px,1fr));gap:12px;margin-bottom:16px;">
                    <div class="sensor-box" style="padding:8px;"><div class="sensor-value" style="font-size:1.2em;" id="flowmonLast1">--</div><div class="sensor-unit"><span class="de">Impulse Beh. 1 (letzter Zyklus)</span><span class="en">Pulses res. 1 (last cycle)</span></div></div>
                    <div class="sensor-box" style="padding:8px;"><div class="sensor-value" style="font-size:1.2em;" id="flowmonLast2">--</div><div class="sensor-unit"><span class="de">Impulse Beh. 2 (letzter Zyklus)</span><span class="en">Pulses res. 2 (last cycle)</span></div></div>
                    <div class="sensor-box" style="padding:8px;"><div class="sensor-value" style="font-size:1.2em;" id="flowmonLast3">--</div><div class="sensor-unit"><span class="de">Impulse Beh. 3 (letzter Zyklus)</span><span class="en">Pulses res. 3 (last cycle)</span></div></div>
                    <div class="sensor-box" style="padding:8px;"><div class="sensor-value" style="font-size:1.2em;" id="flowmonLast4">--</div><div class="sensor-unit"><span class="de">Impulse Beh. 4 (letzter Zyklus)</span><span class="en">Pulses res. 4 (last cycle)</span></div></div>
                </div>

                <div style="display:flex;align-items:center;gap:8px;margin-bottom:12px;">
                    <label style="display:flex;align-items:center;gap:8px;cursor:pointer;">
                        <input type="checkbox" id="flowmonEnabled" style="width:18px;height:18px;">
                        <span class="de">Soll/Ist-Vergleich + Alarm aktiv</span><span class="en">Target/actual comparison + alert active</span>
                    </label>
                </div>

                <div style="display:grid;grid-template-columns:repeat(auto-fit,minmax(180px,1fr));gap:12px;margin-bottom:12px;">
                    <div>
                        <div class="status-label"><span class="de">Erwartet Beh. 1 (Impulse/s)</span><span class="en">Expected res. 1 (pulses/s)</span></div>
                        <input type="number" id="flowmonSoll1" min="0" step="0.1" style="width:100%;padding:7px;border:1px solid #ddd;border-radius:4px;">
                    </div>
                    <div>
                        <div class="status-label"><span class="de">Erwartet Beh. 2 (Impulse/s)</span><span class="en">Expected res. 2 (pulses/s)</span></div>
                        <input type="number" id="flowmonSoll2" min="0" step="0.1" style="width:100%;padding:7px;border:1px solid #ddd;border-radius:4px;">
                    </div>
                    <div>
                        <div class="status-label"><span class="de">Erwartet Beh. 3 (Impulse/s)</span><span class="en">Expected res. 3 (pulses/s)</span></div>
                        <input type="number" id="flowmonSoll3" min="0" step="0.1" style="width:100%;padding:7px;border:1px solid #ddd;border-radius:4px;">
                    </div>
                    <div>
                        <div class="status-label"><span class="de">Erwartet Beh. 4 (Impulse/s)</span><span class="en">Expected res. 4 (pulses/s)</span></div>
                        <input type="number" id="flowmonSoll4" min="0" step="0.1" style="width:100%;padding:7px;border:1px solid #ddd;border-radius:4px;">
                    </div>
                    <div>
                        <div class="status-label"><span class="de">Toleranz (%)</span><span class="en">Tolerance (%)</span></div>
                        <input type="number" id="flowmonToleranz" min="1" max="100" style="width:100%;padding:7px;border:1px solid #ddd;border-radius:4px;">
                    </div>
                </div>
                <div style="font-size:0.78em;color:#888;margin-bottom:12px;">
                    <span class="de">Steht für einen Behälter noch kein Sollwert (0), wird er automatisch vom nächsten Gießzyklus übernommen — manuelles Eintragen ist nur zum Überschreiben nötig.</span>
                    <span class="en">If a reservoir has no target yet (0), it is learned automatically from the next watering cycle — manual entry is only needed to override it.</span>
                </div>

                <button onclick="saveFlowMonConfig()" style="background:#27ae60;color:white;border:none;padding:9px 22px;border-radius:5px;cursor:pointer;font-size:0.95em;">
                    <span class="de">Speichern</span><span class="en">Save</span></button>
                <button onclick="resetFlowMonSollwerte()" style="background:#6c757d;color:white;border:none;padding:9px 22px;border-radius:5px;cursor:pointer;font-size:0.95em;">
                    <span class="de">Sollwerte löschen</span><span class="en">Clear targets</span></button>
                <span id="flowmonSaveStatus" style="font-size:0.85em;color:#888;margin-left:8px;"></span>
            </div>

            <!-- Umwälzpumpe-Steuerung (Vorratsbehälter-Zirkulation) -->
            <div style="margin-top:24px;padding:16px;background:#f0f8ff;border-radius:8px;border-left:4px solid #17a2b8;">
                <h4 style="margin:0 0 8px 0;">🔄 <span class="de">Umwälzpumpe</span><span class="en">Circulation Pump</span></h4>
                <div style="font-size:0.78em;color:#888;margin-bottom:12px;">
                    <span class="de">Zirkulationspumpe im Vorratsbehälter (GPIO47), läuft im eingestellten Takt, sobald mindestens ein Behälter aktiviert ist — unabhängig davon, ob gerade tatsächlich gewässert wird. Ist kein Behälter aktiviert, bleibt sie aus.</span>
                    <span class="en">Circulation pump in the reservoir tank (GPIO47), runs on the configured cycle whenever at least one reservoir is enabled — regardless of whether it's currently watering. Stays off if no reservoir is enabled.</span>
                </div>
                <div style="display:flex;justify-content:space-between;align-items:center;margin-bottom:16px;">
                    <label style="display:flex;align-items:center;gap:8px;cursor:pointer;">
                        <span style="font-size:0.9em;"><span class="de">Aktiv</span><span class="en">Active</span></span>
                        <input type="checkbox" id="umwEnabled" style="width:18px;height:18px;">
                    </label>
                </div>
                <div style="display:grid;grid-template-columns:1fr 1fr;gap:12px;margin-bottom:16px;">
                    <div>
                        <div class="status-label"><span class="de">Laufzeit (s)</span><span class="en">Run time (s)</span></div>
                        <input type="number" id="umwLaufzeit" min="1" max="255" style="width:100%;padding:7px;border:1px solid #ddd;border-radius:4px;">
                    </div>
                    <div>
                        <div class="status-label"><span class="de">Pause (min)</span><span class="en">Pause (min)</span></div>
                        <input type="number" id="umwPause" min="1" max="255" style="width:100%;padding:7px;border:1px solid #ddd;border-radius:4px;">
                    </div>
                </div>
                <div style="display:flex;gap:8px;align-items:center;">
                    <button onclick="saveUmwaelzForm()"
                        style="background:#27ae60;color:white;border:none;padding:9px 22px;border-radius:5px;cursor:pointer;font-size:0.95em;">
                        <span class="de">Speichern</span><span class="en">Save</span></button>
                    <span id="umwSaveStatus" style="font-size:0.85em;color:#888;"></span>
                </div>
            </div>

        </div>
)rawliteral"
