import { HitboxHID } from '../webhid.mjs';

// Reserved integration point for the versioned telemetry extension that the
// firmware-side WebHID update will expose. The legacy 0x01..0x07 protocol only
// reports a battery percentage in GET_INFO byte 24; this bridge never invents
// millivolts, sample ages or validity for legacy devices.
let telemetryProvider = null;

export function registerTelemetryProvider(fn) {
  telemetryProvider = typeof fn === 'function' ? fn : null;
  return telemetryProvider;
}

function numberOrNull(value) {
  return typeof value === 'number' && Number.isFinite(value) ? value : null;
}

function normalizeTelemetry(raw, info) {
  const legacyPercent =
    info && info[24] !== undefined && info[24] <= 100 ? Number(info[24]) : null;
  if (raw && typeof raw === 'object') {
    const version = Number.isInteger(raw.version) ? raw.version : 1;
    const mv = numberOrNull(raw.millivolts ?? raw.mv ?? raw.raw_mv);
    const calibrated = numberOrNull(
      raw.calibratedMillivolts ?? raw.calibrated_mv ?? raw.calibratedMv,
    );
    const percent = numberOrNull(raw.percent ?? raw.percentNow);
    return {
      available: raw.available !== false,
      version,
      source: raw.source || raw.sampleSource || 'telemetry',
      valid: raw.valid !== false,
      percent: percent ?? legacyPercent,
      millivolts: mv,
      calibratedMillivolts: calibrated,
      sampleAgeSec: numberOrNull(raw.sampleAgeSec ?? raw.sample_age_sec ?? raw.ageSec),
      sampleSeq: numberOrNull(raw.sampleSeq ?? raw.sample_seq),
      powered: raw.powered || raw.power || raw.powerState || null,
      error: raw.error || null,
    };
  }
  if (!info) {
    return {
      available: false,
      version: 0,
      source: 'none',
      valid: false,
      percent: null,
      millivolts: null,
      calibratedMillivolts: null,
      sampleAgeSec: null,
      sampleSeq: null,
      powered: null,
      error: null,
    };
  }
  return {
    available: true,
    version: 0,
    source: 'legacy_percent',
    valid: legacyPercent !== null,
    percent: legacyPercent,
    millivolts: null,
    calibratedMillivolts: null,
    sampleAgeSec: null,
    sampleSeq: null,
    powered: null,
    error: null,
  };
}

function parseMonitor(data) {
  if (!data || data.byteLength < 12) throw Error('监控响应长度无效');
  const view = new DataView(data.buffer, data.byteOffset, data.byteLength);
  return {
    keys: view.getUint32(0, true),
    p0: view.getUint32(4, true),
    p1: view.getUint16(8, true),
    selector: data[10],
    battery: data[11],
  };
}

/**
 * Serialized facade over the untouched web/webhid.mjs HitboxHID transport.
 * Firmware-side work may extend webhid.mjs independently; this adapter only
 * relies on the stable 0x01..0x07 methods and dynamically discovers telemetry.
 */
export class V3Device {
  constructor() {
    this.hid = new HitboxHID();
    this._queue = Promise.resolve();
    this._monitoring = false;
    this._monitorTimer = null;
    this._monitorCallback = null;
    this._monitorToken = 0;
  }

  get connected() {
    return Boolean(this.hid.device && this.hid.device.opened !== false);
  }

  get device() {
    return this.hid.device;
  }

  get info() {
    return this.hid.info;
  }

  get monitoring() {
    return this._monitoring;
  }

  _enqueue(task) {
    const run = this._queue.then(task, task);
    this._queue = run.catch(() => {});
    return run;
  }

  async connect() {
    if (!navigator.hid) throw Error('WebHID 需要支持该功能的 Chrome 或 Edge 安全上下文');
    const connected = await this._enqueue(() => this.hid.connect());
    if (!connected) return false;
    return this.hid.info;
  }

  async disconnect() {
    await this.stopMonitor();
    await this._enqueue(async () => {
      try {
        await this.hid.disconnect();
      } catch {
        // A device that unplugged itself may already be gone.
      }
    });
  }

  async refresh() {
    return this._enqueue(() => this.hid.refresh());
  }

  async readConfig() {
    return this._enqueue(() => this.hid.readConfig());
  }

  async writeConfig(payload) {
    await this.stopMonitor();
    return this._enqueue(() => this.hid.writeConfig(payload));
  }

  async rebootUF2() {
    await this.stopMonitor();
    return this._enqueue(() => this.hid.rebootUF2());
  }

  async erase() {
    await this.stopMonitor();
    return this._enqueue(() => this.hid.erase());
  }

  async radioRead() {
    return this._enqueue(() => this.hid.radioRead());
  }

  async radioWrite(base, prefix, channels) {
    return this._enqueue(() => this.hid.radioWrite(base, prefix, channels));
  }

  async readTelemetry() {
    const provider = telemetryProvider || globalThis.__hitboxTelemetryProvider;
    if (typeof provider === 'function') {
      try {
        const value = await provider({
          device: this.hid.device,
          hid: this.hid,
          info: this.hid.info,
        });
        return normalizeTelemetry(value, this.hid.info);
      } catch (error) {
        return { ...normalizeTelemetry(null, this.hid.info), available: false, error: error.message };
      }
    }
    if (this.connected && typeof this.hid.readTelemetry === 'function') {
      try {
        const value = await this._enqueue(() => this.hid.readTelemetry());
        return normalizeTelemetry(value, this.hid.info);
      } catch (error) {
        return { ...normalizeTelemetry(null, this.hid.info), available: false, error: error.message };
      }
    }
    return normalizeTelemetry(null, this.hid.info);
  }

  async startMonitor(callback) {
    if (!this.connected) throw Error('尚未连接设备');
    await this.stopMonitor();
    this._monitorCallback = callback;
    this._monitoring = true;
    const token = ++this._monitorToken;
    let first;
    try {
      first = await this._enqueue(() => this.hid.monitor(true));
    } catch (error) {
      this._monitoring = false;
      this._monitorCallback = null;
      this._monitorToken++;
      throw error;
    }
    if (!this._monitoring || token !== this._monitorToken) return;
    callback(parseMonitor(first), null);
    this._schedulePoll(token);
  }

  _schedulePoll(token) {
    clearTimeout(this._monitorTimer);
    this._monitorTimer = setTimeout(() => this._poll(token), 28);
  }

  async _poll(token) {
    if (!this._monitoring || token !== this._monitorToken) return;
    if (!this.connected) {
      await this.stopMonitor();
      return;
    }
    try {
      const data = await this._enqueue(() => this.hid.monitor(true));
      if (!this._monitoring || token !== this._monitorToken) return;
      this._monitorCallback?.(parseMonitor(data), null);
    } catch (error) {
      this._monitorCallback?.(null, error);
      await this.stopMonitor();
      return;
    }
    this._schedulePoll(token);
  }

  async stopMonitor() {
    this._monitorToken++;
    const wasActive = this._monitoring;
    this._monitoring = false;
    clearTimeout(this._monitorTimer);
    this._monitorTimer = null;
    const callback = this._monitorCallback;
    this._monitorCallback = null;
    if (wasActive && this.connected) {
      try {
        await this._enqueue(() => this.hid.monitor(false));
      } catch {
        // Disconnect or timed-out transport: nothing left to stop.
      }
    }
    if (callback) callback(null, null, true);
  }
}
