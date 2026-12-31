// Generates web/v3/ui.mjs, web/v3/index.html and web/v3/v3.css from the
// approved prototype at .review-input/Hitbox-PLAN.html plus web/v3/overrides.js.
// The prototype/review directory is intentionally never committed; generated
// files are committed so packaging/CI does not depend on .review-input.
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const repo = path.resolve(here, '../..');
const prototypePath = path.join(repo, '.review-input/Hitbox-PLAN.html');
const source = fs.readFileSync(prototypePath, 'utf8');

function fail(message) {
  throw new Error(`prototype conversion failed: ${message}`);
}
function replaceOnce(text, search, replacement) {
  const index = text.indexOf(search);
  if (index < 0) fail(`missing snippet: ${search.slice(0, 90)}`);
  if (text.indexOf(search, index + search.length) >= 0)
    fail(`ambiguous snippet: ${search.slice(0, 90)}`);
  return text.slice(0, index) + replacement + text.slice(index + search.length);
}
function replaceRegexOnce(text, regex, replacement, label) {
  if (!regex.test(text)) fail(`missing regex: ${label || regex}`);
  regex.lastIndex = 0;
  const matches = text.match(new RegExp(regex.source, regex.flags.includes('g') ? regex.flags : regex.flags + 'g'));
  if (matches && matches.length !== 1) fail(`ambiguous regex ${label || regex}: ${matches.length}`);
  regex.lastIndex = 0;
  return text.replace(regex, replacement);
}
function replaceFunction(text, name, code) {
  const regex = new RegExp(`^function ${name}\\([^\\n]*\\)\\{[\\s\\S]*?^\\}\\n`, 'm');
  if (!regex.test(text)) fail(`function ${name} not found`);
  const matches = text.match(new RegExp(regex.source, 'gm'));
  if (matches.length !== 1) fail(`function ${name} matched ${matches.length} times`);
  return text.replace(regex, code.trimEnd() + '\n');
}

const styleMatch = source.match(/<style>([\s\S]*?)<\/style>/);
const bodyMatch = source.match(/<body>([\s\S]*?)<script>/);
const scriptMatch = source.match(/<script>([\s\S]*?)<\/script>/);
if (!styleMatch || !bodyMatch || !scriptMatch) fail('head/body/script extraction');
let css = styleMatch[1];
let markup = bodyMatch[1];
let js = scriptMatch[1];

// ---- HTML productization -------------------------------------------------
markup = replaceOnce(
  markup,
  `<div class="barright"><span class="status">离线原型 · 无真实写入</span>
  <select id="connection" aria-label="模拟设备连接">
  <option value="usb">模拟 · USB 有线</option><option value="rf">模拟 · 2.4 GHz</option>
  <option value="old">初版 · USB 配置</option><option value="oldrf">初版 · 接收器 HID</option><option value="offline">离线编辑</option></select>
 </div>`,
  `<div class="barright"><span class="status" id="connStatus">设备未连接</span>
  <button id="connectBtn" class="primary" type="button">连接设备</button>
 </div>`,
);
markup = replaceOnce(
  markup,
  `<button data-do="new">新加布局配置</button><button data-do="backup">导出当前配置</button><button data-do="restoreLayout">恢复原始布局</button><button id="reset" class="danger">重置演示</button>`,
  `<button data-do="new">新加布局配置</button><button data-do="readDevice">从设备读取配置</button><button data-do="import">导入配置 JSON</button><button data-do="backup">导出配置 JSON</button><button data-do="uf2">生成离线 UF2</button><button data-do="restoreLayout">恢复原始布局</button><button data-do="advanced">打开高级配置器（兼容）</button><button id="reset" class="danger">清除本地数据</button>`,
);
markup = replaceOnce(
  markup,
  `<footer class="row"><span>Hitbox nRF52840 · 本地交互原型，不连接真实设备</span><span id="store"></span></footer>`,
  `<footer class="row"><span>Hitbox nRF52840 · 离线配置器 v3 · 通过 WebHID 连接真实设备（TX 直连可选 XInput + WebHID CAFE:5286 / HID + WebHID CAFE:5285，写入后重新插拔生效；无线 XInput 接收器 CAFE:5287 输出固定为 XInput，配置经无线转发，需键盘 NORMAL 下物理 左+右+上 3 秒激活，退出配置模式后生效）</span><span id="store"></span></footer>`,
);
markup = replaceOnce(
  markup,
  `<div class="wrap"><main id="page"></main>`,
  `<div class="wrap"><div id="wiredNotice" class="wiredNotice" role="status" hidden></div><main id="page"></main>`,
);
markup = replaceOnce(
  markup,
  `<dialog id="modal" aria-labelledby="dialogName"></dialog><div id="toast" role="status" hidden></div>`,
  `<dialog id="modal" aria-labelledby="dialogName"></dialog><div id="toast" role="status" hidden></div>
<input id="v3file" type="file" accept=".json,application/json" hidden>`,
);

css += `
#connStatus{overflow:hidden;text-overflow:ellipsis;white-space:nowrap;max-width:min(46vw,520px)}
#connectBtn{font-size:13px;min-height:33px;padding:5px 12px}
#page .key.real-down .face{fill:#8ff2c4;stroke:#40c98e}
#realInfo{min-height:18px;overflow-wrap:anywhere}
.wiredNotice{margin-bottom:14px;padding:11px 14px;border:1px solid #9bd7bd;border-radius:6px;background:#eaf8f1;color:#11623f;font-size:14px;font-weight:600;line-height:1.55}
.wiredNotice.warn{border-color:#f1cd8b;background:#fff6e5;color:#8a4d00}
.comboBox{margin:10px 0;padding:10px;border:1px solid var(--line);border-radius:6px;background:var(--soft)}
.comboGrid{display:grid;grid-template-columns:repeat(auto-fill,minmax(150px,1fr));gap:4px 10px;max-height:210px;overflow:auto;margin-top:7px}
.combo-item{font-size:13px;line-height:1.35}
.comboChips{display:flex;flex-wrap:wrap;gap:6px;margin-top:8px}
.combo-chip{display:inline-flex;align-items:center;gap:4px;padding:3px 4px 3px 8px;border:1px solid var(--line);border-radius:999px;background:#fff;font-size:12px}
.combo-chip button{border:0;background:transparent;color:var(--danger);cursor:pointer;font-size:15px;line-height:1;padding:0 4px}
@media(max-width:800px){#connStatus{display:block;max-width:38vw;font-size:12px}}
`;

// ---- JavaScript productization ------------------------------------------
const overrides = fs.readFileSync(path.join(here, 'overrides.js'), 'utf8');
const blocks = [];
const marker = /^\/\/ @(replace|append)(?: (\w+))?\n/gm;
let match;
while ((match = marker.exec(overrides))) {
  const kind = match[1];
  const name = match[2] || '';
  const start = marker.lastIndex;
  const next = overrides.slice(start).search(/^\/\/ @(?:replace|append)/m);
  const end = next < 0 ? overrides.length : start + next;
  blocks.push({ kind, name, code: overrides.slice(start, end).trimEnd() });
}
const replaces = blocks.filter((b) => b.kind === 'replace');
const append = blocks.filter((b) => b.kind === 'append').map((b) => b.code).join('\n\n');

js = `import { actions, gpioName, validateProfile, decodeProfile } from '../schema.mjs';
import { completeUF2 } from '../uf2_pack.mjs';
import { modes, defaults, outputs, previewModes, dirs, dirLabels, hid, xinput, km, keyboard, HID_MAPPING_VERSION, migrateV3State, normalizeOutputs, usbModeForMode, usbModeLabel } from './tables.mjs';
import { v1ProfileToLayout, convertDraftToProfile, DEFAULT_HARDWARE, profileSummary } from './compat.mjs';
import { V3Device, registerTelemetryProvider } from './transport.mjs';
` + js;

// Official presets supplied by packaging override the embedded reference copies.
js = replaceOnce(js, 'const boardData={', 'let boardData={');
js = replaceOnce(js, '\nconst micro={', '\nlet micro={');
js = replaceRegexOnce(
  js,
  /^const proKeys=\[.*\];\n/m,
  (m) =>
    m +
    `if(globalThis.__hitboxPresets?.['20cm_nrf.json'])boardData=copy(globalThis.__hitboxPresets['20cm_nrf.json']);
if(globalThis.__hitboxPresets?.['promicro_17key.json'])micro=copy(globalThis.__hitboxPresets['promicro_17key.json']);
`,
  'official presets injection',
);

// Shared tables now live in ./tables.mjs (single source of truth for compat/UI).
js = replaceRegexOnce(js, /^const actions=\[.*\];\n/m, '', 'actions table');
js = replaceRegexOnce(js, /^const dirs=\[.*\];\n/m, '', 'dirs table');
js = replaceRegexOnce(js, /^const hid=.*\n/m, '', 'hid table');
js = replaceRegexOnce(js, /^const xinput=\[.*\];\n/m, '', 'xinput table');
js = replaceRegexOnce(js, /^const km=\[.*\];\n/m, '', 'km table');
js = replaceRegexOnce(js, /^const keyboard=\[.*\];\n/m, '', 'keyboard table');
js = replaceRegexOnce(js, /^const byId=\(keys,id\)=>keys\.find\(k=>k\.id===id\);\n/m, 'const byId=(keys,id)=>keys.find(k=>k.id===id);\n', 'byId keep');
js = replaceRegexOnce(
  js,
  /^const modes=\{.*\};\nconst ps=\[.*\];\nconst sw=\[.*\];\nconst defaults=\{.*\};\nconst outputs=.*\nconst previewModes=\[.*\];\n/m,
  '// modes/defaults/outputs/previewModes are imported from ./tables.mjs.\n',
  'mode tables block',
);

// Official preset stock definitions and hardware-aware restoration.
js = replaceRegexOnce(
  js,
  /^const stockBoards=\{[\s\S]*?^\};\n/m,
  `const stockBoards={
 twenty:{name:'20cm',w:200,h:100,r:3,keys:v1ProfileToLayout(boardData).board.keys,cuts:boardData.layout.cutouts||[],profile:boardData},
 pro:{name:'天刃星 Pro',w:300,h:200,r:6,keys:copy(proKeys),cuts:[],profile:null},
 micro:{name:'ProMicro 圆键版',w:301,h:201,r:6,keys:v1ProfileToLayout(micro).board.keys,cuts:[...(micro.layout.cutouts||[]),...(micro.layout.oled_box?[{...micro.layout.oled_box,label:'OLED'}]:[])],profile:micro}
};
`,
  'stockBoards',
);

js = replaceOnce(
  js,
  "const page=$('#page'), modal=$('#modal'), storageKey='hitbox.review.layout.03';",
  "const page=$('#page'), modal=$('#modal'), storageKey='hitbox.configurator.v3.state';",
);
js = replaceOnce(
  js,
  "let connection='usb',sample='cell',mv=3850,held=new Set(),tested=new Set(),log=[],timer,task=null;",
  "let connection='offline',sample='cell',mv=3850,held=new Set(),tested=new Set(),log=[],timer,task=null;",
);
js = replaceOnce(
  js,
  "let state=initial(),noStore=false;\ntry{const x=JSON.parse(localStorage.getItem(storageKey));if(x?.library?.[x.idx]?.board&&x?.draft?.send&&x.draft?.board?.keys?.length)state=x}catch{noStore=true}",
  `let state=initial(),noStore=false;
try{const x=JSON.parse(localStorage.getItem(storageKey));if(x?.library?.[x.idx]?.board&&x?.draft?.send&&x.draft?.board?.keys?.length){const migrated=migrateV3State(x);state=x;if(migrated){try{localStorage.setItem(storageKey,JSON.stringify(x))}catch{noStore=true}}}}catch{noStore=true}`,
);
js = replaceOnce(
  js,
  "let mapping=hw?k.gpio||'未接':output(k).replace('Button ','B').replace('十字键 ','');",
  "let mapping=hw?k.gpio||'未接':output(k).replaceAll('Button ','B').replaceAll('十字键 ','').replaceAll('方向帽 ','');",
);
js = replaceOnce(
  js,
  "const code=k=>draft.maps[modeOf(k)][k.id]||'禁用';",
  "const code=k=>{const list=normalizeOutputs(draft.maps[modeOf(k)]?.[k.id]);return list.join(' + ')||'禁用';};",
);
js = replaceOnce(
  js,
  'if(!applied?.layout)applied=snapshot();',
  'if(!applied?.layout)applied=null;',
);
js = replaceOnce(
  js,
  'const fromDevice=()=>changes(applied,snapshot());',
  `const fromDevice=()=>{if(!applied?.layout)return [];const rows=layoutRows(applied.layout,draft,applied.options,state),prefs=[];
 const appliedUsb=applied?.profile?.hardware?.defaults?.usb_mode||(applied?.options?.mode==='x'?'xinput':'hid');
 const currentUsb=usbModeForMode(state.mode);
 if(appliedUsb!==currentUsb)prefs.push(['USB 模式',usbModeLabel(appliedUsb),usbModeLabel(currentUsb)]);
 if(applied.options?.debounce!==state.debounce)prefs.push(['按键消抖',valueName('debounce',applied.options?.debounce),valueName('debounce',state.debounce)]);
 if(applied.options?.sleep!==state.sleep)prefs.push(['休眠时间',valueName('sleep',applied.options?.sleep),valueName('sleep',state.sleep)]);
 return [...prefs,...rows];};`,
);

// Copy/productization strings kept from prototype interactions.
js = replaceOnce(
  js,
  "正在预览 '+modes[m]+' 键位，可保存到本地。此模式不能应用到模拟设备。",
  "正在预览 '+modes[m]+' 键位（仅预览），仅保存在本地，不能写入 v1 设备或生成 UF2。",
);
js = replaceOnce(js, "toast('已载入「'+draft.name+'」供编辑，模拟设备未改变。');", "toast('已载入「'+draft.name+'」供编辑，设备配置未改变。');");
js = replaceOnce(js, "将载入目标板的外壳、按键、接线与映射。模拟设备保持原样。", "将载入目标板的外壳、按键、接线与映射。设备配置未改变。");
js = replaceOnce(js, "已保存到本地。模拟设备未改变。", "已保存到本地。设备配置未改变。");
js = replaceOnce(js, 'hw?stockBoards[draft.kind].cuts.map', 'hw?stockCuts().map');
js = replaceOnce(js, '${draft.kind==="twenty"?"20":draft.kind==="pro"?"PRO":"17"}', '${draft.kind==="twenty"?"20":draft.kind==="pro"?"PRO":draft.kind==="micro"?"17":"自定义"}');
js = replaceOnce(
  js,
  "const debounce=select('debounce',[0,1,2,3,4,5,6,7,8,9,10,15,20].map(n=>[n,n+' ms']),state.debounce,'按键消抖');",
  "const debounce=select('debounce',[1,2,3,4,5,6,7,8,9,10].map(n=>[n,n+' ms']),state.debounce,'按键消抖');",
);
js = replaceOnce(
  js,
  '赛事锁会屏蔽功能键，应用后只能通过本体 USB 解锁。消抖时间仅作设置预览。',
  '赛事锁为预览设置，v1 配置无法写入；消抖时间会写入配置页（1–10 ms）。',
);
// Replace functions and append productized device layer.
for (const block of replaces) js = replaceFunction(js, block.name, block.code);

js = replaceOnce(
  js,
  " $('#dock').innerHTML=dock();\n filterPins();renderEnergy();",
  " $('#dock').innerHTML=dock();\n renderConnectionUi();filterPins();renderEnergy();",
);

js = replaceOnce(
  js,
  "$('#connection').onchange=e=>{connection=e.target.value;held.clear();render();toast('已切换模拟场景。草稿保持不变。')};\n",
  '',
);
js = replaceOnce(
  js,
  `$('#reset').onclick=()=>confirmBox('重置本地演示','仅清空本原型的配置、草稿与装机设计，保留正式配置器和真实设备的数据。','重置',()=>{
 try{localStorage.removeItem(storageKey)}catch{} location.reload();
},'danger');`,
  `$('#reset').onclick=()=>confirmBox('清除本地配置器数据','仅清除本页保存的 v3 布局库、草稿、通用设置和上次设备确认记录；不会擦除或改写设备配置，也不会修改高级配置器的本地数据。','清除',()=>{
 try{localStorage.removeItem(storageKey)}catch{} location.reload();
},'danger');`,
);

const renderCall = '\nrender();\n';
const lastCall = js.lastIndexOf(renderCall);
if (lastCall < 0) fail('final render() not found');
js = js.slice(0, lastCall) + '\n' + append + '\n' + js.slice(lastCall);

// New HTML template referencing the generated CSS/JS; package_web.mjs inlines both.
const indexHtml = `<!doctype html>
<html lang="zh-CN"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Hitbox nRF · 控制器设置</title>
<link rel="stylesheet" href="v3.css">
</head><body>${markup}<script type="module" src="ui.mjs"></script></body></html>
`;

fs.writeFileSync(path.join(here, 'v3.css'), css.trimStart());
fs.writeFileSync(path.join(here, 'index.html'), indexHtml);
fs.writeFileSync(path.join(here, 'ui.mjs'), js);
console.log(`generated web/v3/ui.mjs (${js.length} bytes), index.html and v3.css from prototype`);
