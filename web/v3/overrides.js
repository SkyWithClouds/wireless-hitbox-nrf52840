// Source overrides consumed by prototype_convert.mjs. This file is not packaged
// directly; the converter splices these definitions into the generated ui.mjs
// so the approved prototype markup, CSS and interaction code stay authoritative.

// @replace initial
function initial(){
 const library=Object.keys(stockBoards).map(makeLayout);
 return {library,idx:0,draft:copy(library[0]),mode:'x',lock:false,speed:5,unit:'default',curve:[3300,3500,3650,3750,3850,4000,4200],route:'auto',sleep:5,stick:'dpad',debounce:5,psSwap:false,mix:false,
  applied:null,hidMappingVersion:HID_MAPPING_VERSION};
}

// @replace makeLayout
function makeLayout(kind){
 if(kind==='twenty'||kind==='micro'){
  const src=kind==='twenty'?boardData:micro;
  const l=v1ProfileToLayout(src);
  l.kind=kind;l.name=stockBoards[kind].name;
  l.board.keys=copy(stockBoards[kind].keys);
  l.maps=defaultMaps(l.board.keys);
  return l;
 }
 if(kind==='pro'){
  const b=stockBoards.pro,keys=copy(b.keys).map(k=>({...k,layer:k.layer||'UNMAPPED'}));
  return {name:b.name,kind,board:{keys,shell:{x:0,y:0,w:b.w,h:b.h,r:b.r},seq:0},send:{x:{},hid:{}},boot:{},maps:defaultMaps(keys),
   hardware:copy(DEFAULT_HARDWARE),meta:{name:b.name,version:'2.0',mcu:'nrf52840_supermini',notes:'机械参考布局，GPIO 待核实，仅预览'},
   profileLayout:{units:'mm',origin:'top-left',board:{width:b.w,height:b.h,corner_radius:b.r},cutouts:[]}};
 }
 const s=draft?.stock||{name:'自定义布局',w:200,h:100,r:3,keys:[],cuts:[],profileLayout:{units:'mm',origin:'top-left',board:{width:200,height:100,corner_radius:3}}};
 const keys=copy(s.keys||[]);
 return {name:s.name||draft?.name||'自定义布局',kind:'custom',board:{keys,shell:{x:0,y:0,w:s.w,h:s.h,r:s.r},seq:0},send:{x:{},hid:{}},boot:{},maps:defaultMaps(keys),
  hardware:copy(s.hardware||DEFAULT_HARDWARE),meta:copy(s.meta||{name:s.name||'自定义布局',version:'1.0',mcu:'nrf52840_supermini'}),
  profileLayout:copy(s.profileLayout||{units:'mm',origin:'top-left',board:{width:s.w,height:s.h,corner_radius:s.r},cutouts:s.cuts||[]}),stock:copy(s)};
}

// @replace defaultMaps
function defaultMaps(keys){
 return Object.fromEntries(Object.keys(modes).map(m=>[m,Object.fromEntries(keys.map(k=>{
  const value=defaults[m][actions.indexOf(k.action)]||'禁用';
  return [k.id,normalizeOutputs(value)];
 }))]));
}

// @replace modeSettings
function modeSettings(){
 const m=state.mode,ps=m==='ps4'||m==='ps5',keyboard=m==='km';
 const mode=field('输入模式 · 全布局共用',select('mode',Object.entries(modes).map(([v,l])=>[v,l+(previewModes.includes(v)?' · 仅预览':'')]),m,'输入模式'));
 const toggle=(id,text,checked)=>`<label class="switch"><input id="${id}" type="checkbox" ${checked?'checked':''}>${text}</label>`;
 const direction=field('方向键模式',select('stick',[['dpad','十字键'],['left','左摇杆'],['right','右摇杆']],state.stick,'方向键模式'));
 const pointer=field('鼠标移动速度',select('speed',Array.from({length:10},(_,i)=>[i+1,(i+1)+' / 10']),state.speed,'鼠标移动速度'));
 const keyboardKeys=field('方向键快速映射',`<div class="flex">${btn('wasd','WASD')+btn('arrows','方向键')}</div>`);
 const mixed=toggle('mix','允许单键改为键盘输入',state.mix);
 const options=keyboard?keyboardKeys+pointer:m==='hid'?field('USB 输出模式','<input value="HID + WebHID · CAFE:5285" readonly>')+mixed:
  m==='x'?field('USB 输出模式','<input value="XInput + WebHID · CAFE:5286" readonly>')+direction+mixed:
  direction+(ps?toggle('psSwap',m==='ps4'?'交换触摸板和 Share':'交换触摸板和 Create',state.psSwap):'');
 const choose=field('布局配置',select('layout',[...library.map((l,i)=>[i,names(l)]),['new','＋ 新加布局…']],idx,'布局配置'));
 const modeNote=m==='hid'
  ? '有线 Generic HID 使用方向帽，A1–A14 对应 Button 1–14，F1–F5 对应 Button 15–19。切换协议后，请重新插拔 USB。'
  : m==='x'
   ? '键盘直连电脑时使用 XInput。应用后重新插拔 USB 即可切换协议。无线接收器保持原模式。'
   : '此模式仅供预览。切换到 XInput 或 Generic HID 后可写入本体。';
 return `<section class="panel topSettings">
 <div class="setup">${mode}${choose}${options}</div>
 ${isPreview()?'<div class="preview">正在预览 '+modes[m]+' 键位（仅预览），仅保存在本地，不能写入 v1 设备或生成 UF2。</div>':''}
 <div class="hint">${note(modeNote,'info')}</div>
 <div class="hint">${note('无线配置（测试版，CAFE:5287 接收器）：键盘无需接 USB，在 NORMAL 模式下同时按住物理 左+右+上 3 秒激活配置（暂停游戏）；60 秒无新命令、键盘接 USB 或断电重启后退出，退出后新配置生效。仅支持读取、写入、监控和遥测，不支持重启、擦除或修改配对；无加密。','info')}</div></section>`;
}

// @replace resolved
function resolved(){
 const keys=board.keys.filter(k=>held.has(k.id));
 const values=new Set();
 for(const k of keys){
  for(const v of outputList(k)){
   if(v==='禁用'||v==='锁定')continue;
   values.add(modeOf(k)==='km'?bindingName('km',v):(axes[v]||pretty(v)));
  }
 }
 const pairs=[['键盘 ↑','键盘 ↓'],['键盘 ←','键盘 →'],['键盘 W','键盘 S'],['键盘 A','键盘 D'],['鼠标上移','鼠标下移'],['鼠标左移','鼠标右移']];
 for(const axis of ['十字键','左摇杆','右摇杆','方向帽'])pairs.push([axis+' 上',axis+' 下'],[axis+' 左',axis+' 右']);
 let neutral=false;
 for(const [a,b] of pairs){
  if(values.has(a)&&values.has(b)){values.delete(a);values.delete(b);neutral=true}
 }
 return {raw:keys.map(labelOf),pins:keys.map(k=>k.gpio||'未接'),out:[...values],neutral};
}

// @replace binding
function binding(){
 const k=activeKey(),m=modeOf(k),selected=rawBinding(m,k.id),c=selected[0]||'禁用';
 const labels={LP:'轻拳',MP:'中拳',HP:'重拳',LK:'轻脚',MK:'中脚',HK:'重脚'};
 const extra=labels[k.label]||'';
 const mix=hasMix()?mixBlocked(k)?'<small>摇杆方向保留手柄输出。</small>':`<label class="check"><input type="checkbox" id="sendKey" ${m==='km'?'checked':''}>此键使用「键盘」映射</label>`:'';
 const shortcut=m==='km'?['W','A','S','D','J','K','L','Space']:m==='hid'?hid.slice(4,12):defaults[m].slice(4,12);
 const quick=shortcut.map(x=>btn('bind-'+x,html(pretty(x)),selected.length===1&&selected[0]===x?'chosen':'')).join('');
 const combo=outputs[m].filter(x=>x!=='禁用').map(x=>`<label class="check combo-item"><input type="checkbox" class="combo-out" value="${html(x)}" ${selected.includes(x)?'checked':''}><span>${html(bindingName(m,x))}</span></label>`).join('');
 const chosen=selected.map((x,i)=>`<span class="combo-chip">${html(bindingName(m,x))}<button data-do="removeOut-${i}" aria-label="移除 ${html(x)}" title="移除该输出">×</button></span>`).join('');
 const shown=state.lock&&k.action.startsWith('F')?'锁定':(selected.map(x=>{const t=transformed(x,{...state,mode:m});return axes[t]||pretty(t);}).join(' + ')||'禁用');
 const defaultsList=normalizeOutputs(defaults[m][actions.indexOf(k.action)]||'禁用');
 const tip=m==='km'&&hasMix()?'与键盘模式共享此键的绑定。':state.lock&&k.action.startsWith('F')?'赛事锁会屏蔽此功能键。':'勾选多个输出可同时触发。不同实体键可以共用一个输出。';
 return `<div class="mapping"><div><small>实体键</small><b>${labelOf(k)} ${extra}</b></div><span>→</span><div><small>预计输出</small><b>${html(shown)}</b></div></div>
 ${mix}${field(modes[m]+' 单个输出',select('binding',outputs[m].map(x=>[x,bindingName(m,x)]),c,'按键输出'))}
 <div class="comboBox"><div class="spread"><small>组合输出（可多选，同时按下）</small>${selected.length?btn('clearBinding','解除全部','small'):''}</div>
 <div class="comboGrid">${combo}</div>${selected.length?`<div class="comboChips">${chosen}</div>`:note('当前无输出（禁用/解除）。','info')}</div>
 <div class="quick">${quick}</div><p class="sub">${tip}</p>
 <div class="line">${btn('disable',selected.length?'解除此键':'已解除','small','',!selected.length)+btn('defaultKey','恢复默认','small','',same(selected,defaultsList))}</div>`;
}

// @replace output
function output(k){
 return outputList(k).join(' + ')||'禁用';
}

// @replace effective
function effective(data,k){
 const o=data.options||state,d=data.layout;
 const m=o.mix&&d.send?.[o.mode]?.[k.id]&&!(o.mode==='x'&&o.stick!=='dpad'&&actions.indexOf(k.action)<4)?'km':o.mode;
 if(o.lock&&k.action.startsWith('F'))return '锁定';
 return transformedList(rawBinding(m,k.id,d),o).join(' + ')||'禁用';
}

// @replace transformed
function transformed(c,state){
 if(state.psSwap&&['ps4','ps5'].includes(state.mode)){
  const share=state.mode==='ps5'?'Create':'Share';
  if(c===share)return '触摸板';if(c==='触摸板')return share;
 }
 if(state.stick!=='dpad'&&c.startsWith('十字键'))return (state.stick==='left'?'左摇杆 ':'右摇杆 ')+c.slice(-1);
 return c;
}

// @replace bindingName
function bindingName(m,v,opts=state){
 const out=transformed(v,{...opts,mode:m});
 if(m==='km'&&v!=='禁用'&&!v.startsWith('鼠标')&&!v.startsWith('滚轮'))return '键盘 '+v;
 return axes[out]?axes[out]+'（'+out+'）':pretty(out);
}

// @replace describeBinding
function describeBinding(boardSet,opts,k,m,v){
 if(!k)return '—';
 const list=normalizeOutputs(v);
 const label=list.map(x=>bindingName(m,x,opts)).join(' + ')||'禁用';
 const actual=effective({layout:boardSet,options:{...opts,mode:m}},k);
 const mapped=transformedList(list,{...opts,mode:m}).join(' + ')||'禁用';
 return actual===mapped?label:pretty(actual)+'（'+(actual==='锁定'?'赛事锁':'键盘接口')+'，原绑定 '+label+'）';
}

// @replace bind
function bind(value){
 const k=activeKey(),m=modeOf(k),next=value==='禁用'?[]:[value];
 edit(p=>{if(!p.maps[m])p.maps[m]={};p.maps[m][k.id]=next;});
}

// @replace directionSet
function directionSet(values){
 const proposal=copy(draft),map=proposal.maps.km;
 const targets=actions.slice(0,4).map(action=>board.keys.find(k=>k.action===action));
 if(targets.includes(undefined))return toast('缺少方向键，请先核对装机布局。');
 targets.forEach((k,i)=>{
  for(const b of board.keys){
   if(b.id===k.id)continue;
   const list=rawBinding('km',b.id,proposal),next=list.filter(v=>v!==values[i]);
   if(next.length!==list.length)map[b.id]=next;
  }
  map[k.id]=[values[i]];
 });
 const diff=compare(draft,proposal);
 if(!diff)return toast('已使用这组方向键。');
 confirmBox('批量设置方向',diff+note('目标方向键会设为对应方向，其它键中重复的同名输出会解除。'),'确认替换',()=>edit(p=>p.maps.km=map));
}

// @replace directionAlert
function directionAlert(dir,m,proposal){
 const target=rawBinding(m,dir.id,proposal);
 const text=target.map(x=>bindingName(m,x)).join(' + ')||'禁用';
 return note('注意　实体方向键「'+labelOf(dir)+'」将改为「'+html(text)+'」。取消可保留原方向。','warn emphasis');
}

// @replace addKey
function addKey(){
 if(!editing||board.keys.length>=23)return;
 const s=board.shell,prev=copy(board);
 const action=actions.find(a=>!board.keys.some(k=>k.action===a));
 const k={id:'N'+(++board.seq),label:action,action,x:s.x+s.w/2,y:s.y+s.h/2,gpio:'',d:16};
 board.keys.push(k);
 outer:for(let y=s.y+11;y<=s.y+s.h-9;y+=5){
  for(let x=s.x+11;x<=s.x+s.w-9;x+=5){
   k.x=x;k.y=y;
   if(!checkBoard().some(e=>!e.missing&&e.ids.includes(k.id)))break outer;
  }
 }
 keyId=k.id;
 const next=board;draft.board=board=prev;
 edit(d=>{
  d.board=next;
  for(const m in modes){
   const value=defaults[m][actions.indexOf(action)]||'禁用';
   d.maps[m][k.id]=normalizeOutputs(value);
  }
 });
}

// @replace edit
function edit(fn){
 const prev=snapshot();fn(draft);board=draft.board;
 syncDraftDefaults();
 if(!same(snapshot(),prev)){undo.push(prev);if(undo.length>80)undo.shift();redo=[];sync();clearTest()}
 render();
}

// @replace changeTo
function changeTo(i){
 idx=i;keyId='';assignDraft(copy(library[i]));
 syncStateDefaultsFromLayout(library[i],{baseline:true});
 syncDraftDefaults();
 undo=[];redo=[];clearTest();searchTerm='';sync();changeView(0);
 toast('已载入「'+draft.name+'」供编辑，设备配置未改变。');
}

// @replace switchLayout
function switchLayout(i){
 const dest=library[i];if(idx===i||!dest)return;
 const intro=lines([['正在编辑',html(names(draft))],['切换至',html(names(dest))],['保留输入模式',modes[state.mode]]])+
 note('将载入目标板的外壳、按键、接线与映射。设备配置未改变。'+(dest.kind==='pro'?'该板型按机械参考绘制，接线需核对。':''));
 if(layoutChanged())return saveDialog(()=>changeTo(i),true,intro);
 confirmBox('切换编辑布局',intro,'确认切换',()=>changeTo(i));
}

// @replace saveLocal
function saveLocal(){
 syncDraftDefaults();
 library[idx]=copy(draft);state.saved=settingsOf();sync();
}

// @replace saveDialog
function saveDialog(then,leaving=false,intro=''){
 if(!dirty())return then?.();
 const hasLayout=layoutChanged();
 const list=leaving?[...defaultDiffRows(current(),draft),...layoutRows(current(),draft)]:fromLocal();
 dialog(leaving?'切换前处理当前布局':'保存到本地',intro+`<p>本地配置「${html(current().name)}」的改动</p>`+table(list)+note(leaving?'只处理当前板的修改，通用设置继续保留。':'只保存在此浏览器。输入模式和通用设置由所有布局共享。'),
 (leaving?btn('discard','放弃本板修改','danger'):'')+cancel()+(hasLayout?btn('copy','新建副本…'):'')+btn('replace',leaving?'覆盖本地并切换':hasLayout?'覆盖本地':'保存设置','primary'),a=>{
  if(a==='copy')return newDialog(true,then,leaving);
  if(a==='discard'){close();assignDraft(copy(current()));undo=[];redo=[];sync();then();return}
  if(a==='replace'){
   if(leaving){syncDraftDefaults();library[idx]=copy(draft);sync()}else saveLocal();
   close();render();toast(noStore?'浏览器存储不可用，仅本次有效。':'已保存到本地。设备配置未改变。');then?.();
  }
 });
}

// @replace layoutRows
function layoutRows(a,b,oldOpts=state,newOpts=state){
 const rows=[];
 if(!sameData(a.board.shell,b.board.shell)){
  const info=s=>s.w+' × '+s.h+' mm · '+s.x+', '+s.y;
  rows.push(['外壳',info(a.board.shell),info(b.board.shell)]);
 }
 rows.push(...hardwareDiffRows(a.hardware,b.hardware));
 rows.push(...geometryDiffRows(a.profileLayout,b.profileLayout));
 const allKeys=new Map([...a.board.keys,...b.board.keys].map(k=>[k.id,k]));
 for(const k of allKeys.values()){
  const left=byId(a.board.keys,k.id),right=byId(b.board.keys,k.id);
  if(!sameData(left,right)){
   const describe=t=>t?(t.gpio||'未接')+' · '+t.x+', '+t.y+' · '+(t.bean?t.bean.theta_deg+'°':t.d?'Ø'+t.d:t.w+' × '+t.h):'无';
   rows.push([k.label+' · '+k.id,describe(left),describe(right)]);
  }
  if(a.boot[k.id]!==b.boot[k.id])rows.push(['启动 · '+labelOf(k),modes[a.boot[k.id]]||'无',modes[b.boot[k.id]]||'无']);
  for(const m of ['x','hid'])if(a.send[m][k.id]!==b.send[m][k.id])rows.push([modes[m]+' · '+labelOf(k),a.send[m][k.id]?'键盘':'手柄',b.send[m][k.id]?'键盘':'手柄']);
  for(const m in modes){
   const before=rawBinding(m,k.id,a),after=rawBinding(m,k.id,b);
   if(!same(before,after))rows.push([modes[m]+' · '+labelOf(k),describeBinding(a,oldOpts,left,m,before),describeBinding(b,newOpts,right,m,after)]);
  }
 }
 return rows;
}

// @replace reserved
function reserved(){
 const r={'P0.13':'电源保留','P0.18':'复位'},h=draft?.hardware||{};
 if(h.lf_xtal){r['P0.00']='晶振';r['P0.01']='晶振';}
 if(h.extvcc_en&&h.extvcc_en!=='P0.13')r[h.extvcc_en]='电源';
 if(h.oled?.sda)r[h.oled.sda]='SDA';
 if(h.oled?.scl)r[h.oled.scl]='SCL';
 if(h.rgb?.pin)r[h.rgb.pin]='RGB';
 if(h.battery?.mode==='external_ain'&&h.battery.pin)r[h.battery.pin]='电池';
 if(h.selector?.lock_pin)r[h.selector.lock_pin]='锁定';
 if(h.selector?.special_pin)r[h.selector.special_pin]='特殊层';
 if(h.selector?.mode==='analog'&&h.selector.mode_ain_pin)r[h.selector.mode_ain_pin]='档位';
 for(let i=0;i<48;i++)if(pselResetMask&(1n<<BigInt(i))){const p=gpioName(i);r[p]=r[p]?r[p]+' / RESET':'RESET';}
 return r;
}

// @replace checkBoard
function checkBoard(){
 const s=board.shell,result=[],used=new Map(),keys=board.keys,res=reserved();
 const add=(text,...items)=>result.push({text,ids:items.map(k=>k.id)});
 for(const k of keys){
  const parts=footprint(k);
  if(parts.some(p=>p.x-(p.d||p.w)/2<s.x||p.y-(p.d||p.h)/2<s.y||p.x+(p.d||p.w)/2>s.x+s.w||p.y+(p.d||p.h)/2>s.y+s.h))add(k.label+' 超出板框',k);
  for(const c of stockCuts()){
   if(parts.some(p=>overlaps(p,{...c,x:c.x+c.w/2,y:c.y+c.h/2})))add(k.label+' 与 '+c.label+' 预留区相交',k);
  }
  if(!k.gpio)result.push({text:k.label+' 未分配 GPIO',ids:[k.id],missing:true});
  else{
   if(res[k.gpio])add(k.label+' 使用保留引脚 '+k.gpio+'（'+res[k.gpio]+'）',k);
   if(used.has(k.gpio))add(used.get(k.gpio).label+' 和 '+k.label+' 共用 '+k.gpio,k,used.get(k.gpio));
   else used.set(k.gpio,k);
  }
  for(const b of keys){
   if(b===k)break;
   if(parts.some(p=>footprint(b).some(q=>overlaps(p,q))))add(k.label+' 与 '+b.label+' 重叠',k,b);
  }
 }
 return result;
}

// @replace pinViewer
function pinViewer(){
 const real=realMonitor.active;
 return `<div class="block columns"><div class="line">${btn('monitor',real?'停止真机监测':'真机监测','small','',!device.connected)}${btn('sample','离线模拟低电平','small','',!board.keys.some(k=>k.gpio))}${btn('release','清除离线模拟','small')}<span class="sub">${real?'真机监测中 · 绿色表示设备当前低电平':'离线模拟仅用于预览；连接设备后可读取真实电平。'}</span></div><div class="pins">${gpio.map(p=>{
  const keys=board.keys.filter(k=>k.gpio===p);
  const label=reserved()[p]||keys.map(t=>t.label).join('/')||'—';
  let low=keys.some(k=>held.has(k.id));
  if(real&&realMonitor.report){
   const bit=Number(p.slice(3));
   low=(p.startsWith('P0.')?((realMonitor.report.p0>>>bit)&1):((realMonitor.report.p1>>>bit)&1))===0;
  }
  const action=keys.length?'fix-'+keys[0].id:'none';
  return `<button data-do="${action}" data-pin="${p}" class="${low?'on':''}" ${!keys.length?'disabled':''}>${p}<small>${html(label)}</small></button>`;
 }).join('')}</div><div id="realInfo" class="sub">${realMonitorText()}</div></div>`;
}

// @replace testBar
function testBar(){
 const real=realMonitor.active;
 return `<div class="testbar"><div class="row"><label class="switch"><input id="latch" type="checkbox" ${latch?'checked':''}>保持按下</label>
 <small>${latch?'再点一次松开':'按住测试，松手释放'}</small>${btn('release','全部松开','small')}${btn('monitor',real?'停止真机监测':'真机监测','small','',!device.connected)}</div>
 <div class="scope ${fromDevice().length?'warn':'good'}">${fromDevice().length?'测试编辑稿 · 与设备已确认配置不同':'测试编辑稿 · 与设备已确认配置一致或尚未读取'}</div>
 <div id="realInfo" class="sub">${realMonitorText()}</div><div id="feedback" aria-live="polite">${testFeedback()}</div></div>`;
}

// @replace testFeedback
function testFeedback(){
 const {raw,out,neutral}=resolved(),last=log[0];
 if(!raw.length)return last?'已松开　上次输出　'+last[1]:'离线模拟：按图点击，不检测硬件；真机输入请用「真机监测」';
 const pressed=raw.map(s=>s.replace(/^[↑↓←→] /,'')).join(' + ');
 return '实体键　'+pressed+'\n输出　　'+([...(neutral?['相反方向回中']:[]),...out].join(' + ')||'禁用或锁定');
}

// @replace blockers
function blockers(){
 const ls=configIssues();
 if(device.connected)for(const text of deviceCompatIssues())if(!ls.includes(text))ls.push(text);
 if(!device.connected)ls.push('未连接设备');
 return ls;
}

// @replace inspect
function inspect(){
 const diff=fromDevice(),changesHere=fromLocal(),blocks=configIssues();
 const rows=applied?.layout?applied.layout.board.keys.map(k=>{
  const out=effective(applied,k);
  return [labelOf(k),k.gpio||'未分配',axes[out]||pretty(out)];
 }):[];
 const target=device.connected?('设备 · '+html(deviceDisplayName())+' · 固件 '+html(firmwareVersion())):'设备未连接';
 const appliedBlock=applied?.profile?`<p class="sub">${html(profileSummary(applied.profile))} · 固件代数 ${applied.generation} · ${applied.source==='write'?'写入并回读确认':'设备读取'}于 ${formatTime(applied.readAt)}</p>
 <details><summary>查看已确认的按键与输出 ▾</summary><div class="diff"><table><thead><tr><th>实体键</th><th>引脚</th><th>输出</th></tr></thead><tbody>${rows.map(r=>'<tr>'+r.map(x=>'<td>'+html(x)+'</td>').join('')+'</tr>').join('')}</tbody></table></div></details>`:'<p class="sub">尚未读取设备配置。</p>';
 dialog('核对配置',`<h3>${target}</h3>
 ${appliedBlock}
 <hr><h3>编辑稿与设备已确认配置的差异</h3>${applied?(table(diff)||note('完全一致。','good')):note('尚未读取设备配置；写入前会列出完整目标配置。','warn')}
 ${blocks.length?note(blocks.join(' · '),'warn'):''}
 <hr><h3>编辑稿与本地保存版本的差异</h3>${table(changesHere)||note('完全一致。','good')}`,
 (changesHere.length?btn('revert','撤销未保存修改','danger'):'')+btn('cancel','关闭'),a=>{
  if(a==='revert')confirmBox('恢复本地保存版本','这将撤销当前布局和通用设置尚未保存的改动。不会写入设备。','恢复',()=>{
   keyId='';assignDraft(copy(current()));Object.assign(state,state.saved);undo=[];redo=[];clearTest();sync();changeView(0);
  });
 });
}

// @replace apply
function apply(){
 if(!device.connected){toast('请先连接设备，或使用「生成离线 UF2」');inspect();return;}
 const blocks=blockers();
 if(blocks.length)return inspect();
 const diff=fromDevice();
 if(applied&&!diff.length)return inspect();
 const conv=convertDraftToProfile(draft,state,pselResetMask);
 if(!conv.canWrite)return inspect();
 const changed=dirty(),choose=layoutChanged(),diffs=diff,localDiff=fromLocal();
 let copyName=draft.name.slice(0,16)+' 副本',n=2;
 while(library.some(p=>p.name===copyName))copyName=draft.name.slice(0,16)+' 副本 '+n++;
 const saveAs=choose?`<div id="copyFields" hidden>${field('副本名称','<input id="copyName" aria-label="副本名称" value="'+html(copyName)+'" maxlength="24">')}<small id="badName" class="error" hidden>名称为空或已存在。</small></div>`:'';
 const actionRows=conv.actionMap.map(e=>`<tr><td>${html(labelOf(byId(board.keys,e.id)||{}))} · ${html(e.id)}</td><td>${html(e.output)}</td><td>${html(Array.isArray(e.outputs)?(e.outputs.join(' + ')||'禁用'):'—')}</td></tr>`).join('');
 const usbMode=usbModeForMode(state.mode);
 const wirelessTarget=note('无线接收器 CAFE:5287 输出固定为 XInput，不会随本配置改变；USB 模式只影响键盘直连 USB（TX 直连）时的协议。配置经无线转发：写入后先逐字节回读校验，退出配置模式（断开后 60 秒无新命令，或键盘接 USB / 断电重启）后生效；配置期间游戏暂停。不支持重启、擦除或修改配对。若读写超时，请在键盘 NORMAL 模式下同时按住物理 左+右+上 3 秒重新激活。测试版功能，无加密。','warn');
 const targetNote=device.wireless?wirelessTarget:note('本体将使用 '+usbModeLabel(usbMode)+'。更改协议后请重新插拔 USB。不会更改接收器 USB 输出模式。','warn');
 const desc=`<p>目标　设备 · ${html(deviceDisplayName())} · 固件 ${html(firmwareVersion())} · 代数 ${generationOf()}</p>
 <h3>布局「${html(draft.name)}」 · ${modes[state.mode]}</h3>
 ${targetNote}
 <details open><summary>映射摘要与逻辑动作转换（${conv.actionMap.length} 键） ▾</summary><div class="diff"><table><thead><tr><th>实体键</th><th>目标输出</th><th>逻辑动作</th></tr></thead><tbody>${actionRows}</tbody></table></div></details>
 ${table(diffs)||note('与设备当前已确认配置一致。','good')}
 ${saveAs}${changed&&!same(localDiff,diffs)?'<details><summary>同时保存的本地改动 ▾</summary>'+table(localDiff)+'</details>':''}
 ${note((choose?'覆盖本地会更新原布局。另存副本会保留原布局。':changed?'确认后同时保存本地设置。':'')+'写入后固件会逐字节回读并核对，校验失败不会标记为已生效。')}`;
 dialog(changed?'保存并应用到设备':'应用到设备',desc,cancel()+(choose?'<button id="asCopy" data-do="asCopy">另存副本并应用…</button>':'')+btn('commit',choose?'覆盖本地并写入设备':changed?'确认保存并写入':'确认写入','primary'),a=>{
  if(a==='asCopy'){
   const asCopy=$('#copyFields').hidden;$('#copyFields').hidden=!asCopy;
   $('#asCopy').textContent=asCopy?'返回':'另存副本并应用…';
   $('#modal [data-do="commit"]').textContent=asCopy?'保存副本并写入设备':(choose?'覆盖本地并写入设备':changed?'确认保存并写入':'确认写入');
   if(asCopy)$('#copyName').select();
   return;
  }
  if(a!=='commit')return;
  const name=choose&&!$('#copyFields').hidden?$('#copyName').value.trim():null;
  if(name!==null&&(!name||library.some(l=>l.name===name))){$('#badName').hidden=false;return;}
  commitApply(name,changed);
 });
}
async function commitApply(name,changed){
 if(deviceBusy)return;
 const prevIdx=idx,prevName=draft.name,prevSaved=copy(state.saved),prevUndo=undo.slice(),prevRedo=redo.slice();
 const previousUsb=applied?.profile?.hardware?.defaults?.usb_mode||(wiredDevicePid()===0x5286?'xinput':'hid');
 deviceBusy=true;setModalBusy(true);
 try{
  if(name!==null){draft.name=name;idx=library.length;undo=[];redo=[];}
  const conv=convertDraftToProfile(draft,state,pselResetMask);
  if(!conv.canWrite)throw Error(conv.issues[0]||'配置无法转换为 v1 逻辑动作');
  await device.writeConfig(conv.payload);
  const readback=await device.readConfig();
  deviceInfo=device.info;updatePselMask(deviceInfo);
  const profile=decodeProfile(readback);
  const validation=validateProfile(profile,pselResetMask);
  if(validation.length)throw Error('回读配置校验失败：'+validation.map(e=>e.path+' '+e.message).join('; '));
  setApplied(profile,generationOf(deviceInfo),'write');
  linkIssue=null;
  const canonical=copy(applied.layout);
  canonical.name=profile.meta.name;
  assignDraft(canonical);
  if(!byId(board.keys,keyId))keyId=(board.keys.find(k=>k.action==='A1')||board.keys[0]).id;
  await refreshTelemetry();
  saveLocal();
  close();clearTest();render();
  const modeChanged=conv.usbMode!==previousUsb;
  const wireless=device.wireless;
  toast('写入、逐字节回读与校验完成 · 固件代数 '+applied.generation+
   (wireless
    ? ' · 无线配置在退出配置模式后生效（断开后 60 秒无新命令，或键盘接 USB / 断电重启）'+(modeChanged?' · 键盘直连 USB 模式改为 '+usbModeLabel(conv.usbMode)+'（接收器仍固定 XInput）':'')
    : modeChanged?' · USB 模式已切换为 '+usbModeLabel(conv.usbMode)+'，请重新插拔 USB 生效':''));
 }catch(error){
  idx=prevIdx;draft.name=prevName;state.saved=prevSaved;undo=prevUndo;redo=prevRedo;
  linkIssue=error.message||String(error);
  try{
   if(device.connected&&error?.code==='TIMEOUT'){applied=null;sync();}
   else if(device.connected){const rb=await device.readConfig();deviceInfo=device.info;updatePselMask(deviceInfo);const p=decodeProfile(rb);setApplied(p,generationOf(deviceInfo),'recover-read');}
  }catch{if(device.connected){applied=null;sync();}}
  toast('写入失败：'+(error.message||String(error)));
 }finally{
  deviceBusy=false;setModalBusy(false);
  if($('#modal').open)close();
  render();
 }
}

// @replace dock
function dock(){
 const blocks=blockers(),issues=[...configIssues(),...(device.connected?deviceCompatIssues():[])],count=applied?.layout?fromDevice().length:null,unsaved=dirty();
 const live=applied?.profile?`${html(applied.profile.meta.name)} · 代数 ${applied.generation||0} · ${applied.source==='write'?'写入回读确认':'设备读取'}`:(device.connected?'设备尚未配置或尚未读取':'尚无设备确认记录');
 const status=unsaved?'本地未保存':noStore?'仅本次有效':'本地已保存';
 const summary=!device.connected?(applied?'上次设备确认':'未连接设备'):!applied?'待写入设备配置':count?'有 '+count+' 项待应用':'与设备一致';
 const problem=issues.join(' · ')+(device.connected?'':' · 未连接设备');
 const canApply=!blocks.length&&device.connected&&(count===null||count>0||!applied);
 const action=issues.length?(isPreview()?'仅预览':'无法应用'):!device.connected?'连接设备后应用':!applied?'写入设备配置':count?(unsaved?'保存并应用':'应用到设备'):'已应用';
 return `<div class="dockIn"><div class="state" role="status">
 <div><span class="lamp ${device.connected?'':'dim'}"></span>${device.connected?'设备已连接':'上次设备确认'}　<b>${live}</b></div>
 <div class="sub"><span class="${unsaved?'warn':''}">${status}</span>　·　<span class="${count?'warn':'good'}">${summary}</span>${problem?'　<span class="warn">'+html(problem)+'</span>':''}</div></div>
 <div class="dockActions">${btn('inspect',count?'查看差异':'核对配置','link small')+btn('save','保存到本地','','save',!unsaved)}
 <button class="primary" id="apply" data-do="apply" ${canApply?'':'disabled'}>${canApply?ico('check'):''}${action}</button></div></div>`;
}

// @replace backup
function backup(){
 const conv=convertDraftToProfile(draft,state,pselResetMask),issues=configIssues(conv);
 if(issues.length)return showIssuesDialog('无法导出 hitbox-profile/v1',issues);
 saveBlob(new Blob([JSON.stringify(conv.profile,null,2)],{type:'application/json'}),safeName(draft.name)+'.json');
 toast('已导出 hitbox-profile/v1 JSON');
}

// @replace restoreLayout
function restoreLayout(){
 const fresh=makeLayout(draft.kind);
 confirmBox('恢复原始布局','当前草稿将恢复为「'+(stockBoards[draft.kind]?.name||draft.name)+'」出厂参考值。保留配置名称，保存前可撤销。','恢复',()=>{
  edit(d=>{d.board=fresh.board;board=d.board;d.maps=fresh.maps;d.send=fresh.send;d.boot=fresh.boot;d.hardware=copy(fresh.hardware);d.meta=fresh.meta;d.profileLayout=fresh.profileLayout;keyId=board.keys[0]?.id||'';syncStateDefaultsFromLayout(fresh);});
 });
}

// @replace energyInfo
function telemetrySourceLabel(t){
 if(!t)return '未知来源';
 if(t.version===0)return t.source==='legacy_percent'?'设备报告百分比（旧 WebHID 接口无 mV/样本年龄）':'旧接口百分比';
 if(t.source==='vddh_rail'||t.source==='rail')return '供电轨电压（非电芯电压）';
 if(t.source==='battery'||t.source==='cell')return t.rawSource==='external_ain'?'电池采样（外部 AIN 分压）':'电池采样';
 if(t.source==='none')return '无采样来源';
 return String(t.source||'未知来源');
}
function energyInfo(){
 if(!device.connected)return ['—','—','未连接设备','连接设备后读取设备报告的电池遥测。'];
 if(!telemetry||!telemetry.available)return ['—','—','暂无遥测','设备未提供有效电池样本。'+(telemetry?.error?'（'+telemetry.error+'）':'')];
 if(telemetry.version===0){
  const pct=telemetry.percent!==null&&state.unit!=='volt'?telemetry.percent+'%':'—';
  return [pct,'—','旧接口仅百分比','旧接口只提供百分比，不能从百分比反推电压；新版固件遥测会提供真实 mV、样本有效性、来源和年龄。'];
 }
 const valid=telemetry.valid!==false;
 const mv=valid?telemetry.millivolts:null;
 const voltage=mv!==null&&Number.isFinite(mv)?(mv/1000).toFixed(3)+' V':'—';
 const rail=telemetry.cell===false||telemetry.source==='vddh_rail'||telemetry.source==='rail';
 const stale=telemetry.fresh===false;
 const sourceLabel=telemetrySourceLabel(telemetry);
 const age=telemetry.sampleAgeSec!==null?(telemetry.sampleAgeSec<=0?'刚刚':telemetry.sampleAgeSec+' 秒前'):telemetry.sampleSeq!==null?'样本 #'+telemetry.sampleSeq:'样本年龄未知';
 let pct='—',explain='';
 if(!valid)explain='最近一次 ADC 采样无效或从未采样，不显示电压或估算电量。';
 else if(rail)explain='测得的是供电轨电压，不可当作电芯电压估算电量。USB 供电不代表电池正在充电。';
 else if(stale)explain='仅保留上次有效样本的电压，样本已过期，当前不估算电量。';
 else if(state.unit==='volt')explain='当前显示方式为仅显示检测电压。';
 else if(telemetry.estimateValid===false||telemetry.percent===null)explain='当前样本不用于电量估算，仅显示检测电压。';
 else{
  const base=telemetry.calibratedMillivolts??mv;
  const shown=state.unit==='custom'?curvePercent(base):telemetry.percent;
  pct='约 '+shown+'%';
  explain='电量仅根据电压曲线估算，负载和充电会影响结果。可在估算设置中更换曲线。';
 }
 const when=!valid?'无有效样本':age+(stale?' · 已过期':'');
 return [pct,voltage,when+' · '+sourceLabel,explain];
}

// @replace renderEnergy
function renderEnergy(){
 const el=$('#reading');if(!el)return;
 const [pct,v,age,explain]=energyInfo();
 el.innerHTML=`<div class="spread"><div><small>检测电压</small><div class="stat">${html(v)}</div></div><div><small>预测电量</small><div class="stat">${html(pct)}</div></div></div><p class="sub hint">${html(age)}</p><div class="hint">${note(html(explain))}</div>`;
 const noteEl=$('#telemetryNote');
 if(noteEl){
  const connected=device.connected;
  const v1=connected&&telemetry?.available&&telemetry?.version>=1;
  noteEl.innerHTML=note(!connected
   ? '设备未连接时不显示电池数据；连接支持遥测 v1 的设备后可读取真实 mV、样本有效性、来源和年龄。'
   : v1
    ? '设备遥测 v1 已连接：只读显示真实 mV、样本有效性、来源与年龄；USB 供电轨样本不会当作电芯电压估算。'
    : '当前设备仅支持旧 WebHID 0x01 百分比，不提供 mV、有效位和样本年龄；页面不会虚构电压或曲线数据。',v1?'good':'info');
 }
 const curve=$('#curve');if(!curve)return;
 const mv=telemetry?.valid!==false?telemetry?.millivolts:null;
 const usable=device.connected&&telemetry?.available&&telemetry?.version>=1&&telemetry?.valid!==false&&telemetry?.fresh!==false&&telemetry?.cell!==false&&telemetry?.source!=='vddh_rail'&&telemetry?.source!=='rail'&&telemetry?.estimateValid!==false&&mv!==null&&state.unit!=='volt';
 const hint=$('#curveHint');
 if(!usable){
  let msg='连接支持遥测 v1 的设备并取得有效电芯样本后显示估算曲线';
  if(!device.connected)msg='设备未连接，不显示估算曲线';
  else if(telemetry?.version===0)msg='旧接口只有百分比，没有可用的 mV，不绘制估算曲线';
  else if(telemetry?.valid===false)msg='暂无有效电池样本，不绘制估算曲线';
  else if(telemetry?.fresh===false)msg='电池样本已过期，不绘制估算曲线';
  else if(telemetry?.cell===false||telemetry?.source==='vddh_rail'||telemetry?.source==='rail')msg='供电轨电压不用于电芯估算曲线';
  else if(state.unit==='volt')msg='当前为仅显示检测电压';
  curve.innerHTML='<g font-size="10" fill="#69748a"><text x="12" y="80">'+html(msg)+'</text></g>';
  if(hint)hint.textContent=msg+'。';
  return;
 }
 const values=state.unit==='custom'?state.curve:curveV;
 const base=telemetry.calibratedMillivolts??mv;
 const pctValue=curvePercent(base);
 const x=v=>28+Math.max(0,Math.min(1,(v-3100)/1250))*282,y=p=>126-p*1.04;
 const pts=values.map((val,i)=>[x(val),y(curveP[i])]);
 curve.innerHTML=`<g font-size="10" fill="#69748a">${[0,50,100].map(p=>`<path d="M28 ${y(p)}H313" stroke="#e4e7ee"/><text y="${y(p)+3}" x="3">${p}</text>`).join('')}
 <text x="28" y="145">3.1 V</text><text x="277" y="145">4.35 V</text></g><polyline points="${pts.join(' ')}" fill="none" stroke="#d22f71" stroke-width="2.5"/>
 ${pts.map(([a,b])=>`<circle r="3" cx="${a}" cy="${b}" fill="white" stroke="#d22f71" stroke-width="1.5"/>`).join('')}
 <path d="M${x(base)} 126V${y(pctValue)}" stroke="#13976d" stroke-dasharray="3 3"/><circle r="5" fill="#13976d" cx="${x(base)}" cy="${y(pctValue)}"/>`;
 if(hint)hint.textContent='曲线与显示方式仅保存在本地；仅对有效且未过期的电芯样本绘制估算。';
}

// @replace energy
function energy(){
 return `<div class="panel block" style="margin-bottom:16px"><h2>连接偏好</h2>
 <div class="grid hint">${field('接入 USB 时',select('route',[['auto','有数据优先有线，只有供电继续无线'],['charge','只充电，继续使用无线'],['manage','进入维护，暂停游戏']],state.route,'连接偏好'))}
 ${field('无操作时进入深睡眠',select('sleep',sleepOptions(),state.sleep,'休眠时间'))}</div>
 <div class="hint">${note('连接偏好仅作为本地预览保存，v1 本体不保存；休眠时间会写入配置页 deep_sleep_min。')}</div>
 <div class="hint">${note(wiredProtocolNote(),'info')}</div></div>
 <div class="grid"><div class="panel block columns"><div class="spread"><h2>本体电池</h2><span class="line"><span class="chip">${device.connected?'设备遥测':'未连接'}</span>${btn('telemetry','刷新遥测','small','',!device.connected)}</span></div><div id="reading"></div>
 <div id="telemetryNote"></div>
 </div><div class="panel block columns"><h2>估算设置</h2>
 ${field('显示方式',select('unit',[['default','默认 · 七点分段曲线'],['custom','自定义 · 标定电压'],['volt','仅显示检测电压']],state.unit,'显示方式'))}
 <svg id="curve" viewBox="0 0 336 154" aria-label="电压与估算百分比"></svg>
 <p class="sub" id="curveHint"></p>
 <div class="line">${btn('calibrate','编辑自定义曲线','light')+btn('defaultCurve','恢复默认','small')}</div>
 </div></div>`;
}

// @replace command
function command(a){
 if(modal.open){if(a==='cancel')return close();return task?.(a)}
 if(a.startsWith('view-'))return changeView(+a.at(-1));
 if(a.startsWith('fix-')){keyId=a.slice(4);changeView(4);return}
 if(a.startsWith('bind-'))return bind(a.slice(5));
 if(a.startsWith('removeOut-'))return removeOut(Number(a.slice(10)));
 if(a.startsWith('unbind-'))return edit(d=>delete d.boot[a.slice(7)]);
 if(a.startsWith('try-'))return bootPreview(a.slice(4));
 const defaultKey=()=>bind(defaults[modeOf(activeKey())][actions.indexOf(activeKey().action)]||'禁用');
 const commands={setBoot,
  new:()=>newDialog(),inspect,list:()=>{releaseAll();showList=!showList;render()},
  wasd:()=>directionSet(['W','S','A','D']),arrows:()=>directionSet(dirs),save:()=>saveDialog(),apply,undo:()=>step(true),redo:()=>step(false),backup,restoreLayout,import:()=>$('#v3file').click(),uf2:generateUF2,advanced:openAdvanced,readDevice:readDeviceToDraft,monitor:toggleRealMonitor,
  telemetry:async()=>{
   if(deviceBusy||!device.connected)return;
   deviceBusy=true;renderConnectionUi();
   try{
    const reading=await refreshTelemetry();
    if(!reading||reading.available===false){linkIssue=reading?.error||'设备未返回遥测';toast('遥测读取失败：'+linkIssue);}
    else{linkIssue=null;toast(device.wireless?'已刷新无线遥测（命令会延长配置模式 60 秒超时）':'遥测已刷新');}
   }finally{deviceBusy=false;render();}
  },
  disable:()=>bind('禁用'),clearBinding:()=>setCombo([]),defaultKey,
  release:()=>{releaseAll();if(view===3)render()},clearTest:()=>{clearTest();render()},
  calibrate:customizeCurve,defaultCurve:()=>confirmBox('恢复默认曲线','自定义标定点将被清除。','恢复',()=>{edit(()=>{state.curve=curveV.slice();state.unit='default'})}),
  shell:()=>keyClick('shell'),add:addKey,remove,
  sample:()=>{const keys=board.keys.filter(k=>k.gpio);held.clear();if(keys.length)held.add(keys[++sampleIdx%keys.length].id);render()}
 };
 commands[a]?.();
}

// @append
let device=new V3Device();
let deviceInfo=null;
let telemetry=null;
let telemetryTimer=null;
let pselResetMask=0n;
let deviceBusy=false;
let realMonitor={active:false,report:null,error:null};
let linkIssue=null;

function rawBinding(m,id,data=draft){return normalizeOutputs(data?.maps?.[m]?.[id]);}
function transformedList(list,opts=state){return normalizeOutputs(list).map(v=>transformed(v,opts));}
function outputList(k){if(state.lock&&k.action.startsWith('F'))return ['锁定'];return transformedList(rawBinding(modeOf(k),k.id),state);}
function setCombo(values){
 const k=activeKey(),m=modeOf(k),next=normalizeOutputs(values);
 edit(p=>{if(!p.maps[m])p.maps[m]={};p.maps[m][k.id]=next;});
}
function removeOut(index){
 const k=activeKey(),m=modeOf(k),list=rawBinding(m,k.id);
 if(!Number.isInteger(index)||index<0||index>=list.length)return;
 setCombo(list.filter((_,i)=>i!==index));
}
function deviceCompatIssues(conv){
 if(!device.connected||!(wiredDevicePid()===0x5284||device.info?.[0]===1&&device.info[1]===0))return [];
 const c=conv||convertDraftToProfile(draft,state,pselResetMask);
 if(c.usbMode==='xinput'||c.requiresExtension)return [device.wireless?'请先升级键盘固件，再应用 XInput、组合键或重复映射。':'请先升级本体固件，再应用 XInput、组合键或重复映射。'];
 return [];
}
function stockCuts(){return draft?.kind==='custom'?(draft.stock?.cuts||[]):(stockBoards[draft?.kind]?.cuts||[]);}
function safeName(name){return String(name||'hitbox').replace(/[^\p{L}\p{N}-]+/gu,'_');}
function is20cmBoard(){const s=draft.board.shell;return s.w===200&&s.h===100&&([18,19].includes(board.keys.length)||String(draft.name||'').toLowerCase().includes('20cm'));}
function usesOldClock(){return Boolean(draft.hardware?.lf_xtal&&is20cmBoard());}
const NICE_NANO_20CM_WARNING='20cm 板常用 nice!nano 0.6.0 引导程序，其 UF2 引导盘的可写范围不包含 0xE9000/0xEA000 配置页，完整配置 UF2 可能被拒绝或写入失败。推荐先刷普通 v2_tx_nrf52840_universal.uf2，再打开本页连接设备用网页写入配置；若仍要生成完整配置 UF2 请确认。';
function saveBlob(blob,name){const url=URL.createObjectURL(blob),a=document.createElement('a');a.href=url;a.download=name;a.click();setTimeout(()=>URL.revokeObjectURL(url),1500);}
function formatTime(ts){if(!ts)return '—';try{return new Date(ts).toLocaleString('zh-CN',{hour12:false})}catch{return String(ts)}}
function deviceDisplayName(){return device.hid.device?.productName||'Hitbox 配置接口';}
function firmwareVersion(){const i=deviceInfo||device.info;return i?[...i.slice(0,3)].join('.'):'—';}
function generationOf(info=deviceInfo){if(!info)return 0;return new DataView(info.buffer,info.byteOffset,info.byteLength).getUint32(6,true);}
function updatePselMask(info){if(!info||info.length<33){pselResetMask=0n;return;}let m=0n;for(let i=0;i<8;i++)m|=BigInt(info[25+i])<<(8n*BigInt(i));pselResetMask=m;}
function stableJson(value){
 if(value===undefined)return 'null';
 if(value===null||typeof value!=='object')return JSON.stringify(value);
 if(Array.isArray(value))return '['+value.map(stableJson).join(',')+']';
 return '{'+Object.keys(value).sort().filter(k=>value[k]!==undefined).map(k=>JSON.stringify(k)+':'+stableJson(value[k])).join(',')+'}';
}
function sameData(a,b){return stableJson(a)===stableJson(b);}
function hardwareSide(h){
 const x=copy(h||{});
 if(x.defaults){delete x.defaults.debounce_ms;delete x.defaults.deep_sleep_min;delete x.defaults.usb_mode;}
 return x;
}
function geometrySide(p){
 const x=p||{};
 return {units:x.units,origin:x.origin,cutouts:x.cutouts||[],oled_box:Object.prototype.hasOwnProperty.call(x,'oled_box')?x.oled_box:null};
}
function hardwareDiffRows(a,b){
 const left=hardwareSide(a),right=hardwareSide(b);
 const keys=[...new Set([...Object.keys(left),...Object.keys(right)])].filter(k=>!sameData(left[k],right[k]));
 if(!keys.length)return [];
 if(keys.length===1){const k=keys[0];return [['硬件 · '+k,JSON.stringify(left[k]??null),JSON.stringify(right[k]??null)]];}
 return [['硬件配置',JSON.stringify(Object.fromEntries(keys.map(k=>[k,left[k]??null]))),JSON.stringify(Object.fromEntries(keys.map(k=>[k,right[k]??null])))]];
}
function geometryDiffRows(a,b){
 const left=geometrySide(a),right=geometrySide(b);
 const keys=[...new Set([...Object.keys(left),...Object.keys(right)])].filter(k=>!sameData(left[k],right[k]));
 if(!keys.length)return [];
 const names={units:'单位',origin:'原点',cutouts:'开孔',oled_box:'OLED 区域'};
 if(keys.length===1){const k=keys[0];return [['布局 · '+(names[k]||k),JSON.stringify(left[k]??null),JSON.stringify(right[k]??null)]];}
 return [['布局几何/开孔',JSON.stringify(left),JSON.stringify(right)]];
}
function ensureDefaults(container){
 if(!container.hardware)container.hardware=copy(DEFAULT_HARDWARE);
 if(!container.hardware.defaults)container.hardware.defaults=copy(DEFAULT_HARDWARE.defaults);
 return container.hardware.defaults;
}
function validDebounce(v){return Number.isInteger(v)?Math.max(1,Math.min(10,v)):DEFAULT_HARDWARE.defaults.debounce_ms;}
function validSleep(v){return Number.isInteger(v)?Math.max(0,Math.min(120,v)):DEFAULT_HARDWARE.defaults.deep_sleep_min;}
function syncDraftDefaults(){
 const d=ensureDefaults(draft);
 state.debounce=validDebounce(state.debounce);
 state.sleep=validSleep(state.sleep);
 d.debounce_ms=state.debounce;
 d.deep_sleep_min=state.sleep;
}
function syncStateDefaultsFromLayout(layout,{baseline=false}={}){
 const d=layout?.hardware?.defaults||{};
 if(!baseline && d.usb_mode)state.mode=d.usb_mode==='xinput'?'x':'hid';
 if(Number.isInteger(d.debounce_ms))state.debounce=validDebounce(d.debounce_ms);
 if(Number.isInteger(d.deep_sleep_min))state.sleep=validSleep(d.deep_sleep_min);
 if(baseline&&state.saved){state.saved.debounce=state.debounce;state.saved.sleep=state.sleep;}
}
function defaultDiffRows(a,b){
 const rows=[],da=a?.hardware?.defaults||{},db=b?.hardware?.defaults||{};
 if(da.debounce_ms!==db.debounce_ms)rows.push(['按键消抖',(da.debounce_ms??'—')+' ms',(db.debounce_ms??'—')+' ms']);
 if(da.deep_sleep_min!==db.deep_sleep_min)rows.push(['休眠时间',da.deep_sleep_min?da.deep_sleep_min+' 分钟':'关闭',db.deep_sleep_min?db.deep_sleep_min+' 分钟':'关闭']);
 return rows;
}
function sleepOptions(){
 const list=[0,1,5,10,15,30,60];
 if(!list.includes(state.sleep))list.push(state.sleep);
 return list.sort((a,b)=>a-b).map(n=>[n,n?n+' 分钟':'不自动休眠']);
}
function configIssues(conv){
 const c=conv||convertDraftToProfile(draft,state,pselResetMask),ls=[];
 for(const issue of c.issues)if(!ls.includes(issue))ls.push(issue);
 for(const err of checkBoard()){if(err.missing)continue;if(!ls.includes(err.text))ls.push(err.text);}
 return ls;
}
function setApplied(profile,generation,source){
 const layout=v1ProfileToLayout(profile);
 const usb=profile?.hardware?.defaults?.usb_mode;
 const mode=usb==='xinput'?'x':usb==='hid'?'hid':state.mode;
 applied={layout,options:{...settingsOf(),mode,debounce:profile.hardware.defaults.debounce_ms,sleep:profile.hardware.defaults.deep_sleep_min,lock:false,mix:false,stick:'dpad',psSwap:false},profile:copy(profile),generation:Number(generation)||0,source:source||'read',readAt:Date.now()};
 sync();
}
function wiredDevicePid(){const d=device.hid.device;if(!d)return null;const pid=Number(d.productId);return Number.isFinite(pid)?pid:null;}
function wiredProtocolNotice(){
 if(!device.connected)return null;
 const pid=wiredDevicePid();
 if(pid===0x5287)return {cls:'good',text:'CAFE:5287 无线 XInput 接收器 · 输出固定为 XInput（网页不可更改）；配置与监控经无线转发到键盘。请在键盘 NORMAL 模式下同时按住物理 左+右+上 3 秒激活配置（暂停游戏）；60 秒无新命令或键盘接 USB / 断电重启后退出，退出后新配置生效；写入后先回读校验。不支持重启、擦除或修改配对。测试版近距离功能，无加密。'};
 if(pid===0x5286)return {cls:'good',text:'CAFE:5286 有线连接 · XInput + WebHID · 当前 USB 输出为 XInput。更改 USB 模式后请重新插拔。'};
 if(pid===0x5285)return {cls:'good',text:'CAFE:5285 有线连接 · HID + WebHID · 当前 USB 输出为 Generic HID（方向帽 + Button 1–19）。更改 USB 模式后请重新插拔。'};
 if(pid===0x5284)return {cls:'warn',text:'CAFE:5284 旧版连接 · 配置仍可读取，但仅支持原有 HID 单输出映射；XInput、组合键、解除输出或重复映射需新版固件（CAFE:5285 HID / 5286 XInput）。'};
 return {cls:'warn',text:'已连接（型号未识别）· 配置可读取；XInput 与 HID 模式需新版固件（CAFE:5285/5286）。'};
}
function wiredProtocolNote(){
 const pid=device.connected?wiredDevicePid():null;
 if(pid===0x5287)return '已连接 CAFE:5287 无线 XInput 接收器（测试版，无加密）：接收器输出固定为 XInput，不受键盘 usb_mode 影响；配置、遥测与按键监控经无线转发到键盘。键盘无需接 USB：在 NORMAL 模式下同时按住物理 左+右+上 3 秒激活配置（暂停游戏），60 秒无新命令或键盘接 USB / 断电重启后退出，退出后新配置生效；写入后先回读校验。不支持重启、擦除或修改配对。';
 if(pid===0x5284)return '当前连接 CAFE:5284 旧版固件：配置仍可读取，但只支持原有 HID 单输出映射；XInput、组合键、解除输出或重复映射需新版固件（CAFE:5285 HID / 5286 XInput）。';
 if(pid===0x5286)return '已连接 XInput 手柄，可同时使用网页配置。';
 if(pid===0x5285)return '已连接 Generic HID 手柄。切换到 XInput 后请重新插拔 USB。';
 return '本体支持 XInput 和 Generic HID。切换协议后请重新插拔 USB。';
}
function renderConnectionUi(){
 const pid=device.connected?wiredDevicePid():null;
 const protocol=pid===0x5287?' · 无线 XInput 接收器 + WebHID':pid===0x5286?' · XInput + WebHID':pid===0x5285?' · HID + WebHID':pid===0x5284?' · 旧版 WebHID':'';
 const el=$('#connStatus');if(el)el.textContent=device.connected?`已连接 · ${deviceDisplayName()} · 固件 ${firmwareVersion()}${protocol}`:(applied?`未连接 · 上次设备确认 ${formatTime(applied.readAt)}`:'设备未连接');
 const b=$('#connectBtn');if(b){b.textContent=device.connected?'断开连接':'连接设备';b.disabled=deviceBusy;}
 const notice=$('#wiredNotice');
 if(notice){
  const info=linkIssue?{cls:'warn',text:linkIssue}:wiredProtocolNotice();
  if(info){notice.hidden=false;notice.className='wiredNotice '+info.cls;notice.textContent=info.text;}
  else{notice.hidden=true;notice.className='wiredNotice';notice.textContent='';}
 }
}
function setModalBusy(on){$$('#modal button').forEach(b=>{b.disabled=on});}
function showIssuesDialog(title,issues){
 dialog(title,`<h3>当前配置不能写入或导出为 v1 设备格式</h3>`+note(issues.map(x=>html(x)).join('<br>'),'warn'),btn('cancel','关闭'),()=>{});
}
async function refreshTelemetry(){if(!device.connected){telemetry=null;return null;}telemetry=await device.readTelemetry();return telemetry;}
function stopTelemetryPolling(){if(telemetryTimer){clearInterval(telemetryTimer);telemetryTimer=null;}}
function startTelemetryPolling(){
 stopTelemetryPolling();
 if(device.wireless)return;
 telemetryTimer=setInterval(async()=>{
  if(!device.connected||deviceBusy)return;
  try{
   const next=await device.readTelemetry();
   if(!device.connected)return;
   telemetry=next;renderEnergy();
  }catch(error){
   if(!device.connected)return;
   telemetry={...(telemetry||{}),available:false,error:error.message||String(error)};
   renderEnergy();
  }
 },5000);
}
function curvePercent(v){const values=state.unit==='custom'?state.curve:curveV;if(v<=values[0])return 0;for(let i=1;i<values.length;i++)if(v<=values[i])return Math.floor(curveP[i-1]+(v-values[i-1])*(curveP[i]-curveP[i-1])/(values[i]-values[i-1]));return 100;}
async function toggleConnection(){
 if(deviceBusy)return;
 if(device.connected){
  deviceBusy=true;renderConnectionUi();
  const wasWireless=device.wireless;
  try{await device.disconnect();}finally{deviceBusy=false;stopTelemetryPolling();deviceInfo=null;telemetry=null;pselResetMask=0n;realMonitor.active=false;realMonitor.report=null;linkIssue=null;render();
   if(wasWireless)toast('已断开无线配置会话；60 秒无新命令或键盘接 USB / 断电重启后退出配置模式并生效');}
  return;
 }
 deviceBusy=true;linkIssue=null;renderConnectionUi();
 try{
  const info=await device.connect();
  if(!info){toast('已取消选择设备');return;}
  linkIssue=null;deviceInfo=info;updatePselMask(info);
  if(info[5]){
   try{
    const payload=await device.readConfig();deviceInfo=device.info;updatePselMask(deviceInfo);
    const profile=decodeProfile(payload);
    const validation=validateProfile(profile,pselResetMask);
    if(validation.length)throw Error(validation.map(e=>e.path+' '+e.message).join('; '));
    setApplied(profile,generationOf(deviceInfo),'read');
    toast('已连接并读取设备当前配置（编辑稿保持不变）');
   }catch(error){
    applied=null;sync();
    toast('已连接，但读取配置失败：'+(error.message||String(error))+'；上次生效记录已失效');
   }
  }else{applied=null;sync();toast('已连接，设备尚未配置');}
  await refreshTelemetry();
  if(device.wireless)stopTelemetryPolling();else startTelemetryPolling();
 }catch(error){if(device.connected){applied=null;sync();}linkIssue=error.message||String(error);toast(linkIssue);deviceInfo=null;telemetry=null;stopTelemetryPolling();}
 finally{deviceBusy=false;render();}
}
async function readDeviceToDraft(){
 if(deviceBusy)return;
 if(!device.connected){toast('请先连接设备');return;}
 deviceBusy=true;renderConnectionUi();
 try{
  const info=await device.refresh();deviceInfo=info;updatePselMask(info);
  if(!info[5])throw Error('设备尚未配置');
  const payload=await device.readConfig();deviceInfo=device.info;updatePselMask(deviceInfo);
  const profile=decodeProfile(payload);
  const validation=validateProfile(profile,pselResetMask);
  if(validation.length)throw Error(validation.map(e=>e.path+' '+e.message).join('; '));
  setApplied(profile,generationOf(deviceInfo),'read');
  linkIssue=null;
  if(adoptLayout(v1ProfileToLayout(profile),'设备配置'))toast('已读取设备配置到编辑稿');
 }catch(error){if(device.connected){applied=null;sync();}linkIssue=error.message||String(error);toast(linkIssue);}
 finally{deviceBusy=false;render();}
}
function adoptLayout(layout,source,quiet=false){
 if(!quiet&&layoutChanged()&&dirty()&&!confirm('当前修改尚未保存，确定用'+source+'替换编辑稿？'))return false;
 assignDraft(copy(layout));
 syncStateDefaultsFromLayout(layout);
 syncDraftDefaults();
 keyId=(board.keys.find(k=>k.action==='A1')||board.keys[0])?.id||'';
 undo=[];redo=[];clearTest();searchTerm='';sync();render();
 return true;
}
function generateUF2(){
 const conv=convertDraftToProfile(draft,state,pselResetMask),issues=configIssues(conv);
 if(issues.length)return showIssuesDialog('无法生成离线 UF2',issues);
 if(usesOldClock()&&!confirm('此 20cm 配置使用外部晶振。已确认板上装有 32.768 kHz 晶振？'))return;
 if(is20cmBoard()&&!confirm(NICE_NANO_20CM_WARNING))return;
 try{
  const app=globalThis.__hitboxBin;
  if(!app)throw Error('未找到内置 Universal TX BIN');
  const bytes=completeUF2(app,conv.hw,conv.layoutBytes);
  saveBlob(new Blob([bytes],{type:'application/octet-stream'}),safeName(draft.name)+'_configured.uf2');
  toast('完整离线 UF2 已生成（应用区 + 配置 Slot A）');
 }catch(error){toast(error.message||String(error));}
}
function openAdvanced(){
 const b64=globalThis.__hitboxAdvancedHtmlB64;
 if(!b64){window.open('hitbox-advanced-configurator-offline.html','_blank');return;}
 try{
  const bytes=Uint8Array.from(atob(b64),c=>c.charCodeAt(0));
  const html=new TextDecoder().decode(bytes);
  const url=URL.createObjectURL(new Blob([html],{type:'text/html'}));
  const win=window.open(url,'_blank');
  setTimeout(()=>URL.revokeObjectURL(url),60000);
  if(!win)toast('浏览器阻止了新窗口，请允许弹出窗口后重试');
 }catch(error){toast('无法打开高级配置器：'+(error.message||String(error)));}
}
async function importProfileFile(file){
 try{
  const parsed=JSON.parse(await file.text());
  if(parsed?.schema!=='hitbox-profile/v1')throw Error('仅支持 hitbox-profile/v1 JSON');
  const errors=validateProfile(parsed);
  if(errors.length)throw Error(errors.map(e=>e.path+' '+e.message).join('; '));
  if(adoptLayout(v1ProfileToLayout(parsed),'导入的配置'))toast('已导入 '+parsed.meta.name);
 }catch(error){showIssuesDialog('导入失败',[error.message||String(error)]);}
}
function realMonitorText(){
 if(!device.connected)return '连接设备后可开启真机输入监测（只读，使用设备当前已生效配置）。';
 if(realMonitor.error)return '真机监测错误：'+html(realMonitor.error);
 if(!realMonitor.active)return '真机监测未开启。';
 if(!realMonitor.report)return '真机监测启动中…';
 const r=realMonitor.report;
 const pressed=actions.filter((_,i)=>r.keys&(1<<i));
 const appliedKeys=applied?.layout?.board?.keys||[];
 const physical=appliedKeys.filter(k=>{const idx=actions.indexOf(k.action);return idx>=0&&(r.keys&(1<<idx));}).map(k=>labelOf(k)+'('+k.id+')');
 const p0=(r.p0>>>0).toString(16).padStart(8,'0'),p1=(r.p1>>>0).toString(16).padStart(4,'0');
 const battery=telemetry&&telemetry.version>=1
  ? (!device.connected||telemetry.available===false||telemetry.valid===false||telemetry.fresh===false||telemetry.cell===false||telemetry.estimateValid===false||telemetry.percent===null?'不可估算':'约 '+telemetry.percent+'%')
  : r.battery+'%';
 return `真机 · 原始 P0 ${html(p0)} · P1 ${html(p1)} · 当前动作 ${html(pressed.join(' + ')||'无')}${physical.length?' · 设备键 '+html(physical.join(' / ')):''} · 选择器 ${html(['普通','特殊','锁定','未定'][r.selector]||String(r.selector))} · 电量 ${html(battery)}`;
}
function handleRealReport(report,error,stopped){
 if(error){realMonitor.active=false;realMonitor.report=null;realMonitor.error=error.message||String(error);}
 else if(stopped){realMonitor.active=false;realMonitor.report=null;realMonitor.error=null;}
 else if(report){realMonitor.report=report;realMonitor.error=null;if(telemetry&&telemetry.version===0&&telemetry.percent!==report.battery){telemetry.percent=report.battery;renderEnergy();}}
 updateRealUi();
}
function updateRealUi(){
 const text=realMonitorText();
 $$('#realInfo').forEach(el=>{el.innerHTML=text;});
 if(!$('#viewer')?.hidden){
  $$('#page .pins button[data-pin]').forEach(btn=>{
   const p=btn.dataset.pin,bit=Number(p.slice(3));
   if(realMonitor.active&&realMonitor.report){
    const low=(p.startsWith('P0.')?((realMonitor.report.p0>>>bit)&1):((realMonitor.report.p1>>>bit)&1))===0;
    btn.classList.toggle('on',low);
   }
  });
 }
 const consistent=!fromDevice().length;
 $$('#board .key').forEach(el=>{
  if(!realMonitor.active||!realMonitor.report||!consistent||!applied?.layout){el.classList.remove('real-down');return;}
  const k=applied.layout.board.keys.find(x=>x.id===el.dataset.id);
  const idx=k?actions.indexOf(k.action):-1;
  el.classList.toggle('real-down',idx>=0&&Boolean(realMonitor.report.keys&(1<<idx)));
 });
}
async function toggleRealMonitor(){
 if(deviceBusy)return;
 if(realMonitor.active){await device.stopMonitor();realMonitor.active=false;realMonitor.report=null;render();return;}
 if(!device.connected){toast('请先连接设备');return;}
 deviceBusy=true;renderConnectionUi();
 realMonitor.active=true;realMonitor.report=null;realMonitor.error=null;
 try{await device.startMonitor(handleRealReport);render();}
 catch(error){realMonitor.active=false;realMonitor.error=error.message||String(error);toast(realMonitor.error);render();}
 finally{deviceBusy=false;renderConnectionUi();}
}
function updateConnectionStatic(){
 renderConnectionUi();
}
$('#connectBtn')?.addEventListener('click',toggleConnection);
document.addEventListener('change',e=>{
 if(e.target?.classList?.contains('combo-out'))return setCombo($$('.combo-out:checked').map(x=>x.value));
});
$('#v3file')?.addEventListener('change',async e=>{
 const file=e.target.files?.[0];if(file)await importProfileFile(file);e.target.value='';
});
navigator.hid?.addEventListener('disconnect',async e=>{
 if(device.hid.device&&e.device===device.hid.device){
  await device.disconnect();
  stopTelemetryPolling();deviceInfo=null;telemetry=null;realMonitor.active=false;realMonitor.report=null;
  toast('设备已断开');render();
 }
});
if(applied?.layout&&applied.profile){
 // Keep the last confirmed device snapshot self-consistent after reload.
 if(!applied.options)applied.options={...settingsOf(),mode:state.mode};
}
if(!state.defaultsV2){
 const savedDeb=state.saved?.debounce,savedSleep=state.saved?.sleep;
 if(state.saved){
  const savedDefaults=ensureDefaults(library[idx]||draft);
  if(Number.isInteger(savedDeb))savedDefaults.debounce_ms=validDebounce(savedDeb);
  if(Number.isInteger(savedSleep))savedDefaults.deep_sleep_min=validSleep(savedSleep);
 }
 for(const entry of library)ensureDefaults(entry);
 syncDraftDefaults();
 state.defaultsV2=true;
 sync();
}
