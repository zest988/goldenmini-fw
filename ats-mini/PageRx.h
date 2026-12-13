// Generated from web/rx.html by tools/embed_page.py - edit the HTML, not this file.
#ifndef PAGE_RX_H
#define PAGE_RX_H

static const char PAGE_RX[] = R"RXPAGE(<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>GoldenMini</title>
<style>
:root{--bg:#06111a;--card:#12212c;--line:#264252;--fg:#eef6f8;--dim:#93aeb9;--acc:#4fe39a;--acc2:#0a8457;--field:#0a1720;--warn:#ffc65c;--bad:#ff7a7a;--ok:#4fe39a}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--fg);font:16px/1.45 system-ui,-apple-system,Segoe UI,Roboto,sans-serif}
main{max-width:620px;margin:auto;padding:16px 14px 48px}
.top{display:flex;align-items:center;gap:10px}.top h1{font-size:22px;margin:0;color:var(--acc);letter-spacing:.3px}.sub{color:var(--dim);font-size:13px}
#conn{margin-left:auto;font-size:12px;padding:3px 10px;border-radius:20px;background:#3b2c17;color:var(--warn)}#conn.ok{background:#0f3324;color:var(--ok)}
.card{background:var(--card);border:1px solid var(--line);border-radius:16px;padding:16px;margin:12px 0}
#freq{text-align:center;font:700 46px/1.1 system-ui,sans-serif;color:#57f0a6;padding:10px 0 2px;cursor:pointer;font-variant-numeric:tabular-nums}
#meta{text-align:center;color:#8cc6d8;font-size:14px}#meta b{color:var(--fg);font-weight:600}
.row{display:flex;flex-wrap:wrap;gap:8px;align-items:center;margin:8px 0}
.grid4{display:grid;grid-template-columns:repeat(4,1fr);gap:8px;margin:8px 0}
button{min-height:48px;border:0;border-radius:12px;background:#1c3846;color:#fff;font:600 16px system-ui,sans-serif;padding:0 14px;cursor:pointer;touch-action:manipulation}
button:active{background:#25604b}button.on{background:var(--acc2);color:#fff}button.primary,button.big{background:var(--acc2);min-height:54px;font-size:18px}
select,input{font:inherit;color:#f2f8fa;background:var(--field);border:1px solid #365161;border-radius:10px;min-height:46px;padding:6px 12px}
input.f{flex:1;min-width:120px}input[type=range]{padding:0;min-height:0;accent-color:var(--acc);width:130px}input[type=checkbox]{min-height:0;accent-color:var(--acc)}
label{color:#b3c6ce;font-size:14px}.small{font-size:13px;color:var(--dim)}.warn{color:var(--warn)}.bad{color:var(--bad)}.ok{color:var(--ok)}
canvas{display:block;width:100%;background:#000;border-radius:10px;touch-action:none}
#specwrap{position:relative;margin-top:12px}#cursor{position:absolute;top:0;bottom:0;width:1px;background:#ffffff90;pointer-events:none;display:none}
#scale{display:flex;justify-content:space-between;font:11px ui-monospace,monospace;color:var(--dim);margin-top:3px}
nav{display:flex;gap:6px;margin-top:16px;overflow-x:auto}nav button{min-height:40px;font-size:14px;background:#14262f;border:1px solid var(--line)}nav button.on{background:var(--acc2);border-color:var(--acc2)}
.panel{display:none}.panel.on{display:block}
table{width:100%;border-collapse:collapse;font:13px/1.4 ui-monospace,Menlo,Consolas,monospace}
td,th{padding:4px 6px;border-bottom:1px solid #1b3240;text-align:left;white-space:nowrap}th{color:var(--dim);font-weight:500}
tr.cq td{color:#ffe08a}tr.me td{color:#ff9bd2}
#declist{max-height:360px;overflow:auto;background:#08141c;border-radius:10px;margin-top:8px}#declist tr:not(.cq):not(.me) td:nth-child(6){color:#65f0aa}#declist td:nth-child(6){font-weight:600}
.bar{height:8px;background:#1c3846;border-radius:4px;overflow:hidden;flex:1;min-width:80px}.bar>i{display:block;height:100%;background:var(--acc);width:0}
#smeter{display:inline-block;width:120px;height:10px;background:#1c3846;border-radius:5px;overflow:hidden;vertical-align:middle}#smeter>i{display:block;height:100%;background:linear-gradient(90deg,#4fe39a,#ffe066 60%,#ff7a7a);width:0}
.imgwrap{overflow:auto;max-height:70vh;background:#000;border-radius:10px}.imgwrap canvas{width:auto;max-width:100%}
#infotab th{width:45%}
</style></head><body>
<main>
<div class="top"><div><h1>GOLDENMINI</h1><div class="sub">ATS Mini receiver · audio, decoders and images</div></div><div id="conn">offline</div></div>
<div class="card">
<div id="freq" title="Tap to enter a frequency">--</div>
<div id="meta"><b id="band">-</b> · <b id="mode">-</b> · BW <b id="bwd">-</b><br><span id="smeter"><i></i></span> <span id="sig">-</span></div>
</div>
<div class="card">
<div class="row">
<button class="big" id="audioBtn">▶ Listen</button>
<label class="small">Vol <input type="range" id="pvol" min="0" max="200" value="100"></label>
<label class="small"><input type="checkbox" id="agc" checked> AGC</label>
<button id="spkBtn" title="Radio speaker">Speaker on</button>
</div>
<div class="grid4" id="modes"></div>
<div class="grid4">
<button data-step="-10000">−10k</button><button data-step="-1000">−1k</button><button data-step="-100">−100</button><button data-step="-10">−10</button>
<button data-step="10">+10</button><button data-step="100">+100</button><button data-step="1000">+1k</button><button data-step="10000">+10k</button>
</div>
<div class="row">
<input class="f" id="fin" placeholder="kHz" inputmode="decimal"><button id="go" class="primary">Tune</button>
<select id="bands"></select><select id="bw"></select>
<label class="small">Radio vol <input type="range" id="rvol" min="0" max="63"></label>
<button id="muteBtn">Mute</button>
</div>
</div>
<div id="specwrap">
<canvas id="spec" width="1024" height="90"></canvas>
<canvas id="wf" width="1024" height="200"></canvas>
<div id="cursor"></div>
</div>
<div id="scale"></div>
<div class="small" id="wfhint">Audio waterfall from the radio. In USB/LSB, tap a signal to tune to it.</div>
<nav id="tabs">
<button data-p="dec" class="on">FT8 · FT4 · WSPR</button><button data-p="sstv">SSTV</button><button data-p="fax">WEFAX</button><button data-p="info">Info</button>
</nav>
<section class="panel on card" id="p-dec">
<div class="row">
<button data-dec="ft8">FT8</button><button data-dec="ft4">FT4</button><button data-dec="wspr">WSPR</button><button data-dec="cw">CW</button><button data-dec="rtty">RTTY</button><button data-dec="psk31">PSK31</button><button data-dec="js8">JS8</button><button data-dec="navtex">NAVTEX</button><button data-dec="off">Off</button>
<select id="preset"><option value="">Band presets…</option></select>
<div class="bar"><i id="prog"></i></div><span class="small" id="decstat"></span>
</div>
<div class="row small">
<label>My locator <input id="myloc" maxlength="6" style="width:80px" placeholder="LM93"></label>
<label>My call <input id="mycall" maxlength="12" style="width:90px"></label>
<button id="clearDec">Clear</button><span id="clkwarn" class="warn"></span>
</div>
<div class="row">
<a href="/api/log.csv" download><button class="primary">⬇ Export CSV</button></a><a href="/api/log.txt" download><button>⬇ Export text</button></a><button id="clearLog">Clear radio log</button>
<label class="small">Map <select id="mapZoom"><option value="1">World</option><option value="2">2×</option><option value="3" selected>3×</option><option value="5">5×</option></select></label>
</div>
<canvas id="map" width="720" height="360" style="margin:6px 0"></canvas>
<pre id="txtout" style="display:none;white-space:pre-wrap;max-height:300px;overflow:auto;background:#08141c;color:#65f0aa;border-radius:10px;padding:8px;font:13px/1.4 ui-monospace,monospace;margin:6px 0"></pre>
<div id="declist"><table><thead><tr><th>UTC</th><th>Mode</th><th>dB</th><th>DT</th><th>Freq</th><th>Message</th><th>km</th></tr></thead><tbody id="decbody"></tbody></table></div>
<div class="small">Decoding runs on the radio from the GPIO11 audio. FT8/FT4/WSPR need USB mode (SSB patch) and the radio clock set — this page sets it from your phone.</div>
</section>
<section class="panel card" id="p-sstv">
<div class="row">
<button id="sstvAuto" class="on">Auto (VIS)</button>
<select id="sstvMode"><option value="44">Martin M1</option><option value="40">Martin M2</option><option value="60">Scottie S1</option><option value="56">Scottie S2</option></select>
<button id="sstvStart">Start now</button><button id="sstvStop">Stop</button><button id="sstvSave">Save PNG</button><button id="sstvRadio" class="primary">Decode on the radio</button>
<span class="small" id="sstvStat">Waiting for VIS…</span>
</div>
<div class="imgwrap"><canvas id="sstvImg" width="320" height="256" style="width:640px"></canvas></div>
<div class="small">Tune USB so the SSTV signal sits between 1100 and 2300 Hz (e.g. 14.230 MHz USB). Decoded in the browser from the radio audio.</div>
<div class="row"><b>Pictures on the radio</b><button id="imgRefresh">Refresh</button></div>
<div id="gallery" class="row small">None yet.</div>
</section>
<section class="panel card" id="p-fax">
<div class="row">
<button id="faxAuto" class="on">Auto (start/stop tones)</button>
<button id="faxStart">Start now</button><button id="faxStop">Stop</button><button id="faxSave">Save PNG</button>
<label class="small">LPM <select id="faxLpm"><option>120</option><option>90</option><option>60</option></select></label>
<label class="small">Slant <input type="range" id="faxSlant" min="-300" max="300" value="0"> <span id="faxSlantV">0</span> ppm</label>
<span class="small" id="faxStat">Idle</span>
</div>
<div class="imgwrap"><canvas id="faxImg" width="904" height="10"></canvas></div>
<div class="small">Tune USB 1.9 kHz below the published WEFAX frequency (e.g. DWD 7880 → 7878.1 kHz). Tap the image to set the left edge.</div>
</section>
<section class="panel card" id="p-info">
<table id="infotab"></table>
<div class="row"><a href="/rx.wav?s=10"><button>Download 10 s of GPIO11 audio</button></a><button id="syncClk">Sync radio clock from phone</button><a href="/"><button>Radio settings</button></a></div>
</section>
</main>
<script>
"use strict";
const $=id=>document.getElementById(id);
const hzFmt=f=>f>=30e6?(f/1e6).toFixed(3)+' MHz':(f/1e3).toFixed(f%1000?2:0).replace(/\.?0+$/,m=>m.includes('.')?'':m)+' kHz';
const fmtKHz=f=>(f/1e3).toFixed(f>=1e7?1:2);
let st=null,hello=null,ws=null,wsOk=false;
const BW={FM:[[0,'Auto'],[110000,'110k'],[84000,'84k'],[60000,'60k'],[40000,'40k']],AM:[[1000,'1.0k'],[1800,'1.8k'],[2000,'2.0k'],[2500,'2.5k'],[3000,'3.0k'],[4000,'4.0k'],[6000,'6.0k']],SSB:[[500,'0.5k'],[1000,'1.0k'],[1200,'1.2k'],[2200,'2.2k'],[3000,'3.0k'],[4000,'4.0k']]};
function store(k,v){try{if(v===undefined)return localStorage.getItem(k);localStorage.setItem(k,v)}catch(e){return null}}
// ---------- WebSocket to the radio ----------
function send(s){if(ws&&ws.readyState===1)ws.send(s)}
function connect(){
ws=new WebSocket((location.protocol==='https:'?'wss://':'ws://')+location.host+'/ws');
ws.binaryType='arraybuffer';
ws.onopen=()=>{wsOk=true;$('conn').textContent='connected';$('conn').className='ok';syncClock();if(store('myloc'))send('loc '+store('myloc'));if(player.running)send('audio 1');fetchHistory()};
ws.onclose=()=>{wsOk=false;$('conn').textContent='offline';$('conn').className='';setTimeout(connect,1500)};
ws.onerror=()=>ws.close();
ws.onmessage=ev=>{
if(typeof ev.data==='string'){let m;try{m=JSON.parse(ev.data)}catch(e){return}onMsg(m);return}
const b=ev.data;if(b.byteLength<8)return;const v=new DataView(b);
if(v.getUint8(0)!==1)return;const n=v.getUint16(2,true);
const pcm=new Int16Array(b,8,n);const f=new Float32Array(n);for(let i=0;i<n;i++)f[i]=pcm[i]/32768;
onAudio(f,hello?hello.rate:12000);
};
}
function syncClock(){send('time '+Date.now())}
setInterval(syncClock,600000);
function fetchHistory(){fetch('/api/decodes').then(r=>r.json()).then(a=>{decs.length=0;a.forEach(addDecode);renderDecodes()}).catch(()=>{})}
function onMsg(m){
if(m.t==='hello'){hello=m;buildBands();buildModes();return}
if(m.t==='st'){st=m;showStatus();return}
if(m.t==='dec'){addDecode(m);renderDecodes();return}
if(m.t==='img'){loadGallery();return}
if(m.t==='txt'){const t=$('txtout');t.style.display='block';t.textContent+=m.c;if(t.textContent.length>20000)t.textContent=t.textContent.slice(-15000);t.scrollTop=t.scrollHeight;return}
if(m.t==='slot'){$('decstat').textContent=m.p+' '+m.ts.replace(/(..)(..)(..)/,'$1:$2:$3')+' → '+(m.n<0?'error':m.n+' decoded');return}
if(m.t==='err'){toast(m.msg)}
}
function toast(msg){const s=$('decstat');s.textContent=msg;s.className='small bad';setTimeout(()=>s.className='small',4000)}
function buildBands(){
const sel=$('bands');sel.innerHTML='';
hello.bands.forEach((b,i)=>{const o=document.createElement('option');o.value=i;o.textContent=b.n+' ('+fmtKHz(b.min)+'–'+fmtKHz(b.max)+')';sel.appendChild(o)});
}
function buildModes(){
const d=$('modes');d.innerHTML='';
hello.modes.forEach(m=>{const b=document.createElement('button');b.textContent=m;b.dataset.mode=m;b.onclick=()=>send('m '+m);d.appendChild(b)});
}
let lastBwMode='';
function showStatus(){
$('freq').textContent=hzFmt(st.f);$('band').textContent=st.band;$('mode').textContent=st.m;$('bwd').textContent=st.bwd;
$('sig').textContent=st.rssi+' dBµV · SNR '+st.snr;$('smeter').firstChild.style.width=Math.min(100,st.rssi*100/70)+'%';
document.querySelectorAll('#modes button').forEach(b=>b.classList.toggle('on',b.dataset.mode===st.m));
if(document.activeElement!==$('bands'))$('bands').value=st.bi;
if(document.activeElement!==$('rvol'))$('rvol').value=st.vol;
$('muteBtn').classList.toggle('on',st.mute);$('spkBtn').textContent=st.spk?'Speaker on':'Speaker off';$('spkBtn').classList.toggle('on',!st.spk);
const bm=st.m==='FM'?'FM':st.m==='AM'?'AM':'SSB';
if(bm!==lastBwMode){lastBwMode=bm;const s=$('bw');s.innerHTML='';BW[bm].forEach(([hz,t])=>{const o=document.createElement('option');o.value=hz;o.textContent='BW '+t;s.appendChild(o)})}
if(document.activeElement!==$('bw'))$('bw').value=st.bw;
const d=st.dec;$('prog').style.width=(d.prog||0)+'%';
document.querySelectorAll('[data-dec]').forEach(b=>b.classList.toggle('on',b.dataset.dec.toUpperCase()===d.mode));
$('clkwarn').textContent=st.clk?'':'Radio clock not set';
if(d.mode!=='OFF'&&!/SB$/.test(st.m))$('clkwarn').textContent+=' · switch to USB';
updateScale();updateInfo();
}
// ---------- controls ----------
document.querySelectorAll('[data-step]').forEach(b=>b.onclick=()=>{if(st)send('f '+Math.max(1,st.f+ +b.dataset.step))});
function tuneKHz(txt){const v=parseFloat(String(txt).replace(',','.'));if(!(v>0))return;send('f '+Math.round(v*1000))}
$('go').onclick=()=>tuneKHz($('fin').value);$('fin').onkeydown=e=>{if(e.key==='Enter')tuneKHz($('fin').value)};
$('freq').onclick=()=>{const v=prompt('Frequency in kHz',st?st.f/1000:'');if(v)tuneKHz(v)};
$('bands').onchange=e=>send('band '+e.target.value);$('bw').onchange=e=>send('bw '+e.target.value);
$('rvol').onchange=e=>send('vol '+e.target.value);
$('muteBtn').onclick=()=>send('mute '+(st&&st.mute?0:1));
$('spkBtn').onclick=()=>send('spk '+(st&&st.spk?0:1));
$('syncClk').onclick=syncClock;
// ---------- audio playback ----------
const source='radio';
const player={ctx:null,gain:null,next:0,running:false,agc:1,
start(){if(!this.ctx){this.ctx=new (window.AudioContext||window.webkitAudioContext)();this.gain=this.ctx.createGain();this.gain.connect(this.ctx.destination)}
this.ctx.resume();this.running=true;this.next=0;this.setVol()},
stop(){this.running=false;if(this.ctx)this.ctx.suspend()},
setVol(){if(this.gain)this.gain.gain.value=$('pvol').value/100},
push(f,rate){if(!this.running||!this.ctx)return;
let peak=0;for(let i=0;i<f.length;i++){const a=Math.abs(f[i]);if(a>peak)peak=a}
if($('agc').checked){const target=0.5/Math.max(peak,1e-4);this.agc=target<this.agc?target:Math.min(this.agc*1.02,target,200)}else this.agc=1;
const buf=this.ctx.createBuffer(1,f.length,rate);const ch=buf.getChannelData(0);for(let i=0;i<f.length;i++)ch[i]=f[i]*this.agc;
const s=this.ctx.createBufferSource();s.buffer=buf;s.connect(this.gain);
const now=this.ctx.currentTime;if(this.next<now+0.05||this.next>now+1.0)this.next=now+0.25;
s.start(this.next);this.next+=buf.duration}
};
$('pvol').oninput=()=>player.setVol();
$('audioBtn').onclick=()=>{
if(player.running){player.stop();send('audio 0');$('audioBtn').textContent='▶ Listen';$('audioBtn').classList.remove('on');return}
player.start();send('audio 1');$('audioBtn').textContent='■ Stop';$('audioBtn').classList.add('on')
};
// The radio keeps streaming for the decoders' sake only while this page asks for it
function onAudio(f,rate){player.push(f,rate);specPush(f,rate);sstv.push(f,rate);fax.push(f,rate)}
// ---------- FFT ----------
function makeFFT(n){const lev=Math.log2(n)|0,cos=new Float32Array(n/2),sin=new Float32Array(n/2),rev=new Uint32Array(n);
for(let i=0;i<n/2;i++){cos[i]=Math.cos(2*Math.PI*i/n);sin[i]=Math.sin(2*Math.PI*i/n)}
for(let i=0;i<n;i++){let r=0;for(let b=0;b<lev;b++)r|=((i>>b)&1)<<(lev-1-b);rev[i]=r}
return(re,im)=>{for(let i=0;i<n;i++){const j=rev[i];if(j>i){let t=re[i];re[i]=re[j];re[j]=t;t=im[i];im[i]=im[j];im[j]=t}}
for(let size=2;size<=n;size*=2){const h=size/2,step=n/size;for(let i=0;i<n;i+=size)for(let j=i,k=0;j<i+h;j++,k+=step){
const l=j+h,tr=re[l]*cos[k]+im[l]*sin[k],ti=-re[l]*sin[k]+im[l]*cos[k];re[l]=re[j]-tr;im[l]=im[j]-ti;re[j]+=tr;im[j]+=ti}}}}
// ---------- spectrum + waterfall (audio baseband) ----------
const N=1024,fft=makeFFT(N),hann=new Float32Array(N).map((_,i)=>0.5-0.5*Math.cos(2*Math.PI*i/(N-1)));
const acc=new Float32Array(N);let accN=0,specRate=12000;const sre=new Float32Array(N),sim=new Float32Array(N),avg=new Float32Array(N/2).fill(-100);
const spec=$('spec'),sctx=spec.getContext('2d'),wf=$('wf'),wctx=wf.getContext('2d');
function color(v){v=Math.max(0,Math.min(1,v));const r=Math.min(255,Math.max(0,(v*3-1.2)*255)),g=Math.min(255,Math.max(0,(v*3-0.4)*200)),b=Math.min(255,Math.max(0,(v<0.5?v*2:2-v*2)*255+v*60));return[r|0,g|0,b|0]}
const pal=[];for(let i=0;i<256;i++)pal.push(color(i/255));
const row=wctx.createImageData(N,1);
let wfMin=-90,wfMax=-30;
function specPush(f,rate){specRate=rate;let i=0;
while(i<f.length){const k=Math.min(N-accN,f.length-i);acc.set(f.subarray(i,i+k),accN);accN+=k;i+=k;
if(accN===N){accN=N/2;specFrame();acc.copyWithin(0,N/2)}}}
function specFrame(){
for(let i=0;i<N;i++){sre[i]=acc[i]*hann[i];sim[i]=0}fft(sre,sim);
const H=N/2;let lo=1e9,hi=-1e9;const db=new Float32Array(H);
for(let i=0;i<H;i++){const p=sre[i]*sre[i]+sim[i]*sim[i];db[i]=10*Math.log10(p+1e-12);avg[i]=avg[i]*0.6+db[i]*0.4;if(db[i]<lo)lo=db[i];if(db[i]>hi)hi=db[i]}
const sorted=Array.from(db).sort((a,b)=>a-b),floor=sorted[H*0.3|0];wfMin=wfMin*0.95+(floor-5)*0.05;wfMax=wfMax*0.95+Math.max(floor+35,hi)*0.05;
wctx.drawImage(wf,0,0,N,wf.height-1,0,1,N,wf.height-1);
for(let x=0;x<N;x++){const v=db[x>>1];const c=pal[Math.max(0,Math.min(255,((v-wfMin)/(wfMax-wfMin)*255)|0))];row.data[x*4]=c[0];row.data[x*4+1]=c[1];row.data[x*4+2]=c[2];row.data[x*4+3]=255}
wctx.putImageData(row,0,0);
sctx.fillStyle='#000';sctx.fillRect(0,0,N,spec.height);sctx.strokeStyle='#1d3440';
for(let k=1000;k<specRate/2;k+=1000){const x=k/(specRate/2)*N;sctx.beginPath();sctx.moveTo(x,0);sctx.lineTo(x,spec.height);sctx.stroke()}
sctx.strokeStyle='#57f0a6';sctx.beginPath();
for(let x=0;x<N;x++){const v=avg[x>>1];const y=spec.height-(v-wfMin)/(wfMax-wfMin+10)*spec.height;x?sctx.lineTo(x,y):sctx.moveTo(x,y)}sctx.stroke();
}
function updateScale(){const s=$('scale');let h='';const ssb=st&&/SB$/.test(st.m);
for(let k=0;k<=4;k++){const a=k*specRate/8;h+='<span>'+(ssb?fmtKHz(st.m==='USB'?st.f+a:st.f-a):(a/1000).toFixed(1)+'k')+'</span>'}s.innerHTML=h}
function audioHzAt(e,c){const r=c.getBoundingClientRect();return(e.clientX-r.left)/r.width*specRate/2}
[spec,wf].forEach(c=>{
c.addEventListener('pointermove',e=>{const r=c.getBoundingClientRect(),cur=$('cursor');cur.style.display='block';cur.style.left=(e.clientX-r.left)+'px'});
c.addEventListener('pointerleave',()=>$('cursor').style.display='none');
c.addEventListener('click',e=>{if(!st||!/SB$/.test(st.m))return;const a=audioHzAt(e,c);
// Bring the clicked tone down to 1 kHz audio, keeping SSB voice and data signals readable
const d=Math.round(a-1000);send('f '+(st.m==='USB'?st.f+d:st.f-d))})
});
// ---------- decodes + map ----------
const decs=[];const PRESETS={ft8:[1840,3573,5357,7074,10136,14074,18100,21074,24915,28074],ft4:[3575,7047.5,10140,14080,18104,21140,24919,28180],wspr:[474.2,1836.6,3568.6,5287.2,7038.6,10138.7,14095.6,18104.6,21094.6,24924.6,28124.6]};
(function(){const s=$('preset');for(const m in PRESETS){const g=document.createElement('optgroup');g.label=m.toUpperCase();PRESETS[m].forEach(k=>{const o=document.createElement('option');o.value=m+':'+k;o.textContent=m.toUpperCase()+' '+k+' kHz';g.appendChild(o)});s.appendChild(g)}
s.onchange=()=>{const[m,k]=s.value.split(':');if(!m)return;send('f '+Math.round(k*1000)+' USB');send('dec '+m);s.value=''}})();
document.querySelectorAll('[data-dec]').forEach(b=>b.onclick=()=>{if(b.dataset.dec!=='off'&&(!st||!/SB$/.test(st.m)))send('m USB');syncClock();send('dec '+b.dataset.dec)});
$('myloc').value=store('myloc')||'';$('mycall').value=store('mycall')||'';
$('myloc').onchange=e=>{const v=e.target.value.toUpperCase();store('myloc',v);send('loc '+v);renderDecodes()};$('mycall').onchange=e=>{store('mycall',e.target.value.toUpperCase());renderDecodes()};
$('clearDec').onclick=()=>{decs.length=0;renderDecodes()};
function grid2ll(g){if(!/^[A-R]{2}[0-9]{2}([A-X]{2})?$/i.test(g))return null;g=g.toUpperCase();
let lon=(g.charCodeAt(0)-65)*20-180+(+g[2])*2,lat=(g.charCodeAt(1)-65)*10-90+(+g[3]);
if(g.length===6){lon+=(g.charCodeAt(4)-65)/12+1/24;lat+=(g.charCodeAt(5)-65)/24+1/48}else{lon+=1;lat+=0.5}return[lat,lon]}
function dist(a,b){const r=Math.PI/180,s=Math.sin((b[0]-a[0])*r/2)**2+Math.cos(a[0]*r)*Math.cos(b[0]*r)*Math.sin((b[1]-a[1])*r/2)**2;return 12742*Math.asin(Math.sqrt(s))}
function findGrid(msg){const w=msg.split(/\s+/);for(let i=w.length-1;i>0;i--){if(/^[A-R]{2}[0-9]{2}$/i.test(w[i])&&w[i]!=='RR73')return w[i]}return null}
function addDecode(m){const g=findGrid(m.msg);m.grid=g;m.ll=g?grid2ll(g):null;decs.push(m);if(decs.length>400)decs.shift()}
function renderDecodes(){
const me=grid2ll($('myloc').value),call=$('mycall').value.toUpperCase();let h='';
for(let i=decs.length-1;i>=0&&i>=decs.length-150;i--){const d=decs[i];const km=me&&d.ll?Math.round(dist(me,d.ll)):'';
const cls=call&&d.msg.toUpperCase().split(' ').includes(call)?'me':/^CQ /.test(d.msg)?'cq':'';
h+=`<tr class="${cls}"><td>${d.ts.replace(/(..)(..)(..)/,'$1:$2:$3')}</td><td>${d.p}</td><td>${d.snr}</td><td>${d.dt}</td><td>${fmtKHz(d.f)}</td><td>${d.msg.replace(/</g,'&lt;')}</td><td>${km}</td></tr>`}
$('decbody').innerHTML=h;drawMap()}
// World land mask from the radio (720x360 bits, 0.5 degree cells)
let land=null;
fetch('/api/land.bin').then(r=>r.arrayBuffer()).then(b=>{land=new Uint8Array(b);drawMap()}).catch(()=>{});
function landAt(lat,lon){if(!land)return false;let x=Math.floor((lon+180)*2),y=Math.floor((90-lat)*2);x=((x%720)+720)%720;if(y<0||y>=360)return false;return(land[y*90+(x>>3)]&(0x80>>(x&7)))!==0}
$('mapZoom').onchange=drawMap;
$('clearLog').onclick=()=>{if(confirm('Delete the decode log stored on the radio?'))fetch('/api/log/clear',{method:'POST'}).then(()=>{decs.length=0;renderDecodes();$('txtout').textContent=''})};
function drawMap(){
const c=$('map'),x=c.getContext('2d'),W=c.width,H=c.height;
const me=grid2ll($('myloc').value),z=+$('mapZoom').value;
const spanLon=360/z,spanLat=spanLon*H/W;
let cLat=me&&z>1?me[0]:0,cLon=me&&z>1?me[1]:0;cLat=Math.max(-90+spanLat/2,Math.min(90-spanLat/2,cLat));
const lon0=cLon-spanLon/2,lat0=cLat+spanLat/2;
const P=ll=>{let dl=ll[1]-lon0;dl=((dl%360)+360)%360;return[dl/spanLon*W,(lat0-ll[0])/spanLat*H]};
// Land and sea
const img=x.createImageData(W,H);
for(let py=0;py<H;py++){const lat=lat0-(py+0.5)/H*spanLat;for(let px=0;px<W;px++){const lon=lon0+(px+0.5)/W*spanLon;const l=landAt(lat,lon),i=(py*W+px)*4;
img.data[i]=l?28:6;img.data[i+1]=l?96:28;img.data[i+2]=l?62:70;img.data[i+3]=255}}
x.putImageData(img,0,0);
// Grid every 10 or 20 degrees
x.strokeStyle='#ffffff18';x.lineWidth=1;const step=z>=3?10:20;
for(let lo=Math.ceil(lon0/step)*step;lo<lon0+spanLon;lo+=step){const px=(lo-lon0)/spanLon*W;x.beginPath();x.moveTo(px,0);x.lineTo(px,H);x.stroke()}
for(let la=Math.ceil((lat0-spanLat)/step)*step;la<lat0;la+=step){const py=(lat0-la)/spanLat*H;x.beginPath();x.moveTo(0,py);x.lineTo(W,py);x.stroke()}
const now=decs.length?decs[decs.length-1].ts:'',seen=new Set();
x.font='11px ui-monospace,monospace';
for(let i=decs.length-1;i>=0;i--){const d=decs[i];if(!d.ll)continue;const call=d.msg.split(' ')[d.msg.startsWith('CQ ')?1:1]||'';
const key=call+d.grid;if(seen.has(key))continue;seen.add(key);const[px,py]=P(d.ll);if(px<0||px>W||py<0||py>H)continue;const fresh=d.ts===now;
if(me){const[mx,my]=P(me);x.strokeStyle=fresh?'#ffe08a80':'#57f0a625';x.beginPath();x.moveTo(mx,my);x.lineTo(px,py);x.stroke()}
x.fillStyle=d.p==='WSPR'?'#ff9bd2':fresh?'#ffe08a':'#57f0a6';x.beginPath();x.arc(px,py,fresh?4:3,0,7);x.fill();
if(z>=3){x.fillStyle='#ffffffcc';x.fillText(call,px+5,py-4)}}
if(me){const[mx,my]=P(me);x.fillStyle='#ff6b6b';x.beginPath();x.arc(mx,my,5,0,7);x.fill()}
}
// ---------- FM discriminator shared by SSTV and WEFAX ----------
class Discriminator{
constructor(center,cutoff){this.center=center;this.cutoff=cutoff;this.rate=0;this.ph=0;this.pi=0;this.pq=0;this.zi=[0,0,0,0];this.zq=[0,0,0,0]}
setup(rate){this.rate=rate;const w=Math.tan(Math.PI*this.cutoff/rate),q=Math.SQRT1_2,n=1/(1+w/q+w*w);
this.b0=w*w*n;this.b1=2*this.b0;this.b2=this.b0;this.a1=2*(w*w-1)*n;this.a2=(1-w/q+w*w)*n;this.dph=2*Math.PI*this.center/rate}
bq(z,x){const y=this.b0*x+z[0];z[0]=this.b1*x-this.a1*y+z[1];z[1]=this.b2*x-this.a2*y;return y}
bq2(z,x){const y=this.b0*x+z[2];z[2]=this.b1*x-this.a1*y+z[3];z[3]=this.b2*x-this.a2*y;return y}
process(f,rate){if(rate!==this.rate)this.setup(rate);const out=new Float32Array(f.length),k=rate/(2*Math.PI);
for(let n=0;n<f.length;n++){this.ph+=this.dph;if(this.ph>6.283185307)this.ph-=6.283185307;
const i=this.bq2(this.zi,this.bq(this.zi,f[n]*Math.cos(this.ph))),q=this.bq2(this.zq,this.bq(this.zq,-f[n]*Math.sin(this.ph)));
// phase difference via conj product
const re=i*this.pi+q*this.pq,im=q*this.pi-i*this.pq;this.pi=i;this.pq=q;
out[n]=this.center+Math.atan2(im,re)*k}
return out}
}
// ---------- SSTV (Martin M1/M2, Scottie S1/S2) ----------
const SSTV_MODES={44:{name:'Martin M1',kind:'martin',scan:146.432,lines:256},40:{name:'Martin M2',kind:'martin',scan:73.216,lines:256},
60:{name:'Scottie S1',kind:'scottie',scan:138.24,lines:256},56:{name:'Scottie S2',kind:'scottie',scan:88.064,lines:256}};
function sstvLineMs(m){return m.kind==='martin'?4.862+0.572+3*(m.scan+0.572):3*m.scan+3*1.5+9}
const sstv={disc:new Discriminator(1700,950),rate:12000,buf:new Float32Array(0),base:0,state:'idle',auto:true,win:[],winAcc:0,winN:0,
mode:null,t0:0,line:0,corr:0,img:null,ctx:$('sstvImg').getContext('2d'),vis:{run:0,low:0,lowStart:0,stage:0},
push(f,rate){if(!$('p-sstv').classList.contains('on')&&this.state==='idle'&&!this.auto)return;
this.rate=rate;const fr=this.disc.process(f,rate);
// append to rolling frequency buffer
const nb=new Float32Array(this.buf.length+fr.length);nb.set(this.buf);nb.set(fr,this.buf.length);this.buf=nb;
if(this.state==='idle'){this.visScan(fr);this.trim(rate*2)}
if(this.state==='image')this.render();},
trim(keep){if(this.buf.length>keep){const d=this.buf.length-keep;this.buf=this.buf.slice(d);this.base+=d}},
// 10 ms windows for the VIS state machine
visScan(fr){const W=Math.round(this.rate/100);for(let i=0;i<fr.length;i++){this.winAcc+=fr[i];if(++this.winN===W){this.visWindow(this.winAcc/W,this.base+this.buf.length-fr.length+i);this.winAcc=0;this.winN=0}}},
visWindow(f,idx){if(!this.auto)return;const v=this.vis,near=(a,b)=>Math.abs(a-b)<90;
this.win.push(f);if(this.win.length>60)this.win.shift();
if(v.stage===0){v.run=near(f,1900)?v.run+1:0;if(v.run>=20){v.stage=1;v.low=0}}
else if(v.stage===1){if(Math.abs(f-1200)<45){if(!v.low)v.lowStart=idx-Math.round(this.rate*0.005);v.low++}
else if(near(f,1900)){if(v.low>=4){v.stage=0;v.run=0}v.low=0}
else if(v.low>=2&&v.low<=4){v.stage=2;v.bitsStart=v.lowStart+Math.round(this.rate*0.030);v.wait=idx}
else{v.stage=0;v.run=0;v.low=0}
if(v.low>5){v.stage=0;v.run=0;v.low=0}}
if(v.stage===2){const end=v.bitsStart+Math.round(this.rate*0.270);if(this.base+this.buf.length<end+10)return;
let code=0,ones=0;for(let b=0;b<8;b++){const s=v.bitsStart+Math.round(this.rate*(0.030*b+0.008)),e=s+Math.round(this.rate*0.014);
let a=0;for(let k=s;k<e;k++)a+=this.buf[k-this.base];a/=(e-s);const bit=a<1200?1:0;if(bit)ones++;if(b<7)code|=bit<<b}
v.stage=0;v.run=0;
if(ones%2===0&&SSTV_MODES[code])this.begin(code,v.bitsStart+Math.round(this.rate*0.270));
else $('sstvStat').textContent='VIS '+code+' not supported or parity error'}},
begin(code,startIdx){const m=SSTV_MODES[code];this.mode=m;this.state='image';this.line=0;this.corr=0;
this.t0=startIdx+(m.kind==='scottie'?Math.round(this.rate*0.009):0);
this.img=this.ctx.createImageData(320,m.lines);for(let i=3;i<this.img.data.length;i+=4)this.img.data[i]=255;
this.ctx.putImageData(this.img,0,0);$('sstvStat').textContent=m.name+' receiving…';$('sstvMode').value=code},
start(code){this.begin(code,this.base+this.buf.length)},
stop(){if(this.state==='image')$('sstvStat').textContent='Stopped';this.state='idle';this.vis.stage=0;this.vis.run=0},
render(){const m=this.mode,R=this.rate,ms=x=>x*R/1000,L=ms(sstvLineMs(m));
while(this.line<m.lines){const ls=this.t0+this.line*L+this.corr;if(this.base+this.buf.length<ls+L+ms(12))break;
// sync tracking: Martin sync at line start, Scottie sync before the red scan
const syncAt=m.kind==='martin'?ls:ls+ms(1.5+m.scan+1.5+m.scan),sw=ms(m.kind==='martin'?4.862:9);
let best=0,bestV=1e9;for(let d=-ms(3);d<=ms(3);d+=ms(0.25)){let a=0,c=0;for(let k=syncAt+d;k<syncAt+d+sw;k+=2){a+=this.buf[(k|0)-this.base]||1900;c++}a/=c;if(a<bestV){bestV=a;best=d}}
if(bestV<1350&&this.line>0)this.corr+=0.25*best;
const chans=m.kind==='martin'?[[1,ls+ms(4.862+0.572)],[2,ls+ms(4.862+0.572*2+m.scan)],[0,ls+ms(4.862+0.572*3+2*m.scan)]]
:[[1,ls+ms(1.5)],[2,ls+ms(1.5*2+m.scan)],[0,ls+ms(1.5*2+m.scan*2+9+1.5)]];
const px=ms(m.scan)/320;
for(const[ch,s0]of chans)for(let x=0;x<320;x++){const a0=s0+x*px,a1=a0+px;let a=0,c=0;for(let k=Math.floor(a0);k<a1;k++){const v=this.buf[k-this.base];if(v!==undefined){a+=v;c++}}
const v=c?(a/c-1500)/800*255:0;this.img.data[(this.line*320+x)*4+ch]=v<0?0:v>255?255:v}
this.ctx.putImageData(this.img,0,0,0,this.line,320,1);this.line++;
$('sstvStat').textContent=m.name+' line '+this.line+'/'+m.lines;
const keepFrom=Math.floor(ls)-this.base-ms(50);if(keepFrom>0){this.buf=this.buf.slice(keepFrom);this.base+=keepFrom}}
if(this.line>=m.lines){this.state='idle';$('sstvStat').textContent=m.name+' done · waiting for VIS…';this.vis.stage=0;this.vis.run=0}}
};
$('sstvAuto').onclick=()=>{sstv.auto=!sstv.auto;$('sstvAuto').classList.toggle('on',sstv.auto)};
$('sstvStart').onclick=()=>sstv.start(+$('sstvMode').value);$('sstvStop').onclick=()=>sstv.stop();
$('sstvSave').onclick=()=>savePng($('sstvImg'),'sstv');
$('sstvRadio').onclick=()=>{send('m USB');send('dec sstv');toast('SSTV decoding started on the radio')};
$('imgRefresh').onclick=()=>loadGallery();
function loadGallery(){fetch('/api/images').then(r=>r.json()).then(a=>{const g=$('gallery');if(!a.length){g.textContent='None yet.';return}
const t=Date.now();g.innerHTML=a.map(p=>`<a href="/api/image.bmp?i=${p.i}&t=${t}" download="sstv-${p.i}.bmp" style="text-decoration:none;color:inherit"><img src="/api/image.bmp?i=${p.i}&t=${t}" width="160" height="128" style="border-radius:6px;display:block"><div>${p.info.replace(/</g,'&lt;')}</div></a>`).join('')}).catch(()=>{})}
function savePng(c,name){const a=document.createElement('a');a.href=c.toDataURL('image/png');a.download=name+'-'+new Date().toISOString().replace(/[:.]/g,'-')+'.png';a.click()}
// ---------- WEFAX (IOC 576) ----------
const FAX_W=904;
const fax={disc:new Discriminator(1900,700),rate:12000,state:'idle',auto:true,lineBuf:[],pos:0,acc:null,lines:0,ctx:null,c:$('faxImg'),
g300:{s1:0,s2:0,n:0},tone:{start:0,stop:0},phase:[],offset:0,startHeld:0,stopHeld:0,
spl(){const lpm=+$('faxLpm').value;return this.rate*60/lpm*(1+$('faxSlant').value*1e-6)},
push(f,rate){this.rate=rate;const fr=this.disc.process(f,rate);this.detectTones(fr);
if(this.state==='idle')return;for(let i=0;i<fr.length;i++)this.lineBuf.push(fr[i]);this.drain()},
// Goertzel on the discriminator output: 300 Hz = start (IOC 576), 450 Hz = stop
detectTones(fr){const blk=Math.round(this.rate*0.1);if(!this.tb){this.tb=[]}for(let i=0;i<fr.length;i++){this.tb.push(fr[i]-1900);if(this.tb.length===blk){
const p=f=>{const w=2*Math.PI*f/this.rate,c=2*Math.cos(w);let s1=0,s2=0;for(const x of this.tb){const s=x+c*s1-s2;s2=s1;s1=s}return s1*s1+s2*s2-c*s1*s2};
let e=0;for(const x of this.tb)e+=x*x;e*=blk;const r3=p(300)/(e+1e-9),r4=p(450)/(e+1e-9);
this.startHeld=r3>0.18?this.startHeld+1:0;this.stopHeld=r4>0.18?this.stopHeld+1:0;this.tb=[];this.onTones()}}},
onTones(){if(!this.auto)return;
if(this.startHeld===15&&this.state!=='phasing'){this.begin('phasing');$('faxStat').textContent='Start tone – phasing…'}
if(this.state==='phasing'&&this.startHeld===0&&!this.phaseStarted){this.phaseStarted=true;this.phase=[]}
if(this.stopHeld===15&&(this.state==='image'||this.state==='phasing')){this.state='idle';$('faxStat').textContent='Stop tone – done ('+this.lines+' lines)'}},
begin(state){this.state=state;this.lineBuf=[];this.lines=0;this.phase=[];this.phaseStarted=false;this.offset=0;
const c=this.c;c.height=10;this.ctx=c.getContext('2d');this.ctx.fillStyle='#000';this.ctx.fillRect(0,0,FAX_W,10);this.store=[]},
drain(){const L=this.spl();
while(this.lineBuf.length>=L+Math.abs(this.offset)+2){
const start=Math.max(0,Math.round(this.offset));const line=this.lineBuf.slice(start,start+Math.ceil(L));
// consume exactly one line (fractional samples carried by offset)
const whole=Math.floor(L);this.lineBuf.splice(0,whole);this.offset+=L-whole;if(this.offset>=1){this.lineBuf.splice(0,1);this.offset-=1}
const px=new Uint8ClampedArray(FAX_W);for(let x=0;x<FAX_W;x++){const a0=x*L/FAX_W,a1=(x+1)*L/FAX_W;let a=0,c=0;for(let k=Math.floor(a0);k<a1&&k<line.length;k++){a+=line[k];c++}px[x]=c?(a/c-1500)/800*255:0}
if(this.state==='phasing'){this.phase.push(px);
// Align on 20 phasing lines (10 s) after the start tone, or give up after 40 s
if((this.phaseStarted&&this.phase.length>=20)||this.phase.length>80){this.align();this.state='image';$('faxStat').textContent='Receiving image…'}
continue}
this.drawLine(px)}},
align(){// phasing lines carry a short pulse at the line start; find it by column contrast
const n=this.phase.length,col=new Float32Array(FAX_W);for(const p of this.phase.slice(-Math.min(n,40)))for(let x=0;x<FAX_W;x++)col[x]+=p[x];
let mean=0;for(const v of col)mean+=v;mean/=FAX_W;const w=Math.round(FAX_W*0.05);let best=0,bv=-1;
for(let x=0;x<FAX_W;x++){let s=0;for(let k=0;k<w;k++)s+=col[(x+k)%FAX_W];const d=Math.abs(s/w-mean);if(d>bv){bv=d;best=x}}
this.shift=best},
drawLine(px){const c=this.c,y=this.lines++;this.store.push(px);
if(y>=c.height){const keep=this.ctx.getImageData(0,0,FAX_W,c.height);c.height=Math.min(4000,c.height+200);this.ctx=c.getContext('2d');this.ctx.putImageData(keep,0,0)}
const im=this.ctx.createImageData(FAX_W,1),s=this.shift||0;for(let x=0;x<FAX_W;x++){const v=px[(x+s)%FAX_W];im.data[x*4]=im.data[x*4+1]=im.data[x*4+2]=v;im.data[x*4+3]=255}
this.ctx.putImageData(im,0,y);if(y%10===0)$('faxStat').textContent='Receiving · line '+this.lines},
redraw(){const c=this.c;c.height=Math.max(10,this.store.length);this.ctx=c.getContext('2d');const s=this.shift||0;
this.store.forEach((px,y)=>{const im=this.ctx.createImageData(FAX_W,1);for(let x=0;x<FAX_W;x++){const v=px[(x+s)%FAX_W];im.data[x*4]=im.data[x*4+1]=im.data[x*4+2]=v;im.data[x*4+3]=255}this.ctx.putImageData(im,0,y)})}
};
$('faxAuto').onclick=()=>{fax.auto=!fax.auto;$('faxAuto').classList.toggle('on',fax.auto)};
$('faxStart').onclick=()=>{fax.begin('image');fax.shift=0;$('faxStat').textContent='Receiving (manual)…'};
$('faxStop').onclick=()=>{fax.state='idle';$('faxStat').textContent='Stopped ('+fax.lines+' lines)'};
$('faxSave').onclick=()=>savePng(fax.c,'wefax');
$('faxSlant').oninput=e=>$('faxSlantV').textContent=e.target.value;
fax.c.addEventListener('click',e=>{const r=fax.c.getBoundingClientRect();const x=Math.round((e.clientX-r.left)/r.width*FAX_W);fax.shift=((fax.shift||0)+x)%FAX_W;fax.redraw()});
// ---------- tabs + info ----------
document.querySelectorAll('#tabs button').forEach(b=>b.onclick=()=>{document.querySelectorAll('#tabs button').forEach(x=>x.classList.toggle('on',x===b));
document.querySelectorAll('.panel').forEach(p=>p.classList.toggle('on',p.id==='p-'+b.dataset.p));if(b.dataset.p==='dec')drawMap();if(b.dataset.p==='sstv')loadGallery()});
function updateInfo(){if(!$('p-info').classList.contains('on')||!st)return;const a=st.adc;
const rows=[['Radio UTC',st.clk?new Date(st.utc*1000).toISOString().slice(11,19):'not set'],['Phone UTC',new Date().toISOString().slice(11,19)],
['GPIO11 capture',a.on?'running':'stopped'],['Audio level',a.rms.toFixed(1)+' dBFS'],['ADC range',a.min+' … '+a.max+' (of 0…4095)'],
['ADC read errors',a.err],['Missed samples',a.miss],['Decoder',st.dec.mode+(st.dec.busy?' (decoding)':'')]];
$('infotab').innerHTML=rows.map(r=>`<tr><th>${r[0]}</th><td>${r[1]}</td></tr>`).join('')+
(a.on&&a.max-a.min<40?'<tr><td colspan=2 class=warn>Very low signal on GPIO11 – raise the radio volume.</td></tr>':'')+
(a.on&&(a.min<20||a.max>4075)?'<tr><td colspan=2 class=warn>GPIO11 is clipping – lower the radio volume.</td></tr>':'')}
connect();drawMap();updateScale();
</script>
</body></html>)RXPAGE";

#endif
