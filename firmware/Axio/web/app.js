'use strict';
const $=s=>document.querySelector(s), esc=v=>String(v??'—').replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const main=$('#main');
const page=new URLSearchParams(location.search).get('page')||'overview';
document.querySelectorAll('[data-page]').forEach(a=>a.classList.toggle('active',a.dataset.page===page));
const card=(t,c,k='')=>`<section class="card ${k}"><h2>${t}</h2><div class="content">${c}</div></section>`, kv=rows=>`<div class="kv">${rows.map(([k,v])=>`<div class="k">${k}</div><div class="v">${esc(v)}</div>`).join('')}</div>`;
const input=(id,v='',type='text',extra='')=>`<input id="${id}" class="field" type="${type}" value="${esc(v)}" ${extra}>`, btn=(id,t,k='')=>`<button id="${id}" class="btn ${k}">${t}</button>`;
const notice=()=>'<p id="notice" class="notice" role="status"></p>';
// Compare editor values rather than DOM events: buttons and imported drafts count too.
let savedDraft='',readDraft=null;
function watchDraft(read,baseline){readDraft=read;savedDraft=JSON.stringify(baseline===undefined?read():baseline);}
function hasUnsavedChanges(){return !!readDraft&&JSON.stringify(readDraft())!==savedDraft;}
function markSaved(value){savedDraft=JSON.stringify(value);}
window.addEventListener('beforeunload',event=>{if(hasUnsavedChanges()){event.preventDefault();event.returnValue='';}});
const slashInput=(id,value)=>`<div class="slash"><span aria-hidden="true">/</span>${input(id,String(value).replace(/^\//,''))}</div>`;
function fullAddress(id){return '/'+$('#'+id).value.replace(/^\/+/,'');}
function bindFullAddress(id){$('#'+id).addEventListener('input',()=>{$('#'+id).value=$('#'+id).value.replace(/^\/+/,'');});}
function sensorLabel(code){return ({ready:'Active',init_failed:'Not detected',read_error:'Read error',uninitialized:'Initializing',failed:'Power error',sensor_suspend:'Suspended'})[code]||code;}
function bytesLabel(value,unit='KB'){const match=String(value).match(/^([0-9]+) B$/);if(!match)return value;const bytes=Number(match[1]);return Number.isFinite(bytes)?(bytes/(unit==='MB'?1048576:1024)).toFixed(unit==='MB'?2:1)+' '+unit:value;}
function normalizeSnapshot(s){
 if(s.diagnostics){const d=s.diagnostics;d.heap_free=bytesLabel(d.heap_free);d.heap_min=bytesLabel(d.heap_min);d.largest_block=d.largest_block==null?null:bytesLabel(d.largest_block);d.flash_used=bytesLabel(d.flash_used,'MB');
 const seconds=Number(String(d.uptime).match(/^([0-9]+) s$/)?.[1]);if(Number.isFinite(seconds))d.uptime=String(Math.floor(seconds/3600)).padStart(2,'0')+'h '+String(Math.floor(seconds/60)%60).padStart(2,'0')+'m '+String(seconds%60).padStart(2,'0')+'s';}

 if(s.network?.networks)s.network.networks.forEach(n=>{if(n.ssid===undefined&&n.ssid_hex!==undefined)n.ssid=new TextDecoder().decode(Uint8Array.from(n.ssid_hex.match(/../g)||[],b=>parseInt(b,16)));});
 return s;
}
function setStreamStatus(text){const label=$('#stream-status');if(!label)return;label.textContent=text;}
let token='', state={}, paused=false, timer, batteryTimer, inFlight=false, webInterval=100, streamFailures=0, streamError=false, latestWebSample=null;
async function api(path,body){const r=await fetch('/api/'+path,{cache:'no-store',method:body===undefined?'GET':'POST',headers:body===undefined?{}:{'Content-Type':'application/json','X-Axio-Token':token},body:body===undefined?undefined:JSON.stringify(body)});const data=await r.json();if(!r.ok||data.ok===false)throw Error(data.error||`HTTP ${r.status}`);return data.data??data;}
function report(text){const el=$('#notice');if(el)el.textContent=String(text).replaceAll('_',' ');}
function action(id,fn){const el=$('#'+id);if(el)el.onclick=async()=>{el.disabled=true;try{await fn();}catch(e){report(e.message);}finally{el.disabled=false;}};}
async function command(command){return api('command',{command});}
const groups=[['Orientation',['yaw','pitch','roll']],['Real Acceleration',['axReal','ayReal','azReal']],['World Acceleration',['axWorld','ayWorld','azWorld']],['Gyroscope',['gx','gy','gz']],['Quaternion',['q0','q1','q2','q3']]];
function overview(){const d=state.device,s=state.status,switchPower=state.controls?.power_mode==='switch';main.innerHTML=card('This Axio',`<div class="row" style="margin-bottom:11px"><span class="icon">▣</span><div class="grow"><label for="tracker-id" class="label">Tracker ID</label>${input('tracker-id',d.id,'text','maxlength="16"')}</div>${btn('save-id','Save')}</div>${kv([['Hardware ID / MAC',d.mac],['IP Address',d.ip],['mDNS',d.hostname],['AP SSID',d.ap_ssid]])}`)+card('Device Status',`<div class="four">${[['◉','Wi-Fi',s.wifi_connected?'Connected':state.network.ap_active?'Access Point':'Disconnected'],['✧','IMU',sensorLabel(s.imu)],['<svg class="osc-icon" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M2 12h3l3-7 4 14 3-7h7"/></svg>','OSC',d.osc_status],['▣','Firmware',d.version]].map(([i,k,v])=>`<div class="stat"><span class="icon">${i}</span><div><strong>${k}</strong><small>${esc(v)}</small></div></div>`).join('')}</div>`,'yellow')+card('Other Axio Devices',state.peers.length?state.peers.map(p=>`<div class="peer"><span class="icon">▣</span><div class="name"><b>${esc(p.id||p.hw)}</b><div class="mini">${esc(p.ip)}</div></div><a class="link" href="http://${esc(p.ip)}/" target="_blank" rel="noopener noreferrer">Open Dashboard ↗</a></div>`).join(''):'<p class="muted">No other Axio devices discovered.</p>')+card('Device Controls',`<div class="control"><div><b>Restart Device</b><p class="muted">Restart Axio while keeping saved settings.</p></div>${btn('restart','Restart','secondary')}</div><div class="control"><div><b>Deep Sleep</b><p class="muted">${switchPower?'Use the power switch to turn Axio on or off.':'Hold the Axio button for 5 seconds to sleep. Hold it for about 3 seconds to wake.'}</p></div>${switchPower?'':btn('sleep','Sleep','purple')}</div>${notice()}`,'yellow');
watchDraft(()=>({id:$('#tracker-id').value}));
action('save-id',async()=>{const saved={id:$('#tracker-id').value};await api('identity',saved);state.device.id=saved.id;markSaved(saved);report('Tracker ID saved. Network services may reconnect.');});
action('restart',async()=>{if(confirm('Restart Axio while keeping saved settings?')){await api('control',{action:'restart',confirm:true});report('Restart acknowledged. Connection may close.');}});
action('sleep',async()=>{if(confirm('Axio will enter Deep Sleep and stop all communications. Hold the Axio button for about 3 seconds to wake it.')){await api('control',{action:'sleep',confirm:true});report('Sleep acknowledged. Completion cannot be verified after disconnect.');}});}
function motion(){main.innerHTML=card('Sensor Stream',`<div class="row between"><div><b>Web telemetry · target 10 Hz</b><div class="muted" style="margin-top:4px">IMU active · OSC independent</div><div id="stream-status" class="muted" role="status">Waiting for sensor data</div></div>${btn('pause','Pause','secondary')}</div>${notice()}`)+card('Calibration Sensor',`<div class="row between"><div><b>Orientation reference</b><div class="muted">Set the current orientation as zero.${state.controls?.button_present===false?'':' You can also briefly press the Axio button to calibrate.'}</div></div>${btn('calibrate','Calibration')}</div>`,'yellow')+groups.slice(0,4).map(([name,fields],i)=>card(name,fields.map(f=>`<div class="barrow"><b>${f}</b><span id="value-${f}" class="val">—</span><div id="bar-${f}" class="bar"><div class="fill"></div></div></div>`).join(''),i%2?'yellow':'')).join('')+card('Advanced Visualization',`<label class="checkline"><input id="show-3d" type="checkbox">Show Quaternion &amp; 3D</label><div id="advanced" hidden><div class="divider"></div><div class="quat">${groups[4][1].map(f=>`<div class="qcell"><div class="muted">${f}</div><b id="value-${f}">—</b></div>`).join('')}</div><figure class="cube-area"><canvas id="orientation" width="360" height="260" role="img" aria-label="Sensor orientation with rotating axes: X pitch, Y yaw, Z roll, in isometric view"></canvas><figcaption class="muted">Yaw: Y · Pitch: X · Roll: Z</figcaption></figure><span id="render-status" class="muted"></span></div>`);
$('#show-3d').onchange=()=>{$('#advanced').hidden=!$('#show-3d').checked;if($('#show-3d').checked&&latestWebSample)render3d(latestWebSample);};
action('pause',async()=>{paused=!paused;$('#pause').textContent=paused?'Resume':'Pause';setStreamStatus(paused?'Paused':'Waiting for sensor data');if(!paused){webInterval=100;streamFailures=0;pollSample();}});
action('calibrate',async()=>{await command('CALIBRATION');report('Orientation reference set.');});pollSample();}
async function pollSample(){if(page!=='motion'||paused||document.hidden||inFlight)return;inFlight=true;const requestStart=performance.now();try{const s=await api('sample');if(!s.valid)throw Error('IMU sample unavailable');latestWebSample=s;for(const [,fields] of groups)for(const f of fields){const v=s[f];$('#value-'+f).textContent=Number.isFinite(v)?(f[0]==='q'?v.toFixed(6):(v>=0?'+':'')+v.toFixed(3)):'—';const bar=$('#bar-'+f);if(bar){const fill=bar.firstElementChild;fill.className='fill '+(v>=0?'pos':'neg');fill.style.width=Math.min(1,Math.abs(v))*50+'%';bar.classList.toggle('over',Math.abs(v)>1);}}
if($('#show-3d').checked)render3d(s);setStreamStatus('Live');if(streamError)report('');streamError=false;streamFailures=0;}catch(e){streamError=true;setStreamStatus('Stream unavailable');report(e.message);if(++streamFailures>=3)webInterval=200;}finally{inFlight=false;clearTimeout(timer);if(!paused&&!document.hidden)timer=setTimeout(pollSample,Math.max(0,webInterval-(performance.now()-requestStart)));}}
// Camera looks along (1,1,1), with Y up. The three unit axes have equal
// projected lengths and form 120-degree angles. This affects display only.
function projectIsometric([x,y,z]){return [(x-z)/Math.SQRT2,(x-2*y+z)/Math.sqrt(6),(x+y+z)/Math.sqrt(3)];}
function orientationGeometry(s){
 const q=[s.q0,s.q1,s.q2,s.q3],length=Math.hypot(...q);
 if(!q.every(Number.isFinite)||!length||!Number.isFinite(length))return null;
 const [w,sx,sy,sz]=q.map(v=>v/length);
 // Display-only change of basis: sensor Z-up -> view Y-up.
 // Heading/Z becomes yaw/Y, pitch/X stays X, and sensor Y becomes -Z.
 const [x,y,z]=[sx,sz,-sy];
 const rotate=([a,b,c])=>{
  return [(1-2*y*y-2*z*z)*a+(2*x*y-2*w*z)*b+(2*x*z+2*w*y)*c,(2*x*y+2*w*z)*a+(1-2*x*x-2*z*z)*b+(2*y*z-2*w*x)*c,(2*x*z-2*w*y)*a+(2*y*z+2*w*x)*b+(1-2*x*x-2*y*y)*c];
 };
 return {
  vertices:[[-1,-1,-1],[1,-1,-1],[1,1,-1],[-1,1,-1],[-1,-1,1],[1,-1,1],[1,1,1],[-1,1,1]].map(p=>rotate(p.map(v=>v*.72))),
  axes:[[1,0,0],[0,1,0],[0,0,1]].map(rotate)
 };
}
function orientationVertices(s){return orientationGeometry(s)?.vertices??null;}
function render3d(s){
 const canvas=$('#orientation'),ctx=canvas.getContext('2d');
 if(!ctx){$('#render-status').textContent='3D rendering unavailable. Quaternion values remain available.';return;}
 const width=canvas.clientWidth||360,height=width*13/18,dpr=Math.min(window.devicePixelRatio||1,2);
 if(canvas.width!==Math.round(width*dpr)||canvas.height!==Math.round(height*dpr)){canvas.width=Math.round(width*dpr);canvas.height=Math.round(height*dpr);}
 ctx.setTransform(dpr,0,0,dpr,0,0);ctx.clearRect(0,0,width,height);
 const geometry=orientationGeometry(s);
 if(!geometry){$('#render-status').textContent='Orientation unavailable. A valid quaternion is required.';return;}
 $('#render-status').textContent='';
 const scale=Math.min(width/6.5,height/5.2),origin=[width/2,height*.53];
 const screen=p=>{const [x,y]=projectIsometric(p);return [origin[0]+x*scale,origin[1]+y*scale];};
 const line=(a,b)=>{ctx.beginPath();ctx.moveTo(...a);ctx.lineTo(...b);ctx.stroke();};
 const projected=geometry.vertices.map(p=>{const [x,y,depth]=projectIsometric(p);return [origin[0]+x*scale,origin[1]+y*scale,depth];});
 const faces=[{indices:[0,1,2,3],color:'#6420ac'},{indices:[4,5,6,7],color:'#7b2bc8'},{indices:[0,1,5,4],color:'#e9b717'},{indices:[2,3,7,6],color:'#ffcc24'},{indices:[1,2,6,5],color:'#f341a5'},{indices:[0,3,7,4],color:'#d83391'}];
 faces.sort((a,b)=>a.indices.reduce((sum,i)=>sum+projected[i][2],0)-b.indices.reduce((sum,i)=>sum+projected[i][2],0));
 ctx.lineWidth=1.2;ctx.strokeStyle='#151019';
 for(const face of faces){
  ctx.beginPath();face.indices.forEach((index,j)=>{const [x,y]=projected[index];j?ctx.lineTo(x,y):ctx.moveTo(x,y);});ctx.closePath();ctx.fillStyle=face.color;ctx.fill();ctx.stroke();
 }
 // Axes and box use the same rotation. Draw the guide over the box so that
 // the body-frame directions remain readable while the sensor moves.
 const axes=geometry.axes.map((vector,i)=>({vector,label:['X','Y','Z'][i],color:['#c4374b','#168249','#2667d9'][i]}));
 ctx.lineWidth=1.8;ctx.font='bold 13px Arial';ctx.textAlign='center';ctx.textBaseline='middle';
 for(const axis of axes){
  const end=screen(axis.vector.map(v=>v*2.15)),negative=screen(axis.vector.map(v=>v*-1.8));
  ctx.strokeStyle=axis.color;ctx.setLineDash([4,4]);ctx.globalAlpha=.55;line(negative,origin);
  ctx.setLineDash([]);ctx.globalAlpha=1;line(origin,end);
  const angle=Math.atan2(end[1]-origin[1],end[0]-origin[0]);
  line(end,[end[0]-7*Math.cos(angle-.45),end[1]-7*Math.sin(angle-.45)]);
  line(end,[end[0]-7*Math.cos(angle+.45),end[1]-7*Math.sin(angle+.45)]);
  ctx.fillStyle=axis.color;ctx.fillText(axis.label,end[0]+13*Math.cos(angle),end[1]+13*Math.sin(angle));
 }
}
function editorMessages(editor,id){const merged=new Map();groups.forEach(([,fields],g)=>{const addr=(editor.main_address+(editor.suffixes[g]?'/'+editor.suffixes[g]:'')).replaceAll('{id}',id);const chosen=fields.filter((f,i)=>editor.selected[g]&(1<<i));if(chosen.length)merged.set(addr,[...(merged.get(addr)||[]),...chosen]);});return [...merged].map(([address,fields])=>({address:address.replaceAll('{id}',id),fields}));}
function osc(preserveBaseline=false){const c=state.osc;let destinations=structuredClone(c.destinations);const e=structuredClone(c.editor);if(!e){main.innerHTML=card('Messages','<p class="muted">Configuration requires the single-editor schema.</p>');return;}
main.innerHTML=card('Destinations','<div id="destinations"></div>'+btn('add-destination','+ Add Destination','yellow')+'<div class="muted" style="margin-top:8px">All destinations receive all configured messages.</div>')+card('Messages',`<label class="label" for="main-address">Main Address</label>${slashInput('main-address',e.main_address)}<div id="message-preview" class="subcard message-preview"></div>${groups.map(([name,args],g)=>`<div class="editor-group"><div class="section-title">${name}</div><div class="editor-grid"><div class="chiprow">${args.map((f,i)=>`<button type="button" data-group="${g}" data-bit="${i}" class="chip ${e.selected[g]&(1<<i)?'on':''}" aria-pressed="${!!(e.selected[g]&(1<<i))}">${f}</button>`).join('')}</div><div><label class="label" for="suffix-${g}">Address</label><div class="slash"><span>/</span>${input('suffix-'+g,e.suffixes[g])}</div></div></div></div>`).join('')}<div style="margin-top:12px"><label class="label" for="interval">Send Interval (ms) · minimum 10 ms</label>${input('interval',e.interval_ms,'number','min="10" max="65535" step="1"')}</div>`,'yellow')+card('Advanced',`<div class="grid-two"><div><label class="label" for="listen-port">Listen Port</label>${input('listen-port',c.listen_port,'number','min="1" max="65535" aria-describedby="calibration-target"')}</div><div><label class="label" for="calibration-address">Calibration Address</label>${slashInput('calibration-address',c.calibration_address)}</div></div><p id="calibration-target" class="footnote">Send OSC calibration commands to ${esc(state.device.ip)} on the listen port.</p><label class="checkline" style="margin:12px 0"><input id="ack-enabled" type="checkbox" ${c.ack.enabled?'checked':''}>Enable Calibration Acknowledgement</label><div id="ack-settings" class="grid-two" ${c.ack.enabled?'':'hidden'}><div><label class="label" for="ack-address">Acknowledgement Address</label>${slashInput('ack-address',c.ack.address)}</div><div><label class="label" for="ack-destination">Acknowledgement Destination</label><select id="ack-destination" class="field"></select></div></div><section class="config-transfer" aria-labelledby="transfer-title"><h3 id="transfer-title">Configuration Files</h3><div class="actions">${btn('import','Import','secondary')}${btn('export','Export','secondary')}</div><input id="import-file" type="file" accept="application/json,.json" hidden></section>`)+`<div class="actions">${btn('validate','Validate','yellow')}${btn('apply','Apply','purple')}</div>${notice()}`;
function preview(){e.main_address=fullAddress('main-address');e.suffixes=e.suffixes.map((s,g)=>$('#suffix-'+g).value);e.interval_ms=Number($('#interval').value);const title=document.createElement('b');title.className='section-title';title.textContent='Message Preview';const lines=document.createElement('div');lines.className='preview-lines';lines.textContent=editorMessages(e,state.device.id).map(m=>m.address+'  '+m.fields.join(', ')).join('\n');$('#message-preview').replaceChildren(title,lines);}
function drawDest(){ $('#destinations').innerHTML=destinations.map((d,i)=>`<div class="drow"><div class="dhead"><div><label class="label">IP Address</label>${input('dest-ip-'+i,d.ip)}</div><div><label class="label">Port</label>${input('dest-port-'+i,d.port,'number','min="1" max="65535"')}</div></div><div class="row between"><span class="muted">Destination ${String(i+1).padStart(2,'0')}</span><button class="btn small secondary" data-remove="${i}" ${destinations.length===1?'disabled':''}>Remove</button></div></div>`).join('');destinations.forEach((d,i)=>{ $('#dest-ip-'+i).oninput=ev=>d.ip=ev.target.value;$('#dest-port-'+i).oninput=ev=>d.port=Number(ev.target.value);});document.querySelectorAll('[data-remove]').forEach(b=>b.onclick=()=>{destinations.splice(Number(b.dataset.remove),1);drawDest();});$('#add-destination').disabled=destinations.length>=8;$('#ack-destination').innerHTML=destinations.map((d,i)=>`<option value="${i}" ${i===c.ack.destination?'selected':''}>${esc(d.ip)}:${d.port}</option>`).join('');}
['main-address','calibration-address','ack-address'].forEach(bindFullAddress);
drawDest();$('#add-destination').onclick=()=>{if(destinations.length<8){destinations.push({ip:'',port:9000});drawDest();}};
document.querySelectorAll('[data-group]').forEach(b=>b.onclick=()=>{const g=Number(b.dataset.group),bit=1<<Number(b.dataset.bit);e.selected[g]^=bit;b.classList.toggle('on',!!(e.selected[g]&bit));b.setAttribute('aria-pressed',String(!!(e.selected[g]&bit)));preview();});
['main-address','interval',...groups.map((g,i)=>'suffix-'+i)].forEach(id=>$('#'+id).oninput=preview);preview();
$('#ack-enabled').onchange=()=>$('#ack-settings').hidden=!$('#ack-enabled').checked;
function draft(){preview();return {schema:2,id:state.device.id,destinations,editor:e,listen_port:Number($('#listen-port').value),calibration_address:fullAddress('calibration-address'),ack:{enabled:$('#ack-enabled').checked,address:fullAddress('ack-address'),destination:Number($('#ack-destination').value)}};}
if(!preserveBaseline)watchDraft(draft);else readDraft=draft;
action('validate',async()=>{await api('osc/validate',draft());report('Configuration valid.');});action('apply',async()=>{const saved=structuredClone(draft());await api('osc/apply',saved);markSaved(saved);report('Configuration saved and applied.');});
action('export',async()=>{const blob=new Blob([JSON.stringify(draft(),null,2)],{type:'application/json'}),url=URL.createObjectURL(blob),a=document.createElement('a');a.href=url;a.download='axio-osc.json';a.click();setTimeout(()=>URL.revokeObjectURL(url),1000);});
$('#import').onclick=()=>$('#import-file').click();$('#import-file').onchange=async ev=>{try{const f=ev.target.files[0];if(!f)return;if(f.size>7168)throw Error('Configuration file too large');const imported=JSON.parse(await f.text());imported.id=state.device.id;await api('osc/validate',imported);if(imported.calibration_address===undefined)imported.calibration_address=imported.tare_address;delete imported.tare_address;state.osc=imported;osc(true);report('File loaded into editor. Apply to save it.');}catch(err){report(err.message);}};}
function network(){const n=state.network;let rows=structuredClone(n.networks);main.innerHTML=card('Connection Status',`<div class="row between" style="margin-bottom:10px"><div><div class="muted">Current Network</div><b>${esc(n.connected?n.ssid:n.ap_active?'Access Point':'Disconnected')}</b></div><span class="badge">STA ${n.connected?'connected':'disconnected'}</span></div>${kv([['IP Address',n.ip],['Gateway',n.gateway],['Subnet',n.subnet],['Signal',n.rssi==null?'Not measured':n.rssi+' dBm'],['Hostname',state.device.hostname],['Entry Point',n.entry_point||'Unavailable']])}<p class="footnote">${n.entry_point?'The common entry point may be served by another elected Axio.':"Use the AP IP while AP is active; use this device’s hostname or STA IP after connecting."}</p>`)+card('Saved Networks',`<div class="row between"><div class="muted">Priority: top to bottom</div><span id="network-count" class="badge"></span></div><div id="networks" style="margin-top:8px"></div>${btn('add-network','+ Add Network','yellow')}`,'yellow')+card('Access Point',`${kv([['Mode','Automatic fallback'],['SSID',state.device.ap_ssid],['AP IP',n.ap_ip],['Security','WPA2']])}<div style="margin-top:10px"><label class="label" for="ap-password">AP Password</label><div class="row">${input('ap-password','','password','placeholder="Unchanged" autocomplete="new-password"')}${eyeButton('ap-eye')}</div></div>`)+card('Network Configuration',`<div class="actions">${btn('validate','Validate','yellow')}${btn('apply','Apply','purple')}</div><p class="footnote">Applying new Wi-Fi credentials may interrupt this connection.</p>${notice()}`,'yellow');
function draw(){
 $('#network-count').textContent=rows.length+' / 8';
 $('#networks').innerHTML=rows.map((r,i)=>{
  const enabled=r.auto_connect!==false;
  return `<div class="network"><div class="top">
   <span class="rank">${String(i+1).padStart(2,'0')}</span><strong title="${esc(r.ssid)}">${esc(r.ssid)}</strong>
   <div class="actions-small">
    <button id="wifi-auto-connect-${i}" type="button" class="btn small ${enabled?'purple':'secondary'}" aria-label="Autoconnect for ${esc(r.ssid||'network '+(i+1))}" aria-pressed="${enabled}">Autoconnect</button>
    <button data-up="${i}" class="btn small secondary" ${i===0?'disabled':''}>↑</button><button data-down="${i}" class="btn small secondary" ${i===rows.length-1?'disabled':''}>↓</button><button data-delete="${i}" class="btn small secondary" aria-label="Remove network">×</button>
   </div></div><div class="two"><div><label class="label">SSID</label>${input('ssid-'+i,r.ssid,'text','maxlength="32"')}</div><div><label class="label">Password</label><div class="row">${input('password-'+i,r.password??'','password','placeholder="Unchanged" autocomplete="new-password"')}${eyeButton('eye-'+i)}</div></div></div></div>`;
 }).join('');
 rows.forEach((r,i)=>{
  $('#ssid-'+i).oninput=ev=>{r.ssid=ev.target.value;delete r.ssid_hex;};
  $('#password-'+i).oninput=ev=>r.password=ev.target.value;
  const autoconnect=$('#wifi-auto-connect-'+i);
  autoconnect.onclick=()=>{
   r.auto_connect=r.auto_connect===false;
   autoconnect.classList.toggle('purple',r.auto_connect);
   autoconnect.classList.toggle('secondary',!r.auto_connect);
   autoconnect.setAttribute('aria-pressed',String(r.auto_connect));
  };
  $('#eye-'+i).onclick=()=>togglePassword('password-'+i,'eye-'+i);
 });
 for(const [key,move] of [['up',-1],['down',1],['delete',0]])document.querySelectorAll('[data-'+key+']').forEach(b=>b.onclick=()=>{const i=Number(b.dataset[key]);if(!move)rows.splice(i,1);else [rows[i],rows[i+move]]=[rows[i+move],rows[i]];draw();});
 $('#add-network').disabled=rows.length>=8;
}
draw();$('#add-network').onclick=()=>{if(rows.length<8){rows.push({ssid:'',password:''});draw();}};$('#ap-eye').onclick=()=>togglePassword('ap-password','ap-eye');
const hex=value=>[...new TextEncoder().encode(value)].map(v=>v.toString(16).padStart(2,'0')).join('');
function draft(){
 const networks=rows.map(r=>({ssid_hex:r.ssid_hex??hex(r.ssid),auto_connect:r.auto_connect!==false,...(Number.isInteger(r.original)?{original:r.original}:{}),...(r.password!==undefined?{password_hex:hex(r.password)}:{})}));
 const config={revision:n.revision,networks};
 const apPassword=$('#ap-password').value;
 if(apPassword)config.ap_password_hex=hex(apPassword);
 return config;
}
watchDraft(draft);
action('validate',async()=>{await api('network/validate',draft());report('Configuration valid.');});
action('apply',async()=>{
 if(!confirm('Applying network settings may disconnect this browser. You can reconnect through the Axio access point at 192.168.4.1. Continue?'))return;
 const saved=draft();await api('network/apply',saved);markSaved(saved);
 report(saved.networks.some(network=>network.auto_connect)?'Settings saved. Reload the page before making further changes.':`Settings saved. Join ${state.device.ap_ssid} and open http://192.168.4.1/.`);
});}

function eyeButton(id){return `<button id="${id}" class="btn small secondary" type="button" aria-label="Show password" title="Show password" aria-pressed="false"><svg width="14" height="14" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.5" aria-hidden="true"><path d="M2 12s3.5-7 10-7 10 7 10 7-3.5 7-10 7S2 12 2 12Z"/><circle cx="12" cy="12" r="3"/><path class="eye-slash" d="M3 3 21 21"/></svg></button>`;}
function togglePassword(id,button){const el=$('#'+id);el.type=el.type==='password'?'text':'password';const control=$('#'+button),visible=el.type==='text';control.dataset.visible=String(visible);control.setAttribute('aria-pressed',String(visible));control.setAttribute('aria-label',visible?'Hide password':'Show password');control.title=visible?'Hide password':'Show password';}
function diagnostics(){const d=state.diagnostics;const metric=(k,v)=>`<div class="metric"><div class="muted">${k}</div><b>${esc(v??'Not measured')}</b></div>`;main.innerHTML=card('System',`<div class="row between" style="margin-bottom:9px"><span class="mini">Device information</span>${btn('refresh','Refresh','small secondary')}</div>${kv([['Firmware',state.device.version],['Hardware',state.device.board],['Uptime',d.uptime],['Free Heap',d.heap_free],['Minimum Free Heap',d.heap_min],['Flash Used',d.flash_used]])}`)+card('Sensor',`<div class="row between" style="margin-bottom:9px"><b>BNO055</b><span class="badge">${esc(sensorLabel(state.status.imu))}</span></div><div class="grid-two" style="margin-bottom:10px">${metric('IMU Sample Rate',d.imu_hz==null?null:d.imu_hz.toFixed(2)+' Hz')}${metric('Max Sample Interval',d.max_interval_us==null?null:(d.max_interval_us/1000).toFixed(2)+' ms')}</div>${kv([['I²C Address','0x29'],['Sensor Status',sensorLabel(state.status.imu)],['Sensor Restarts (This Session)',d.sensor_restarts]])}`,'yellow')+card('OSC & Network',`<div class="grid-two" style="margin-bottom:10px">${metric('OSC Output',d.osc_hz==null?null:d.osc_hz.toFixed(1)+' pkt/s')}${metric('Wi-Fi Signal',state.network.rssi==null?null:state.network.rssi+' dBm')}</div>${kv([['OSC Destinations',d.destinations],['UDP Send Errors',d.udp_errors],['Wi-Fi Mode',d.wifi_mode],['mDNS Discovery',d.mdns]])}`)+card('Detailed Metrics',`<label class="row between"><span class="muted">Additional counters and memory metrics</span><span class="checkline"><input id="details-toggle" type="checkbox">Show</span></label><div id="details" hidden style="margin-top:10px">${kv([['IMU Samples',d.samples],['OSC Datagrams Sent',d.datagrams],['OSC Send Failures',d.udp_errors],['Wi-Fi Reconnects',d.reconnects],['Largest Free Block',d.largest_block??'Not measured']])}</div>`,'yellow')+card('Diagnostic Tools',`<div class="control"><div><b>Reset Metrics</b><p class="muted">Clear resettable diagnostic counters.</p></div>${btn('reset','Reset')}</div>${notice()}`);$('#details-toggle').onchange=()=>$('#details').hidden=!$('#details-toggle').checked;action('refresh',async()=>{state=normalizeSnapshot(await api('snapshot'));diagnostics();});action('reset',async()=>{if(confirm('Reset diagnostic counters? Saved settings and orientation reference are preserved.')){await command('DIAG RESET');state=normalizeSnapshot(await api('snapshot'));diagnostics();report('Metrics reset.');}});}
function showBattery(b){
 const percent=Number.isFinite(b.percent)&&b.percent>=0&&b.percent<=100,voltage=Number.isFinite(b.voltage);
 $('#battery').textContent=percent?Math.round(b.percent)+'%':voltage?b.voltage.toFixed(2)+' V':'—';
 $('.battery').dataset.level=percent?(b.percent<=10?'critical':b.percent<=20?'low':'normal'):voltage?'voltage':'unavailable';
 $('.batt').innerHTML=percent?'<i></i>'.repeat(Math.max(1,Math.ceil(b.percent/34))):'';
 const description=percent?`Battery: ${Math.round(b.percent)}%${voltage?' · '+b.voltage.toFixed(3)+' V':''}`:voltage?`Battery voltage: ${b.voltage.toFixed(3)} V · state of charge unavailable`:'Battery measurement unavailable';
 $('.battery').title=description;$('.battery').setAttribute('aria-label',description);
 return percent||voltage;
}
async function battery(){
 clearTimeout(batteryTimer);let available=false,failed=false;
 try{available=showBattery(await api('battery'));}catch{failed=true;showBattery({});}
 batteryTimer=setTimeout(()=>{if(!document.hidden)battery();},available||failed?30000:1000);
}
async function boot(){main.textContent='Connecting to Axio…';try{const session=await api('session');token=session.token;state=normalizeSnapshot(await api('snapshot'));({overview,motion,osc,network,diagnostics}[page]||overview)();if(state.configuration_error)report(state.configuration_error);battery();}catch(e){main.textContent='Unable to load dashboard: '+e.message;}}
document.addEventListener('visibilitychange',()=>{clearTimeout(timer);clearTimeout(batteryTimer);if(!document.hidden){battery();if(page==='motion'&&!paused)pollSample();}});window.addEventListener('pagehide',()=>{paused=true;clearTimeout(timer);clearTimeout(batteryTimer);});boot();
