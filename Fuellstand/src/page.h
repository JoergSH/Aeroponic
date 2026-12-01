#ifndef PAGE_H
#define PAGE_H

// Einzelne Seite, Daten kommen per fetch() von /api/... (siehe web.cpp)
static const char PAGE_HTML[] = R"HTML(<!DOCTYPE html>
<html lang="de">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Füllstand</title>
<style>
  :root { --bg:#f2f4f7; --card:#fff; --text:#1f2933; --muted:#6b7785; --ok:#2e9d5b; --warn:#d9822b;
          --err:#d64545; --acc:#2f6fdb; --border:#e1e5ea; }
  @media (prefers-color-scheme: dark) {
    :root { --bg:#14181d; --card:#1e242b; --text:#e6e9ed; --muted:#97a1ad; --border:#2c343d; }
  }
  * { box-sizing:border-box; }
  body { margin:0; font-family:system-ui,-apple-system,Segoe UI,Roboto,sans-serif; background:var(--bg);
         color:var(--text); }
  main { max-width:640px; margin:0 auto; padding:16px; }
  h1 { font-size:1.4em; margin:4px 0 16px; }
  h2 { font-size:1.05em; margin:0 0 12px; }
  .card { background:var(--card); border:1px solid var(--border); border-radius:10px; padding:16px; margin-bottom:14px; }
  .row { display:flex; justify-content:space-between; align-items:center; padding:6px 0;
         border-bottom:1px solid var(--border); gap:10px; }
  .row:last-child { border-bottom:none; }
  .muted { color:var(--muted); font-size:.9em; }
  .badge { display:inline-block; padding:3px 10px; border-radius:12px; font-weight:600; font-size:.9em; color:#fff; }
  .b-idle { background:var(--muted); } .b-pumping { background:var(--acc); } .b-nachlauf { background:var(--warn); }
  .b-locked { background:var(--err); }
  .tank { display:flex; gap:12px; margin:10px 0 4px; }
  .float { flex:1; text-align:center; padding:10px; border-radius:8px; border:1px solid var(--border); }
  .float.wet { background:rgba(47,111,219,.15); border-color:var(--acc); }
  .float b { display:block; font-size:1.1em; }
  .float .raw { display:block; font-size:.8em; margin-top:2px; }
  button { font:inherit; padding:9px 14px; border-radius:7px; border:1px solid var(--border);
           background:var(--card); color:var(--text); cursor:pointer; }
  button.primary { background:var(--acc); border-color:var(--acc); color:#fff; }
  button.danger { background:var(--err); border-color:var(--err); color:#fff; }
  .btns { display:flex; flex-wrap:wrap; gap:8px; margin-top:10px; }
  label { display:block; margin:10px 0 4px; font-size:.92em; }
  input[type=number], input[type=text], input[type=password] { width:100%; padding:8px; border-radius:6px;
           border:1px solid var(--border); background:var(--bg); color:var(--text); font:inherit; }
  .check { display:flex; align-items:center; gap:8px; margin:10px 0; }
  .hint { font-size:.85em; color:var(--muted); margin-top:3px; }
  table.log { width:100%; border-collapse:collapse; font-size:.9em; }
  table.log th, table.log td { text-align:right; padding:5px 6px; border-bottom:1px solid var(--border); }
  table.log th:first-child, table.log td:first-child { text-align:left; }
  table.log th { color:var(--muted); font-weight:600; }
  .alert { background:rgba(214,69,69,.12); border:1px solid var(--err); border-radius:8px; padding:10px; margin-top:10px; }
  #msg { position:fixed; left:50%; bottom:16px; transform:translateX(-50%); background:#333; color:#fff;
         padding:8px 16px; border-radius:6px; display:none; }
</style>
</head>
<body>
<main>
  <h1>💧 Füllstand</h1>

  <div class="card">
    <h2>Status <span id="state" class="badge b-idle">–</span></h2>
    <div class="tank">
      <div class="float" id="fMax"><span class="muted">oben (MAX) · GPIO5</span><b>–</b>
        <span class="muted raw">–</span></div>
      <div class="float" id="fMin"><span class="muted">unten (MIN) · GPIO4</span><b>–</b>
        <span class="muted raw">–</span></div>
    </div>
    <div id="fault" class="alert" style="display:none">⚠️ Schwimmer unplausibel: MAX meldet Wasser, MIN nicht.
      Automatik pausiert — Schwimmer/Verkabelung bzw. Invertierung prüfen.</div>
    <div id="locked" class="alert" style="display:none">🚨 Pumpe nach Zeitüberschreitung abgeschaltet.
      Ursache prüfen und quittieren.</div>
    <div class="row"><span>Pumpe</span><span id="duty">–</span></div>
    <div class="row"><span>Laufender Zyklus</span><span id="cycle">–</span></div>
    <div class="btns">
      <button class="primary" onclick="act('start')">Abpumpen starten</button>
      <button onclick="act('stop')">Stopp</button>
      <button class="danger" id="ackBtn" onclick="act('ack')" style="display:none">Alarm quittieren</button>
    </div>
  </div>

  <div class="card">
    <h2>Statistik</h2>
    <div class="row"><span>Pumpzyklen gesamt</span><span id="sCycles">–</span></div>
    <div class="row"><span>Laufzeit gesamt</span><span id="sRuntime">–</span></div>
    <div class="row"><span>Letzter Zyklus</span><span id="sLast">–</span></div>
    <div class="row"><span>Zyklen seit letzter Meldung</span><span id="sSince">–</span></div>
    <div class="row"><span>Zeitüberschreitungen</span><span id="sAlarms">–</span></div>
    <div class="btns"><button onclick="resetStats()">Statistik zurücksetzen</button></div>
  </div>

  <div class="card">
    <h2>Rücklauf-Log</h2>
    <div class="muted" id="logInfo">–</div>
    <div class="row"><span>Meldung an die Steuerung</span><span id="masterStatus">–</span></div>
    <h2 style="margin-top:14px">Pro Tag</h2>
    <table class="log"><thead><tr><th>Tag</th><th>Zyklen</th><th>Liter</th><th>Pumpzeit</th></tr></thead>
      <tbody id="logDays"><tr><td colspan="4" class="muted">–</td></tr></tbody></table>
    <h2 style="margin-top:14px">Letzte Zyklen</h2>
    <table class="log"><thead><tr><th>Start</th><th>Abstand</th><th>bis MIN</th><th>Dauer</th><th>Art</th></tr></thead>
      <tbody id="logLast"><tr><td colspan="5" class="muted">–</td></tr></tbody></table>
    <div class="hint">Liter = vollständige automatische Zyklen × Volumen zwischen MIN und MAX (Einstellungen). Abstand = Zeit seit dem vorigen Zyklus.</div>
    <div class="btns">
      <button onclick="loadLog()">Aktualisieren</button>
      <button onclick="location.href='/api/log?download=1'">CSV herunterladen</button>
      <button onclick="clearLog()">Log löschen</button>
    </div>
  </div>

  <div class="card">
    <h2>Einstellungen</h2>
    <div class="check"><input type="checkbox" id="auto_enabled"><label for="auto_enabled" style="margin:0">Automatik aktiv</label></div>
    <label>Nachlaufzeit (s)</label><input type="number" id="nachlauf_s" min="0" max="3600">
    <div class="hint">Pumpe läuft noch so lange weiter, nachdem der untere Schwimmer frei geworden ist.</div>
    <label>Alarm, wenn MIN nicht erreicht nach (min)</label><input type="number" id="alarm_min" min="0" max="1440">
    <div class="hint">0 = aus</div>
    <div class="check"><input type="checkbox" id="stop_on_alarm"><label for="stop_on_alarm" style="margin:0">Pumpe bei diesem Alarm abschalten (Trockenlaufschutz)</label></div>
    <label>Benachrichtigung alle x Pumpzyklen</label><input type="number" id="notify_cycles" min="0" max="10000">
    <div class="hint">0 = aus</div>
    <label>Volumen zwischen MIN und MAX (ml)</label><input type="number" id="volume_ml" min="0" max="100000">
    <div class="hint">So viel wird pro automatischem Zyklus abgepumpt -- für die Liter im Rücklauf-Log.</div>
    <label>Adresse der Aeroponik-Steuerung</label><input type="text" id="master_host" placeholder="z. B. 192.168.1.50">
    <div class="hint">Jeder Pumpzyklus wird dorthin gemeldet (Auswertung → Rücklauf). Leer = nicht melden.</div>
    <label>Pumpenleistung (%)</label><input type="number" id="pump_power_pct" min="30" max="100">
    <label>Sanftanlauf / -auslauf (ms)</label><input type="number" id="ramp_ms" min="0" max="10000">
    <div class="check"><input type="checkbox" id="invert_max"><label for="invert_max" style="margin:0">Schwimmer oben (MAX) invertieren</label></div>
    <div class="check"><input type="checkbox" id="invert_min"><label for="invert_min" style="margin:0">Schwimmer unten (MIN) invertieren</label></div>
    <div class="hint">Nicht invertiert: Reed-Kontakt geschlossen = Wasser. Standard: oben nicht invertiert, unten invertiert (geschlossen = Füllstand auf MIN). Anpassen, wenn die Anzeige oben verkehrt herum ist.</div>
    <div class="btns"><button class="primary" onclick="saveSettings()">Speichern</button></div>
  </div>

  <div class="card">
    <h2>Telegram</h2>
    <div class="check"><input type="checkbox" id="telegram_enabled"><label for="telegram_enabled" style="margin:0">Benachrichtigungen aktiv</label></div>
    <label>Bot-Token</label><input type="password" id="telegram_token" placeholder="unverändert" autocomplete="off">
    <div class="hint">Bot bei @BotFather anlegen. Leer lassen = gespeicherten Token behalten.</div>
    <label>Chat-ID</label><input type="text" id="telegram_chat_id">
    <div class="hint">z. B. über @userinfobot ermitteln</div>
    <div class="btns">
      <button class="primary" onclick="saveSettings()">Speichern</button>
      <button onclick="testTelegram()">Testnachricht</button>
    </div>
  </div>

  <div class="card">
    <h2>WLAN</h2>
    <div class="row"><span>Verbindung</span><span id="wifiInfo">–</span></div>
    <label>SSID</label><input type="text" id="wifi_ssid">
    <label>Passwort</label><input type="password" id="wifi_pass" autocomplete="off">
    <div class="btns"><button class="primary" onclick="saveWifi()">Speichern &amp; neu starten</button></div>
  </div>

  <div class="card">
    <h2>Firmware-Update</h2>
    <div class="muted">Version <span id="fw">–</span> · <code>.pio/build/nologo_esp32c3_super_mini/firmware.bin</code></div>
    <input type="file" id="fwFile" accept=".bin" style="margin-top:10px">
    <div class="btns"><button onclick="uploadFw()">Update starten</button></div>
    <div id="fwStatus" class="muted"></div>
  </div>
</main>
<div id="msg"></div>

<script>
const $ = id => document.getElementById(id);
const STATES = { idle: 'Bereit', pumping: 'Pumpt', nachlauf: 'Nachlauf', locked: 'Gesperrt' };

function toast(t) { const m = $('msg'); m.textContent = t; m.style.display = 'block';
  clearTimeout(toast.t); toast.t = setTimeout(() => m.style.display = 'none', 2500); }

function dur(s) {
  if (s >= 3600) return Math.floor(s / 3600) + ' h ' + String(Math.floor(s / 60) % 60).padStart(2, '0') + ' min';
  return Math.floor(s / 60) + ' min ' + String(s % 60).padStart(2, '0') + ' s';
}

// wet = entprellt + ggf. invertiert (das, womit die Steuerung arbeitet),
// closed = roher Reed-Kontakt live (zum Pruefen der Verdrahtung/Invertierung)
function setFloat(id, wet, closed) {
  $(id).classList.toggle('wet', wet);
  $(id).querySelector('b').textContent = wet ? '💧 nass' : 'trocken';
  $(id).querySelector('.raw').textContent = 'Kontakt ' + (closed ? 'geschlossen' : 'offen');
}

async function refresh() {
  try {
    const d = await (await fetch('/api/status')).json();
    const st = $('state');
    st.textContent = STATES[d.state] || d.state;
    st.className = 'badge b-' + d.state;
    setFloat('fMax', d.max_wet, d.max_closed);
    setFloat('fMin', d.min_wet, d.min_closed);
    $('fault').style.display = d.fault ? 'block' : 'none';
    $('locked').style.display = d.state === 'locked' ? 'block' : 'none';
    $('ackBtn').style.display = d.state === 'locked' ? 'inline-block' : 'none';
    $('duty').textContent = d.duty > 0 ? 'läuft (' + d.duty + ' %)' : 'aus';
    $('cycle').textContent = d.cycle_s > 0 ? dur(d.cycle_s) : '–';
    $('sCycles').textContent = d.stats.cycles;
    $('sRuntime').textContent = dur(d.stats.runtime_s);
    $('sLast').textContent = d.stats.last_s ? dur(d.stats.last_s) : '–';
    $('sSince').textContent = d.stats.since_notify;
    $('sAlarms').textContent = d.stats.alarms;
    $('wifiInfo').textContent = d.wifi;
    $('fw').textContent = d.fw;
    $('masterStatus').textContent = d.master_status + (d.master_pending ? ' · ' + d.master_pending + ' wartend' : '');
    if (!d.time_ok) $('logInfo').textContent = '⚠️ Noch keine Uhrzeit aus dem Netz -- Einträge ohne Datum';
    if (d.stats.cycles !== refresh.lastCycles) { if (refresh.lastCycles !== undefined) loadLog(); refresh.lastCycles = d.stats.cycles; }
  } catch (e) { /* Geraet kurz nicht erreichbar */ }
}

async function loadSettings() {
  const s = await (await fetch('/api/settings')).json();
  for (const k of ['nachlauf_s', 'alarm_min', 'notify_cycles', 'pump_power_pct', 'ramp_ms', 'telegram_chat_id', 'volume_ml', 'master_host'])
    $(k).value = s[k];
  for (const k of ['auto_enabled', 'stop_on_alarm', 'invert_min', 'invert_max', 'telegram_enabled'])
    $(k).checked = s[k];
  $('telegram_token').placeholder = s.telegram_token_set ? 'gespeichert – leer lassen = behalten' : 'nicht gesetzt';
  $('wifi_ssid').value = s.wifi_ssid;
}

async function post(url, body) {
  const r = await fetch(url, { method: 'POST', headers: { 'Content-Type': 'application/json' },
                                body: JSON.stringify(body || {}) });
  return r.json();
}

async function saveSettings() {
  const s = {};
  for (const k of ['nachlauf_s', 'alarm_min', 'notify_cycles', 'pump_power_pct', 'ramp_ms', 'volume_ml'])
    s[k] = parseInt($(k).value, 10) || 0;
  for (const k of ['auto_enabled', 'stop_on_alarm', 'invert_min', 'invert_max', 'telegram_enabled'])
    s[k] = $(k).checked;
  s.telegram_chat_id = $('telegram_chat_id').value.trim();
  s.master_host = $('master_host').value.trim();
  if ($('telegram_token').value.trim()) s.telegram_token = $('telegram_token').value.trim();
  const r = await post('/api/settings', s);
  $('telegram_token').value = '';
  toast(r.ok ? 'Gespeichert' : 'Fehler: ' + r.error);
  loadSettings();
}

async function act(a) {
  if (a === 'stop' && !confirm('Pumpe jetzt stoppen?')) return;
  const r = await post('/api/pump', { action: a });
  if (!r.ok) toast('Fehler: ' + r.error);
  refresh();
}

async function resetStats() {
  if (!confirm('Statistik wirklich zurücksetzen?')) return;
  await post('/api/stats/reset');
  refresh();
}

async function testTelegram() {
  toast('Sende…');
  const r = await post('/api/telegram/test');
  toast(r.ok ? 'Testnachricht gesendet' : 'Fehler: ' + r.error);
}

async function saveWifi() {
  if (!$('wifi_ssid').value.trim()) { toast('SSID fehlt'); return; }
  if (!confirm('WLAN speichern und neu starten?')) return;
  await post('/api/wifi', { ssid: $('wifi_ssid').value.trim(), password: $('wifi_pass').value });
  toast('Startet neu…');
}

async function uploadFw() {
  const f = $('fwFile').files[0];
  if (!f) { toast('Bitte .bin-Datei wählen'); return; }
  if (!confirm('Firmware jetzt aktualisieren? Eine laufende Pumpe wird dabei gestoppt.')) return;
  $('fwStatus').textContent = 'Lade hoch…';
  const fd = new FormData();
  fd.append('firmware', f, 'firmware.bin');
  try {
    const r = await fetch('/update', { method: 'POST', body: fd });
    const t = await r.text();
    $('fwStatus').textContent = t === 'OK' ? 'Erfolgreich – Gerät startet neu…' : 'Fehler: ' + t;
    if (t === 'OK') setTimeout(() => location.reload(), 8000);
  } catch (e) { $('fwStatus').textContent = 'Fehler: ' + e.message; }
}

// ---------- Rücklauf-Log ----------
const KIND = { auto: 'auto', manuell: 'manuell', stopp: 'abgebr.', alarm: 'Alarm' };
const pad = n => String(n).padStart(2, '0');

async function loadLog() {
  let txt;
  try { txt = await (await fetch('/api/log')).text(); } catch (e) { return; }
  const rows = txt.trim().split('\n').slice(1).map(l => l.split(';')).filter(c => c.length >= 5)
    .map(c => ({ start: c[0], t: Date.parse(c[0].replace(' ', 'T')), dur: +c[1], toMin: +c[2], kind: c[3], ml: +c[4] }));
  const days = {};
  for (const r of rows) {
    if (isNaN(r.t)) continue;
    const d = r.start.slice(0, 10);
    const o = days[d] || (days[d] = { n: 0, ml: 0, s: 0 });
    if (r.kind === 'auto' || r.kind === 'manuell') o.n++;
    o.ml += r.ml; o.s += r.dur;
  }
  const dk = Object.keys(days).sort().reverse().slice(0, 14);
  $('logDays').innerHTML = dk.length ? dk.map(d => {
    const o = days[d], [y, m, dd] = d.split('-');
    return `<tr><td>${dd}.${m}.</td><td>${o.n}</td><td>${(o.ml / 1000).toFixed(1)}</td><td>${dur(o.s)}</td></tr>`;
  }).join('') : '<tr><td colspan="4" class="muted">noch keine Einträge</td></tr>';
  const last = rows.slice(-15).reverse();
  $('logLast').innerHTML = last.length ? last.map((r, i) => {
    const prev = rows[rows.length - 2 - i];
    const gap = prev && !isNaN(r.t) && !isNaN(prev.t) ? dur(Math.round((r.t - prev.t) / 1000)) : '–';
    const st = isNaN(r.t) ? r.start : r.start.slice(8, 10) + '.' + r.start.slice(5, 7) + '. ' + r.start.slice(11, 16);
    return `<tr><td>${st}</td><td>${gap}</td><td>${dur(r.toMin)}</td><td>${dur(r.dur)}</td><td>${KIND[r.kind] || r.kind}</td></tr>`;
  }).join('') : '<tr><td colspan="5" class="muted">noch keine Einträge</td></tr>';
  $('logInfo').textContent = rows.length + ' Einträge';
}

async function clearLog() {
  if (!confirm('Log wirklich löschen?')) return;
  await post('/api/log/clear');
  loadLog();
}

loadSettings();
loadLog();
refresh();
setInterval(refresh, 2000);
</script>
</body>
</html>
)HTML";

#endif
