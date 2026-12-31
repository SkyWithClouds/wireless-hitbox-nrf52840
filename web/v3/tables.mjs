import { actions } from '../schema.mjs';

export const dirs = ['↑', '↓', '←', '→'];
export const dirLabels = ['上', '下', '左', '右'];
export const hid = actions.map((_, i) => 'Button ' + (i + 1));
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
  x: 'XInput',
  ps4: 'PS4',
  ps5: 'PS5',
  ps3: 'PS3',
  sw: 'Nintendo Switch',
  hid: 'Generic HID（DInput）',
  km: '键盘',
};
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
