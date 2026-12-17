R"rawliteral(
        <!-- ============================================================ -->
        <!-- LICHT — Licht-Ausgang, Zeitplan, Lampen-Kennlinie, Raumlicht   -->
        <!-- (seit FW 1.31.0 eigener Reiter, vorher Teil von Klima)          -->
        <!-- ============================================================ -->
        <div id="lichtTab" class="tab-content">

            <!-- Licht-Ausgang: speichert gemeinsam mit dem Luefter-Ausgang (Reiter Klima) ueber /api/output/save -->
            <h3 class="section-heading">🔌 <span class="de">Licht-Ausgang</span><span class="en">Light Output</span></h3>
            <div class="status-box-info">
                <div style="display:grid;grid-template-columns:1fr 1fr;gap:12px;margin-bottom:16px;">
                    <div>
                        <div class="status-label"><span class="de">Licht-Ausgang</span><span class="en">Light Output</span></div>
                        <select id="outputLight" onchange="document.getElementById('outputLightSdRow').style.display = this.value == 5 ? 'grid' : 'none'" style="width:100%;padding:7px;border:1px solid #ddd;border-radius:4px;">
                            <option value="0" class="i18n-opt" data-de="Lichtx4 (Relais)" data-en="Lichtx4 (Relay)">Lichtx4 (Relais)</option>
                            <option value="1" class="i18n-opt" data-de="RS485-Analogmodul (0-10V)" data-en="RS485 analog module (0-10V)">RS485-Analogmodul (0-10V)</option>
                            <option value="2" class="i18n-opt" data-de="GP8403 I2C-DAC (0-10V)" data-en="GP8403 I2C DAC (0-10V)">GP8403 I2C-DAC (0-10V)</option>
                            <option value="3" class="i18n-opt" data-de="Kombi: Analogmodul (0-10V) + Lichtx4" data-en="Combined: analog module (0-10V) + Lichtx4">Kombi: Analogmodul (0-10V) + Lichtx4</option>
                            <option value="4" class="i18n-opt" data-de="Kombi: GP8403 (0-10V) + Lichtx4" data-en="Combined: GP8403 (0-10V) + Lichtx4">Kombi: GP8403 (0-10V) + Lichtx4</option>
                            <option value="5" class="i18n-opt" data-de="Steckdosen-Node (Relais)" data-en="Socket node (relay)">Steckdosen-Node (Relais)</option>
                        </select>
                    </div>
                </div>
                <!-- nur bei Licht-Ausgang "Steckdosen-Node" (5) sichtbar -->
                <div id="outputLightSdRow" style="display:none;grid-template-columns:1fr 1fr;gap:12px;margin-bottom:16px;">
                    <div>
                        <div class="status-label"><span class="de">Licht-Steckdose (Node)</span><span class="en">Light socket (node)</span></div>
                        <select id="outputLightNode" style="width:100%;padding:7px;border:1px solid #ddd;border-radius:4px;">
                            <option value="">— keine —</option>
                        </select>
                    </div>
                    <div>
                        <div class="status-label"><span class="de">Licht-Ausgänge</span><span class="en">Light outputs</span></div>
                        <div style="display:flex;gap:12px;padding:7px 0;">
                            <label><input type="checkbox" class="outputLightSel" value="0"> R1</label>
                            <label><input type="checkbox" class="outputLightSel" value="1"> R2</label>
                            <label><input type="checkbox" class="outputLightSel" value="2"> R3</label>
                            <label><input type="checkbox" class="outputLightSel" value="3"> R4</label>
                        </div>
                    </div>
                    <div style="grid-column:1/-1;font-size:0.78em;color:#888;">
                        <span class="de">Die gewählten Ausgänge sind die Lichtkanäle des Zeitplans (Kanal 1 = erster gewählter Ausgang), die übrigen Ausgänge des Nodes bleiben frei für Heizung, Raumlicht usw. Mit einem Ausgang geht das Licht zu Beginn des Sonnenaufgangs an und zu Beginn des Sonnenuntergangs aus.</span>
                        <span class="en">The selected outputs are the light channels of the schedule (channel 1 = first selected output); the node's other outputs stay free for heater, room light etc. With one output the light switches on at the start of sunrise and off at the start of sunset.</span>
                    </div>
                </div>
                <div style="font-size:0.78em;color:#888;margin-bottom:16px;">
                    <span class="de">Legt fest, welches Gerät das Licht schaltet — nur dieses wird auch auf dem RS485-Bus abgefragt.</span>
                    <span class="en">Determines which device drives the light — only that device is polled on the RS485 bus.</span>
                </div>
                <div style="display:flex;gap:8px;align-items:center;">
                    <button onclick="saveOutputConfigForm('outputSaveStatusLicht')"
                        style="background:#27ae60;color:white;border:none;padding:9px 22px;border-radius:5px;cursor:pointer;font-size:0.95em;">
                        <span class="de">Speichern</span><span class="en">Save</span></button>
                    <span id="outputSaveStatusLicht" style="font-size:0.85em;color:#888;"></span>
                </div>
            </div>

            <!-- Zeitplan-Konfiguration -->
            <h3 class="section-heading">🌅 <span class="de">Zeitplan-Konfiguration</span><span class="en">Schedule Configuration</span></h3>
            <div class="status-box-info">
                <div style="font-size:0.78em;color:#888;margin-bottom:12px;">
                    <span class="de">Ausgang (Lichtx4 / Analog / Steckdose) wird oben unter Geräte festgelegt.</span>
                    <span class="en">Output (Lichtx4 / analog / socket) is set above under Devices.</span>
                </div>
                <div style="display:flex;justify-content:space-between;align-items:center;margin-bottom:16px;">
                    <label style="display:flex;align-items:center;gap:8px;cursor:pointer;">
                        <span style="font-size:0.9em;"><span class="de">Aktiv</span><span class="en">Active</span></span>
                        <input type="checkbox" id="schedEnabled" onchange="schedDirty();updateSchedPhase()" style="width:18px;height:18px;">
                    </label>
                </div>

                <div id="schedNumSsrRow" style="display:grid;grid-template-columns:1fr 1fr;gap:12px;margin-bottom:16px;">
                    <div>
                        <div class="status-label"><span class="de">Anzahl Kanäle</span><span class="en">Channel Count</span></div>
                        <input type="number" id="schedNumSsr" min="1" max="4" value="4"
                            oninput="schedDirty();drawSchedChart();updateSchedPhase()" style="width:100%;padding:7px;border:1px solid #ddd;border-radius:4px;">
                        <div style="font-size:0.78em;color:#888;margin-top:3px;"><span class="de">Anzahl SSR-Ausgänge (1–4)</span><span class="en">Number of SSR outputs (1–4)</span></div>
                    </div>
                </div>

                <div id="schedKombiRow" style="display:none;margin-bottom:16px;">
                    <div style="display:grid;grid-template-columns:1fr 1fr;gap:12px;">
                        <div>
                            <div class="status-label"><span class="de">Hauptlampe max (%)</span><span class="en">Main lamp max (%)</span></div>
                            <input type="number" id="schedKombiMax" min="1" max="100" step="1" value="100"
                                oninput="schedDirty();drawSchedChart();updateSchedPhase()" style="width:100%;padding:7px;border:1px solid #ddd;border-radius:4px;">
                            <div style="font-size:0.78em;color:#888;margin-top:3px;"><span class="de">Helligkeit des 0-10V-Ausgangs am Tag</span><span class="en">0-10V output brightness during the day</span></div>
                        </div>
                        <div>
                            <div class="status-label"><span class="de">Zusatzlicht Lichtx4</span><span class="en">Extra light Lichtx4</span></div>
                            <div style="display:flex;gap:12px;padding:7px 0;flex-wrap:wrap;">
                                <label style="display:flex;align-items:center;gap:4px;cursor:pointer;"><input type="checkbox" id="schedKombiK1" onchange="schedDirty();drawSchedChart();updateSchedPhase()" style="width:16px;height:16px;">K1</label>
                                <label style="display:flex;align-items:center;gap:4px;cursor:pointer;"><input type="checkbox" id="schedKombiK2" onchange="schedDirty();drawSchedChart();updateSchedPhase()" style="width:16px;height:16px;">K2</label>
                                <label style="display:flex;align-items:center;gap:4px;cursor:pointer;"><input type="checkbox" id="schedKombiK3" onchange="schedDirty();drawSchedChart();updateSchedPhase()" style="width:16px;height:16px;">K3</label>
                                <label style="display:flex;align-items:center;gap:4px;cursor:pointer;"><input type="checkbox" id="schedKombiK4" onchange="schedDirty();drawSchedChart();updateSchedPhase()" style="width:16px;height:16px;">K4</label>
                            </div>
                            <div style="font-size:0.78em;color:#888;margin-top:3px;"><span class="de">Kanäle, die tagsüber dazukommen</span><span class="en">Channels added during the day</span></div>
                        </div>
                    </div>
                    <div style="font-size:0.78em;color:#888;margin-top:8px;">
                        <span class="de">Morgens dimmt die Hauptlampe im Sonnenaufgang bis zu ihrem Max-Wert hoch, danach werden die Lichtx4-Kanäle zugeschaltet. Abends gehen die Lichtx4-Kanäle mit Beginn des Sonnenuntergangs aus, dann dimmt die Hauptlampe herunter.</span>
                        <span class="en">In the morning the main lamp ramps up to its max during sunrise, then the Lichtx4 channels are switched on. In the evening the Lichtx4 channels switch off at the start of sunset, then the main lamp dims down.</span>
                    </div>
                </div>

                <div style="display:grid;grid-template-columns:1fr 1fr;gap:12px;margin-bottom:16px;">
                    <div>
                        <div class="status-label"><span class="de">Sonnenaufgang — Start</span><span class="en">Sunrise — Start</span></div>
                        <input type="time" id="schedDawnStart" oninput="schedDirty();drawSchedChart();updateSchedPhase()" style="width:100%;padding:7px;border:1px solid #ddd;border-radius:4px;">
                        <div style="font-size:0.78em;color:#888;margin-top:3px;"><span class="de">Beginn Aufblenden</span><span class="en">Fade-in start</span></div>
                    </div>
                    <div>
                        <div class="status-label"><span class="de">Sonnenaufgang — Ende</span><span class="en">Sunrise — End</span></div>
                        <input type="time" id="schedDawnEnd" oninput="schedDirty();drawSchedChart();updateSchedPhase()" style="width:100%;padding:7px;border:1px solid #ddd;border-radius:4px;">
                        <div style="font-size:0.78em;color:#888;margin-top:3px;"><span class="de">Volle Helligkeit ab</span><span class="en">Full brightness from</span></div>
                    </div>
                    <div>
                        <div class="status-label"><span class="de">Sonnenuntergang — Start</span><span class="en">Sunset — Start</span></div>
                        <input type="time" id="schedDuskStart" oninput="schedDirty();drawSchedChart();updateSchedPhase()" style="width:100%;padding:7px;border:1px solid #ddd;border-radius:4px;">
                        <div style="font-size:0.78em;color:#888;margin-top:3px;"><span class="de">Beginn Abblenden</span><span class="en">Fade-out start</span></div>
                    </div>
                    <div>
                        <div class="status-label"><span class="de">Sonnenuntergang — Ende</span><span class="en">Sunset — End</span></div>
                        <input type="time" id="schedDuskEnd" oninput="schedDirty();drawSchedChart();updateSchedPhase()" style="width:100%;padding:7px;border:1px solid #ddd;border-radius:4px;">
                        <div style="font-size:0.78em;color:#888;margin-top:3px;"><span class="de">Licht aus</span><span class="en">Light off</span></div>
                    </div>
                </div>

                <div style="display:flex;gap:8px;align-items:center;">
                    <button id="schedSaveBtn" onclick="saveZeitplan()"
                        style="background:#27ae60;color:white;border:none;padding:9px 22px;border-radius:5px;cursor:pointer;font-size:0.95em;">
                        <span class="de">Speichern</span><span class="en">Save</span></button>
                    <span id="schedSaveStatus" style="font-size:0.85em;color:#888;"></span>
                </div>
            </div>

            <!-- Lampen-Kennlinie (0-10V-Ausgang gegen PPFD, siehe loopLichtKalib() im Master) -->
            <h3 class="section-heading">📈 <span class="de">Lampen-Kennlinie (PPFD)</span><span class="en">Lamp Response Curve (PPFD)</span></h3>
            <div class="status-box-info">
                <div style="font-size:0.78em;color:#888;margin-bottom:12px;">
                    <span class="de">Fährt den 0–10V-Lichtausgang in 5-%-Schritten von 0 bis 100 % und misst je Schritt die PPFD des Multisensors — zeigt, wie linear die Lampe auf die Steuerspannung reagiert. Dauer ca. 8–10 min, währenddessen ist der Zeitplan überstimmt. Sensor dabei nicht bewegen, Zelt möglichst geschlossen (der 0-%-Wert wird als Restlicht abgezogen).</span>
                    <span class="en">Steps the 0–10V light output from 0 to 100 % in 5 % steps and measures the multisensor's PPFD at each step — shows how linearly the lamp responds to the control voltage. Takes about 8–10 min, the schedule is overridden meanwhile. Do not move the sensor, keep the tent closed if possible (the 0 % value is subtracted as residual light).</span>
                </div>
                <div style="display:flex;gap:8px;align-items:center;flex-wrap:wrap;margin-bottom:12px;">
                    <button id="lkStartBtn" onclick="lichtKalibStart()"
                        style="background:#27ae60;color:white;border:none;padding:9px 22px;border-radius:5px;cursor:pointer;font-size:0.95em;">
                        ▶ <span class="de">Messung starten</span><span class="en">Start measurement</span></button>
                    <button id="lkAbortBtn" onclick="lichtKalibAbort()" style="display:none;background:#dc3545;color:white;border:none;padding:9px 22px;border-radius:5px;cursor:pointer;font-size:0.95em;">
                        ■ <span class="de">Abbrechen</span><span class="en">Abort</span></button>
                    <span id="lkStatus" style="font-size:0.85em;color:#888;"></span>
                </div>
                <label style="display:flex;gap:8px;align-items:flex-start;cursor:pointer;margin-bottom:4px;">
                    <input type="checkbox" id="lkApply" onchange="lichtKalibApply(this.checked)" style="width:18px;height:18px;margin-top:1px;">
                    <span style="font-size:0.9em;"><span class="de">Kennlinie anwenden (Zeitplan und manueller Regler)</span><span class="en">Apply response curve (schedule and manual slider)</span></span>
                </label>
                <div style="font-size:0.78em;color:#888;margin-bottom:12px;">
                    <span class="de">Rechnet die Helligkeit über die gespeicherte Messung in die passende Steuerspannung um, damit z. B. 50 % auch 50 % der vollen PPFD ergeben. 0 % bleibt aus; unterhalb der kleinsten Stufe, ab der die Lampe leuchtet, gibt es diese Stufe. Nach einem Lampenwechsel neu messen.</span>
                    <span class="en">Converts the brightness into the matching control voltage using the stored measurement, so that e.g. 50 % really gives 50 % of full PPFD. 0 % stays off; below the lowest step at which the lamp lights up, that step is used. Measure again after changing the lamp.</span>
                </div>
                <canvas id="lkChart" width="420" height="220" style="width:100%;max-width:420px;display:none;"></canvas>
                <div id="lkTable" style="margin-top:10px;font-size:0.85em;overflow-x:auto;"></div>
            </div>

            <!-- Raumlicht: rein manueller Schalter (kein Timer/Automatik), geschaltet ueber einen
                 Ausgang eines Steckdosen-Nodes. Solange kein Ausgang ausgewaehlt ist, bleibt die
                 Karte auf der Startseite versteckt. -->
            <h3 class="section-heading">💡 <span class="de">Raumlicht</span><span class="en">Room Light</span></h3>
            <div class="status-box-info">
                <div style="font-size:0.78em;color:#888;margin-bottom:12px;">
                    <span class="de">Manueller Ein/Aus-Schalter für ein Raumlicht über einen Ausgang eines Steckdosen-Nodes — erscheint als Schalter auf der Startseite, sobald hier ein Ausgang ausgewählt wurde.</span>
                    <span class="en">Manual on/off switch for a room light via an output on a socket node — appears as a switch on the home page once an output is selected here.</span>
                </div>
                <div style="display:grid;grid-template-columns:1fr 1fr;gap:12px;margin-bottom:16px;">
                    <div>
                        <div class="status-label"><span class="de">Steckdose (Node)</span><span class="en">Socket (Node)</span></div>
                        <select id="raumlichtNode" style="width:100%;padding:7px;border:1px solid #ddd;border-radius:4px;">
                            <option value="" id="raumlichtNodeNoneOpt">— keine —</option>
                        </select>
                        <div style="font-size:0.78em;color:#888;margin-top:3px;"><span class="de">Nur online erkannte Steckdosen-Nodes</span><span class="en">Only sockets currently detected online</span></div>
                    </div>
                    <div>
                        <div class="status-label"><span class="de">Ausgang</span><span class="en">Output</span></div>
                        <select id="raumlichtRelayBit" style="width:100%;padding:7px;border:1px solid #ddd;border-radius:4px;">
                            <option value="0">R1</option>
                            <option value="1">R2</option>
                            <option value="2">R3</option>
                            <option value="3">R4</option>
                        </select>
                    </div>
                </div>
                <div style="display:flex;gap:8px;align-items:center;">
                    <button onclick="saveRaumlichtConfigForm()"
                        style="background:#27ae60;color:white;border:none;padding:9px 22px;border-radius:5px;cursor:pointer;font-size:0.95em;">
                        <span class="de">Speichern</span><span class="en">Save</span></button>
                    <span id="raumlichtSaveStatus" style="font-size:0.85em;color:#888;"></span>
                </div>
            </div>

        </div>
)rawliteral"
