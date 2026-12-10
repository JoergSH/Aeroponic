#ifndef PAGE_H
#define PAGE_H

// Einzelne Seite, Daten kommen per fetch() von /api/... (siehe web.cpp)
static const char PAGE_HTML[] = R"HTML(<!DOCTYPE html>
<html lang="de">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Entfeuchter</title>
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
  .row > span:last-child { text-align:right; }
  .muted { color:var(--muted); font-size:.9em; }
  .badge { display:inline-block; padding:3px 10px; border-radius:12px; font-weight:600; font-size:.9em; color:#fff;
           background:var(--muted); }
  .b-on { background:var(--ok); } .b-off { background:var(--muted); } .b-err { background:var(--err); }
  .big { display:flex; gap:12px; margin:10px 0 4px; }
  .big div { flex:1; text-align:center; padding:10px; border-radius:8px; border:1px solid var(--border); }
  .big b { display:block; font-size:1.5em; }
  button { font:inherit; padding:9px 14px; border-radius:7px; border:1px solid var(--border);
           background:var(--card); color:var(--text); cursor:pointer; }
  button.primary { background:var(--acc); border-color:var(--acc); color:#fff; }
  button.on { background:var(--ok); border-color:var(--ok); color:#fff; }
  button.danger { background:var(--err); border-color:var(--err); color:#fff; }
  .btns { display:flex; flex-wrap:wrap; gap:8px; margin-top:10px; }
  label { display:block; margin:10px 0 4px; font-size:.92em; }
  input[type=number], input[type=text], input[type=password], select { width:100%; padding:8px; border-radius:6px;
           border:1px solid var(--border); background:var(--bg); color:var(--text); font:inherit; }
  input[type=range] { width:100%; }
  .grid2 { display:grid; grid-template-columns:1fr 1fr; gap:0 12px; }
  .check { display:flex; align-items:center; gap:8px; margin:10px 0; }
  .hint { font-size:.85em; color:var(--muted); margin-top:3px; }
  .alert { background:rgba(214,69,69,.12); border:1px solid var(--err); border-radius:8px; padding:10px; margin-top:10px; }
  .info { background:rgba(47,111,219,.10); border:1px solid var(--acc); border-radius:8px; padding:10px; margin-top:10px; font-size:.92em; }
  code { font-size:.88em; }
  #msg { position:fixed; left:50%; bottom:16px; transform:translateX(-50%); background:#333; color:#fff;
         padding:8px 16px; border-radius:6px; display:none; }
</style>
</head>
<body>
<main>
  <h1>💧 <span id="title">Entfeuchter</span></h1>

  <div class="card">
    <h2>Status <span id="state" class="badge">–</span></h2>
    <div class="big">
      <div><span class="muted">Feuchte (Gerät)</span><b id="ist">–</b></div>
      <div><span class="muted">Temperatur (Gerät)</span><b id="temp">–</b></div>
    </div>
    <div id="errBox" class="alert" style="display:none"></div>
    <div class="row"><span>Modus</span><span id="mode">–</span></div>
    <div class="row"><span>Lüfter</span><span id="fan">–</span></div>
    <div class="row"><span>Sollfeuchte</span><span id="soll">–</span></div>
    <div class="row"><span>Steuerquelle</span><span id="src">–</span></div>
    <div class="row" id="srcDetailRow"><span id="srcDetailLbl">–</span><span id="srcDetail">–</span></div>
  </div>

  <div class="card" id="handCard">
    <h2>Bedienung</h2>
    <div class="btns" style="margin-top:0">
      <button id="btnOn" onclick="ctl({on:true})">An</button>
      <button id="btnOff" onclick="ctl({on:false})">Aus</button>
    </div>
    <div class="grid2">
      <div><label>Modus</label>
        <select id="hMode" onchange="ctl({mode:+this.value})">
          <option value="1">Sollfeuchte</option><option value="2">Dauerbetrieb</option>
          <option value="3">Smart</option><option value="4">Trocknen</option></select></div>
      <div><label>Lüfter</label>
        <select id="hFan" onchange="ctl({fan:+this.value})">
          <option value="40">niedrig</option><option value="60">mittel</option><option value="80">hoch</option></select></div>
    </div>
    <label>Sollfeuchte: <b id="hSollVal">–</b> %</label>
    <input type="range" id="hSoll" min="35" max="85" step="5"
           oninput="$('hSollVal').textContent=this.value; touched()" onchange="ctl({soll:+this.value})">
    <div class="hint">Sollfeuchte wirkt nur im Modus „Sollfeuchte“. „Smart“ regelt auf ca. 50 %, „Dauerbetrieb“ läuft ohne Regelung durch. Die Tasten am Gerät funktionieren weiterhin.</div>
  </div>

  <div class="card">
    <h2>Steuerquelle</h2>
    <label>Wer steuert den Entfeuchter?</label>
    <select id="source" onchange="showSource()">
      <option value="1">Aeroponik-Steuerung (ESP-NOW)</option>
      <option value="0">Hand / Netzwerk (Weboberfläche, HTTP, MQTT, Tasten am Gerät)</option>
      <option value="2">Steuereingang (Schaltsignal oder 0–10 V)</option>
    </select>

    <div id="srcMaster">
      <label>Notbetrieb-Sollfeuchte (%)</label><input type="number" id="fb_soll" min="35" max="85">
      <div class="hint">Kommen 10 min lang keine Befehle von der Steuerung, regelt das Gerät selbst auf diesen Wert.</div>
      <div class="row"><span>Node</span><span id="mNode">–</span></div>
      <div class="btns"><button onclick="unpair()">Kopplung lösen</button>
        <button id="searchBtn" onclick="searchAgain()" style="display:none">Erneut suchen</button></div>
      <div class="hint">Ungekoppelt sucht der Entfeuchter 2 min lang nach einer Steuerung und hört dann auf (danach Hotspot, falls kein WLAN eingerichtet ist). „Erneut suchen“ startet ihn neu.</div>
      <div class="hint">Steuerung und Entfeuchter müssen im selben WLAN sein (gleicher Funkkanal). Ohne WLAN sucht der Entfeuchter den Kanal der Steuerung selbst. Koppeln an der Steuerung unter Geräte → „Neu gefunden“.</div>
    </div>

    <div id="srcInput">
      <label>Eingang auswerten als</label>
      <select id="in_mode" onchange="showSource()">
        <option value="0">Schaltsignal (Spannung da = an)</option>
        <option value="1">0–10 V stufenlos</option>
      </select>
      <div id="inSwitch">
        <div class="grid2">
          <div><label>An ab (V)</label><input type="number" id="in_on_v" min="0.5" max="30" step="0.1"></div>
          <div><label>Aus unter (V)</label><input type="number" id="in_off_v" min="0" max="30" step="0.1"></div>
        </div>
        <div class="grid2">
          <div><label>Modus bei „an“</label>
            <select id="in_dev_mode"><option value="2">Dauerbetrieb</option><option value="1">Sollfeuchte</option>
              <option value="3">Smart</option><option value="4">Trocknen</option></select></div>
          <div><label>Sollfeuchte (%)</label><input type="number" id="in_soll" min="35" max="85" step="5"></div>
        </div>
        <div class="hint">Für Steuerungen, die eine Steckdose schalten: ein USB-Netzteil in diese Steckdose, seine 5 V auf den Eingang. Ebenso 12/24 V aus einer SPS; ein potentialfreier Kontakt schaltet die 5 V des Entfeuchters auf den Eingang.</div>
      </div>
      <div id="inAnalog">
        <label>0–10 V steuert</label>
        <select id="in_target" onchange="showSource()">
          <option value="0">Sollfeuchte (Gerät regelt selbst)</option>
          <option value="1">Lüfterstufe im Dauerbetrieb</option>
        </select>
        <div class="grid2" id="inAnalogHum">
          <div><label>Sollfeuchte bei 1 V (%)</label><input type="number" id="in_soll_1v" min="35" max="85" step="5"></div>
          <div><label>Sollfeuchte bei 10 V (%)</label><input type="number" id="in_soll_10v" min="35" max="85" step="5"></div>
        </div>
        <div class="hint">Unter 1 V ist der Entfeuchter aus. Lüfterstufe: 1–4 V niedrig, 4–7 V mittel, 7–10 V hoch.</div>
      </div>
      <label>Lüfter</label>
      <select id="in_fan"><option value="40">niedrig</option><option value="60">mittel</option><option value="80">hoch</option></select>
      <label>Teilerfaktor (Kalibrierung)</label><input type="number" id="in_scale" min="1" max="20" step="0.001">
      <div class="hint">Eingangsspannung = Spannung am GPIO × Faktor. Standard 9,333 für 100 kΩ / 12 kΩ. Zum Kalibrieren eine bekannte Spannung anlegen und den Faktor anpassen, bis die Anzeige stimmt. Aktuell am Eingang: <b id="inNow">–</b></div>
    </div>

    <div id="srcHand">
      <div class="hint">Steuerung über die Bedienung oben, die HTTP-API (<code>POST /api/control</code>) oder MQTT.</div>
    </div>
    <label>Gerätename</label><input type="text" id="name" maxlength="23">
    <div class="hint">Erscheint in Telegram-Meldungen und in Home Assistant.</div>
    <div class="btns"><button class="primary" onclick="saveSettings()">Speichern</button></div>
  </div>

  <div class="card">
    <h2>MQTT / Home Assistant</h2>
    <div class="row"><span>Status</span><span id="mqttStatus">–</span></div>
    <div class="check"><input type="checkbox" id="mqtt_enabled"><label for="mqtt_enabled" style="margin:0">MQTT aktiv</label></div>
    <div class="grid2">
      <div><label>Broker</label><input type="text" id="mqtt_host" placeholder="z. B. homeassistant.local"></div>
      <div><label>Port</label><input type="number" id="mqtt_port" min="1" max="65535"></div>
      <div><label>Benutzer</label><input type="text" id="mqtt_user" autocomplete="off"></div>
      <div><label>Passwort</label><input type="password" id="mqtt_pass" placeholder="unverändert" autocomplete="off"></div>
    </div>
    <label>Basis-Topic</label><input type="text" id="mqtt_topic" maxlength="31">
    <div class="check"><input type="checkbox" id="mqtt_ha"><label for="mqtt_ha" style="margin:0">Home-Assistant-Autodiscovery</label></div>
    <div class="hint">Zustand: <code><span class="tp">entfeuchter</span>/state</code> · Befehle: <code><span class="tp">entfeuchter</span>/set/power</code> (ON/OFF), <code>/set/mode</code>, <code>/set/fan</code>, <code>/set/humidity</code> oder JSON an <code><span class="tp">entfeuchter</span>/set</code>. Befehle wirken nur mit Steuerquelle „Hand / Netzwerk“.</div>
    <div class="btns"><button class="primary" onclick="saveSettings()">Speichern</button></div>
  </div>

  <div class="card">
    <h2>Telegram</h2>
    <div class="check"><input type="checkbox" id="telegram_enabled"><label for="telegram_enabled" style="margin:0">Benachrichtigungen aktiv</label></div>
    <label>Bot-Token</label><input type="password" id="telegram_token" placeholder="unverändert" autocomplete="off">
    <div class="hint">Bot bei @BotFather anlegen. Leer lassen = gespeicherten Token behalten.</div>
    <label>Chat-ID</label><input type="text" id="telegram_chat_id">
    <div class="hint">Meldet: Wasser voll, Gerätefehler, Gerät antwortet nicht, Notbetrieb.</div>
    <div class="btns">
      <button class="primary" onclick="saveSettings()">Speichern</button>
      <button onclick="testTelegram()">Testnachricht</button>
    </div>
  </div>

  <div class="card">
    <h2>Statistik</h2>
    <div class="row"><span>Laufzeit gesamt</span><span id="sRuntime">–</span></div>
    <div class="row"><span>„Wasser voll“-Meldungen</span><span id="sFull">–</span></div>
    <div class="row"><span>Seit dem Start</span><span id="uptime">–</span></div>
    <div class="btns"><button onclick="resetStats()">Statistik zurücksetzen</button></div>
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
    <div class="btns"><button onclick="uploadFw()">Update starten</button>
      <button onclick="restart()">Neu starten</button></div>
    <div id="fwStatus" class="muted"></div>
  </div>
</main>
<div id="msg"></div>

<script>
const $ = id => document.getElementById(id);
const MODES = { 1: 'Sollfeuchte', 2: 'Dauerbetrieb', 3: 'Smart', 4: 'Trocknen' };
const FANS = { 40: 'niedrig', 60: 'mittel', 80: 'hoch' };
let lastTouch = 0;
const touched = () => lastTouch = Date.now();

function toast(t) { const m = $('msg'); m.textContent = t; m.style.display = 'block';
  clearTimeout(toast.t); toast.t = setTimeout(() => m.style.display = 'none', 2500); }

function dur(s) {
  if (s >= 86400) return Math.floor(s / 86400) + ' d ' + Math.floor(s / 3600) % 24 + ' h';
  if (s >= 3600) return Math.floor(s / 3600) + ' h ' + String(Math.floor(s / 60) % 60).padStart(2, '0') + ' min';
  return Math.floor(s / 60) + ' min ' + String(s % 60).padStart(2, '0') + ' s';
}
const volt = mv => (mv / 1000).toFixed(2).replace('.', ',') + ' V';

async function refresh() {
  let d;
  try { d = await (await fetch('/api/status')).json(); } catch (e) { return; }
  $('title').textContent = d.name; document.title = d.name;
  const st = $('state');
  if (!d.uart_ok) { st.textContent = d.valid ? 'keine Antwort' : 'verbinde…'; st.className = 'badge b-err'; }
  else { st.textContent = d.on ? 'an' : 'aus'; st.className = 'badge ' + (d.on ? 'b-on' : 'b-off'); }
  const ok = d.uart_ok;
  $('ist').textContent = ok ? d.ist + ' %' : '–';
  $('temp').textContent = ok ? d.temp.toFixed(1).replace('.', ',') + ' °C' : '–';
  $('mode').textContent = ok ? (MODES[d.mode] || d.mode) : '–';
  $('fan').textContent = ok ? (FANS[d.fan] || d.fan) : '–';
  $('soll').textContent = ok ? d.soll + ' %' + (d.mode !== 1 ? ' (wirkt nur im Modus Sollfeuchte)' : '') : '–';
  const eb = $('errBox');
  if (!d.uart_ok) { eb.style.display = 'block'; eb.textContent = '⚠️ Das Gerät antwortet nicht auf der seriellen Schnittstelle (Kabel, Pegelwandler, Gerät ohne Strom?).'; }
  else if (d.err === 38) { eb.style.display = 'block'; eb.textContent = '⚠️ Wasser voll / Tank fehlt (Fehler 38) – Tank leeren bzw. Ablaufschlauch prüfen.'; }
  else if (d.err) { eb.style.display = 'block'; eb.textContent = '⚠️ Gerätefehler ' + d.err; }
  else eb.style.display = 'none';
  $('src').textContent = d.source_name;
  let lbl = '', det = '';
  if (d.source === 1) {
    lbl = 'Aeroponik-Steuerung';
    det = d.master.search_stopped ? 'nicht gekoppelt – Suche beendet'
        : !d.master.paired ? 'nicht gekoppelt – sucht Steuerung (Kanal ' + d.master.channel + ')'
        : d.master.online ? 'verbunden' : 'sucht Steuerung (Kanal ' + d.master.channel + ')';
    if (d.master.fallback) det += ' · ⚠️ Notbetrieb';
    else if (d.master.online && !d.master.has_cmd) det += ' · steuert nicht (freigegeben)';
    $('searchBtn').style.display = d.master.search_stopped || !d.master.paired ? '' : 'none';
    $('mNode').textContent = d.master.node_id ? 'Node ' + d.master.node_id + ' · Kanal ' + d.master.channel : '–';
  } else if (d.source === 2) {
    lbl = 'Eingang';
    const w = d.input_wish;
    det = volt(d.input_mv) + ' → ' + (w.on ? 'an · ' + MODES[w.mode] + (w.mode === 1 ? ' ' + w.soll + ' %' : '') + ' · ' + FANS[w.fan] : 'aus');
  }
  $('srcDetailRow').style.display = lbl ? '' : 'none';
  $('srcDetailLbl').textContent = lbl; $('srcDetail').textContent = det;
  $('inNow').textContent = volt(d.input_mv);
  // Bedienung nur im Hand-Betrieb
  $('handCard').style.display = d.source === 0 ? '' : 'none';
  $('btnOn').className = ok && d.on ? 'on' : '';
  $('btnOff').className = ok && !d.on ? 'primary' : '';
  if (ok && Date.now() - lastTouch > 4000 && document.activeElement?.closest('#handCard') == null) {
    $('hMode').value = d.mode; $('hFan').value = d.fan;
    $('hSoll').value = d.soll; $('hSollVal').textContent = d.soll;
  }
  $('mqttStatus').textContent = d.mqtt;
  $('sRuntime').textContent = dur(d.stats.runtime_s);
  $('sFull').textContent = d.stats.full_count;
  $('uptime').textContent = dur(d.uptime_s);
  $('wifiInfo').textContent = d.wifi;
  $('fw').textContent = d.fw;
}

function showSource() {
  const s = $('source').value, im = $('in_mode').value;
  $('srcMaster').style.display = s === '1' ? '' : 'none';
  $('srcInput').style.display = s === '2' ? '' : 'none';
  $('srcHand').style.display = s === '0' ? '' : 'none';
  $('inSwitch').style.display = im === '0' ? '' : 'none';
  $('inAnalog').style.display = im === '1' ? '' : 'none';
  $('inAnalogHum').style.display = $('in_target').value === '0' ? '' : 'none';
}

async function loadSettings() {
  const s = await (await fetch('/api/settings')).json();
  for (const k of ['source', 'name', 'in_mode', 'in_dev_mode', 'in_soll', 'in_fan', 'in_target', 'in_soll_10v',
                   'in_soll_1v', 'in_scale', 'fb_soll', 'mqtt_host', 'mqtt_port', 'mqtt_user', 'mqtt_topic', 'telegram_chat_id'])
    $(k).value = s[k];
  $('in_on_v').value = (s.in_on_mv / 1000).toFixed(1);
  $('in_off_v').value = (s.in_off_mv / 1000).toFixed(1);
  for (const k of ['mqtt_enabled', 'mqtt_ha', 'telegram_enabled']) $(k).checked = s[k];
  $('mqtt_pass').placeholder = s.mqtt_pass_set ? 'gespeichert – leer lassen = behalten' : 'keins';
  $('telegram_token').placeholder = s.telegram_token_set ? 'gespeichert – leer lassen = behalten' : 'nicht gesetzt';
  $('wifi_ssid').value = s.wifi_ssid;
  document.querySelectorAll('.tp').forEach(e => e.textContent = s.mqtt_topic);
  showSource();
}

async function post(url, body) {
  const r = await fetch(url, { method: 'POST', headers: { 'Content-Type': 'application/json' },
                                body: JSON.stringify(body || {}) });
  return r.json();
}

async function saveSettings() {
  const s = {};
  for (const k of ['source', 'in_mode', 'in_dev_mode', 'in_soll', 'in_fan', 'in_target', 'in_soll_10v',
                   'in_soll_1v', 'fb_soll', 'mqtt_port'])
    s[k] = parseInt($(k).value, 10) || 0;
  s.in_scale = parseFloat($('in_scale').value) || 9.333;
  s.in_on_mv = Math.round(parseFloat($('in_on_v').value) * 1000) || 3000;
  s.in_off_mv = Math.round(parseFloat($('in_off_v').value) * 1000) || 0;
  for (const k of ['mqtt_enabled', 'mqtt_ha', 'telegram_enabled']) s[k] = $(k).checked;
  for (const k of ['name', 'mqtt_host', 'mqtt_user', 'mqtt_topic', 'telegram_chat_id']) s[k] = $(k).value.trim();
  if ($('mqtt_pass').value) s.mqtt_pass = $('mqtt_pass').value;
  if ($('telegram_token').value.trim()) s.telegram_token = $('telegram_token').value.trim();
  const r = await post('/api/settings', s);
  $('telegram_token').value = ''; $('mqtt_pass').value = '';
  toast(!r.ok ? 'Fehler: ' + r.error : r.restart ? 'Gespeichert – startet neu…' : 'Gespeichert');
  if (r.restart) setTimeout(() => location.reload(), 8000); else { loadSettings(); refresh(); }
}

async function ctl(body) {
  touched();
  const r = await post('/api/control', body);
  if (!r.ok) toast('Fehler: ' + r.error);
  setTimeout(refresh, 1800);
}

async function unpair() {
  if (!confirm('Kopplung mit der Aeroponik-Steuerung lösen? Danach dort neu koppeln.')) return;
  const r = await post('/api/unpair');
  toast(r.ok ? 'Kopplung gelöst – startet neu und sucht 2 min…' : 'Fehler: ' + r.error);
  if (r.ok) setTimeout(() => location.reload(), 8000);
}

async function searchAgain() {
  const r = await post('/api/master/search');
  toast(r.ok ? 'Startet neu und sucht 2 min…' : 'Fehler');
  setTimeout(() => location.reload(), 8000);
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

async function restart() {
  if (!confirm('Jetzt neu starten?')) return;
  await post('/api/restart');
  toast('Startet neu…');
  setTimeout(() => location.reload(), 8000);
}

async function uploadFw() {
  const f = $('fwFile').files[0];
  if (!f) { toast('Bitte .bin-Datei wählen'); return; }
  if (!confirm('Firmware jetzt aktualisieren?')) return;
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

loadSettings();
refresh();
setInterval(() => { if (!document.hidden) refresh(); }, 2000);
</script>
</body>
</html>
)HTML";

#endif
