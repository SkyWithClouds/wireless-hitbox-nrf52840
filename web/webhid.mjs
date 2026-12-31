import { crc32 } from './uf2_pack.mjs';
const FRAME = 64,
  PAYLOAD = 58;
const statuses = [
  '正常',
  '长度或范围错误',
  'CRC 校验失败',
  '硬件或网络配置无效',
  'Flash 校验失败',
  '未知命令',
  '设备忙',
];
export const TELEMETRY_LENGTH = 16;
// Composite wired firmware uses a new PID so Windows cannot reuse a cached
// single-interface configuration; old CAFE:5284 devices remain selectable.
export const HID_DEVICE_FILTERS = [
  { vendorId: 0xcafe, productId: 0x5286, usagePage: 0xff00, usage: 1 },
  { vendorId: 0xcafe, productId: 0x5285, usagePage: 0xff00, usage: 1 },
  { vendorId: 0xcafe, productId: 0x5284, usagePage: 0xff00, usage: 1 },
];
const telemetrySources = ['none', 'internal_vddh', 'external_ain'];
export function parseTelemetry(bytes) {
  if (!bytes || bytes.length !== TELEMETRY_LENGTH) throw Error('遥测长度错误');
  if (bytes[0] !== 1) throw Error('固件遥测版本不兼容');
  const source = telemetrySources[bytes[3]];
  if (!source) throw Error('遥测来源无效');
  if (bytes[4] > 1) throw Error('遥测供电状态无效');
  const percent = bytes[5];
  if (percent !== 0xff && percent > 100) throw Error('遥测电量越界');
  const v = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength),
    caps = bytes[1],
    validity = bytes[2],
    age = v.getUint32(12, true);
  return {
    version: 1,
    capabilities: {
      mv: !!(caps & 1),
      age: !!(caps & 2),
      usb: !!(caps & 4),
      cellSource: !!(caps & 8),
      railSource: !!(caps & 16),
      configWrite: !!(caps & 32),
    },
    valid: !!(validity & 1),
    fresh: !!(validity & 2),
    cell: !!(validity & 4),
    estimateValid: !!(validity & 8),
    source,
    usbPresent: bytes[4] === 1,
    rawMv: v.getUint16(6, true),
    mv: v.getUint16(8, true),
    percent: percent === 0xff ? null : percent,
    sampleSeq: v.getUint16(10, true),
    ageMs: age === 0xffffffff ? null : age,
  };
}
export class HitboxHID {
  device = null;
  seq = 0;
  pending = null;
  info = null;
  telemetrySupported = null;
  async connect() {
    if (!navigator.hid) throw Error('WebHID 需要支持该功能的 Chrome 或 Edge 安全上下文');
    const devices = await navigator.hid.requestDevice({
      filters: HID_DEVICE_FILTERS,
    });
    if (!devices.length) return false;
    this.device = devices[0];
    try {
      await this.device.open();
      this.device.addEventListener('inputreport', this.input);
      await this.refresh();
      return true;
    } catch (error) {
      await this.disconnect();
      throw error;
    }
  }
  input = (e) => {
    const pending = this.pending;
    if (!pending || e.reportId !== 0 || e.data.byteLength !== FRAME) return;
    const b = new Uint8Array(e.data.buffer, e.data.byteOffset, FRAME);
    if (b[0] !== (pending.cmd | 128) || b[1] !== pending.seq) return;
    const len = e.data.getUint16(4, true);
    if (b[2]) pending.reject(Error(statuses[b[2]] || '设备错误'));
    else if (b[3] || len > PAYLOAD || len !== pending.length)
      pending.reject(Error('响应长度或保留位错误'));
    else pending.resolve(b.slice(6, 6 + len));
  };
  async command(cmd, payload = new Uint8Array(), length = 0) {
    if (!this.device?.opened) throw Error('尚未连接设备');
    if (this.pending) throw Error('设备忙');
    const seq = this.seq++ & 255,
      frame = new Uint8Array(FRAME);
    frame.set([cmd, seq, 0, 0, payload.length, 0]);
    frame.set(payload, 6);
    let timer;
    try {
      return await new Promise((resolve, reject) => {
        this.pending = { cmd, seq, length, resolve, reject };
        timer = setTimeout(() => reject(Error('设备响应超时')), 3000);
        this.device.sendReport(0, frame).catch(reject);
      });
    } finally {
      clearTimeout(timer);
      this.pending = null;
    }
  }
  async refresh() {
    const info = await this.command(1, undefined, 33),
      v = new DataView(info.buffer);
    if (
      v.getUint16(3, true) !== 1 ||
      info[5] > 1 ||
      v.getUint16(10, true) !== 256 ||
      v.getUint16(12, true) > 3808 ||
      v.getUint16(14, true) !== 4096
    )
      throw Error('固件配置格式不兼容');
    this.info = info;
    return info;
  }
  async readConfig() {
    const info = await this.refresh();
    if (!info[5]) throw Error('设备尚未配置');
    const total = 256 + new DataView(info.buffer).getUint16(12, true);
    const result = new Uint8Array(total);
    for (let offset = 0; offset < total; offset += 58) {
      const n = Math.min(58, total - offset);
      result.set(await this.command(2, Uint8Array.of(offset, offset >> 8, n, 0), n), offset);
    }
    return result;
  }
  async writeConfig(payload) {
    if (payload[84] === 0x58 && this.info?.[0] === 1 && this.info[1] === 0)
      throw Error('请先升级键盘固件，再写入组合键、重复映射或 XInput 配置。');
    if (payload.length < 256 || payload.length > 4064) throw Error('配置长度超限');
    const begin = new Uint8Array(7),
      v = new DataView(begin.buffer);
    v.setUint16(1, payload.length, true);
    v.setUint32(3, crc32(payload), true);
    await this.command(3, begin);
    for (let offset = 0; offset < payload.length; offset += 54) {
      const n = Math.min(54, payload.length - offset);
      const chunk = Uint8Array.of(1, offset, offset >> 8, n, ...payload.subarray(offset, offset + n));
      await this.command(3, chunk);
    }
    const generation = await this.command(3, Uint8Array.of(2), 4);
    const check = await this.readConfig();
    if (
      !generation.every((x, i) => this.info[6 + i] === x) ||
      check.length !== payload.length ||
      check.some((x, i) => payload[i] !== x)
    )
      throw Error('写入和回读不匹配');
  }
  rebootUF2() {
    return this.command(5, Uint8Array.of(0x42, 0x48, 0x42, 0x57));
  }
  async erase() {
    await this.command(6, Uint8Array.of(0x53, 0x41, 0x52, 0x45));
    await this.refresh();
    if (this.info[5]) throw Error('擦除失败');
  }
  monitor(enable) {
    return this.command(4, Uint8Array.of(enable ? 1 : 0), 12);
  }
  async telemetry() {
    try {
      const reading = parseTelemetry(await this.command(8, undefined, TELEMETRY_LENGTH));
      this.telemetrySupported = true;
      return reading;
    } catch (error) {
      if (error.message === statuses[5]) {
        this.telemetrySupported = false;
        return null;
      }
      throw error;
    }
  }
  radioRead() {
    return this.command(7, Uint8Array.of(0), 12);
  }
  radioWrite(base, prefix, channels) {
    if (!/^(0x)?[0-9a-f]{1,8}$/i.test(base)) throw Error('请输入 1–8 位十六进制 ID');
    const id = parseInt(base, 16);
    if ([0, 0xffffffff, 0x37504248, 0x42485832].includes(id)) throw Error('该 ID 为保留值');
    const data = new Uint8Array(channels ? 9 : 5);
    data[0] = 1;
    new DataView(data.buffer).setUint32(1, id, true);
    if (channels) {
      if (
        !/^(0x)?[0-9a-f]{1,2}$/i.test(prefix) ||
        channels.length !== 3 ||
        new Set(channels).size !== 3 ||
        channels.some((x) => !Number.isInteger(x) || x < 0 || x > 80)
      )
        throw Error('请检查前缀与三个不同的信道（0–80）');
      data[5] = parseInt(prefix, 16);
      data.set(channels, 6);
    }
    return this.command(7, data, 12);
  }
  async disconnect() {
    this.pending?.reject(Error('设备断开'));
    const d = this.device;
    this.device = this.info = null;
    this.telemetrySupported = null;
    d?.removeEventListener('inputreport', this.input);
    if (d?.opened) await d.close();
  }
}
