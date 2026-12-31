import {
  actions,
  validateProfile,
  encodeHardware,
  layoutMetadata,
  gpioName,
} from '../schema.mjs';
import {
  defaults,
  modes,
  previewModes,
  fixedWritableModes,
  normalizeOutputs,
  usbModeForMode,
} from './tables.mjs';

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

function keyActionOutputs(key) {
  if (Array.isArray(key.outputs)) {
    return [...new Set(key.outputs.filter((action) => actions.includes(action)))];
  }
  return actions.includes(key.action) ? [key.action] : [];
}

function outputsEqual(a, b) {
  return a.length === b.length && a.every((value, index) => value === b[index]);
}

function isSelfOutputs(outputs, action) {
  return outputs.length === 1 && outputs[0] === action;
}

/**
 * Convert an official/imported hitbox-profile/v1 into the editable v3 layout model.
 * key.action remains the unique physical slot; optional key.outputs lists the
 * logical actions emitted by that slot (omitted = itself, [] = disabled).
 * Every preview mode is derived from those logical outputs.
 */
export function v1ProfileToLayout(profile) {
  const board = profile.layout.board;
  const count = profile.keys.length;
  let kind = 'custom';
  if (Math.abs(board.width - 200) < 0.01 && Math.abs(board.height - 100) < 0.01 && [18,19].includes(count))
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

  const modeKeys = Object.keys(modes);
  const maps = Object.fromEntries(modeKeys.map((m) => [m, {}]));
  for (const rawKey of profile.keys) {
    const selected = keyActionOutputs(rawKey);
    for (const mode of modeKeys) {
      const list = [];
      for (const action of selected) {
        const index = actions.indexOf(action);
        const value = index >= 0 ? defaults[mode]?.[index] : null;
        if (value && value !== '禁用' && !list.includes(value)) list.push(value);
      }
      maps[mode][rawKey.id] = list;
    }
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
      ? '仅预览，设备只支持 XInput 与 HID 模式写入'
      : '设备只支持 XInput 与 HID 模式写入';
    add(`${modeLabel(mode)} ${why}`);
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
 * Project the v3 draft onto the v1 profile stored by firmware.
 *
 * key.action remains the unique physical slot; the selected outputs of the
 * current XInput/HID mode are written as logical action masks in key.outputs
 * (omitted when it is just the slot itself, [] when disabled). Duplicate
 * outputs across keys and multiple outputs on one key are valid; GPIO
 * uniqueness and hardware validation stay enforced by validateProfile.
 * XInput consumes 5286 (XInput + WebHID); HID consumes 5285 (HID + WebHID).
 */
export function convertDraftToProfile(draft, options, pselResetMask = 0n) {
  const issues = featureIssues(draft, options);
  const errors = [];
  const actionMap = [];
  const mode = options.mode;
  const writableMode = fixedWritableModes.includes(mode);
  const usbMode = usbModeForMode(mode);
  const keysIn = draft?.board?.keys || [];
  const plans = new Map();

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
    if (!actions.includes(key.action)) issues.push(`${label} 的物理槽位动作「${key.action}」无效`);

    const outputLabels = normalizeOutputs(draft.maps?.[mode]?.[key.id]);
    const outputText = outputLabels.join(' + ') || '禁用';

    if (!writableMode) {
      actionMap.push({
        id: key.id,
        label: key.label,
        output: outputText,
        outputs: null,
        action: null,
        previous: key.action,
      });
      continue;
    }

    const mappedActions = [];
    let failed = false;
    for (const output of outputLabels) {
      const candidates = outputCandidates(mode, output);
      if (!candidates.length) {
        issues.push(
          `${key.label || key.id} 的输出「${output}」在 ${modeLabel(mode)} 固定输出表中没有对应逻辑动作`,
        );
        failed = true;
        continue;
      }
      const target = candidates[0];
      if (!mappedActions.includes(target)) mappedActions.push(target);
    }
    if (mappedActions.length > 23) {
      issues.push(`${label} 同时选择的输出超过 23 个`);
      failed = true;
    }
    actionMap.push({
      id: key.id,
      label: key.label,
      output: outputText,
      outputs: failed ? null : mappedActions,
      action: mappedActions.length === 1 && !failed ? mappedActions[0] : null,
      previous: key.action,
    });
    if (!failed) plans.set(key.id, mappedActions);
  }

  // Keep actionMap in the physical key display order.
  const byId = new Map(actionMap.map((entry) => [entry.id, entry]));
  const orderedMap = keysIn.map(
    (key) =>
      byId.get(key.id) || {
        id: key.id,
        label: key.label,
        output: normalizeOutputs(draft.maps?.[mode]?.[key.id]).join(' + ') || '禁用',
        outputs: null,
        action: null,
        previous: key.action,
      },
  );

  let profile = null;
  let hw = null;
  let layoutBytes = null;
  let payload = null;
  let requiresExtension = usbMode === 'xinput';
  const convertedKeys = [];
  if (writableMode && orderedMap.every((entry) => Array.isArray(entry.outputs))) {
    for (const key of keysIn) {
      const entry = byId.get(key.id);
      const outputs = entry.outputs;
      const out = {
        id: key.id,
        label: key.label,
        gpio: key.gpio,
        action: key.action,
        x: key.x,
        y: key.y,
      };
      if (!isSelfOutputs(outputs, key.action)) {
        out.outputs = outputs;
        requiresExtension = true;
      }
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
      usb_mode: usbMode,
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

  const changed = orderedMap.filter(
    (entry) => Array.isArray(entry.outputs) && !isSelfOutputs(entry.outputs, entry.previous),
  );
  return {
    mode,
    usbMode,
    requiresExtension,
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
  const usb = profile.hardware?.defaults?.usb_mode === 'xinput' ? 'XInput' : 'HID';
  return `${profile.meta.name} · ${profile.keys.length} 键 / ${gpioCount} 引脚 · ${profile.layout.board.width} × ${profile.layout.board.height} mm · ${usb}`;
}

export function gpioLabel(n) {
  return gpioName(n);
}
