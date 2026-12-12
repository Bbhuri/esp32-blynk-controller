#include "web_pages.h"

#include <Arduino.h>

namespace web_pages {

const char kMainPage[] PROGMEM = R"HTML(<!doctype html>
<html lang="th"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>ตู้ควบคุม</title>
<style>
body{font-family:system-ui,sans-serif;max-width:480px;margin:0 auto;padding:16px;background:#f4f6f8;color:#222}
.card{background:#fff;border-radius:12px;padding:16px;margin-bottom:12px;box-shadow:0 1px 3px #0002}
.big{font-size:2.2rem;font-weight:600}.row{display:flex;justify-content:space-between;gap:12px}
.on{color:#0a7d2c;font-weight:600}.off{color:#888}.bad{color:#c0392b}
label{display:block;margin:8px 0 2px;font-size:.9rem}input{width:100%;padding:8px;box-sizing:border-box;font-size:1rem}
button{margin-top:12px;width:100%;padding:12px;font-size:1rem;border:0;border-radius:8px;background:#1a73e8;color:#fff}
small{color:#666}a{color:#1a73e8}
</style></head><body>
<div class="card"><div class="row">
<div>อุณหภูมิ<div class="big" id="t">--</div></div>
<div>ความชื้น<div class="big" id="h">--</div></div></div>
<small>ค่ากลางของเซนเซอร์ที่ตอบ</small></div>
<div class="card"><div class="row"><div>พัดลม: <span id="fan">--</span></div><div>ปั๊ม: <span id="pump">--</span></div></div>
<small id="sens"></small></div>
<form class="card" method="POST" action="/save">
<b>ตั้งค่า</b>
<label>พัดลมเปิดเมื่ออุณหภูมิสูงกว่า (°C)</label><input name="fanOnTemp" id="fanOnTemp" type="number" step="0.1">
<label>พัดลมปิดเมื่ออุณหภูมิต่ำกว่า (°C)</label><input name="fanOffTemp" id="fanOffTemp" type="number" step="0.1">
<label>ปั๊มเปิดเมื่อความชื้นต่ำกว่า (%)</label><input name="pumpOnHum" id="pumpOnHum" type="number" step="0.1">
<label>ปั๊มปิดเมื่อความชื้นสูงกว่า (%)</label><input name="pumpOffHum" id="pumpOffHum" type="number" step="0.1">
<button type="submit">บันทึก</button></form>
<p><small><a href="/wifi">ตั้งค่า Wi-Fi</a></small></p>
<script>
let filled=false;
async function tick(){
 try{
  const r=await (await fetch('/api/status')).json();
  document.getElementById('t').textContent=r.temp===null?'--':r.temp.toFixed(1)+' °C';
  document.getElementById('h').textContent=r.hum===null?'--':r.hum.toFixed(1)+' %';
  const f=document.getElementById('fan'),p=document.getElementById('pump');
  f.textContent=r.fan?'เปิด':'ปิด';f.className=r.fan?'on':'off';
  p.textContent=r.pump?'เปิด':'ปิด';p.className=r.pump?'on':'off';
  document.getElementById('sens').innerHTML=r.sensors.map(s=>'เซนเซอร์ #'+s.addr+': '+(s.ok?s.temp.toFixed(1)+'°C / '+s.hum.toFixed(1)+'%':'<span class="bad">ไม่ตอบสนอง</span>')).join('<br>');
  if(!filled){for(const k in r.cfg)document.getElementById(k).value=r.cfg[k];filled=true;}
 }catch(e){}
}
tick();setInterval(tick,3000);
</script></body></html>)HTML";

const char kWifiPage[] PROGMEM = R"HTML(<!doctype html>
<html lang="th"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>ตั้งค่า Wi-Fi</title>
<style>
body{font-family:system-ui,sans-serif;max-width:480px;margin:0 auto;padding:16px;background:#f4f6f8;color:#222}
.card{background:#fff;border-radius:12px;padding:16px;margin-bottom:12px;box-shadow:0 1px 3px #0002}
label{display:block;margin:8px 0 2px;font-size:.9rem}input{width:100%;padding:8px;box-sizing:border-box;font-size:1rem}
button{margin-top:12px;width:100%;padding:12px;font-size:1rem;border:0;border-radius:8px;background:#1a73e8;color:#fff}
</style></head><body>
<form class="card" method="POST" action="/wifi">
<b>ตั้งค่า Wi-Fi</b>
<label>ชื่อ Wi-Fi (SSID)</label><input name="ssid" required maxlength="32">
<label>รหัสผ่าน</label><input name="pass" type="password" maxlength="64">
<button type="submit">บันทึกและรีสตาร์ท</button></form>
<form class="card" method="POST" action="/mqtt">
<b>เชื่อมต่อเซิร์ฟเวอร์ (MQTT broker)</b>
<small>ปล่อยที่อยู่ว่างเพื่อปิดการเชื่อมต่อ ตู้ยังควบคุมเองได้ตามปกติ</small>
<label>ที่อยู่เซิร์ฟเวอร์ (IP หรือชื่อ)</label><input name="host" id="mh" maxlength="64" placeholder="192.168.1.10">
<label>พอร์ต</label><input name="port" id="mp" type="number" min="1" max="65535" value="1883">
<label>ชื่อผู้ใช้</label><input name="user" id="mu" maxlength="32">
<label>รหัสผ่าน (เว้นว่าง = ใช้ค่าเดิม)</label><input name="pass" type="password" maxlength="64">
<button type="submit">บันทึกและรีสตาร์ท</button></form>
<p><a href="/">กลับหน้าหลัก</a></p>
<script>fetch('/api/mqtt').then(r=>r.json()).then(r=>{mh.value=r.host;mp.value=r.port;mu.value=r.user;}).catch(()=>{});</script>
</body></html>)HTML";

}  // namespace web_pages
