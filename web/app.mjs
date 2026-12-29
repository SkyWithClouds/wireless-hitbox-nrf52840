import {
  validateProfile,
  encodeHardware,
  layoutMetadata,
  decodeProfile,
  actions,
  layers,
  gpioName,
} from './schema.mjs';
import { checkUniversalBin, completeUF2 } from './uf2_pack.mjs';
import { renderBoard } from './svg_view.mjs';
import { HitboxHID } from './webhid.mjs';

const $ = (s) => document.querySelector(s),
  $$ = (s) => [...document.querySelectorAll(s)];
const clone = (x) => structuredClone(x),
  hid = new HitboxHID();
let profile = null,
  selected = -1,
  monitoring = false,
  pressed = 0,
  capturing = false,
  bundledBin = globalThis.__hitboxBin || null,
  lastRaw = null,
  pselResetMask = 0n;
const gpioOptions = [
  'NONE',
  ...Array.from({ length: 32 }, (_, i) => `P0.${String(i).padStart(2, '0')}`),
  ...Array.from({ length: 16 }, (_, i) => `P1.${String(i).padStart(2, '0')}`),
];
function notify(message) {
  const t = $('#toast');
  t.textContent = message;
  t.classList.add('show');
  setTimeout(() => t.classList.remove('show'), 2600);
}
function render() {
  if (!profile) return;
  $('#profile-name').value = profile.meta.name;
  $$('[data-board]').forEach((el) => (el.value = profile.layout.board[el.dataset.board]));
  $('#board-title').textContent = profile.meta.name;
  $('#measure').textContent =
    `${profile.layout.board.width} × ${profile.layout.board.height} mm　·　R${profile.layout.board.corner_radius}`;
  $('#key-count').textContent = `${profile.keys.length} KEYS`;
  $('#delete-key').disabled = selected < 0 || profile.keys.length === 1;
  $('#add-key').disabled = profile.keys.length >= 23;
  renderBoard($('#board'), profile, {
    selected,
    pressed,
    select: (i) => {
      selected = i;
      render();
    },
  });
  drawEditor();
  validate();
}
function makeSelect(select, options) {
  select.replaceChildren(
    ...options.map(([value, label]) => {
      const o = document.createElement('option');
      o.value = value;
      o.textContent = label;
      return o;
    }),
  );
}
function drawEditor() {
  const fields = $('#key-fields');
  $('#empty').hidden = selected >= 0;
  fields.hidden = selected < 0;
  if (selected >= 0) {
    const key = profile.keys[selected];
    $$('[data-key]').forEach((el) => {
      const name = el.dataset.key;
      el.value = key[name] ?? (name === 'rot' ? 0 : '');
    });
    makeSelect(
      $('[data-key="gpio"]'),
      gpioOptions.map((x) => [x === 'NONE' ? 'null' : x, x]),
    );
    $('[data-key="gpio"]').value = key.gpio || 'null';
    makeSelect(
      $('[data-key="action"]'),
      actions.map((x) => [x, x]),
    );
    $('[data-key="action"]').value = key.action;
    makeSelect(
      $('[data-key="layer"]'),
      layers.map((x) => [x, x]),
    );
    $('[data-key="layer"]').value = key.layer || 'UNMAPPED';
    $$('.circle-field').forEach((e) => (e.hidden = key.shape !== 'circle'));
    $$('.rect-field').forEach((e) => (e.hidden = key.shape !== 'rect'));
  }
  const h = profile.hardware;
  $$('[data-hw]').forEach((el) => {
    const name = el.dataset.hw;
    let value;
    if (name === 'pull') value = h.pull;
    else if (name === 'rgb_enabled') value = String(h.rgb.enabled);
    else if (name === 'socd') value = h.defaults.socd;
    else if (name === 'debounce_ms' || name === 'deep_sleep_min') value = h.defaults[name];
    else if (name === 'lf_xtal') value = String(h.lf_xtal);
    else if (name === 'extvcc_en') value = h.extvcc_en || 'null';
    else if (name === 'selector') value = h.selector.mode;
    else if (['lock_pin', 'special_pin', 'mode_ain_pin'].includes(name))
      value = h.selector[name] || 'null';
    else if (name.endsWith('_mv')) value = h.selector[name];
    else if (name === 'oled') value = String(h.oled.enabled);
    else if (name === 'panel') value = h.oled.panel;
    else if (name === 'sda' || name === 'scl' || name === 'addr')
      value = h.oled[name] ?? (name === 'addr' ? '' : 'null');
    else if (name === 'rgb_pin') value = h.rgb.pin || 'null';
    else if (name === 'rgb_count' || name === 'rgb_max_ma') value = h.rgb[name.slice(4)];
    else if (name === 'rgb_order') value = h.rgb.order;
    else if (name === 'battery') value = h.battery.mode;
    else if (name === 'battery_pin') value = h.battery.pin || 'null';
    else if (name === 'divider_num' || name === 'divider_den') value = h.battery[name] || '';
    if (
      [
        'extvcc_en',
        'lock_pin',
        'special_pin',
        'mode_ain_pin',
        'sda',
        'scl',
        'rgb_pin',
        'battery_pin',
      ].includes(name)
    )
      makeSelect(
        el,
        gpioOptions.map((x) => [x === 'NONE' ? 'null' : x, x]),
      );
    el.value = value;
  });
}
function validate() {
  const errors = validateProfile(profile, pselResetMask);
  const box = $('#validation-state'),
    list = $('#errors');
  box.textContent = errors.length ? `⚠ ${errors.length} 项需要修正` : '✓ 配置有效';
  box.classList.toggle('invalid', errors.length > 0);
  list.textContent = errors.length
    ? errors.map((e) => `${e.path}　${e.message}`).join('　·　')
    : 'GPIO 唯一性、AIN 能力、外设组合和档位阈值均通过检查。';
  return errors;
}
function load(value, quiet = false) {
  const errors = validateProfile(value);
  if (errors.length) throw Error(errors.map((e) => e.path + ' ' + e.message).join('\n'));
  profile = value;
  selected = -1;
  capturing = false;
  $('#error').textContent = '';
  render();
  if (!quiet) notify(`已载入 ${profile.meta.name}`);
}
async function fetchPreset(name) {
  if (globalThis.__hitboxPresets?.[name]) return clone(globalThis.__hitboxPresets[name]);
  for (const path of [`./profiles/${name}`, `../profiles/${name}`]) {
    const response = await fetch(path);
    if (response.ok) return response.json();
  }
  throw Error('预设文件不可用');
}
async function openImport(file) {
  try {
    const parsed = JSON.parse(await file.text()),
      errors = validateProfile(parsed);
    if (errors.length) throw Error(errors.map((e) => `${e.path}: ${e.message}`).join('\n'));
    load(parsed);
  } catch (e) {
    $('#error').textContent = e.message;
    notify('导入失败，请查看下方字段提示');
  }
}
function saveBlob(blob, name) {
  const a = document.createElement('a');
  a.href = URL.createObjectURL(blob);
  a.download = name;
  a.click();
  setTimeout(() => URL.revokeObjectURL(a.href), 1200);
}
function configBytes() {
  const hw = encodeHardware(profile),
    layout = layoutMetadata(profile);
  if (layout.length > 3808) throw Error(`布局数据 ${layout.length} 字节，超过 3808 字节上限`);
  const payload = new Uint8Array(hw.length + layout.length);
  payload.set(hw);
  payload.set(layout, 256);
  return { hw, layout, payload };
}
function connectState(connected) {
  $('#status-dot').classList.toggle('online', connected);
  $('#status-text').textContent = connected ? 'WebHID 已连接' : '设备未连接';
  $('#device-name').textContent = connected
    ? hid.device.productName || 'nRF52840 Universal TX'
    : '尚未连接';
  for (const id of [
    'monitor',
    'save-device',
    'read-device',
    'reboot',
    'erase',
    'radio-read',
    'radio-save',
  ])
    $(`#${id}`).disabled = !connected;
}
let timer,
  busy = false,
  inFlight = null,
  candidate = null;
function showInfo() {
  const info = hid.info;
  if (!info) return;
  const v = new DataView(info.buffer);
  pselResetMask = v.getBigUint64(25, true);
  $('#device-info').textContent =
    '固件 ' +
    [...info.slice(0, 3)].join('.') +
    ' · ' +
    (info[5] ? '已配置' : '安全未配置') +
    ' · 代数 ' +
    v.getUint32(6, true) +
    ' · 电量 ' +
    info[24] +
    '%';
  validate();
}
function showRadio(p) {
  const v = new DataView(p.buffer, p.byteOffset, p.byteLength);
  $('#radio-base').value = '0x' + v.getUint32(0, true).toString(16).padStart(8, '0');
  $('#radio-prefix').value = '0x' + p[4].toString(16).padStart(2, '0');
  for (let i = 0; i < 3; i++) $('#radio-ch' + i).value = p[i + 5];
  $('#radio-read').textContent = '读取无线参数 · 代数 ' + v.getUint32(8, true);
}
function stop() {
  clearTimeout(timer);
  monitoring = capturing = false;
  lastRaw = candidate = null;
  pressed = 0;
  $('#monitor').textContent = '启动按键监控';
  $('#live').textContent = '';
  $$('.pressed').forEach((el) => el.classList.remove('pressed'));
}
async function poll() {
  if (!monitoring) return;
  try {
    inFlight = hid.monitor(true);
    const data = await inFlight;
    if (!monitoring) return;
    const v = new DataView(data.buffer);
    pressed = v.getUint32(0, true);
    const raw = BigInt(v.getUint32(4, true)) | (BigInt(v.getUint16(8, true)) << 32n);
    $$('.key').forEach((g) =>
      g.classList.toggle('pressed', Boolean(pressed & (1 << Number(g.dataset.slot)))),
    );
    $('#live').textContent =
      'P0 ' +
      v.getUint32(4, true).toString(16).padStart(8, '0') +
      ' · P1 ' +
      v.getUint16(8, true).toString(16).padStart(4, '0') +
      ' · ' +
      ['普通', '特殊', '锁定', '未定'][data[10]] +
      ' · ' +
      data[11] +
      '%';
    // First report precedes enabling weak pulls. Ignore it while inputs settle.
    if (capturing && lastRaw===null) {
      lastRaw=0n;
    } else if(capturing && lastRaw===0n){
      lastRaw=raw;
    } else if (capturing && lastRaw !== null && selected >= 0) {
      const falling = lastRaw & ~raw;
      if (falling && (falling & (falling - 1n)) === 0n) {
        if (candidate === falling) {
          profile.keys[selected].gpio = gpioName(falling.toString(2).length - 1);
          capturing = false;
          render();
          notify('已识别 ' + profile.keys[selected].gpio + '，请核对引脚');
        }
        candidate = falling;
      } else candidate = null;
    } else lastRaw = raw;
    timer = setTimeout(poll, 25);
  } catch (error) {
    stop();
    notify(error.message);
  } finally {
    inFlight = null;
  }
}
function deviceAction(id, fn) {
  $('#' + id).onclick = async () => {
    if (busy) return;
    busy = true;
    try {
      if (monitoring) {
        stop();
        await inFlight;
        if (hid.device) await hid.monitor(false);
      }
      await fn();
      showInfo();
    } catch (e) {
      notify(e.message);
    } finally {
      busy = false;
    }
  };
}
function disconnected() {
  stop();
  pselResetMask = 0n;
  connectState(false);
  $('#connect').textContent = '连接设备';
  $('#device-info').textContent = '设备未连接';
  if (profile) validate();
}
navigator.hid?.addEventListener('disconnect', (e) => {
  if (e.device === hid.device) {
    disconnected();
    hid.disconnect().catch(() => {});
  }
});
deviceAction('connect', async () => {
  if (hid.device) {
    await hid.disconnect();
    disconnected();
    return;
  }
  if (!(await hid.connect())) return;
  connectState(true);
  $('#connect').textContent = '断开连接';
  showInfo();
  showRadio(await hid.radioRead());
  if (hid.info[5]) load(decodeProfile(await hid.readConfig()));
  else notify('安全未配置，请选择或导入配置');
});
$('#profile-name').onchange = (e) => {
  profile.meta.name = e.target.value;
  render();
};
$$('[data-board]').forEach(
  (el) =>
    (el.onchange = () => {
      const b = profile.layout.board,
        n = el.dataset.board,
        x = Number(el.value);
      if (x < 0 || (n !== 'corner_radius' && !x)) {
        el.value = b[n];
        return;
      }
      b[n] = x;
      render();
    }),
);
$('#import').onclick = () => $('#file').click();
$('#file').onchange = (e) => e.target.files[0] && openImport(e.target.files[0]);
window.addEventListener('dragover', (e) => e.preventDefault());
window.addEventListener('drop', (e) => {
  e.preventDefault();
  const file = e.dataTransfer.files[0];
  if (file?.name.toLowerCase().endsWith('.json')) openImport(file);
  else if (file?.name.toLowerCase().endsWith('.bin')) importBin(file);
});
async function importBin(file) {
  try {
    const bytes = new Uint8Array(await file.arrayBuffer());
    checkUniversalBin(bytes);
    bundledBin = bytes;
    $('#bin-status').textContent = '使用本地文件 ' + file.name;
    notify('Universal TX BIN 已载入');
  } catch (e) {
    notify(e.message);
  }
}
$('#add-key').onclick = () => {
  if (profile.keys.length >= 23) return;
  const action = actions.find((a) => !profile.keys.some((k) => k.action === a));
  if (!action) {
    notify('23 个逻辑动作均已占用');
    return;
  }
  const used = new Set(profile.keys.map((k) => Number((/^K(\d+)$/.exec(k.id) || [])[1] || 0)));
  let idn = 1;
  while (used.has(idn)) idn++;
  profile.keys.push({
    id: `K${String(idn).padStart(2, '0')}`,
    label: action,
    x: profile.layout.board.width / 2,
    y: profile.layout.board.height / 2,
    shape: 'circle',
    d: 18,
    gpio: null,
    action,
    layer: 'UNMAPPED',
  });
  selected = profile.keys.length - 1;
  render();
};
$('#delete-key').onclick = () => {
  if (selected < 0) return;
  profile.keys.splice(selected, 1);
  selected = -1;
  render();
};
$('#export').onclick = () => {
  try {
    if (validate().length) throw Error('请先修复配置错误');
    saveBlob(
      new Blob([JSON.stringify(profile, null, 2)], { type: 'application/json' }),
      `${profile.meta.name.replace(/[^\p{L}\p{N}-]+/gu, '_')}.json`,
    );
  } catch (e) {
    notify(e.message);
  }
};
$$('[data-preset]').forEach(
  (b) =>
    (b.onclick = async () => {
      try {
        load(await fetchPreset(b.dataset.preset));
      } catch (e) {
        notify(e.message);
      }
    }),
);
$$('[data-key]').forEach((el) =>
  el.addEventListener('change', () => {
    if (selected < 0) return;
    const name = el.dataset.key;
    let value = el.value;
    if (['x', 'y', 'd', 'w', 'h', 'rot'].includes(name)) value = Number(value);
    if (name === 'gpio') value = value === 'null' ? null : value;
    const k = profile.keys[selected];
    if (name === 'shape') {
      if (value === 'circle') {
        k.d = k.w;
        delete k.w;
        delete k.h;
        delete k.rot;
      } else {
        k.w = k.h = k.d;
        delete k.d;
      }
    }
    if (name === 'action') {
      const other = profile.keys.find((x) => x.action === value);
      if (other) other.action = k.action;
    }
    k[name] = value;
    render();
  }),
);
$$('[data-hw]').forEach((el) =>
  el.addEventListener('change', () => {
    const h = profile.hardware,
      n = el.dataset.hw,
      v = el.value;
    if (n === 'pull') h.pull = v;
    else if (n === 'rgb_enabled') {
      h.rgb.enabled = v === 'true';
      if (!h.rgb.enabled) {
        h.rgb.pin = null;
        h.rgb.count = 0;
      }
    } else if (n === 'socd') h.defaults.socd = v;
    else if (n === 'debounce_ms' || n === 'deep_sleep_min') h.defaults[n] = Number(v);
    else if (n === 'lf_xtal') h.lf_xtal = v === 'true';
    else if (n === 'extvcc_en') h.extvcc_en = v === 'null' ? null : v;
    else if (n === 'selector') {
      h.selector.mode = v;
      if (v === 'none') {
        h.selector.mode_ain_pin = h.selector.lock_pin = h.selector.special_pin = null;
      } else if (v === 'gpio') h.selector.mode_ain_pin = null;
      else h.selector.lock_pin = h.selector.special_pin = null;
    } else if (['lock_pin', 'special_pin', 'mode_ain_pin'].includes(n))
      h.selector[n] = v === 'null' ? null : v;
    else if (n.endsWith('_mv')) {
      if (v) h.selector[n] = Number(v);
      else delete h.selector[n];
    } else if (n === 'oled') {
      h.oled.enabled = v === 'true';
      if (!h.oled.enabled) h.oled.addr = h.oled.sda = h.oled.scl = null;
    } else if (n === 'panel') h.oled.panel = v;
    else if (n === 'sda' || n === 'scl') h.oled[n] = v === 'null' ? null : v;
    else if (n === 'addr') h.oled.addr = v || null;
    else if (n === 'rgb_pin') h.rgb.pin = v === 'null' ? null : v;
    else if (n === 'rgb_count') {
      h.rgb.count = Number(v);
      if (!h.rgb.count) h.rgb.pin = null;
    } else if (n === 'rgb_max_ma') h.rgb.max_ma = Number(v);
    else if (n === 'rgb_order') h.rgb.order = v;
    else if (n === 'battery') {
      h.battery.mode = v;
      if (v === 'internal_vddh') h.battery.pin = null;
    } else if (n === 'battery_pin') h.battery.pin = v === 'null' ? null : v;
    else if (n === 'divider_num' || n === 'divider_den') {
      if (v) h.battery[n] = Number(v);
      else delete h.battery[n];
    }
    render();
  }),
);
$$('.tab').forEach(
  (b) =>
    (b.onclick = () => {
      $$('.tab').forEach((x) => x.classList.toggle('active', x === b));
      $$('.tab-body').forEach((x) => (x.hidden = x.id !== `${b.dataset.tab}-editor`));
    }),
);
$('#dark').onchange = (e) => document.body.classList.toggle('light', !e.target.checked);
$('#capture').onclick = () => {
  if (!hid.device || busy) return notify('请连接空闲设备');
  capturing = true;
  lastRaw = candidate = null;
  monitoring = true;
  $('#monitor').textContent = '停止按键监控';
  clearTimeout(timer);
  if (!inFlight) poll();
  notify('请先松开全部按键，再按住一个实体键');
};
$('#monitor').onclick = async () => {
  if (busy) return;
  if (monitoring) {
    stop();
    try {
      await inFlight;
      await hid.monitor(false);
    } catch (e) {
      notify(e.message);
    }
    return;
  }
  monitoring = true;
  $('#monitor').textContent = '停止按键监控';
  poll();
};
deviceAction('save-device', async () => {
  if (validate().length) throw Error('请先修复配置错误');
  if (!confirm('确认实际接线和电源引脚？使用 P0.09/10 时，电池启动会将 NFC 引脚切换为 GPIO。')) return;
  await hid.writeConfig(configBytes().payload);
  notify('Flash 写入及逐字节回读完成');
});
deviceAction('read-device', async () => load(decodeProfile(await hid.readConfig())));
deviceAction('reboot', async () => {
  await hid.rebootUF2();
  notify('正在进入 UF2 Bootloader');
});
deviceAction('erase', async () => {
  if (confirm('擦除两页板卡配置？无线配对信息将保留。')) {
    await hid.erase();
    notify('板卡配置已擦除');
  }
});
deviceAction('radio-read', async () => showRadio(await hid.radioRead()));
deviceAction('radio-save', async () => {
  const channels = $('#derive').checked ? null : [0, 1, 2].map((i) => $('#radio-ch' + i).valueAsNumber);
  if (!confirm('更改配对页会中断与旧接收器的连接。确认双方参数一致？')) return;
  showRadio(await hid.radioWrite($('#radio-base').value, $('#radio-prefix').value, channels));
  notify('配对页已更新');
});
$('#bin-file').onchange = async (e) => {
  if (e.target.files[0]) await importBin(e.target.files[0]);
  e.target.value = "";
};
$('#download-uf2').onclick = async () => {
  try {
    if (validate().length) throw Error('配置校验未通过');
    const { hw, layout } = configBytes();
    let app = bundledBin;
    if (!app) {
      const r = await fetch('./v2_tx_nrf52840_universal.bin');
      if (!r.ok) throw Error('未找到内置 BIN，请选择 Universal TX BIN 文件');
      app = new Uint8Array(await r.arrayBuffer());
    }
    const bytes = completeUF2(app, hw, layout);
    saveBlob(
      new Blob([bytes], { type: 'application/octet-stream' }),
      `${profile.meta.name.replace(/[^\p{L}\p{N}-]+/gu, '_')}_configured.uf2`,
    );
    notify('完整离线 UF2 已生成');
  } catch (e) {
    notify(e.message);
  }
};
$('#prompt').onclick = async () => {
  const prompt = `请将以下 PCB 资料转换为可导入 Universal nRF52840 Hitbox Configurator 的 hitbox-profile/v1 JSON。坐标以板左上角为原点，单位毫米，+X 向右、+Y 向下。不要猜测未知 GPIO 或元件位置，未知 GPIO 填 null 并在 meta.notes 说明，缺少板框尺寸、按键中心坐标或形状尺寸时先索取缺失资料。按键 ID、动作和已分配引脚各自唯一，SOCD 仅允许 neutral。按键 action 只能使用 UP/DOWN/LEFT/RIGHT、A1..A14、F1..F5。GPIO 使用 P0.00..P0.31 或 P1.00..P1.15。请检查引脚冲突、AIN 能力、P0.00/P0.01 晶振占用、P0.13 电源使能安全、OLED/RGB/选择器一致性。输出完整 JSON，不要 Markdown 围栏。Schema 文件为 schemas/hitbox-profile-v1.schema.json。\n\n请粘贴 PCB 布局坐标、引脚表或 KiCad/LCEDA 导出资料：`;
  const full =
    prompt + '\n使用以下完整对象作为字段结构参考，不得直接沿用示例接线。' + JSON.stringify(profile);
  try {
    await navigator.clipboard.writeText(full);
  } catch {
    window.prompt('复制以下提示词', full);
    return;
  }
  notify('AI 转换提示词已复制');
};
try {
  load(await fetchPreset('20cm_nrf.json'), true);
} catch (e) {
  $('#error').textContent = e.message;
}
