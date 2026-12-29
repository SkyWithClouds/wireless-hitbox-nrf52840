import {validateProfile,encodeHardware,layoutMetadata,decodeProfile,actions,layers} from './schema.mjs';
import {completeUF2} from './uf2_pack.mjs';
import {renderBoard} from './svg_view.mjs';
import {HitboxHID} from './webhid.mjs';

const $=s=>document.querySelector(s), $$=s=>[...document.querySelectorAll(s)];
const clone=x=>structuredClone(x),hid=new HitboxHID();
let profile=null,selected=-1,monitoring=false,pressed=0,capturing=false,bundledBin=null;
const gpioOptions=['NONE',...Array.from({length:32},(_,i)=>`P0.${String(i).padStart(2,'0')}`),...Array.from({length:16},(_,i)=>`P1.${String(i).padStart(2,'0')}`)];
function notify(message){const t=$('#toast');t.textContent=message;t.classList.add('show');setTimeout(()=>t.classList.remove('show'),2600);}
function render(){if(!profile)return;$('#board-title').textContent=profile.meta.name;$('#measure').textContent=`${profile.layout.board.width} × ${profile.layout.board.height} mm　·　R${profile.layout.board.corner_radius}`;$('#key-count').textContent=`${profile.keys.length} KEYS`;renderBoard($('#board'),profile,{selected,pressed,select:i=>{selected=i;render();}});drawEditor();validate();}
function makeSelect(select,options){select.replaceChildren(...options.map(([value,label])=>{const o=document.createElement('option');o.value=value;o.textContent=label;return o;}));}
function drawEditor(){
  const fields=$('#key-fields');$('#empty').hidden=selected>=0;fields.hidden=selected<0;
  if(selected>=0){const key=profile.keys[selected];$$('[data-key]').forEach(el=>{const name=el.dataset.key;el.value=key[name]??(name==='rot'?0:'');});
    makeSelect($('[data-key="gpio"]'),gpioOptions.map(x=>[x==='NONE'?'null':x,x]));$('[data-key="gpio"]').value=key.gpio||'null';
    makeSelect($('[data-key="action"]'),actions.map(x=>[x,x]));makeSelect($('[data-key="layer"]'),layers.map(x=>[x,x]));$('[data-key="layer"]').value=key.layer||'UNMAPPED';
    $$('.circle-field').forEach(e=>e.hidden=key.shape!=='circle');$$('.rect-field').forEach(e=>e.hidden=key.shape!=='rect');
  }
  const h=profile.hardware;$$('[data-hw]').forEach(el=>{const name=el.dataset.hw;let value;
    if(name==='socd')value=h.defaults.socd;else if(name==='debounce_ms'||name==='deep_sleep_min')value=h.defaults[name];else if(name==='lf_xtal')value=String(h.lf_xtal);else if(name==='extvcc_en')value=h.extvcc_en||'null';else if(name==='selector')value=h.selector.mode;else if(name==='lock_pin'||name==='special_pin')value=h.selector[name]||'null';else if(name==='oled')value=String(h.oled.enabled);else if(name==='sda'||name==='scl'||name==='addr')value=h.oled[name]??(name==='addr'?'':'null');else if(name==='rgb_pin')value=h.rgb.pin||'null';else if(name==='rgb_count')value=h.rgb.count;else if(name==='battery')value=h.battery.mode;else if(name==='battery_pin')value=h.battery.pin||'null';
    if(['extvcc_en','lock_pin','special_pin','sda','scl','rgb_pin','battery_pin'].includes(name))makeSelect(el,gpioOptions.map(x=>[x==='NONE'?'null':x,x]));el.value=value;
  });
}
function validate(){const errors=validateProfile(profile);const box=$('#validation-state'),list=$('#errors');box.textContent=errors.length?`⚠ ${errors.length} 项需要修正`:'✓ 配置有效';box.classList.toggle('invalid',errors.length>0);list.textContent=errors.length?errors.map(e=>`${e.path}　${e.message}`).join('　·　'):'GPIO 唯一性、AIN 能力、外设组合和档位阈值均通过检查。';return errors;}
function load(value){profile=value;selected=-1;render();notify(`已载入 ${profile.meta.name}`);}
async function fetchPreset(name){const response=await fetch(`../profiles/${name}`);if(!response.ok)throw Error('预设文件不可用');return response.json();}
async function openImport(file){try{const parsed=JSON.parse(await file.text()),errors=validateProfile(parsed);if(errors.length)throw Error(errors.map(e=>`${e.path}: ${e.message}`).join('\n'));load(parsed);}catch(e){notify(`导入失败：${e.message}`);}}
function saveBlob(blob,name){const a=document.createElement('a');a.href=URL.createObjectURL(blob);a.download=name;a.click();setTimeout(()=>URL.revokeObjectURL(a.href),1200);}
function configBytes(){const hw=encodeHardware(profile),layout=layoutMetadata(profile);if(layout.length>3808)throw Error(`布局数据 ${layout.length} 字节，超过 3808 字节上限`);const payload=new Uint8Array(hw.length+layout.length);payload.set(hw);payload.set(layout,256);return {hw,layout,payload};}
function connectState(connected){$('#status-dot').classList.toggle('online',connected);$('#status-text').textContent=connected?'WebHID 已连接':'设备未连接';$('#device-name').textContent=connected?hid.device.productName||'nRF52840 Universal TX':'尚未连接';for(const id of ['monitor','save-device','read-device','reboot','erase'])$(`#${id}`).disabled=!connected;}
function handleMonitor(event){const data=event.detail.payload;if(data.length<9)return;const v=new DataView(data.buffer,data.byteOffset,data.byteLength),logical=v.getUint32(0,true);pressed=logical;renderBoard($('#board'),profile,{selected,pressed,select:i=>{selected=i;render();}});if(capturing){const p0=v.getUint32(4,true),p1=v.getUint16(8,true);let pin=-1;for(let i=0;i<32;i++)if(p0&(1<<i)){pin=i;break;}if(pin<0)for(let i=0;i<16;i++)if(p1&(1<<i)){pin=32+i;break;}if(pin>=0&&selected>=0){profile.keys[selected].gpio=`P${pin>=32?1:0}.${String(pin%32).padStart(2,'0')}`;capturing=false;render();notify(`GPIO 已捕获：${profile.keys[selected].gpio}`);}}}
hid.addEventListener('monitor',handleMonitor);
$('#connect').addEventListener('click',async()=>{try{if(await hid.connect()){connectState(true);const v=new DataView(hid.info.buffer,hid.info.byteOffset,hid.info.byteLength),version=[...hid.info.slice(0,3)].join('.'),state=hid.info[5]?'已配置':'未配置';$('#device-info').textContent=`固件 ${version} · ${state} · generation ${v.getUint32(6,true)} · USB WebHID`;notify('设备连接成功');}}catch(e){notify(e.message);}});
$('#import').onclick=()=>$('#file').click();$('#file').onchange=e=>e.target.files[0]&&openImport(e.target.files[0]);
$('#export').onclick=()=>{try{if(validate().length)throw Error('请先修复配置错误');saveBlob(new Blob([JSON.stringify(profile,null,2)],{type:'application/json'}),`${profile.meta.name.replace(/[^\p{L}\p{N}-]+/gu,'_')}.json`);}catch(e){notify(e.message);}};
$$('[data-preset]').forEach(b=>b.onclick=async()=>{try{load(await fetchPreset(b.dataset.preset));}catch(e){notify(e.message);}});
$$('[data-key]').forEach(el=>el.addEventListener('change',()=>{if(selected<0)return;const name=el.dataset.key;let value=el.value;if(['x','y','d','w','h','rot'].includes(name))value=Number(value);if(name==='gpio')value=value==='null'?null:value;profile.keys[selected][name]=value;render();}));
$$('[data-hw]').forEach(el=>el.addEventListener('change',()=>{const h=profile.hardware,n=el.dataset.hw,v=el.value;if(n==='socd')h.defaults.socd=v;else if(n==='debounce_ms'||n==='deep_sleep_min')h.defaults[n]=Number(v);else if(n==='lf_xtal')h.lf_xtal=v==='true';else if(n==='extvcc_en')h.extvcc_en=v==='null'?null:v;else if(n==='selector')h.selector.mode=v;else if(n==='lock_pin'||n==='special_pin')h.selector[n]=v==='null'?null:v;else if(n==='oled')h.oled.enabled=v==='true';else if(n==='sda'||n==='scl')h.oled[n]=v==='null'?null:v;else if(n==='addr')h.oled.addr=v||null;else if(n==='rgb_pin')h.rgb.pin=v==='null'?null:v;else if(n==='rgb_count')h.rgb.count=Number(v);else if(n==='battery')h.battery.mode=v;else if(n==='battery_pin')h.battery.pin=v==='null'?null:v;render();}));
$$('.tab').forEach(b=>b.onclick=()=>{$$('.tab').forEach(x=>x.classList.toggle('active',x===b));$$('.tab-body').forEach(x=>x.hidden=x.id!==`${b.dataset.tab}-editor`);});
$('#dark').onchange=e=>document.body.classList.toggle('light',!e.target.checked);
$('#capture').onclick=async()=>{if(!hid.device){notify('请先连接设备');return;}capturing=true;await hid.monitor(true);notify('请按下要识别的实体按键');};
$('#monitor').onclick=async()=>{monitoring=!monitoring;await hid.monitor(monitoring);$('#monitor').textContent=monitoring?'停止按键监控':'启动按键监控';};
$('#save-device').onclick=async()=>{try{if(validate().length)throw Error('配置校验未通过');const {payload}=configBytes();await hid.writeConfig(payload);const check=await hid.readConfig();if(check.length!==payload.length||check.some((b,i)=>b!==payload[i]))throw Error('设备回读与写入配置不一致');notify('Flash 写入和回读验证完成');}catch(e){notify(e.message);}};
$('#read-device').onclick=async()=>{try{const payload=await hid.readConfig();load(decodeProfile(payload));notify('设备配置已完整还原');}catch(e){notify(e.message);}};
$('#reboot').onclick=()=>hid.rebootUF2().then(()=>notify('正在进入 UF2 Bootloader')).catch(e=>notify(e.message));$('#erase').onclick=()=>hid.erase().then(()=>notify('配置页已擦除')).catch(e=>notify(e.message));
$('#bin-file').onchange=async e=>{if(e.target.files[0])bundledBin=new Uint8Array(await e.target.files[0].arrayBuffer());};
$('#download-uf2').onclick=async()=>{try{if(validate().length)throw Error('配置校验未通过');const {hw,layout}=configBytes();let app=bundledBin;if(!app){const r=await fetch('./v2_tx_nrf52840_universal.bin');if(!r.ok)throw Error('未找到内置 BIN，请选择 Universal TX BIN 文件');app=new Uint8Array(await r.arrayBuffer());}const bytes=completeUF2(app,hw,layout);saveBlob(new Blob([bytes],{type:'application/octet-stream'}),`${profile.meta.name.replace(/[^\p{L}\p{N}-]+/gu,'_')}_configured.uf2`);notify('完整离线 UF2 已生成');}catch(e){notify(e.message);}};
$('#prompt').onclick=async()=>{const prompt=`请将以下 PCB 资料转换为可导入 Universal nRF52840 Hitbox Configurator 的 hitbox-profile/v1 JSON。坐标以板左上角为原点，单位毫米，+X 向右、+Y 向下。不要猜测未知 GPIO 或元件位置，未知项设为 null 并在 notes 说明。按键 action 只能使用 UP/DOWN/LEFT/RIGHT、A1..A14、F1..F5。GPIO 使用 P0.00..P0.31 或 P1.00..P1.15。请检查引脚冲突、AIN 能力、P0.00/P0.01 晶振占用、P0.13 电源使能安全、OLED/RGB/选择器一致性。输出完整 JSON，不要 Markdown 围栏。Schema 文件为 schemas/hitbox-profile-v1.schema.json。\n\n请粘贴 PCB 布局坐标、引脚表或 KiCad/LCEDA 导出资料：`;await navigator.clipboard.writeText(prompt);notify('AI 转换提示词已复制');};
for(const name of ['20cm_nrf.json','promicro_17key.json']){try{const response=await fetch(`../profiles/${name}`);if(response.ok){if(name==='20cm_nrf.json')load(await response.json());}}catch{}}
