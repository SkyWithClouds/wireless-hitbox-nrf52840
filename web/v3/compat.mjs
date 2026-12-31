import {
  actions,
  validateProfile,
  encodeHardware,
  layoutMetadata,
  gpioName,
} from '../schema.mjs';
import { defaults, modes, previewModes, fixedWritableModes } from './tables.mjs';

const clone = (value) => JSON.parse(JSON.stringify(value));

export const DEFAULT_HARDWARE = {
  lf_xtal: false,
  pull: 'internal_pullup',
  battery: { mode: 'internal_vddh', pin: null },
  selector: {
    mode: 'none',
    mode_ain_pin: null,
    lock_pin: null,
    special_pin: null,
  },
  oled: { enabled: false, sda: null, scl: null, panel: 'ssd1306', addr: null },
  rgb: { enabled: false, pin: null, count: 0, order: 'grb', max_ma: 0 },
  extvcc_en: 'P0.13',
  defaults: { socd: 'neutral', debounce_ms: 5, deep_sleep_min: 5 },
};

function emptyHardware() {
  return clone(DEFAULT_HARDWARE);
}

function normalizeHardware(hardware) {
  const h = clone(hardware || emptyHardware());
  if (!h.battery) h.battery = clone(DEFAULT_HARDWARE.battery);
  if (!h.selector) h.selector = clone(DEFAULT_HARDWARE.selector);
  if (!h.oled) h.oled = clone(DEFAULT_HARDWARE.oled);
  if (!h.rgb) h.rgb = clone(DEFAULT_HARDWARE.rgb);
  if (!h.defaults) h.defaults = clone(DEFAULT_HARDWARE.defaults);
  return h;
}

function normalizeMeta(draft) {
  const src = draft.meta && typeof draft.meta === 'object' ? clone(draft.meta) : {};
  const meta = {
    name: draft.name || src.name || '未命名布局',
    version: src.version || '1.0',
    mcu: src.mcu || 'nrf52840_supermini',
  };
  if (typeof src.notes === 'string' && src.notes.length <= 200) meta.notes = src.notes;
  return meta;
}

function profileLayoutOf(draft) {
  const shell = draft.board.shell;
  const src = draft.profileLayout && typeof draft.profileLayout === 'object' ? draft.profileLayout : {};
  const result = {
    units: src.units || 'mm',
    origin: src.origin || 'top-left',
    board: {
      width: shell.w,
      height: shell.h,
      corner_radius: shell.r,
    },
  };
  if (Array.isArray(src.cutouts)) result.cutouts = clone(src.cutouts);
  if (Object.prototype.hasOwnProperty.call(src, 'oled_box')) result.oled_box = clone(src.oled_box);
  return result;
}

function cutoutsOf(profileLayout) {
  const out = [];
  if (Array.isArray(profileLayout?.cutouts)) out.push(...clone(profileLayout.cutouts));
  if (profileLayout?.oled_box) out.push({ ...clone(profileLayout.oled_box), label: 'OLED' });
  return out;
}

/**
 * Convert an official/imported hitbox-profile/v1 into the editable v3 layout model.
 * The v3 model keeps per-mode preview bindings; for v1 devices those preview tables
 * are always derived from the stored logical action.
 */
export function v1ProfileToLayout(profile) {
  const board = profile.layout.board;
  const count = profile.keys.length;
  let kind = 'custom';
  if (Math.abs(board.width - 200) < 0.01 && Math.abs(board.height - 100) < 0.01 && count === 19)
    kind = 'twenty';
  else if (Math.abs(board.width - 301) < 0.01 && Math.abs(board.height - 201) < 0.01 && count === 17)
    kind = 'micro';
  else if (Math.abs(board.width - 300) < 0.01 && Math.abs(board.height - 200) < 0.01 && count === 22)
    kind = 'pro';

  const keys = profile.keys.map((k) => {
    const key = {
      id: k.id,
      label: k.label,
      gpio: k.gpio || '',
      action: k.action,
      x: k.x,
      y: k.y,
    };
    if (k.shape === 'circle') key.d = k.d;
    else {
      key.w = k.w;
      key.h = k.h;
      if (k.rot !== undefined) key.rot = k.rot;
    }
    key.layer = k.layer || 'UNMAPPED';
    return key;
  });

  const maps = Object.fromEntries(Object.keys(modes).map((m) => [m, {}]));
  for (const key of keys) {
    const index = actions.indexOf(key.action);
    for (const mode of Object.keys(modes))
      maps[mode][key.id] = index >= 0 ? defaults[mode][index] || '禁用' : '禁用';
  }

  const layout = {
    name: profile.meta.name,
    kind,
    board: {
      keys,
      shell: { x: 0, y: 0, w: board.width, h: board.height, r: board.corner_radius },
      seq: 0,
    },
    send: { x: {}, hid: {} },
    boot: {},
    maps,
    hardware: normalizeHardware(profile.hardware),
    meta: clone(profile.meta),
    profileLayout: clone(profile.layout),
  };

  if (kind === 'custom' || kind === 'pro') {
    layout.stock = {
      name: profile.meta.name,
      w: board.width,
      h: board.height,
      r: board.corner_radius,
      keys: clone(keys),
      cuts: cutoutsOf(profile.layout),
      profileLayout: clone(profile.layout),
      hardware: normalizeHardware(profile.hardware),
      meta: clone(profile.meta),
    };
  }
  return layout;
}

export function layoutToProfileBasics(draft, type = 'draft') {
  return {
    schema: 'hitbox-profile/v1',
    meta: normalizeMeta(draft),
    hardware: normalizeHardware(draft.hardware),
    layout: profileLayoutOf(draft),
  };
}

function modeLabel(mode) {
  return modes[mode] || mode;
}

function outputCandidates(mode, output) {
  const table = defaults[mode] || [];
  const result = [];
  for (let i = 0; i < table.length; i++) if (table[i] === output) result.push(actions[i]);
  return result;
}

function featureIssues(draft, options) {
  const issues = [];
  const add = (text) => {
    if (!issues.includes(text)) issues.push(text);
  };
  const mode = options.mode;
  if (!fixedWritableModes.includes(mode)) {
    const why = previewModes.includes(mode)
      ? '仅预览，v1 本体不支持该输入模式'
      : 'v1 本体不支持该输入模式';
    add(`${modeLabel(mode)} ${why}；写入的是逻辑动作，不能更改接收器 USB 输出模式，也不会切换有线协议（CAFE:5285 实机固定为 Generic HID），XInput 仅作映射参考`);
  }
  if (options.mix) add('键鼠混合输入仅预览，v1 本体无法保存');
  if (options.stick && options.stick !== 'dpad')
    add('左/右摇杆方向模式仅预览，v1 固定输出表不支持');
  if (options.lock) add('赛事锁仅预览，v1 配置不保存赛事锁状态');
  const boot = draft.boot && typeof draft.boot === 'object' ? draft.boot : {};
  if (Object.keys(boot).some((id) => boot[id]))
    add('启动输入模式仅预览，v1 配置不保存启动按键规则');
  for (const m of ['x', 'hid']) {
    const send = draft.send?.[m];
    if (send && Object.values(send).some(Boolean))
      add('单键键盘/鼠标映射仅预览，v1 本体不支持');
  }
  return issues;
}

/**
 * Project the v3 draft onto the single logical-action table stored by v1 firmware.
 * XInput is only a mapping reference. Wired CAFE:5285 outputs Generic HID
 * (hat switch + Button 1..19 for A1..A14/F1..F5). The default 8K HID receiver
 * on PCB4_1 (AT32 receiver/device.c, 7d0ea8e) uses a different fixed 23-button
 * table: directions = Button 1..4, A1..A14 = Button 5..18, F1..F5 = Button
 * 19..23. v1 stores logical actions and each output converts with its own table.
 * Representable rebindings become the matching 23-bit logical action. Anything
 * unrepresentable is reported as a blocking issue instead of being dropped.
 */
export function convertDraftToProfile(draft, options, pselResetMask = 0n) {
  const issues = featureIssues(draft, options);
  const errors = [];
  const actionMap = [];
  const mode = options.mode;
  const table = defaults[mode];
  const writableMode = fixedWritableModes.includes(mode);
  const keysIn = draft?.board?.keys || [];

  if (!keysIn.length) issues.push('布局没有按键');
  const shell = draft?.board?.shell || { x: 0, y: 0, w: 0, h: 0, r: 0 };
  if (Number(shell.x) !== 0 || Number(shell.y) !== 0)
    issues.push('外壳偏移量无法保存到 v1 布局，请将外壳左上角恢复为 0, 0');

  for (const key of keysIn) {
    const label = `${key.label || key.id}（${key.id}）`;
    if (!key.gpio) issues.push(`${label} 未分配 GPIO，禁止写入设备`);
    if (key.bean) issues.push(`${label} 为弯豆键，v1 配置仅支持圆键或矩形键`);
    if (!key.bean && !(key.d > 0) && !(key.w > 0 && key.h > 0))
      issues.push(`${label} 缺少有效的按键尺寸`);
  }

  const used = new Map();
  const disabledKeys = [];
  if (writableMode && table) {
    for (const key of keysIn) {
      const output = draft.maps?.[mode]?.[key.id] || '禁用';
      const prev = key.action;
      if (output === '禁用') {
        disabledKeys.push({ key, output });
        continue;
      }
      const candidates = outputCandidates(mode, output);
      if (!candidates.length) {
        issues.push(
          `${key.label || key.id} 的输出「${output}」在 v1 ${modeLabel(mode)} 固定输出表中没有对应逻辑动作`,
        );
        actionMap.push({ id: key.id, label: key.label, output, action: null, previous: prev });
        continue;
      }
      let target = candidates.includes(prev) ? prev : candidates[0];
      if (used.has(target)) {
        const free = candidates.find((a) => !used.has(a));
        if (free) target = free;
        else {
          issues.push(
            `${key.label || key.id} 与 ${used.get(target)} 争用逻辑动作 ${target}，无法写入`,
          );
          actionMap.push({ id: key.id, label: key.label, output, action: null, previous: prev });
          continue;
        }
      }
      used.set(target, key.id);
      actionMap.push({ id: key.id, label: key.label, output, action: target, previous: prev });
    }

    const disabledSlots = table
      .map((out, i) => (out === '禁用' ? actions[i] : null))
      .filter(Boolean);
    for (const { key, output } of disabledKeys) {
      const prev = key.action;
      let target =
        disabledSlots.includes(prev) && !used.has(prev)
          ? prev
          : disabledSlots.find((a) => !used.has(a));
      if (!target) {
        issues.push(
          `${key.label || key.id} 设为禁用：v1 ${modeLabel(mode)} 固定表没有空闲的禁用逻辑槽位`,
        );
        actionMap.push({ id: key.id, label: key.label, output, action: null, previous: prev });
        continue;
      }
      used.set(target, key.id);
      actionMap.push({ id: key.id, label: key.label, output, action: target, previous: prev });
    }
  } else {
    for (const key of keysIn) {
      const output = draft.maps?.[mode]?.[key.id] || '禁用';
      actionMap.push({
        id: key.id,
        label: key.label,
        output,
        action: null,
        previous: key.action,
      });
    }
  }

  // Keep actionMap in the physical key display order even when some entries failed.
  const byId = new Map(actionMap.map((entry) => [entry.id, entry]));
  const orderedMap = keysIn.map(
    (key) =>
      byId.get(key.id) || {
        id: key.id,
        label: key.label,
        output: draft.maps?.[mode]?.[key.id] || '禁用',
        action: null,
        previous: key.action,
      },
  );

  let profile = null;
  let hw = null;
  let layoutBytes = null;
  let payload = null;
  const convertedKeys = [];
  if (writableMode && orderedMap.every((entry) => entry.action)) {
    for (const key of keysIn) {
      const entry = byId.get(key.id);
      const out = {
        id: key.id,
        label: key.label,
        gpio: key.gpio,
        action: entry.action,
        x: key.x,
        y: key.y,
      };
      if (key.bean) continue;
      if (key.d > 0) {
        out.shape = 'circle';
        out.d = key.d;
      } else {
        out.shape = 'rect';
        out.w = key.w;
        out.h = key.h;
        if (key.rot !== undefined) out.rot = key.rot;
      }
      out.layer = key.layer || 'UNMAPPED';
      convertedKeys.push(out);
    }

    const basics = layoutToProfileBasics(draft, 'device');
    basics.hardware.defaults = {
      ...basics.hardware.defaults,
      socd: 'neutral',
      debounce_ms: Number.isInteger(options.debounce)
        ? options.debounce
        : basics.hardware.defaults.debounce_ms,
      deep_sleep_min: Number.isInteger(options.sleep)
        ? options.sleep
        : basics.hardware.defaults.deep_sleep_min,
    };
    profile = {
      schema: 'hitbox-profile/v1',
      meta: basics.meta,
      hardware: basics.hardware,
      layout: basics.layout,
      keys: convertedKeys,
    };
    const validation = validateProfile(profile, pselResetMask);
    for (const error of validation) {
      errors.push(error);
      const text = `${error.path} · ${error.message}`;
      if (!issues.includes(text)) issues.push(text);
    }
    if (!validation.length) {
      try {
        hw = encodeHardware(profile);
        layoutBytes = layoutMetadata(profile);
        if (layoutBytes.length > 3808) {
          issues.push(`布局数据 ${layoutBytes.length} 字节，超过 3808 字节上限`);
          layoutBytes = null;
        } else {
          payload = new Uint8Array(hw.length + layoutBytes.length);
          payload.set(hw);
          payload.set(layoutBytes, 256);
        }
      } catch (error) {
        const text = error.message || String(error);
        issues.push(text);
        errors.push({ path: 'profile', message: text });
      }
    }
  }

  const changed = orderedMap.filter((entry) => entry.action && entry.action !== entry.previous);
  return {
    mode,
    canWrite: issues.length === 0 && Boolean(profile && hw && layoutBytes && payload),
    issues,
    errors,
    featureIssues: issues.filter((x) => !errors.some((e) => x === `${e.path} · ${e.message}`)),
    profile,
    hw,
    layoutBytes,
    payload,
    actionMap: orderedMap,
    changed,
    pselResetMask,
  };
}

export function profileSummary(profile) {
  if (!profile) return '';
  const gpioCount = profile.keys.filter((k) => k.gpio).length;
  return `${profile.meta.name} · ${profile.keys.length} 键 / ${gpioCount} 引脚 · ${profile.layout.board.width} × ${profile.layout.board.height} mm`;
}

export function gpioLabel(n) {
  return gpioName(n);
}
