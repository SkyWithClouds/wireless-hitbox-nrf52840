import { actions } from '../schema.mjs';

export const dirs = ['↑', '↓', '←', '→'];
export const dirLabels = ['上', '下', '左', '右'];
// Wired CAFE:5285 standard HID gamepad (firmware/nrf52840_rf/src/wired_usb.c):
// logical bits 0..3 become the hat switch, bits 4..22 become buttons 1..19
// in A1..A14, F1..F5 order. The default 8K HID receiver on PCB4_1 (AT32
// receiver/device.c, 7d0ea8e) uses a different 23-button table: directions
// are Button 1..4, A1..A14 are Button 5..18, F1..F5 are Button 19..23.
export const hidDirs = ['方向帽 上', '方向帽 下', '方向帽 左', '方向帽 右'];
export const hid = [
  ...hidDirs,
  ...Array.from({ length: 19 }, (_, i) => 'Button ' + (i + 1)),
];
// Receiver 23-button numbering and the pre-alignment v3 hid table:
// Button 1..23 for [directions, A1..A14, F1..F5]. Keep it only to migrate
// old local storage once without shifting logical actions.
export const legacyHid = actions.map((_, i) => 'Button ' + (i + 1));
export const HID_MAPPING_VERSION = 2;
const legacyHidToHid = Object.fromEntries(legacyHid.map((value, i) => [value, hid[i]]));

export const xinput = [
  ...dirLabels.map((x) => '十字键 ' + x),
  'A',
  'B',
  'X',
  'Y',
  'LB',
  'RB',
  'LT',
  'RT',
  'LS',
  'RS',
  'LX+',
  'LY+',
  'RX+',
  'RY+',
  'Start',
  'Back',
  'Guide',
  '禁用',
  '禁用',
];
export const km = [
  'W',
  'S',
  'A',
  'D',
  'J',
  'K',
  'L',
  'U',
  'I',
  'O',
  'P',
  'H',
  '鼠标左键',
  '鼠标右键',
  'Q',
  'E',
  'R',
  'T',
  'Enter',
  'Esc',
  'Tab',
  'Space',
  'Backspace',
];
export const keyboard = [
  ...'ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789',
  'Enter',
  'Esc',
  'Space',
  'Tab',
  'Backspace',
  'Shift',
  'Ctrl',
  'Alt',
  '↑',
  '↓',
  '←',
  '→',
  '鼠标左键',
  '鼠标右键',
  '鼠标中键',
  '滚轮向上',
  '滚轮向下',
  '鼠标上移',
  '鼠标下移',
  '鼠标左移',
  '鼠标右移',
];
export const modes = {
  x: 'XInput（CAFE:5286）',
  ps4: 'PS4',
  ps5: 'PS5',
  ps3: 'PS3',
  sw: 'Nintendo Switch',
  hid: 'Generic HID（CAFE:5285）',
  km: '键盘',
};
// Normalize a per-key binding (legacy string or array) to a unique list of
// selected outputs. '禁用' and empty selections mean no output.
export function normalizeOutputs(value) {
  const list = Array.isArray(value) ? value : typeof value === 'string' ? [value] : [];
  return [...new Set(list.filter((item) => typeof item === 'string' && item && item !== '禁用'))];
}
export function usbModeForMode(mode) {
  return mode === 'x' ? 'xinput' : 'hid';
}
export function usbModeLabel(mode) {
  return mode === 'xinput' ? 'XInput' : 'HID';
}
const ps = [...xinput.slice(0, 4), '×', '○', '□', '△', 'L1', 'R1', 'L2', 'R2', 'L3', 'R3', 'LX+', 'LY+', 'RX+', 'RY+', 'Options', 'Share', 'PS', '触摸板', '禁用'];
const sw = [...xinput.slice(0, 4), 'B', 'A', 'Y', 'X', 'L', 'R', 'ZL', 'ZR', 'LS', 'RS', 'LX+', 'LY+', 'RX+', 'RY+', '+', '−', 'Home', '截图', '禁用'];
export const defaults = {
  x: xinput,
  ps4: ps,
  ps5: [...ps.slice(0, 19), 'Create', 'PS', '触摸板', '禁用'],
  ps3: [...ps.slice(0, 18), 'Start', 'Select', 'PS', '禁用', '禁用'],
  sw,
  hid,
  km,
};
export const outputs = Object.fromEntries(
  Object.keys(modes).map((m) => [m, [...new Set([...(m === 'km' ? keyboard : defaults[m]), '禁用'])]]),
);
// Keyboard/mouse and host modes are preview-only for the v1 universal TX protocol.
export const previewModes = ['ps3', 'ps4', 'ps5', 'sw', 'km'];
export const modeKeys = Object.keys(modes);
export const fixedWritableModes = ['x', 'hid'];

export function migrateLegacyHidMap(map) {
  if (!map || typeof map !== 'object') return map;
  const migrateValue = (value) =>
    Object.prototype.hasOwnProperty.call(legacyHidToHid, value)
      ? legacyHidToHid[value]
      : value;
  for (const [id, value] of Object.entries(map)) {
    if (Array.isArray(value)) map[id] = [...new Set(value.map(migrateValue))];
    else if (typeof value === 'string') map[id] = migrateValue(value);
  }
  return map;
}

export function migrateLegacyHidLayout(layout) {
  const map = layout?.maps?.hid;
  if (map && typeof map === 'object') migrateLegacyHidMap(map);
  return layout;
}

export function migrateV3State(state) {
  if (!state || typeof state !== 'object') return false;
  if (state.hidMappingVersion === HID_MAPPING_VERSION) return false;
  for (const layout of Array.isArray(state.library) ? state.library : [])
    migrateLegacyHidLayout(layout);
  migrateLegacyHidLayout(state.draft);
  if (state.applied?.layout) migrateLegacyHidLayout(state.applied.layout);
  state.hidMappingVersion = HID_MAPPING_VERSION;
  return true;
}
