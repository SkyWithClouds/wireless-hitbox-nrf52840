export const actions = [
  'UP',
  'DOWN',
  'LEFT',
  'RIGHT',
  ...Array.from({ length: 14 }, (_, i) => `A${i + 1}`),
  ...Array.from({ length: 5 }, (_, i) => `F${i + 1}`),
];
export const layers = [
  'UNMAPPED',
  'OPTIONS',
  'SHARE',
  'HOME',
  'TOUCHPAD',
  'CAPTURE',
  'PAIR',
  'RGB_TOGGLE',
  'OLED_TOGGLE',
];
const ain = new Set([2, 3, 4, 5, 28, 29, 30, 31]);
const gpioNumber = (value) => {
  if (value == null || value === 'NONE') return -1;
  const match = /^P([01])\.(\d{2})$/.exec(value);
  if (!match) throw new Error(`无效 GPIO ${value}`);
  const n = Number(match[2]) + Number(match[1]) * 32;
  if (Number(match[2]) >= 32 || n > 47) throw new Error(`GPIO 超出范围 ${value}`);
  return n;
};
const gpioName = (n) => (n < 0 ? 'NONE' : `P${n >= 32 ? 1 : 0}.${String(n % 32).padStart(2, '0')}`);
export { gpioNumber, gpioName };

// The same Draft 2020-12 profile is used in the standalone app and Node.
// Only the schema keywords used by this project's v1 file are needed here.
async function loadRules() {
  if (globalThis.__hitboxSchema) return globalThis.__hitboxSchema;
  const name = 'schemas/hitbox-profile-v1.schema.json';
  if (typeof document === 'undefined') {
    const fs = await import('node:fs/promises');
    return JSON.parse(await fs.readFile(new URL('../' + name, import.meta.url), 'utf8'));
  }
  for (const prefix of ['./', '../']) {
    const response = await fetch(prefix + name);
    if (response.ok) return response.json();
  }
  throw Error('无法加载配置规范');
}
const rules = await loadRules();
function structural(value, rule, path, errors) {
  const fail = (message) => errors.push({ path, message });
  if (rule.$ref) return structural(value, rules.$defs[rule.$ref.split('/').pop()], path, errors);
  if (
    rule.oneOf &&
    rule.oneOf.filter((choice) => {
      const list = [];
      structural(value, choice, path, list);
      return !list.length;
    }).length !== 1
  )
    fail('请检查引脚格式或形状尺寸');
  const type = value === null ? 'null' : Array.isArray(value) ? 'array' : typeof value;
  if (
    rule.type &&
    ![rule.type].flat().some((t) => t === type || (t === 'integer' && Number.isInteger(value)))
  )
    return fail('数据类型错误');
  if ((rule.enum && !rule.enum.includes(value)) || ('const' in rule && rule.const !== value))
    fail('不支持的选项');
  if (
    type === 'string' &&
    ([...value].length < rule.minLength ||
      [...value].length > rule.maxLength ||
      (rule.pattern && !new RegExp(rule.pattern).test(value)))
  )
    fail('文字长度或格式无效');
  if (
    type === 'number' &&
    (!Number.isFinite(value) ||
      value < rule.minimum ||
      value > rule.maximum ||
      value <= rule.exclusiveMinimum)
  )
    fail('数值超出范围');
  if (type === 'array') {
    if (value.length < rule.minItems || value.length > rule.maxItems) fail('数量超出范围');
    value.forEach((item, i) => structural(item, rule.items, path + '[' + i + ']', errors));
  }
  if (type === 'object') {
    for (const key of rule.required || [])
      if (!Object.hasOwn(value, key)) errors.push({ path: path + '.' + key, message: '缺少必填项' });
    for (const [key, item] of Object.entries(value)) {
      const child = path ? path + '.' + key : key;
      if (rule.properties && Object.hasOwn(rule.properties, key))
        structural(item, rule.properties[key], child, errors);
      else if (rule.additionalProperties === false) errors.push({ path: child, message: '未知字段' });
    }
  }
}

export function validateProfile(p, pselresetMask = 0n) {
  const errors = [];
  const issue = (path, message) => errors.push({ path, message });
  structural(p, rules, '', errors);
  if (errors.length) return errors;
  if (layoutMetadata(p).length > 3808) issue('layout', '布局超过 3808 字节');
  if (!p || p.schema !== 'hitbox-profile/v1')
    return [{ path: 'schema', message: '仅支持 hitbox-profile/v1' }];
  if (!p.meta?.name) issue('meta.name', '名称不能为空');
  if (!p.layout?.board || !(p.layout.board.width > 0) || !(p.layout.board.height > 0))
    issue('layout.board', '板框尺寸必须为正数');
  if (!Array.isArray(p.keys) || p.keys.length < 1 || p.keys.length > 23)
    issue('keys', '按键数量必须为 1..23');
  const ids = new Set();
  const board = p.layout.board;
  if (board.corner_radius > Math.min(board.width, board.height) / 2)
    issue('layout.board.corner_radius', '圆角超出板框');
  for (const [i, key] of p.keys.entries()) {
    if (ids.has(key.id)) issue('keys[' + i + '].id', '重复 ID');
    ids.add(key.id);
    if (key.x < 0 || key.x > board.width || key.y < 0 || key.y > board.height)
      issue('keys[' + i + ']', '按键中心超出板框');
  }
  const claimed = new Map();
  const take = (value, path) => {
    let n;
    try {
      n = gpioNumber(value);
    } catch (e) {
      issue(path, e.message);
      return;
    }
    if (n < 0) return;
    if (n === 18 || (n === 13 && path !== 'hardware.extvcc_en'))
      issue(path, gpioName(n) + ' 保留给复位或电源使能');
    if (claimed.has(n)) issue(path, `${gpioName(n)} 与 ${claimed.get(n)} 引脚冲突`);
    else claimed.set(n, path);
  };
  for (const [i, k] of (p.keys || []).entries()) {
    take(k.gpio, `keys[${i}].gpio`);
    if (!actions.includes(k.action)) issue(`keys[${i}].action`, '未知按键动作');
    if (k.layer && !layers.includes(k.layer)) issue(`keys[${i}].layer`, '未知特殊层绑定');
  }
  const seenActions = new Set();
  for (const [i, k] of (p.keys || []).entries()) {
    if (seenActions.has(k.action)) issue(`keys[${i}].action`, `重复动作 ${k.action}`);
    if (k.outputs && new Set(k.outputs).size !== k.outputs.length)
      issue(`keys[${i}].outputs`, '组合键中同一个动作只能选一次');
    if (!k.gpio && k.outputs?.length) issue(`keys[${i}].outputs`, '请先为组合键分配引脚');
    seenActions.add(k.action);
  }
  const h = p.hardware || {};
  if (!h.oled.enabled && (h.oled.sda || h.oled.scl || h.oled.addr))
    issue('hardware.oled', '关闭 OLED 时请清空引脚和地址');
  if (h.rgb.enabled !== Boolean(h.rgb.count) || (h.rgb.max_ma && h.rgb.max_ma < 2 * h.rgb.count))
    issue('hardware.rgb', '请检查开关、数量和静态电流预算');
  if (h.selector.mode === 'analog' && (h.selector.lock_pin || h.selector.special_pin))
    issue('hardware.selector', '模拟模式不能占用数字选择器脚');
  for (const field of ['sda', 'scl']) take(h.oled?.[field], `hardware.oled.${field}`);
  if (Boolean(h.oled?.sda) !== Boolean(h.oled?.scl)) issue('hardware.oled', 'SDA 与 SCL 必须同时配置');
  if (
    (h.oled?.enabled || h.oled?.sda != null) &&
    !(Number.parseInt(h.oled.addr, 16) >= 8 && Number.parseInt(h.oled.addr, 16) <= 0x77)
  )
    issue('hardware.oled.addr', 'I²C 地址须在 0x08..0x77');
  if (h.oled?.enabled && (h.oled.sda == null || h.oled.scl == null))
    issue('hardware.oled', '启用 OLED 时必须配置 SDA 与 SCL');
  take(h.rgb?.pin, 'hardware.rgb.pin');
  take(h.extvcc_en, 'hardware.extvcc_en');
  take(h.selector?.mode_ain_pin, 'hardware.selector.mode_ain_pin');
  take(h.selector?.lock_pin, 'hardware.selector.lock_pin');
  take(h.selector?.special_pin, 'hardware.selector.special_pin');
  if (h.selector?.mode === 'analog' && !ain.has(gpioNumber(h.selector.mode_ain_pin)))
    issue('hardware.selector.mode_ain_pin', '模拟选择器必须使用 AIN 引脚');
  if (h.selector?.mode === 'gpio' && !h.selector.lock_pin && !h.selector.special_pin)
    issue('hardware.selector', 'GPIO 选择器至少需要一个开关引脚');
  if (h.selector?.mode !== 'analog' && h.selector?.mode_ain_pin != null)
    issue('hardware.selector.mode_ain_pin', '非模拟选择器不能占用模式 AIN');
  if (h.selector?.mode === 'none' && (h.selector.lock_pin != null || h.selector.special_pin != null))
    issue('hardware.selector', '无选择器模式不能分配锁定或特殊层 GPIO');
  if (h.battery?.mode === 'external_ain') take(h.battery.pin, 'hardware.battery.pin');
  else if (h.battery?.pin != null) issue('hardware.battery.pin', '内部电池检测不能分配外部 GPIO');
  if (h.battery?.mode === 'external_ain' && !ain.has(gpioNumber(h.battery.pin)))
    issue('hardware.battery.pin', '电池 ADC 必须使用 AIN 引脚');
  if (
    h.battery?.mode === 'external_ain' &&
    (!(h.battery.divider_num >= h.battery.divider_den) ||
      !(h.battery.divider_den > 0) ||
      h.battery.divider_num > 65535)
  )
    issue('hardware.battery', '分压比例无效');
  if (h.lf_xtal && (claimed.has(0) || claimed.has(1)))
    issue('hardware.lf_xtal', '启用 LF 晶振时不能使用 P0.00/P0.01');
  for (let pin = 0; pin < 48; pin++)
    if (pselresetMask & (1n << BigInt(pin)) && claimed.has(pin))
      issue('hardware.gpio', `${gpioName(pin)} 与设备 PSELRESET 冲突`);
  if (h.defaults?.debounce_ms < 1 || h.defaults?.debounce_ms > 10)
    issue('hardware.defaults.debounce_ms', '范围必须为 1..10 ms');
  if (!['neutral'].includes(h.defaults?.socd)) issue('hardware.defaults.socd', 'SOCD 模式无效');
  if (
    h.rgb?.count > 48 ||
    h.rgb?.max_ma > 120 ||
    (h.rgb?.pin == null) !== (h.rgb?.count === 0) ||
    !['grb', 'grbw'].includes(h.rgb?.order)
  )
    issue('hardware.rgb', 'RGB GPIO、灯珠数量、格式或电流上限不一致');
  if (h.selector?.mode === 'analog') {
    const {
      normal_max_mv: n,
      special_min_mv: s1,
      special_max_mv: s2,
      lock_min_mv: l,
      valid_max_mv: v,
    } = h.selector;
    if (!(n < s1 && s1 <= s2 && s2 < l && l < v && v <= 3600))
      issue('hardware.selector', '模拟档位电压阈值必须严格递增');
  }
  return errors;
}

export function encodeHardware(p) {
  const errors = validateProfile(p);
  if (errors.length) throw new Error(errors.map((e) => `${e.path}: ${e.message}`).join('\n'));
  const out = new Uint8Array(256),
    dv = new DataView(out.buffer);
  out.fill(0);
  const keys = new Int8Array(out.buffer, 0, 23);
  keys.fill(-1);
  const slots = new Map(actions.map((a, i) => [a, i]));
  for (const k of p.keys) {
    const i = slots.get(k.action);
    keys[i] = gpioNumber(k.gpio);
    out[23 + i] = layers.indexOf(k.layer || 'UNMAPPED');
  }
  const h = p.hardware;
  out[46] = h.pull === 'internal_pullup' ? 1 : 0;
  out[47] = h.lf_xtal ? 1 : 0;
  dv.setUint32(
    48,
    p.keys.reduce((m, k) => (k.gpio ? m | (1 << slots.get(k.action)) : m), 0) >>> 0,
    true,
  );
  out[52] = gpioNumber(h.oled.sda);
  out[53] = gpioNumber(h.oled.scl);
  out[54] = h.oled.panel === 'sh1106' ? 1 : 0;
  out[55] = h.oled.addr ? Number.parseInt(h.oled.addr, 16) : 0;
  out[56] = gpioNumber(h.rgb.pin);
  out[57] = h.rgb.count;
  out[58] = h.rgb.order === 'grbw' ? 4 : 3;
  out[59] = h.rgb.max_ma;
  out[60] = gpioNumber(h.extvcc_en);
  out[61] = { none: 0, analog: 1, gpio: 2 }[h.selector.mode];
  out[62] = gpioNumber(h.selector.mode_ain_pin);
  out[63] = gpioNumber(h.selector.lock_pin);
  out[64] = gpioNumber(h.selector.special_pin);
  out[65] = h.battery.mode === 'external_ain' ? 1 : 0;
  out[66] = gpioNumber(h.battery.mode === 'external_ain' ? h.battery.pin : null);
  out[67] = { neutral: 0, up_priority: 1, last_win: 2 }[h.defaults.socd];
  const fields = ['normal_max_mv', 'special_min_mv', 'special_max_mv', 'lock_min_mv', 'valid_max_mv'];
  fields.forEach((f, i) => dv.setUint16(68 + i * 2, h.selector[f] || 0, true));
  dv.setUint16(78, h.battery.divider_num || 0, true);
  dv.setUint16(80, h.battery.divider_den || 0, true);
  out[82] = h.defaults.debounce_ms;
  out[83] = h.defaults.deep_sleep_min;
  const xinput = h.defaults.usb_mode === 'xinput';
  if (xinput || p.keys.some(k => k.outputs && (k.outputs.length !== 1 || k.outputs[0] !== k.action))) {
    out.set([0x58, 1, Number(xinput), 0], 84);
    for (const k of p.keys) {
      if (!k.gpio) continue;
      const mask = (k.outputs ?? [k.action]).reduce((bits, a) => bits | (1 << slots.get(a)), 0);
      dv.setUint32(88 + 4 * slots.get(k.action), mask, true);
    }
  }
  return out;
}

export function layoutMetadata(p) {
  const slots = new Map(actions.map((a, i) => [a, i]));
  const keys = Array(23).fill(null);
  p.keys.forEach((k) => {
    const { id, label, x, y, shape, d, w, h, rot } = k;
    keys[slots.get(k.action)] = { id, label, x, y, shape, d, w, h, rot };
  });
  return new TextEncoder().encode(JSON.stringify({ meta: p.meta, layout: p.layout, keys }));
}

export function decodeProfile(payload) {
  if (payload.length < 256) throw new Error('设备配置数据被截断');
  const hw = payload.subarray(0, 256),
    v = new DataView(hw.buffer, hw.byteOffset, hw.byteLength),
    metadata =
      payload.length === 256
        ? {
            meta: {
              name: '设备配置（无布局）',
              version: '1',
              mcu: 'nrf52840',
              notes: '仅示意，原设备未保存几何数据',
            },
            layout: {
              units: 'mm',
              origin: 'top-left',
              board: { width: 200, height: 100, corner_radius: 0 },
            },
            keys: actions.map((label, i) =>
              hw[i] === 255
                ? null
                : {
                    label,
                    id: label,
                    x: 15 + (i % 8) * 24,
                    y: 20 + Math.floor(i / 8) * 28,
                    d: 18,
                    shape: 'circle',
                  },
            ),
          }
        : JSON.parse(new TextDecoder('utf-8', { fatal: true }).decode(payload.subarray(256)));
  const keys = [];
  for (let i = 0; i < 23; i++)
    if (metadata.keys[i]) {
      const k = metadata.keys[i];
      keys.push({
        ...k,
        gpio: hw[i] === 255 ? null : gpioName(hw[i]),
        action: actions[i],
        layer: layers[hw[23 + i]] || 'UNMAPPED',
      });
    }
  const pin = (n) => (n === 255 ? -1 : n);
  const result = {
    schema: 'hitbox-profile/v1',
    meta: metadata.meta,
    layout: metadata.layout,
    keys,
    hardware: {
      pull: hw[46] ? 'internal_pullup' : 'external_pullup',
      lf_xtal: Boolean(hw[47]),
      battery: {
        mode: hw[65] ? 'external_ain' : 'internal_vddh',
        pin: pin(hw[66]) < 0 ? null : gpioName(pin(hw[66])),
        divider_num: v.getUint16(78, true) || undefined,
        divider_den: v.getUint16(80, true) || undefined,
      },
      selector: {
        mode: ['none', 'analog', 'gpio'][hw[61]],
        mode_ain_pin: pin(hw[62]) < 0 ? null : gpioName(pin(hw[62])),
        lock_pin: pin(hw[63]) < 0 ? null : gpioName(pin(hw[63])),
        special_pin: pin(hw[64]) < 0 ? null : gpioName(pin(hw[64])),
        normal_max_mv: v.getUint16(68, true),
        special_min_mv: v.getUint16(70, true),
        special_max_mv: v.getUint16(72, true),
        lock_min_mv: v.getUint16(74, true),
        valid_max_mv: v.getUint16(76, true),
      },
      oled: {
        enabled: hw[52] !== 255,
        sda: pin(hw[52]) < 0 ? null : gpioName(pin(hw[52])),
        scl: pin(hw[53]) < 0 ? null : gpioName(pin(hw[53])),
        panel: hw[54] ? 'sh1106' : 'ssd1306',
        addr: hw[55] ? `0x${hw[55].toString(16).padStart(2, '0')}` : null,
      },
      rgb: {
        enabled: hw[56] !== 255,
        pin: pin(hw[56]) < 0 ? null : gpioName(pin(hw[56])),
        count: hw[57],
        order: hw[58] === 4 ? 'grbw' : 'grb',
        max_ma: hw[59],
      },
      extvcc_en: pin(hw[60]) < 0 ? null : gpioName(pin(hw[60])),
      defaults: {
        socd: ['neutral', 'up_priority', 'last_win'][hw[67]],
        debounce_ms: hw[82],
        deep_sleep_min: hw[83],
      },
    },
  };
  for (const group of [result.hardware.selector, result.hardware.battery]) {
    for (const [name, value] of Object.entries(group))
      if (value === undefined || (name.endsWith('_mv') && !value)) delete group[name];
  }
  if (hw[84] === 0x58 && hw[85] === 1) {
    result.hardware.defaults.usb_mode = hw[86] ? 'xinput' : 'hid';
    for (const key of result.keys) {
      const slot = actions.indexOf(key.action);
      const bits = v.getUint32(88 + slot * 4, true);
      if (key.gpio && bits !== (1 << slot))
        key.outputs = actions.filter((_, i) => bits & (1 << i));
    }
  }
  const encoded = encodeHardware(result);
  if (encoded.some((b, i) => hw[i] !== b)) throw Error('布局与设备硬件块不匹配，已中止还原');
  return result;
}
