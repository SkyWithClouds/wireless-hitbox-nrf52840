import { initializeControls, readLibrary, storeLibrary } from './controls.mjs';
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
let toastTimer;
function notify(message) {
  clearTimeout(toastTimer);
  const t = $('#toast');
  (document.querySelector('dialog[open]') || document.body).append(t);
  t.textContent = message;
  t.classList.add('show');
  toastTimer = setTimeout(() => t.classList.remove('show'), 2600);
}
function render() {
  if (!profile) return;
  trackChanges();
  $('#clock-warning').hidden = !usesOldClock();
  $('#profile-name').value = profile.meta.name;
  $$('[data-board]').forEach((el) => (el.value = profile.layout.board[el.dataset.board]));
  $('#board-title').textContent = profile.meta.name;
  $('#measure').textContent =
    `${profile.layout.board.width} × ${profile.layout.board.height} mm`;
  $('#key-count').textContent = `${profile.keys.length} 键`;
  $('#delete-key').disabled = selected < 0 || profile.keys.length === 1;
  $('#add-key').disabled = profile.keys.length >= 23;
  renderBoard($('#board'), profile, {
    selected,
    pressed,
    select: selectKey,
  });
  drawEditor();
  const errors = validate();
  refreshViews(errors);
  updateCapture();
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
    $('#cap').textContent = key.label;
    $('#action-name').textContent = actionTitle(key.action);
    $('#hid-label').textContent = 'HID Button ' + (1 + actions.indexOf(key.action)) + '  ·  ' + (key.gpio || '未分配');
    $('#restore').disabled = !originalKey(key) || !keyChanged(key);
    $$('[data-key]').forEach((el) => {
      const name = el.dataset.key;
      el.value = key[name] ?? (name === 'rot' ? 0 : '');
    });
    makeSelect(
      $('[data-key="gpio"]'),
      pinChoices(),
    );
    $('[data-key="gpio"]').value = key.gpio || 'null';
    makeSelect(
      $('[data-key="action"]'),
      actions.map((x) => [x, actionTitle(x)]),
    );
    $('[data-key="action"]').value = key.action;
    makeSelect(
      $('[data-key="layer"]'),
      layers.map((x) => [x, layerNames[x] || x]),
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
    else if (['lock_pin', 'special_pin', 'mode_ain_pin'].includes(name)) value = h.selector[name] || 'null';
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
        pinChoices(),
      );
    el.value = value;
    const visible = {
      gpio: ['lock_pin','special_pin'], analog: ['mode_ain_pin','normal_max_mv','special_min_mv','special_max_mv','lock_min_mv','valid_max_mv'],
      oled: ['sda','scl','panel','addr'], rgb: ['rgb_count','rgb_pin','rgb_order','rgb_max_ma'],
      battery: ['battery_pin','divider_num','divider_den'],
    };
    const enabled = {gpio:h.selector.mode==='gpio',analog:h.selector.mode==='analog',
      oled:h.oled.enabled,rgb:h.rgb.enabled,battery:h.battery.mode==='external_ain'};
    el.closest('label').hidden = Object.entries(visible).some(([k,fields]) => fields.includes(name) && !enabled[k]);
  });
}
function validate() {
  const errors = validateProfile(profile, pselResetMask);
  const box = $('#validation-state'),
    list = $('#errors');
  box.textContent = errors.length ? errors.length + ' 项需要修正' : '配置有效';
  box.classList.toggle('invalid', Boolean(errors.length));
  $('#save-device').disabled = !hid.device || Boolean(errors.length) || busy;
  $('#download-uf2').disabled = Boolean(errors.length);
  list.replaceChildren();
  if (!errors.length) {
    const count = profile.keys.filter(k => !k.gpio).length;
    list.textContent = count ? count + ' 个按键未分配引脚，不会触发输入。' :
      '引脚无冲突，外设与系统参数检查通过。';
  }
  for (const error of errors) {
    const b = document.createElement('button');
    b.textContent = friendly(error.path + ' · ' + error.message);
    b.onclick = () => locateError(error.path);
    list.append(b);
  }
  const size = layoutMetadata(profile).length;
  $('#capacity').value = size;
  $('#usage').textContent = '布局空间  ' + size + ' / 3808 B';
  return errors;
}
function load(value, quiet = false, preset = '') {
  const errors = validateProfile(value);
  if (errors.length) throw Error(errors.map((e) => e.path + ' ' + e.message).join('\n'));
  if (isDirty() && !confirm('当前修改尚未备份或写入。确定替换当前配置？')) return false;
  profile = value;
  sourcePreset = preset;
  reference = clone(value);
  lastSaved = JSON.stringify(value);
  historyStack = [];
  cursor = -1;
  setZoom(false);
  selected = Math.max(0, profile.keys.findIndex(k => k.action === 'A1'));
  capturing = false;
  $('#error').textContent = $('#search').value = '';
  $('#filter').value = 'all';
  render();
  if (!quiet) notify('已载入 ' + profile.meta.name);
  return true;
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
  const wireless = connected && hid.wireless;
  $('#status-dot').classList.toggle('online', connected);
  $('#status-text').textContent = connected ? (wireless ? 'WebHID 已连接 · 无线接收器' : 'WebHID 已连接') : '设备未连接';
  $('#device-name').textContent = connected ? hid.device.productName || 'nRF52840 Universal TX' : '尚未连接';
  for (const id of ['monitor', 'save-device', 'read-device'])
    $(`#${id}`).disabled = !connected;
  // CAFE:5287 rejects reboot, erase and pairing commands: keep them unreachable.
  for (const id of ['reboot', 'erase', 'radio-read', 'radio-save'])
    $(`#${id}`).disabled = !connected || wireless;
  $('#wireless-note').hidden = !wireless;
  $('#radio-wireless').hidden = !wireless;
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
    '%' +
    (hid.wireless ? ' · CAFE:5287 无线 XInput 接收器（输出固定 XInput，配置经无线转发）' : '');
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
  $('#monitor span').textContent = '启动按键监控';
  $('#live').textContent = '';
  updateCapture();
  $$('.low').forEach(el => el.classList.remove('low'));
  $$('.pressed').forEach((el) => el.classList.remove('pressed'));
}
async function poll() {
  if (!monitoring) return;
  try {
    inFlight = hid.monitor(true);
    const data = await inFlight;
    if (!monitoring) return;
    const v = new DataView(data.buffer);
    const before = pressed;
    pressed = v.getUint32(0, true);
    const raw = BigInt(v.getUint32(4, true)) | (BigInt(v.getUint16(8, true)) << 32n);
    showInputs(raw, pressed & ~before);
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
    if (capturing && lastRaw === null) {
      lastRaw = 0n;
    } else if (capturing && lastRaw === 0n) {
      lastRaw = raw;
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
    $('main').inert = true;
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
      if (id === 'connect' || id === 'read-device' || id === 'save-device')
        $('#device-info').textContent = e.message;
    } finally {
      busy = false;
      $('main').inert = false;
      if (profile) validate();
    }
  };
}
function disconnected() {
  stop();
  pselResetMask = 0n;
  connectState(false);
  $('#connect span').textContent = '连接设备';
  $('#device-info').textContent = '设备未连接';
  $('#radio-read').textContent = '读取无线参数';
  $$('.radio-fields input').forEach(el => el.value = '');
  $('#log').textContent = '等待按键输入';
  if (profile) render();
}
navigator.hid?.addEventListener('disconnect', (e) => {
  if (e.device === hid.device) {
    hid.disconnect().catch(() => {});
    disconnected();
  }
});
deviceAction('connect', async () => {
  if (hid.device) {
    await hid.disconnect();
    disconnected();
    return;
  }
  const keepLocal = sourcePreset !== '20cm_nrf.json' || cursor > 0;
  if (!(await hid.connect())) return;
  connectState(true);
  $('#connect span').textContent = '断开连接';
  showInfo();
  if (hid.wireless) {
    // Wireless XInput receiver: pairing is read-only/unsupported over RF.
    notify('已连接 CAFE:5287 无线 XInput 接收器：不支持重启、擦除或修改配对');
  } else {
    showRadio(await hid.radioRead());
  }
  render();
  if (hid.info[5]) {
    if (keepLocal || isDirty()) notify('已保留当前编辑。可在「设备」中读取板上配置。');
    else load(decodeProfile(await hid.readConfig()));
  }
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
$('#file').onchange = (e) => {
  if (e.target.files[0]) openImport(e.target.files[0]);
  e.target.value = '';
};
window.addEventListener('dragover', (e) => e.preventDefault());
window.addEventListener('drop', (e) => {
  e.preventDefault();
  if (busy) return;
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
  capturing = false;
  selectKey(profile.keys.length - 1);
};
$('#delete-key').onclick = () => {
  if (selected < 0) return;
  if (!confirm('删除按键 ' + profile.keys[selected].label + '？')) return;
  profile.keys.splice(selected, 1);
  selected = Math.min(selected, profile.keys.length - 1);
  capturing = false;
  render();
};
$('#export').onclick = () => {
  try {
    if (validate().length) throw Error('请先修复配置错误');
    saveBlob(
      new Blob([JSON.stringify(profile, null, 2)], { type: 'application/json' }),
      `${profile.meta.name.replace(/[^\p{L}\p{N}-]+/gu, '_')}.json`,
    );
    markSaved();
  } catch (e) {
    notify(e.message);
  }
};
$$('[data-preset]').forEach(
  (b) =>
    (b.onclick = async () => {
      try {
        load(await fetchPreset(b.dataset.preset), false, b.dataset.preset);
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
      if (other && other !== k) {
        other.action = k.action;
        notify('已与 ' + other.label + ' 交换动作');
      }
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
$('#dark').onclick = () => {
  const dark = document.body.classList.toggle('dark');
  try { localStorage.setItem('hitbox.theme', dark ? 'dark' : 'light'); } catch {}
};
$('#capture').onclick = () => {
  if (!hid.device || busy) return notify('请先连接设备');
  if (capturing) {
    capturing = false;
    updateCapture();
    return;
  }
  capturing = true;
  updateCapture();
  lastRaw = candidate = null;
  monitoring = true;
  $('#monitor span').textContent = '停止按键监控';
  clearTimeout(timer);
  if (!inFlight) poll();
  notify('请先松开全部按键，再按住一个实体键');
};
$('#monitor').onclick = async () => {
  if (busy) return;
  if (monitoring) {
    busy = true;
    stop();
    try {
      await inFlight;
      await hid.monitor(false);
    } catch (e) {
      notify(e.message);
    } finally {
      busy = false;
      validate();
    }
    return;
  }
  monitoring = true;
  $('#monitor span').textContent = '停止按键监控';
  poll();
};
const WIRELESS_UNSUPPORTED = '无线配置模式不支持重启、擦除或修改无线配对；仅支持读取、写入、按键监控与遥测。';
deviceAction('save-device', async () => {
  if (validate().length) throw Error('请先修复配置错误');
  if (usesOldClock() && !confirm('此 20cm 配置使用外部晶振。已确认板上装有 32.768 kHz 晶振？')) return;
  if (!confirm('确认实际接线和电源引脚？使用 P0.09/10 时，电池启动会将 NFC 引脚切换为 GPIO。')) return;
  await hid.writeConfig(configBytes().payload);
  markSaved();
  notify(hid.wireless
    ? '无线写入及逐字节回读校验完成；退出配置模式（断开后 60 秒无新命令，或键盘接 USB / 断电重启）后生效'
    : 'Flash 写入及逐字节回读完成');
});
deviceAction('read-device', async () => load(decodeProfile(await hid.readConfig())));
deviceAction('reboot', async () => {
  if (hid.wireless) throw Error(WIRELESS_UNSUPPORTED);
  if (!confirm('确定重启进入 UF2 引导模式？')) return;
  await hid.rebootUF2();
  notify('正在进入 UF2 Bootloader');
});
deviceAction('erase', async () => {
  if (hid.wireless) throw Error(WIRELESS_UNSUPPORTED);
  if (confirm('擦除两页板卡配置？无线配对信息将保留。')) {
    await hid.erase();
    notify('板卡配置已擦除');
  }
});
deviceAction('radio-read', async () => {
  if (hid.wireless) throw Error(WIRELESS_UNSUPPORTED);
  showRadio(await hid.radioRead());
});
deviceAction('radio-save', async () => {
  if (hid.wireless) throw Error(WIRELESS_UNSUPPORTED);
  const channels = $('#derive').checked ? null : [0, 1, 2].map((i) => $('#radio-ch' + i).valueAsNumber);
  if (!confirm('更改配对页会中断与旧接收器的连接。确认双方参数一致？')) return;
  showRadio(await hid.radioWrite($('#radio-base').value, $('#radio-prefix').value, channels));
  notify('配对页已更新');
});
$('#bin-file').onchange = async (e) => {
  if (e.target.files[0]) await importBin(e.target.files[0]);
  e.target.value = '';
};
$('#download-uf2').onclick = async () => {
  try {
    if (validate().length) throw Error('配置校验未通过');
    if (usesOldClock() && !confirm('此 20cm 配置使用外部晶振。已确认板上装有 32.768 kHz 晶振？')) return;
    if (is20cmBoard() && !confirm(NICE_NANO_20CM_WARNING)) return;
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


let sourcePreset = '', reference, lastSaved, historyStack = [], cursor = -1;
const layerNames = {
  UNMAPPED:'未绑定', OPTIONS:'开始 / Options', SHARE:'选择 / Share',
  HOME:'主页 / Home', TOUCHPAD:'触摸板', CAPTURE:'截图', PAIR:'无线配对',
  RGB_TOGGLE:'切换 RGB', OLED_TOGGLE:'切换 OLED',
};
const actionNames = {
  UP:'上',DOWN:'下',LEFT:'左',RIGHT:'右',F1:'Start',F2:'Select',F3:'Home',F4:'Touchpad',F5:'Capture',
};
function actionTitle(action) {
  return actionNames[action] ? action + ' · ' + actionNames[action] : action;
}
function isDirty() {
  return profile && JSON.stringify(profile) !== lastSaved;
}
function markSaved() {
  lastSaved = JSON.stringify(profile);
  trackChanges();
}
function trackChanges() {
  const json = JSON.stringify(profile);
  if (historyStack[cursor]?.json !== json) {
    historyStack.splice(cursor + 1);
    historyStack.push({json,selected});
    if (historyStack.length > 80) historyStack.shift();
    cursor = historyStack.length - 1;
  }
  historyStack[cursor].selected = selected;
  $('#undo').disabled = cursor <= 0;
  $('#redo').disabled = cursor >= historyStack.length - 1;
  $('#dirty').textContent = isDirty() ? '有未保存的修改' : '';
  $$('[data-preset]').forEach(el => el.classList.toggle('current',el.dataset.preset === sourcePreset));
  $('.profile-row [data-open]').classList.toggle('current', !sourcePreset);
}
function travel(step) {
  const entry = historyStack[cursor + step];
  if (!entry || busy) return;
  cursor += step;
  selected = entry.selected;
  profile = JSON.parse(entry.json);
  capturing = false;
  render();
}
$('#undo').onclick = () => travel(-1);
$('#redo').onclick = () => travel(1);
window.addEventListener('keydown', e => {
  if (e.key === 'Escape' && capturing) {
    capturing = false;
    updateCapture();
  }
  if (!(e.ctrlKey || e.metaKey) || e.target.matches('input,textarea') || $('dialog[open]')) return;
  const k = e.key.toLowerCase();
  if (k === 'z' || k === 'y') {
    e.preventDefault();
    travel(k === 'y' || e.shiftKey ? 1 : -1);
  }
});
window.addEventListener('beforeunload', e => {
  if (isDirty()) { e.preventDefault(); e.returnValue = true; }
});
function originalKey(key) {
  return reference.keys.find(k => k.id === key.id);
}
function keyChanged(key) {
  return JSON.stringify(originalKey(key)) !== JSON.stringify(key);
}
$('#restore').onclick = () => {
  const key = profile.keys[selected], original = originalKey(key);
  if (!original) return;
  const swapped = profile.keys.find(k => k.action === original.action);
  if (swapped) swapped.action = key.action;
  profile.keys[selected] = clone(original);
  render();
};
function updateCapture() {
  $('#capture span').textContent = capturing ? '取消捕获' : '捕获 GPIO';
  $('#capture-note').textContent = capturing ? '松开所有按键，再按住要识别的实体键。' :
    hid.device ? '点击捕获后，按住一个实体键。' : '连接设备后，按下实体键即可识别引脚。';
}
function selectKey(index) {
  capturing = false;
  selected = (index + profile.keys.length) % profile.keys.length;
  $('[data-tab=key]').click();
  render();
  if (matchMedia('(max-width: 820px)').matches) $('aside').scrollIntoView({block:'nearest'});
}
function is20cmBoard() {
  const board = profile.layout.board;
  return board.width === 200 && board.height === 100 &&
    ([18, 19].includes(profile.keys.length) || profile.meta.name.toLowerCase().includes('20cm'));
}
function usesOldClock() {
  return profile.hardware.lf_xtal && is20cmBoard();
}
const NICE_NANO_20CM_WARNING =
  '20cm 板常用 nice!nano 0.6.0 引导程序，其 UF2 引导盘的可写范围不包含 0xE9000/0xEA000 配置页，完整配置 UF2 可能被拒绝或写入失败。推荐先刷普通 v2_tx_nrf52840_universal.uf2，再打开本页连接设备用网页写入配置；若仍要生成完整配置 UF2 请确认。';
$('#use-rc').onclick = () => {
  profile.hardware.lf_xtal = false;
  render();
};
function setZoom(zoomed) {
  const viewport = $('.viewport');
  viewport.classList.toggle('zoomed',zoomed);
  $('#zoom').setAttribute('aria-pressed',String(zoomed));
  $('#zoom span').textContent = zoomed ? '适应窗口' : '放大布局';
  const key = $('#board .selected');
  if (zoomed && key) {
    const {x,y,width,height} = key.getBoundingClientRect();
    const box = viewport.getBoundingClientRect();
    viewport.scrollLeft += x - box.x + (width - box.width) / 2;
    viewport.scrollTop += y - box.y + (height - box.height) / 2;
  }
}
$('#zoom').onclick = () => setZoom(!$('.viewport').classList.contains('zoomed'));
$('#previous').onclick = () => selectKey(selected - 1);
$('#next').onclick = () => selectKey(selected + 1);
$('#pins').onchange = e => $('#board').classList.toggle('hide-pins', !e.target.checked);
$('#derive').onchange = e => {
  $$('.radio-fields input:not(#radio-base)').forEach(el => el.disabled = e.target.checked);
};
function openPage(id) {
  if (busy) return;
  $('dialog[open]')?.close();
  if (['layout','mapping','viewer'].includes(id)) {
    $$('.view').forEach(el => el.hidden = el.id !== id);
    $$('[data-view]').forEach(el => el.classList.toggle('active', el.dataset.view === id));
    if (id !== 'viewer') $('[data-tab=key]').click();
    render();
    return;
  }
  if (['hardware','device'].includes(id)) {
    $('[data-tab=' + id + ']').click();
    $('aside').scrollIntoView({block:'nearest'});
    return;
  }
  if (id === 'profiles') {
    $('#slot-name').value = profile.meta.name;
    showSlots();
  }
  $('#' + id).showModal();
}
$('#board-edit').onclick = () => openPage('dimensions');
function libraryAction(fn) {
  try { fn(readLibrary()); }
  catch (error) { notify('无法访问本地配置，请使用 JSON 备份。' + error.message); }
}
function showSlots() {
  const list = $('#slots');
  list.replaceChildren();
  libraryAction(items => {
    if (!items.length) list.textContent = '暂无本地配置';
    items.forEach((slot, index) => {
      const row = document.createElement('div');
      const open = document.createElement('button'), remove = document.createElement('button');
      open.textContent = slot.name + ' · ' + slot.profile.keys.length + ' 键';
      open.onclick = () => {
        try {
          if (load(clone(slot.profile))) $('#profiles').close();
        } catch (error) { notify(error.message); }
      };
      remove.textContent = '删除';
      remove.className = 'danger';
      remove.onclick = () => libraryAction(current => {
        if (JSON.stringify(current[index]) !== JSON.stringify(slot)) return showSlots();
        if (!confirm('删除本地配置「' + slot.name + '」？')) return;
        current.splice(index, 1);
        storeLibrary(current);
        showSlots();
      });
      row.append(open, remove);
      list.append(row);
    });
  });
}
$('#save-local').onclick = () => libraryAction(items => {
  const name = $('#slot-name').value.trim();
  if (!name) return notify('请输入配置名称');
  if (validate().length) return notify('请先修复配置错误');
  const index = items.findIndex(item => item.name === name);
  if (index >= 0 && !confirm('覆盖本地配置「' + name + '」？')) return;
  items[index < 0 ? items.length : index] = {name, profile};
  storeLibrary(items);
  markSaved();
  showSlots();
  notify('已保存在当前浏览器');
});
function pinOwners() {
  const h = profile.hardware;
  const owners = new Map();
  function add(pin, name) {
    if (pin) owners.set(pin, [owners.get(pin),name].filter(Boolean).join(' / '));
  }
  add('P0.18','RESET');
  add('P0.13','电源保留');
  if (h.extvcc_en !== 'P0.13') add(h.extvcc_en,'电源');
  if (h.lf_xtal) { add('P0.00','XL1'); add('P0.01','XL2'); }
  for (let i=0;i<48;i++) {
    if (i !== 18 && (pselResetMask & (1n << BigInt(i)))) add(gpioName(i),'RESET');
  }
  add(h.oled.sda,'SDA'); add(h.oled.scl,'SCL'); add(h.rgb.pin,'RGB');
  add(h.battery.pin,'电池'); add(h.selector.lock_pin,'锁定');
  add(h.selector.special_pin,'特殊层'); add(h.selector.mode_ain_pin,'模式');
  profile.keys.forEach(k => add(k.gpio,k.label || k.id));
  return owners;
}
function pinChoices() {
  const owners = pinOwners();
  return gpioOptions.map(pin => pin === 'NONE' ? ['null','未分配'] :
    [pin, pin + (owners.has(pin) ? ' · ' + owners.get(pin) : '')]);
}
function friendly(path) {
  return path.replace(/keys\[(\d+)\]/g, (_,i) => {
    const k = profile.keys[i];
    return k ? k.id + ' (' + k.label + ')' : '按键 ' + i;
  }).replaceAll('.gpio',' 引脚');
}
function locateError(path) {
  const match = /^keys\[(\d+)\](?:\.(\w+))?/.exec(path);
  if (match) {
    selectKey(Number(match[1]));
    const el = $('[data-key="' + (match[2] || 'x') + '"]');
    if (el?.closest('details')) $('#geometry').open = true;
    el?.focus();
  } else if (path.startsWith('hardware')) {
    openPage('hardware');
    const field = path.split('.').pop();
    const alias = {selector:'selector',rgb:'rgb_enabled',count:'rgb_count',max_ma:'rgb_max_ma',
      pin:path.includes('.rgb.') ? 'rgb_pin':'battery_pin', mode:'selector'};
    const el = $('[data-hw="' + (alias[field] || field) + '"]');
    el?.focus();
  } else openPage('dimensions');
}
function refreshViews(errors) {
  const wrong = new Set(errors.map(e => Number(/^keys\[(\d+)\]/.exec(e.path)?.[1])));
  $$('.key').forEach((el,i) => el.classList.toggle('wrong',wrong.has(i)));
  if (!$('#mapping').hidden) drawRows(wrong);
  if (!$('#viewer').hidden) drawPads();
}
function drawRows(wrong) {
  const query = $('#search').value.trim().toLowerCase(), filter = $('#filter').value;
  const rows = $('#rows');
  rows.replaceChildren();
  const options = pinChoices();
  profile.keys.forEach((key,i) => {
    if (![key.id,key.label,key.gpio,key.action].join(' ').toLowerCase().includes(query)) return;
    if ((filter === 'error' && !wrong.has(i)) || (filter === 'free' && key.gpio) ||
      (filter === 'changed' && !keyChanged(key))) return;
    const row = document.createElement('div');
    row.classList.toggle('wrong',wrong.has(i));
    row.classList.toggle('selected',i===selected);
    const button = document.createElement('button');
    button.textContent = key.label || key.id;
    button.title = key.id;
    button.onclick = () => selectKey(i);
    row.append(button);
    for (const name of ['gpio','action']) {
      const field = document.createElement('select');
      field.setAttribute('aria-label', key.id + ' ' + name);
      makeSelect(field, name === 'gpio' ? options : actions.map(a => [a,actionTitle(a)]));
      field.value = key[name] || 'null';
      field.onchange = () => {
        selected = i;
        capturing = false;
        const editor = $('[data-key=' + name + ']');
        editor.value = field.value;
        editor.dispatchEvent(new Event('change'));
        $('#rows [aria-label="' + CSS.escape(key.id + ' ' + name) + '"]')?.focus({preventScroll:true});
      };
      row.append(field);
    }
    rows.append(row);
  });
  if (!rows.children.length) rows.textContent = '没有匹配的按键';
}
$('#filter').onchange = $('#search').oninput = () => refreshViews(validateProfile(profile,pselResetMask));
function drawPads() {
  const owners = pinOwners(), pads = $('#pads');
  pads.replaceChildren();
  for (let i=0;i<48;i++) {
    const pin = gpioName(i), pad = document.createElement('button');
    const label = document.createElement('span');
    pad.textContent = pin;
    label.textContent = owners.get(pin) || '—';
    pad.append(label);
    const index = profile.keys.findIndex(k => k.gpio === pin);
    if (index >= 0) pad.onclick = () => selectKey(index);
    else pad.disabled = true;
    pads.append(pad);
  }
}
function showInputs(raw, down) {
  if (!$('#viewer').hidden)
    $$('#pads button').forEach((el,i) => el.classList.toggle('low', !(raw & (1n << BigInt(i)))));
  if (!down) return;
  const log = $('#log');
  if (!log.children.length) log.textContent = '';
  actions.forEach((action,i) => {
    if (!(down & (1<<i))) return;
    const entry = document.createElement('span');
    entry.textContent = actionTitle(action) + ' · HID ' + (i+1);
    log.prepend(entry);
    while (log.children.length > 12) log.lastChild.remove();
  });
}
$('#clear-log').onclick = () => $('#log').textContent = '等待按键输入';
initializeControls(openPage);
try { document.body.classList.toggle('dark',localStorage.getItem('hitbox.theme') === 'dark'); } catch {}
try {
  load(await fetchPreset('20cm_nrf.json'), true, '20cm_nrf.json');
} catch (e) {
  $('#error').textContent = e.message;
}
