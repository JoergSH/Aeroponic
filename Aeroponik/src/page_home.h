R"rawliteral(
        <!-- ============================================================ -->
        <!-- STARTSEITE — reine Information, read-only                    -->
        <!-- ============================================================ -->
        <div id="startseiteTab" class="tab-content active">
            <div style="display:grid;grid-template-columns:repeat(auto-fill,minmax(260px,1fr));gap:15px;">

                <!-- Messwerte Zelt (alles außer PPFD). Aeroponik-Werte, Behaelter und Pumpen
                     stehen seit FW 1.31.0 oben im Reiter Aeroponik. -->
                <div class="status-box-info">
                    <strong>🌡️ <span class="de">Zeltwerte</span><span class="en">Tent</span></strong>
                    <div id="messwerteExtra"></div>
                </div>

                <!-- Licht (PPFD) & Zeitplan -->
                <div class="status-box-info">
                    <strong>☀ <span class="de">Licht (PPFD) &amp; Zeitplan</span><span class="en">Light (PPFD) &amp; Schedule</span></strong>
                    <div id="lichtsensorData" style="display:none;margin-top:10px;">
                        <div class="sensor-box" style="padding:8px;"><div class="sensor-value" style="font-size:1.4em;" id="lichtPpfd">--</div><div class="sensor-unit">µmol/m²/s PPFD</div></div>
                        <div id="lichtSatBox" style="display:none;margin-top:8px;padding:6px;background:#fde8e8;border-radius:4px;text-align:center;color:#e74c3c;font-weight:bold;font-size:0.85em;"><span class="de">SAT! Sensor gesättigt</span><span class="en">SAT! Sensor saturated</span></div>
                        <div id="lichtMissingBox" style="display:none;margin-top:8px;padding:6px;background:#fde8e8;border-radius:4px;text-align:center;color:#e74c3c;font-weight:bold;font-size:0.85em;">⚠ <span class="de">Lichtsensor fehlt/defekt</span><span class="en">Light sensor missing/faulty</span></div>
                        <canvas id="spektrumChart" width="320" height="110"
                            style="margin-top:10px;border-radius:6px;display:block;max-width:100%;background:#111;"></canvas>
                        <div style="text-align:right;font-size:0.75em;color:#aaa;margin-top:4px;">
                            <span class="de">Zuletzt:</span><span class="en">Last:</span> <span id="lichtAge">--</span>
                        </div>
                    </div>
                    <div id="schedPhaseRow" style="display:flex;justify-content:space-between;align-items:center;margin-top:12px;">
                        <span style="font-size:0.85em;color:#6c757d;"><span class="de">Zeitplan</span><span class="en">Schedule</span></span>
                        <div id="schedPhase" style="padding:2px 10px;border-radius:10px;background:#f0f0f0;font-size:0.8em;">—</div>
                    </div>
                    <canvas id="schedChart" width="800" height="130"
                        style="width:100%;border-radius:6px;margin-top:6px;"></canvas>

                    <!-- Nur sichtbar wenn der Zeitplan deaktiviert ist: manuelle Helligkeit
                         statt der Zeitrampe, analog zur manuellen Luefter-Leistung -->
                    <div id="schedManualRow" style="display:none;margin-top:12px;">
                        <div style="display:flex;justify-content:space-between;align-items:center;font-size:0.85em;color:#6c757d;margin-bottom:4px;">
                            <span class="de">Zeitplan deaktiviert — manuelle Helligkeit</span><span class="en">Schedule disabled — manual brightness</span>
                            <span id="schedManualValue">--%</span>
                        </div>
                        <input type="range" id="schedManualSlider" min="0" max="100" value="0" style="width:100%;"
                            oninput="onSchedManualSliderInput()" onchange="onSchedManualSliderChange()">
                    </div>
                </div>

                <!-- CO2-Steuerung + Abluftluefter, gemeinsame Box (Nutzerwunsch), Abschnitte
                     je nach Bedarf einzeln sichtbar (CO2 nur wenn aktiv, Luefter nur wenn der
                     aktive Ausgang online ist) -->
                <div class="status-box-info" id="co2FanStatusCard" style="display:none;">
                    <div id="co2StatusSection" style="display:none;">
                        <div style="display:flex;justify-content:space-between;align-items:center;">
                            <strong>🌫️ CO2-<span class="de">Steuerung</span><span class="en">Control</span></strong>
                            <span id="co2OutputBadge" style="background:#6c757d;color:white;padding:2px 10px;border-radius:10px;font-size:0.85em;">--</span>
                        </div>
                        <div class="status-pair" style="display:grid;grid-template-columns:1fr 1fr;gap:8px;font-size:0.95em;margin-top:10px;">
                            <div class="sensor-box" style="padding:8px;"><div class="sensor-value" style="font-size:1.4em;" id="co2StatusNow">--</div><div class="sensor-unit">ppm CO2</div></div>
                            <div class="sensor-box" style="padding:8px;"><div class="sensor-value" style="font-size:1.4em;" id="co2StatusRange">--</div><div class="sensor-unit">Min / Max</div></div>
                        </div>
                    </div>

                    <div id="fanStatusSection" style="display:none;margin-top:14px;padding-top:14px;">
                        <div style="display:flex;justify-content:space-between;align-items:center;">
                            <strong>🌀 <span class="de">Abluftlüfter</span><span class="en">Exhaust Fan</span></strong>
                            <span id="fanModeBadge" style="background:#6c757d;color:white;padding:2px 10px;border-radius:10px;font-size:0.85em;">--</span>
                        </div>
                        <div class="status-pair" style="display:grid;grid-template-columns:1fr 1fr;gap:8px;font-size:0.95em;margin-top:10px;">
                            <div class="sensor-box" style="padding:8px;"><div class="sensor-value" style="font-size:1.4em;" id="fanPercent">--</div><div class="sensor-unit">% <span class="de">Leistung</span><span class="en">Power</span></div></div>
                            <div class="sensor-box" style="padding:8px;" id="fanRpmBox"><div class="sensor-value" style="font-size:1.4em;" id="fanRpm">--</div><div class="sensor-unit">RPM</div></div>
                        </div>
                        <div id="fanVpdRow" class="status-pair" style="display:none;grid-template-columns:1fr 1fr;gap:8px;font-size:0.95em;margin-top:8px;">
                            <div class="sensor-box" style="padding:8px;"><div class="sensor-value" style="font-size:1.4em;" id="fanVpdIst">--</div><div class="sensor-unit">kPa <span class="de">VPD Blatt (Ist)</span><span class="en">leaf VPD (actual)</span></div></div>
                            <div class="sensor-box" style="padding:8px;"><div class="sensor-value" style="font-size:1.4em;" id="fanVpdSoll">--</div><div class="sensor-unit">kPa <span class="de">Ziel</span><span class="en">target</span></div></div>
                        </div>
                        <div id="fanManualSliderRow" style="display:none;margin-top:12px;">
                            <div style="display:flex;justify-content:space-between;align-items:center;font-size:0.85em;color:#6c757d;margin-bottom:4px;">
                                <span class="de">Manuelle Leistung</span><span class="en">Manual power</span>
                                <span id="fanManualSliderValue">--%</span>
                            </div>
                            <input type="range" id="fanManualSlider" min="0" max="100" value="0" style="width:100%;"
                                oninput="onFanManualSliderInput()" onchange="onFanManualSliderChange()">
                        </div>
                    </div>
                </div>

                <!-- Luftbefeuchtung-Steuerung — eigene Statuskarte, gleiches Muster wie CO2 -->
                <div class="status-box-info" id="humidStatusCard" style="display:none;">
                    <div style="display:flex;justify-content:space-between;align-items:center;">
                        <strong>💧 <span class="de">Luftbefeuchtung</span><span class="en">Humidification</span></strong>
                        <span id="humidOutputBadge" style="background:#6c757d;color:white;padding:2px 10px;border-radius:10px;font-size:0.85em;">--</span>
                    </div>
                    <div class="status-pair" style="display:grid;grid-template-columns:1fr 1fr;gap:8px;font-size:0.95em;margin-top:10px;">
                        <div class="sensor-box" style="padding:8px;"><div class="sensor-value" style="font-size:1.4em;" id="humidStatusNow">--</div><div class="sensor-unit">% <span class="de">Feuchte</span><span class="en">Humidity</span></div></div>
                        <div class="sensor-box" style="padding:8px;"><div class="sensor-value" style="font-size:1.4em;" id="humidStatusRange">--</div><div class="sensor-unit" id="humidStatusRangeUnit">Min / Max</div></div>
                    </div>
                </div>

                <!-- Zeltheizung (heizctrl.h) -->
                <div class="status-box-info" id="heizStatusCard" style="display:none;">
                    <div style="display:flex;justify-content:space-between;align-items:center;">
                        <strong>🔥 <span class="de">Zeltheizung</span><span class="en">Tent heater</span></strong>
                        <span id="heizOutputBadge" style="background:#6c757d;color:white;padding:2px 10px;border-radius:10px;font-size:0.85em;">--</span>
                    </div>
                    <div class="status-pair" style="display:grid;grid-template-columns:1fr 1fr;gap:8px;font-size:0.95em;margin-top:10px;">
                        <div class="sensor-box" style="padding:8px;"><div class="sensor-value" style="font-size:1.4em;" id="heizStatusNow">--</div><div class="sensor-unit">°C <span class="de">Zelt</span><span class="en">tent</span></div></div>
                        <div class="sensor-box" style="padding:8px;"><div class="sensor-value" style="font-size:1.4em;" id="heizStatusSoll">--</div><div class="sensor-unit" id="heizStatusSollUnit">°C Soll</div></div>
                    </div>
                </div>

                <!-- Entfeuchter (entfctrl.h) -->
                <div class="status-box-info" id="entfStatusCard" style="display:none;">
                    <div style="display:flex;justify-content:space-between;align-items:center;">
                        <strong>🏜️ <span class="de">Entfeuchter</span><span class="en">Dehumidifier</span></strong>
                        <span id="entfBadge" style="background:#6c757d;color:white;padding:2px 10px;border-radius:10px;font-size:0.85em;">--</span>
                    </div>
                    <div style="font-size:0.85em;color:#6c757d;margin-top:8px;" id="entfHomeInfo">--</div>
                    <!-- Manueller Betrieb: direkt hier bedienbar (seit 1.29.0) -->
                    <div id="entfHomeMan" style="display:none;margin-top:10px;">
                        <div style="display:grid;grid-template-columns:1fr 1fr;gap:8px;font-size:0.85em;">
                            <button id="entfHomeOnBtn" onclick="entfHomeToggle()" style="grid-column:1/-1;border:none;color:white;padding:8px;border-radius:5px;cursor:pointer;background:#6c757d;">--</button>
                            <label><span class="de">Modus</span><span class="en">Mode</span><br>
                                <select id="entfHomeMode" onchange="entfHomeSave()" style="padding:5px;border:1px solid #ddd;border-radius:4px;width:100%;">
                                    <option value="1" class="i18n-opt" data-de="Sollfeuchte" data-en="Target humidity">Sollfeuchte</option>
                                    <option value="2" class="i18n-opt" data-de="Dauerbetrieb" data-en="Continuous">Dauerbetrieb</option>
                                    <option value="3" class="i18n-opt" data-de="Smart" data-en="Smart">Smart</option>
                                    <option value="4" class="i18n-opt" data-de="Trocknen" data-en="Dry">Trocknen</option>
                                </select></label>
                            <label><span class="de">Lüfter</span><span class="en">Fan</span><br>
                                <select id="entfHomeFan" onchange="entfHomeSave()" style="padding:5px;border:1px solid #ddd;border-radius:4px;width:100%;">
                                    <option value="40" class="i18n-opt" data-de="niedrig" data-en="low">niedrig</option>
                                    <option value="60" class="i18n-opt" data-de="mittel" data-en="medium">mittel</option>
                                    <option value="80" class="i18n-opt" data-de="hoch" data-en="high">hoch</option>
                                </select></label>
                            <label style="grid-column:1/-1;"><span class="de">Sollfeuchte (%)</span><span class="en">Target humidity (%)</span>
                                <div style="display:flex;gap:6px;align-items:center;">
                                    <input type="range" id="entfHomeSoll" min="35" max="85" step="5" oninput="document.getElementById('entfHomeSollVal').textContent=this.value+' %'" onchange="entfHomeSave()" style="flex:1;">
                                    <span id="entfHomeSollVal" style="min-width:42px;text-align:right;">--</span>
                                </div></label>
                        </div>
                    </div>
                </div>
            </div>
        </div>
)rawliteral"
