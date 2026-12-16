#pragma once
const char PAGE[] PROGMEM = R"DESK(<!doctype html>
<html lang="zh-CN"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>桌面助手</title>
<style>
*{box-sizing:border-box}body{max-width:590px;margin:auto;padding:24px 18px 42px;background:#f3f3ed;color:#183f39;font:16px system-ui}
h1{font-size:22px;margin:0}header,.row{display:flex;align-items:center;gap:8px;flex-wrap:wrap}header{justify-content:space-between}
#clock{display:block;font-size:clamp(48px,13vw,74px);font-variant-numeric:tabular-nums;letter-spacing:-2px}
section{padding:18px 0;border-bottom:1px solid #c7d1c9}h2{font-size:16px;margin:0 0 13px}p{line-height:1.6;margin:10px 0}
input,button{color:inherit;font:inherit;min-height:44px;border:1px solid #c1ccc2;border-radius:12px;padding:9px 13px;background:#fff}
button.active,button:active,.action{background:#16594c;color:white;border-color:#16594c}
input[type=number]{width:85px}small{color:#626e64}#status{font-size:13px}#speed{font-weight:400}
</style></head>
<body><header><h1>桌面助手</h1><span id="status" role="status">正在连接</span></header>
<section><strong id="clock">--:--</strong><p>室温 <b id="room">--</b> °C</p><p>室外 <span id="weather">等待更新</span></p>
<button onclick="setValue('clock',Math.floor(Date.now()/1000))">用手机校时</button></section>
<section><h2>灯光</h2><div class="row" id="light"></div></section>
<section><h2>风扇　<span id="speed"></span></h2><div class="row" id="fan"></div></section>
<section><h2>倒计时　<span id="left"></span></h2><div class="row">
<input aria-label="分钟" id="minutes" type="number" value="25" min="1" max="180">分钟
<button class="action" onclick="startTimer()">开始</button><button onclick="setValue('timer',0)">取消</button></div></section>
<section><h2>每日闹钟　<span id="daily"></span></h2><div class="row"><input aria-label="闹钟时间" id="alarm" type="time" value="07:30">
<button class="action" onclick="alarmSet()">设置</button><button onclick="setValue('alarm',-1)">关闭</button></div></section>
<p><small>天气数据来自 Open-Meteo · 时钟采用北京时间</small></p>
<script>
const el=id=>document.getElementById(id);
const pad=v=>String(v).padStart(2,'0');
for(const [id,labels] of [['light',['关','红','绿','蓝','白']],['fan',['关闭','自动','手动']]]){
  labels.forEach((label,i)=>{
    const b=document.createElement('button');
    b.textContent=label;
    b.onclick=()=>setValue(id,i);
    el(id).appendChild(b);
  });
}
function render(s){
  el('status').textContent='已连接';
  el('clock').textContent=s.time;
  el('room').textContent=s.room;
  el('weather').textContent=s.weather;
  el('speed').textContent=s.speed+'%';
  el('left').textContent=s.timer?Math.floor(s.timer/60)+':'+pad(s.timer%60):'未启动';
  el('daily').textContent=s.alarm<0?'已关闭':pad(Math.floor(s.alarm/60))+':'+pad(s.alarm%60);
  for(const id of ['light','fan']){
    Array.from(el(id).children).forEach((b,i)=>b.classList.toggle('active',s[id]===i));
  }
}
function request(path,body){
  const x=new XMLHttpRequest();
  x.open(body?'POST':'GET',path);
  x.timeout=3500;
  if(body){
    x.setRequestHeader('Content-Type','application/x-www-form-urlencoded');
    x.setRequestHeader('X-Desk','local');
  }
  x.onerror=x.ontimeout=()=>el('status').textContent='连接中断，正在重试';
  x.onload=()=>{if(x.status===200) render(JSON.parse(x.responseText));else el('status').textContent='请检查输入';};
  x.send(body||null);
}
function setValue(op,v){request('/set','op='+op+'&value='+v)}
function startTimer(){
  const t=Number(el('minutes').value);
  if(Number.isInteger(t)&&t>0&&t<=180)setValue('timer',t);
  else alert('请输入 1 到 180 的整数');
}
function alarmSet(){
  const v=el('alarm').value;
  if(v)setValue('alarm',Number(v.slice(0,2))*60+Number(v.slice(3,5)));
}
request('/state');
setInterval(()=>request('/state'),1800);
</script></body></html>)DESK";
