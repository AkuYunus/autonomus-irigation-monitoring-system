// ============================================================
// Halaman portal lokal ESP32 (http://192.168.4.1)
// Dilayani oleh handleRoot() lewat server.send_P().
// Berbicara dengan firmware lewat:
//   GET  /api/state      status lengkap (JSON)
//   POST /api/sensor     tambah / ubah sensor
//   POST /api/pump       tambah / ubah pompa
//   POST /api/delete     hapus sensor / pompa
//   POST /api/schedule   jadwal harian mode AUTO
//   POST /cmd            AUTO | MANUAL | ON | OFF (semua pompa)
//   POST /save           Wi-Fi router
// ============================================================
#pragma once

const char PORTAL_HTML[] PROGMEM = R"rawliteral(<!doctype html>
<html lang="id">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Smart Irrigation - Portal</title>
<style>
:root{
  --bg:#f1f4f8;--card:#fff;--ink:#17263a;--muted:#64748b;--line:#e2e8f0;
  --blue:#2563eb;--blue-d:#1d4ed8;--blue-l:#eff6ff;
  --green:#059669;--green-l:#ecfdf5;--amber:#b45309;--amber-l:#fffbeb;
  --red:#dc2626;--red-l:#fef2f2;--navy:#101c2d;
}
*{box-sizing:border-box}
html{-webkit-text-size-adjust:100%}
body{margin:0;background:var(--bg);color:var(--ink);font:15px/1.45 system-ui,-apple-system,"Segoe UI",Roboto,sans-serif}
header{background:var(--navy);color:#fff;padding:18px 16px 16px}
.wrap{max-width:760px;margin:0 auto}
header h1{margin:0;font-size:18px;letter-spacing:.3px}
header p{margin:2px 0 12px;color:#94a3b8;font-size:12px}
.chips{display:flex;flex-wrap:wrap;gap:8px}
.chip{display:inline-flex;align-items:center;gap:6px;background:#1a2a40;border:1px solid #26364b;border-radius:999px;padding:5px 11px;font-size:12px;color:#e2e8f0}
.dot{width:8px;height:8px;border-radius:50%;background:#94a3b8;flex:none}
.dot.ok{background:#34d399}.dot.warn{background:#fbbf24}
main{padding:14px 12px 40px}
.card{background:var(--card);border:1px solid var(--line);border-radius:14px;padding:16px;margin-bottom:14px}
.card h2{margin:0;font-size:16px}
.sub{margin:3px 0 0;color:var(--muted);font-size:12.5px}
.head{display:flex;align-items:flex-start;justify-content:space-between;gap:10px;margin-bottom:12px}
.count{font-size:12px;color:var(--muted);font-weight:600;white-space:nowrap}
button,.btn{font:inherit;font-weight:700;font-size:14px;border-radius:10px;border:1px solid var(--line);background:#fff;color:var(--ink);padding:0 14px;min-height:44px;cursor:pointer}
button:hover{background:#f8fafc}
button:disabled{opacity:.45;cursor:not-allowed}
button.primary{background:var(--blue);border-color:var(--blue);color:#fff}
button.primary:hover{background:var(--blue-d)}
button.danger{color:var(--red);border-color:#fecaca}
button.small{min-height:38px;padding:0 12px;font-size:13px}
button:focus-visible,input:focus-visible,select:focus-visible{outline:3px solid #bfdbfe;outline-offset:1px}
.hero{display:grid;grid-template-columns:1fr 1fr;gap:10px}
.stat{background:#f7f9fc;border:1px solid var(--line);border-radius:12px;padding:12px}
.stat b{display:block;font-size:30px;line-height:1.1}
.stat span{font-size:12px;color:var(--muted)}
.seg{display:grid;grid-template-columns:1fr 1fr;gap:8px;margin-top:14px}
.seg button.on{background:var(--blue);border-color:var(--blue);color:#fff}
.pumpbtns{display:grid;grid-template-columns:1fr 1fr;gap:8px;margin-top:10px}
.note{margin:12px 0 0;font-size:12.5px;color:var(--muted)}
.empty{border:1px dashed #cbd5e1;border-radius:12px;padding:18px;text-align:center;color:var(--muted);font-size:13px}
.item{border:1px solid var(--line);border-radius:12px;padding:12px;margin-top:10px}
.item:first-of-type{margin-top:0}
.row{display:flex;align-items:center;justify-content:space-between;gap:10px}
.name{font-weight:700;font-size:15px;word-break:break-word}
.badge{display:inline-block;font-size:11px;font-weight:700;border-radius:999px;padding:3px 9px;background:#e2e8f0;color:#475569;white-space:nowrap}
.badge.on{background:var(--green-l);color:var(--green)}
.badge.pin{background:var(--blue-l);color:var(--blue)}
.val{font-size:26px;font-weight:800}
.bar{height:8px;background:#e2e8f0;border-radius:99px;overflow:hidden;margin:8px 0 6px}
.bar i{display:block;height:100%;background:var(--blue);width:0;transition:width .4s}
.meta{font-size:12.5px;color:var(--muted);display:flex;flex-wrap:wrap;gap:4px 12px}
.tags{display:flex;flex-wrap:wrap;gap:6px;margin-top:8px}
.tag{background:var(--blue-l);color:var(--blue);border-radius:8px;padding:3px 9px;font-size:12px;font-weight:600}
.warn-t{background:var(--amber-l);color:var(--amber);border-radius:8px;padding:6px 9px;font-size:12px;margin-top:8px}
.actions{display:flex;gap:8px;margin-top:12px}
.actions button{flex:1}
label{display:block;font-size:12.5px;font-weight:700;margin:12px 0 5px;color:#334155}
input[type=text],input[type=password],input[type=number],input[type=time],select{width:100%;min-height:44px;border:1px solid #cbd5e1;border-radius:10px;padding:0 12px;font:inherit;background:#fff;color:var(--ink)}
input:disabled{background:#f1f5f9;color:#94a3b8}
.hint{font-size:12px;color:var(--muted);margin-top:4px}
.grid2{display:grid;grid-template-columns:1fr 1fr;gap:10px}
.check{display:flex;align-items:center;gap:10px;font-weight:600;margin:12px 0 0;min-height:44px}
.check input{width:20px;height:20px;accent-color:var(--blue)}
.picks{display:flex;flex-wrap:wrap;gap:8px;margin-top:2px}
.pick{display:flex;align-items:center;gap:8px;border:1px solid #cbd5e1;border-radius:10px;padding:0 12px;min-height:44px;font-weight:600;margin:0;cursor:pointer}
.pick input{width:18px;height:18px;accent-color:var(--blue)}
.live{background:var(--blue-l);border:1px solid #bfdbfe;border-radius:12px;padding:12px;margin-top:14px;font-size:13px}
.live b{font-size:20px}
.live .grid2{margin-top:10px}
.modal{position:fixed;inset:0;background:rgba(15,23,42,.55);display:none;align-items:flex-end;justify-content:center;z-index:50}
.modal.show{display:flex}
.sheet{background:#fff;width:100%;max-width:560px;max-height:92vh;overflow:auto;border-radius:18px 18px 0 0;padding:18px 16px 22px}
.sheet h3{margin:0 0 2px;font-size:17px}
.err{background:var(--red-l);color:#991b1b;border:1px solid #fecaca;border-radius:10px;padding:9px 12px;font-size:13px;margin-top:12px;display:none}
.err.show{display:block}
#toast{position:fixed;left:50%;bottom:18px;transform:translateX(-50%) translateY(30px);background:#0f172a;color:#fff;padding:11px 16px;border-radius:12px;font-size:13.5px;opacity:0;pointer-events:none;transition:.25s;z-index:99;max-width:90vw;text-align:center}
#toast.show{opacity:1;transform:translateX(-50%)}
#toast.bad{background:#b91c1c}
@media(min-width:640px){.modal{align-items:center}.sheet{border-radius:18px}}
</style>
</head>
<body>
<header><div class="wrap">
  <h1>SMART IRRIGATION</h1>
  <p>Portal pengaturan lokal &middot; http://192.168.4.1</p>
  <div class="chips">
    <span class="chip"><i class="dot" id="dWifi"></i><span id="tWifi">Wi-Fi...</span></span>
    <span class="chip"><i class="dot" id="dMqtt"></i><span id="tMqtt">MQTT...</span></span>
    <span class="chip"><i class="dot" id="dTime"></i><span id="tTime">Jam WIB: --:--</span></span>
  </div>
</div></header>

<main><div class="wrap">

<section class="card">
  <div class="head"><div><h2>Kontrol Pompa</h2><p class="sub">Berlaku untuk semua pompa yang terdaftar.</p></div></div>
  <div class="hero">
    <div class="stat"><b id="avg">--%</b><span>Rata-rata kelembapan</span></div>
    <div class="stat"><b id="pumpsOn">--</b><span id="pumpsOnLbl">Pompa menyala</span></div>
  </div>
  <div class="seg">
    <button id="bAuto" data-mode="AUTO">Mode AUTO</button>
    <button id="bManual" data-mode="MANUAL">Mode MANUAL</button>
  </div>
  <div class="pumpbtns">
    <button id="bOn" class="primary">Nyalakan semua</button>
    <button id="bOff">Matikan semua</button>
  </div>
  <p class="note" id="modeNote"></p>
</section>

<section class="card">
  <div class="head">
    <div><h2>Sensor Kelembapan</h2><p class="sub">Sensor analog di pin ADC1 (32, 33, 34, 35, 36, 39).</p></div>
    <div style="text-align:right"><div class="count" id="sCount">0/6</div><button class="primary small" id="addSensor" style="margin-top:6px">+ Tambah</button></div>
  </div>
  <div id="sensorList"></div>
</section>

<section class="card">
  <div class="head">
    <div><h2>Pompa / Relay</h2><p class="sub">Pada mode AUTO tiap pompa mengikuti sensor yang dipilih (memakai yang paling kering).</p></div>
    <div style="text-align:right"><div class="count" id="pCount">0/4</div><button class="primary small" id="addPump" style="margin-top:6px">+ Tambah</button></div>
  </div>
  <div id="pumpList"></div>
</section>

<section class="card">
  <div class="head"><div><h2>Jadwal Harian (AUTO)</h2><p class="sub">Pompa hanya boleh mulai menyiram pada rentang jam ini (WIB).</p></div></div>
  <label class="check"><input type="checkbox" id="schOn"> Aktifkan jadwal</label>
  <div class="grid2">
    <div><label for="schStart">Jam mulai</label><input type="time" id="schStart"></div>
    <div><label for="schEnd">Jam selesai</label><input type="time" id="schEnd"></div>
  </div>
  <p class="hint" id="schHint">Jadwal nonaktif: mode AUTO bekerja sepanjang hari. Rentang boleh melewati tengah malam.</p>
  <div class="actions"><button class="primary" id="saveSch">Simpan jadwal</button></div>
</section>

<section class="card">
  <div class="head"><div><h2>Wi-Fi Router</h2><p class="sub">Dibutuhkan agar data terkirim ke dashboard (MQTT) dan jam NTP tersinkron.</p></div></div>
  <div class="row" style="justify-content:flex-start;flex-wrap:wrap"><span class="badge" id="wStatus">-</span><span class="meta"><span id="wSsid">SSID: -</span><span id="wIp">IP: -</span></span></div>
  <label for="ssid">Nama Wi-Fi (SSID)</label>
  <input type="text" id="ssid" maxlength="32" autocomplete="off" autocapitalize="off">
  <label for="pass">Password</label>
  <input type="password" id="pass" maxlength="64" autocomplete="off">
  <label class="check"><input type="checkbox" id="showPass"> Tampilkan password</label>
  <div class="actions"><button class="primary" id="saveWifi">Simpan &amp; hubungkan</button></div>
</section>

</div></main>

<!-- Modal sensor -->
<div class="modal" id="mSensor" role="dialog" aria-modal="true" aria-labelledby="mSensorT"><div class="sheet">
  <h3 id="mSensorT">Sensor</h3><p class="sub">Nama dan pin boleh diubah kapan saja.</p>
  <label for="sName">Nama sensor</label><input type="text" id="sName" maxlength="20" placeholder="Contoh: Bedeng Cabai">
  <label for="sPin">Pin ADC1</label><select id="sPin"></select>
  <div class="grid2">
    <div><label for="sDry">ADC tanah kering</label><input type="number" id="sDry" min="1" max="4095" inputmode="numeric"><p class="hint">= 0%</p></div>
    <div><label for="sWet">ADC tanah basah</label><input type="number" id="sWet" min="0" max="4094" inputmode="numeric"><p class="hint">= 100%</p></div>
  </div>
  <div class="live" id="sLive">
    <div>Bacaan ADC sensor ini sekarang: <b id="sLiveAdc">-</b></div>
    <p class="hint" style="margin:6px 0 0">Kalibrasi: biarkan sensor di udara/tanah kering sampai angka stabil lalu tekan &ldquo;Jadikan kering&rdquo;. Lakukan lagi di air/tanah basah untuk &ldquo;Jadikan basah&rdquo;.</p>
    <div class="grid2"><button type="button" class="small" id="useDry">Jadikan kering</button><button type="button" class="small" id="useWet">Jadikan basah</button></div>
  </div>
  <p class="hint" id="sNew" style="display:none">Sensor baru memakai nilai awal 4095 / 1500. Setelah tersimpan, buka Edit untuk kalibrasi dengan bacaan ADC langsung.</p>
  <div class="err" id="sErr"></div>
  <div class="actions"><button type="button" id="sCancel">Batal</button><button type="button" class="primary" id="sSave">Simpan</button></div>
</div></div>

<!-- Modal pompa -->
<div class="modal" id="mPump" role="dialog" aria-modal="true" aria-labelledby="mPumpT"><div class="sheet">
  <h3 id="mPumpT">Pompa</h3><p class="sub">Aturan AUTO berlaku untuk pompa ini saja.</p>
  <label for="pName">Nama pompa</label><input type="text" id="pName" maxlength="20" placeholder="Contoh: Pompa Bedeng A">
  <div class="grid2">
    <div><label for="pPin">Pin relay</label><select id="pPin"></select></div>
    <div><label for="pLow">Tipe relay</label><select id="pLow"><option value="1">Aktif LOW (umum)</option><option value="0">Aktif HIGH</option></select></div>
  </div>
  <div class="grid2">
    <div><label for="pStart">Nyala &le; (%)</label><input type="number" id="pStart" min="0" max="99" inputmode="numeric"></div>
    <div><label for="pStop">Mati &ge; (%)</label><input type="number" id="pStop" min="1" max="100" inputmode="numeric"></div>
  </div>
  <div class="grid2">
    <div><label for="pMax">Durasi maksimum (detik)</label><input type="number" id="pMax" min="1" max="3600" inputmode="numeric"><p class="hint">Pengaman 1&ndash;3600.</p></div>
    <div><label for="pInt">Jeda antar siklus (detik)</label><input type="number" id="pInt" min="0" max="604800" inputmode="numeric"><p class="hint">Dihitung setelah pompa mati.</p></div>
  </div>
  <label>Sensor yang mengontrol pompa ini</label>
  <div class="picks" id="pPicks"></div>
  <p class="hint">Bila beberapa sensor dipilih, yang paling kering menentukan. Tanpa sensor, pompa tidak jalan otomatis (hanya manual).</p>
  <div class="err" id="pErr"></div>
  <div class="actions"><button type="button" id="pCancel">Batal</button><button type="button" class="primary" id="pSave">Simpan</button></div>
</div></div>

<!-- Modal hapus -->
<div class="modal" id="mDel" role="dialog" aria-modal="true" aria-labelledby="mDelT"><div class="sheet">
  <h3 id="mDelT">Hapus perangkat?</h3><p class="sub" id="mDelP"></p>
  <div class="err" id="dErr"></div>
  <div class="actions"><button type="button" id="dCancel">Batal</button><button type="button" class="danger" id="dOk">Ya, hapus</button></div>
</div></div>

<div id="toast" role="status"></div>

<script>
(function(){
var $=function(id){return document.getElementById(id)};
var S=null, lastKey='', schDirty=false;

function esc(t){return String(t).replace(/[&<>"']/g,function(c){return {'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]})}
function fmtSec(s){s=+s||0;if(s<60)return s+' dtk';if(s<3600)return Math.round(s/60)+' mnt';if(s<86400)return (Math.round(s/360)/10)+' jam';return (Math.round(s/8640)/10)+' hari'}
function fmtRun(s){var m=Math.floor(s/60),d=s%60;return (m?m+' mnt ':'')+d+' dtk'}

var tt=0;
function toast(msg,bad){var t=$('toast');t.textContent=msg;t.className='show'+(bad?' bad':'');clearTimeout(tt);tt=setTimeout(function(){t.className=''},3200)}

function post(url,data){
  var body=new URLSearchParams();for(var k in data)body.append(k,data[k]);
  return fetch(url,{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:body})
    .then(function(r){return r.text().then(function(t){var j=null;try{j=JSON.parse(t)}catch(e){}return {ok:r.ok,json:j,text:t}})});
}

/* ---------- Render ---------- */
function sensorById(slot){for(var i=0;i<S.sensors.length;i++)if(S.sensors[i].slot===slot)return S.sensors[i];return null}

function buildLists(){
  var lim=S.limits;
  $('sCount').textContent=S.sensors.length+'/'+lim.maxSensors;
  $('pCount').textContent=S.pumps.length+'/'+lim.maxPumps;
  $('addSensor').disabled=S.sensors.length>=lim.maxSensors;
  $('addPump').disabled=S.pumps.length>=lim.maxPumps;

  var h='';
  if(!S.sensors.length)h='<div class="empty">Belum ada sensor. Tekan &ldquo;+ Tambah&rdquo; untuk mendaftarkan sensor kelembapan.</div>';
  S.sensors.forEach(function(s){
    h+='<div class="item"><div class="row"><div><div class="name">'+esc(s.name)+'</div><span class="badge pin">GPIO '+s.pin+'</span></div>'
      +'<div class="val" id="sv'+s.slot+'">'+s.moisture+'%</div></div>'
      +'<div class="bar"><i id="sb'+s.slot+'"></i></div>'
      +'<div class="meta"><span>ADC: <b id="sa'+s.slot+'">'+s.adc+'</b></span><span>Kering '+s.dry+' / Basah '+s.wet+'</span></div>'
      +'<div class="actions"><button class="small" data-act="editS" data-slot="'+s.slot+'">Edit / Kalibrasi</button><button class="small danger" data-act="delS" data-slot="'+s.slot+'">Hapus</button></div></div>';
  });
  $('sensorList').innerHTML=h;

  h='';
  if(!S.pumps.length)h='<div class="empty">Belum ada pompa. Tekan &ldquo;+ Tambah&rdquo; untuk mendaftarkan relay pompa.</div>';
  S.pumps.forEach(function(p){
    var tags='',n=0;
    S.sensors.forEach(function(s){if(p.mask&(1<<s.slot)){tags+='<span class="tag">'+esc(s.name)+'</span>';n++}});
    h+='<div class="item"><div class="row"><div><div class="name">'+esc(p.name)+'</div><span class="badge pin">GPIO '+p.pin+'</span> <span class="badge">'+(p.activeLow?'Aktif LOW':'Aktif HIGH')+'</span></div>'
      +'<span class="badge" id="pb'+p.slot+'">MATI</span></div>'
      +'<div class="meta" style="margin-top:8px"><span>Nyala &le; '+p.start+'%</span><span>Mati &ge; '+p.stop+'%</span><span>Maks '+fmtSec(p.maxRun)+'</span><span>Jeda '+fmtSec(p.interval)+'</span></div>'
      +'<div class="meta" id="pm'+p.slot+'" style="margin-top:4px"></div>'
      +(n?'<div class="tags">'+tags+'</div>':'<div class="warn-t">Belum ada sensor dipilih &mdash; pompa ini tidak jalan otomatis.</div>')
      +'<div class="actions"><button class="small" data-act="editP" data-slot="'+p.slot+'">Edit</button><button class="small danger" data-act="delP" data-slot="'+p.slot+'">Hapus</button></div></div>';
  });
  $('pumpList').innerHTML=h;
}

function updateLive(){
  S.sensors.forEach(function(s){
    var v=$('sv'+s.slot);if(!v)return;
    v.textContent=s.moisture+'%';$('sb'+s.slot).style.width=s.moisture+'%';$('sa'+s.slot).textContent=s.adc;
  });
  S.pumps.forEach(function(p){
    var b=$('pb'+p.slot);if(!b)return;
    b.textContent=p.on?'MENYALA':'MATI';b.className='badge'+(p.on?' on':'');
    var m=$('pm'+p.slot);
    m.textContent=p.on?('Sudah menyala '+fmtRun(p.runSec)):(p.cool>0?('Jeda aktif, siap lagi ~'+fmtSec(p.cool)):'');
  });
  if(S.sensors.length) $('avg').textContent=S.avg+'%'; else $('avg').textContent='--%';
  var used=S.pumps.length;
  $('pumpsOn').textContent=S.pumpsOn+' / '+used;
  $('bAuto').className=S.mode==='AUTO'?'on':'';
  $('bManual').className=S.mode==='MANUAL'?'on':'';
  $('modeNote').textContent=S.mode==='AUTO'
    ?'Mode AUTO: tiap pompa menyala/mati sesuai sensor dan batas kelembapannya sendiri.'
    :'Mode MANUAL: pompa hanya berubah lewat tombol di atas (atau perintah suara/dashboard).';
  $('bOn').disabled=!used;$('bOff').disabled=!used;

  $('dWifi').className='dot '+(S.connected?'ok':'warn');
  $('tWifi').textContent='Wi-Fi: '+S.wifiStatus;
  $('dMqtt').className='dot '+(S.mqttConnected?'ok':'warn');
  $('tMqtt').textContent='MQTT: '+(S.mqttConnected?'Terhubung':'Belum terhubung');
  $('dTime').className='dot '+(S.time?'ok':'warn');
  $('tTime').textContent='Jam WIB: '+(S.time||'belum sinkron');
  $('wStatus').textContent=S.wifiStatus;$('wStatus').className='badge'+(S.connected?' on':'');
  $('wSsid').textContent='SSID: '+S.ssid;$('wIp').textContent='IP: '+S.ip;
  if(!$('ssid').value && S.ssid && S.ssid!=='-') $('ssid').placeholder=S.ssid;

  // Modal sensor terbuka: perbarui bacaan ADC langsung.
  if($('mSensor').classList.contains('show') && editSlot>=0){
    var cs=sensorById(editSlot);$('sLiveAdc').textContent=cs?cs.adc:'-';
  }
}

function applyState(st){
  S=st;
  var key=JSON.stringify([st.rev,st.sensors.map(function(s){return s.slot}),st.pumps.map(function(p){return p.slot})]);
  if(key!==lastKey){lastKey=key;buildLists();if(!schDirty)fillSchedule()}
  updateLive();
}

function fillSchedule(){
  $('schOn').checked=S.schedule.enabled;
  $('schStart').value=S.schedule.start;$('schEnd').value=S.schedule.end;
  syncSch();
}
function syncSch(){
  var on=$('schOn').checked;
  $('schStart').disabled=!on;$('schEnd').disabled=!on;
  $('schHint').textContent=on?('AUTO hanya boleh mulai menyiram pukul '+$('schStart').value+'–'+$('schEnd').value+' WIB. Pompa yang sedang menyala tetap berhenti sesuai batas kelembapannya.'):'Jadwal nonaktif: mode AUTO bekerja sepanjang hari. Rentang boleh melewati tengah malam.';
}

/* ---------- Polling ---------- */
var busy=false;
function poll(){
  if(busy)return;busy=true;
  fetch('/api/state',{cache:'no-store'}).then(function(r){return r.json()}).then(applyState)
    .catch(function(){$('tWifi').textContent='Tidak terhubung ke ESP32';$('dWifi').className='dot warn'})
    .then(function(){busy=false});
}

/* ---------- Kontrol ---------- */
function cmd(c){return post('/cmd',{c:c}).then(function(r){if(!r.ok){toast('Perintah gagal.',true)}poll()})}
$('bAuto').onclick=function(){cmd('AUTO')};
$('bManual').onclick=function(){cmd('MANUAL')};
$('bOn').onclick=function(){cmd('ON');toast('Semua pompa dinyalakan (mode MANUAL).')};
$('bOff').onclick=function(){cmd('OFF');toast('Semua pompa dimatikan (mode MANUAL).')};

/* ---------- Jadwal ---------- */
['schOn','schStart','schEnd'].forEach(function(id){$(id).addEventListener('input',function(){schDirty=true;syncSch()})});
$('saveSch').onclick=function(){
  post('/api/schedule',{enabled:$('schOn').checked?1:0,start:$('schStart').value,end:$('schEnd').value}).then(function(r){
    if(r.json&&r.json.ok){schDirty=false;toast('Jadwal tersimpan.');lastKey='';poll()}
    else toast((r.json&&r.json.error)||'Gagal menyimpan jadwal.',true);
  });
};

/* ---------- Wi-Fi ---------- */
$('showPass').onchange=function(){$('pass').type=this.checked?'text':'password'};
$('saveWifi').onclick=function(){
  var ssid=$('ssid').value.trim();
  if(!ssid){toast('Isi nama Wi-Fi terlebih dahulu.',true);return}
  post('/save',{ssid:ssid,password:$('pass').value}).then(function(r){
    if(r.ok){toast('Tersimpan. ESP32 sedang menghubungkan Wi-Fi...');$('pass').value=''}
    else toast(r.text||'Gagal menyimpan Wi-Fi.',true);
  });
};

/* ---------- Modal umum ---------- */
function show(id){$(id).classList.add('show')}
function hide(id){$(id).classList.remove('show')}
['mSensor','mPump','mDel'].forEach(function(id){$(id).addEventListener('click',function(e){if(e.target===this)hide(id)})});
document.addEventListener('keydown',function(e){if(e.key==='Escape'){hide('mSensor');hide('mPump');hide('mDel')}});
function showErr(id,msg){var e=$(id);e.textContent=msg;e.classList.add('show')}
function clearErr(id){$(id).classList.remove('show')}

function pinOptions(list,used,current){
  var h='';
  list.forEach(function(p){
    var busyPin=used.indexOf(p)>=0&&p!==current;
    h+='<option value="'+p+'"'+(p===current?' selected':'')+(busyPin?' disabled':'')+'>GPIO '+p+(busyPin?' (dipakai)':'')+'</option>';
  });
  return h;
}

/* ---------- Sensor ---------- */
var editSlot=-1;
function openSensor(slot){
  editSlot=slot;clearErr('sErr');
  var s=slot>=0?sensorById(slot):null;
  var usedPins=S.sensors.map(function(x){return x.pin});
  var cur=s?s.pin:0;
  if(!s){for(var i=0;i<S.limits.sensorPins.length;i++){if(usedPins.indexOf(S.limits.sensorPins[i])<0){cur=S.limits.sensorPins[i];break}}}
  $('mSensorT').textContent=s?'Edit sensor':'Tambah sensor';
  $('sName').value=s?s.name:'';
  $('sPin').innerHTML=pinOptions(S.limits.sensorPins,usedPins,cur);
  $('sDry').value=s?s.dry:4095;$('sWet').value=s?s.wet:1500;
  $('sLive').style.display=s?'block':'none';$('sNew').style.display=s?'none':'block';
  $('sLiveAdc').textContent=s?s.adc:'-';
  show('mSensor');
}
$('addSensor').onclick=function(){openSensor(-1)};
$('sCancel').onclick=function(){hide('mSensor')};
$('useDry').onclick=function(){var s=sensorById(editSlot);if(s)$('sDry').value=s.adc};
$('useWet').onclick=function(){var s=sensorById(editSlot);if(s)$('sWet').value=s.adc};
$('sSave').onclick=function(){
  var d={name:$('sName').value,pin:$('sPin').value,dry:$('sDry').value,wet:$('sWet').value};
  if(editSlot>=0)d.slot=editSlot;
  $('sSave').disabled=true;
  post('/api/sensor',d).then(function(r){
    if(r.json&&r.json.ok){hide('mSensor');toast('Sensor tersimpan.');lastKey='';poll()}
    else showErr('sErr',(r.json&&r.json.error)||'Gagal menyimpan sensor.');
  }).then(function(){$('sSave').disabled=false});
};

/* ---------- Pompa ---------- */
var editPump=-1;
function openPump(slot){
  editPump=slot;clearErr('pErr');
  var p=null;S.pumps.forEach(function(x){if(x.slot===slot)p=x});
  var usedPins=S.pumps.map(function(x){return x.pin});
  var cur=p?p.pin:0;
  if(!p){for(var i=0;i<S.limits.pumpPins.length;i++){if(usedPins.indexOf(S.limits.pumpPins[i])<0){cur=S.limits.pumpPins[i];break}}}
  $('mPumpT').textContent=p?'Edit pompa':'Tambah pompa';
  $('pName').value=p?p.name:'';
  $('pPin').innerHTML=pinOptions(S.limits.pumpPins,usedPins,cur);
  $('pLow').value=p?(p.activeLow?'1':'0'):'1';
  $('pStart').value=p?p.start:42;$('pStop').value=p?p.stop:50;
  $('pMax').value=p?p.maxRun:600;$('pInt').value=p?p.interval:60;
  var h='';
  if(!S.sensors.length)h='<span class="hint">Belum ada sensor. Tambahkan sensor dahulu agar pompa bisa otomatis.</span>';
  S.sensors.forEach(function(s){
    var on=p?(p.mask&(1<<s.slot)):(S.sensors.length===1);
    h+='<label class="pick"><input type="checkbox" data-bit="'+s.slot+'"'+(on?' checked':'')+'> '+esc(s.name)+'</label>';
  });
  $('pPicks').innerHTML=h;
  show('mPump');
}
$('addPump').onclick=function(){openPump(-1)};
$('pCancel').onclick=function(){hide('mPump')};
$('pSave').onclick=function(){
  var mask=0;
  Array.prototype.forEach.call($('pPicks').querySelectorAll('input'),function(c){if(c.checked)mask|=(1<<(+c.getAttribute('data-bit')))});
  var d={name:$('pName').value,pin:$('pPin').value,activeLow:$('pLow').value,start:$('pStart').value,stop:$('pStop').value,maxRun:$('pMax').value,interval:$('pInt').value,mask:mask};
  if(editPump>=0)d.slot=editPump;
  $('pSave').disabled=true;
  post('/api/pump',d).then(function(r){
    if(r.json&&r.json.ok){hide('mPump');toast('Pompa tersimpan.');lastKey='';poll()}
    else showErr('pErr',(r.json&&r.json.error)||'Gagal menyimpan pompa.');
  }).then(function(){$('pSave').disabled=false});
};

/* ---------- Hapus ---------- */
var delType='',delSlot=-1;
function askDelete(type,slot){
  delType=type;delSlot=slot;clearErr('dErr');
  var o=type==='sensor'?sensorById(slot):S.pumps.filter(function(x){return x.slot===slot})[0];
  $('mDelP').textContent='"'+(o?o.name:'')+'" akan dihapus dari perangkat'+(type==='pump'?' dan pompa dimatikan.':'. Pompa yang memakainya tidak lagi mengikuti sensor ini.');
  show('mDel');
}
$('dCancel').onclick=function(){hide('mDel')};
$('dOk').onclick=function(){
  post('/api/delete',{type:delType,slot:delSlot}).then(function(r){
    if(r.json&&r.json.ok){hide('mDel');toast('Dihapus.');lastKey='';poll()}
    else showErr('dErr',(r.json&&r.json.error)||'Gagal menghapus.');
  });
};

document.addEventListener('click',function(e){
  var b=e.target.closest&&e.target.closest('[data-act]');if(!b)return;
  var slot=+b.getAttribute('data-slot'),a=b.getAttribute('data-act');
  if(a==='editS')openSensor(slot);else if(a==='editP')openPump(slot);
  else if(a==='delS')askDelete('sensor',slot);else if(a==='delP')askDelete('pump',slot);
});

poll();setInterval(poll,1500);
})();
</script>
</body>
</html>
)rawliteral";
