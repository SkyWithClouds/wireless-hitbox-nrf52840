import test from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import { dirname, resolve } from 'node:path';
import { actions, validateProfile, encodeHardware, layoutMetadata } from '../web/schema.mjs';
import { makePage, completeUF2, inspectUF2, crc32 } from '../web/uf2_pack.mjs';
import {
  defaults,
  hid,
  hidDirs,
  legacyHid,
  outputs,
  HID_MAPPING_VERSION,
  migrateLegacyHidMap,
  migrateV3State,
} from '../web/v3/tables.mjs';
import { v1ProfileToLayout, convertDraftToProfile } from '../web/v3/compat.mjs';

const root = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const profiles = [];
for (const name of ['20cm_nrf.json', 'promicro_17key.json'])
  profiles.push(JSON.parse(await readFile(resolve(root, 'profiles', name), 'utf8')));

test('built-in profiles pass shared hardware validation and retain required dimensions', () => {
  assert.deepEqual(
    profiles.map((p) => p.keys.length),
    [18, 17],
  );
  assert.equal(profiles[0].layout.board.width, 200);
  assert.equal(profiles[0].layout.board.height, 100);
  for (const profile of profiles) assert.deepEqual(validateProfile(profile), []);
});

test('JavaScript hardware page exactly matches the C-generated 4096-byte vector', async () => {
  const path =
    process.env.C_VECTOR_PATH ||
    process.argv.find((x) => x.startsWith('--c-vector='))?.slice('--c-vector='.length);
  assert.ok(path, 'run CTest first and pass --c-vector=<path>');
  const c = await readFile(path);
  assert.equal(c.length, 4096);
  const hw = new Uint8Array(256);
  hw.fill(0);
  for (let i = 0; i < 23; i++) hw[i] = 255;
  for (const offset of [52, 53, 56, 60, 62, 63, 64, 66]) hw[offset] = 255;
  for (let i = 0; i < 8; i++) hw[23 + i] = 0;
  hw[46] = 1;
  hw[54] = 0;
  hw[58] = 3;
  hw[61] = 0;
  hw[65] = 0;
  hw[67] = 0;
  hw[82] = 5;
  const layout = new TextEncoder().encode('{"meta":{},"layout":{},"keys":[]}');
  assert.deepEqual(makePage(hw, layout, 0xffffffff), new Uint8Array(c));
  assert.equal(crc32(new TextEncoder().encode('123456789')), 0xcbf43926);
});

function mockApplication(size = 513) {
  const app = new Uint8Array(size);
  app.set([0, 0, 4, 0x20, 1, 0x60, 2, 0]);
  app.set(new TextEncoder().encode('HBUTXV01'), 0x100);
  new DataView(app.buffer).setUint32(0x108, size, true);
  return app;
}

test('offline UF2 includes the application, configured Slot A and erased Slot B', () => {
  const hw = encodeHardware(profiles[0]),
    layout = layoutMetadata(profiles[0]);
  const app = mockApplication();
  const uf2 = completeUF2(app, hw, layout),
    blocks = inspectUF2(uf2);
  assert.equal(blocks.length, Math.ceil(app.length / 256) + 32);
  assert.equal(blocks[0].address, 0x26000);
  assert.ok(blocks.some((b) => b.address === 0xe9000));
  assert.ok(blocks.some((b) => b.address === 0xea000));
  assert.ok(blocks.every((b) => b.family === 0xada52840 && b.size === 256 && b.total === blocks.length));
  const slotA = new DataView(
    uf2.buffer,
    uf2.byteOffset + blocks.findIndex((b) => b.address === 0xe9000) * 512,
    512,
  );
  assert.equal(slotA.getUint32(32, true), 0x31434248);
  const slotBIndex = blocks.findIndex((b) => b.address === 0xea000);
  assert.ok(uf2.subarray(slotBIndex * 512 + 32, slotBIndex * 512 + 288).every((b) => b === 0xff));
  assert.throws(() => completeUF2(new Uint8Array(0xc3001), hw, layout));
  assert.throws(() => completeUF2(mockApplication(0xc3001), hw, layout), /边界/);
  assert.throws(() => completeUF2(app.slice(0, -1), hw, layout), /长度/);
  app[0x100] ^= 1;
  assert.throws(() => completeUF2(app, hw, layout), /标识/);
});

test('duplicate GPIO and illegal AIN assignments are rejected with field paths', () => {
  const p = structuredClone(profiles[0]);
  p.keys[1].gpio = p.keys[0].gpio;
  assert.ok(validateProfile(p).some((e) => e.path === 'keys[1].gpio' && e.message.includes('冲突')));
  const q = structuredClone(profiles[1]);
  q.hardware.selector.mode_ain_pin = 'P0.06';
  assert.ok(validateProfile(q).some((e) => e.path === 'hardware.selector.mode_ain_pin'));
});

test('v3 Generic HID table matches wired_usb.c hat switch and Button 1..19 numbering', () => {
  assert.deepEqual(hidDirs, ['方向帽 上', '方向帽 下', '方向帽 左', '方向帽 右']);
  assert.equal(hid.length, 23);
  for (let i = 0; i < 4; i++) assert.equal(defaults.hid[actions.indexOf(['UP', 'DOWN', 'LEFT', 'RIGHT'][i])], hidDirs[i]);
  for (let i = 1; i <= 14; i++) assert.equal(defaults.hid[actions.indexOf('A' + i)], 'Button ' + i);
  for (let i = 1; i <= 5; i++) assert.equal(defaults.hid[actions.indexOf('F' + i)], 'Button ' + (14 + i));
  assert.deepEqual(outputs.hid, [...hid, '禁用']);
  assert.equal(legacyHid[0], 'Button 1');
  assert.equal(legacyHid[actions.indexOf('A1')], 'Button 5');
  assert.equal(legacyHid[actions.indexOf('F5')], 'Button 23');
});

test('v3 Generic HID rebinding exports the matching logical action', () => {
  const layout = v1ProfileToLayout(profiles[0]);
  layout.maps.hid.U11 = 'Button 14';
  const conv = convertDraftToProfile(
    layout,
    { mode: 'hid', lock: false, mix: false, stick: 'dpad', psSwap: false, debounce: 5, sleep: 5 },
    0n,
  );
  assert.equal(conv.canWrite, true, conv.issues.join('\n'));
  assert.deepEqual(bound(conv.profile, 'U11'), ['A14']);
  assert.deepEqual(bound(conv.profile, 'U10'), ['A4']);
  assert.equal(conv.profile.keys.find((k) => k.id === 'U1').action, 'UP');
  assert.equal(conv.profile.keys.find((k) => k.id === 'SW3').action, 'F1');
});

test('legacy v3 local data migrates Generic HID bindings once without shifting logical actions', () => {
  const map = Object.fromEntries(actions.map((_, i) => ['K' + i, legacyHid[i]]));
  migrateLegacyHidMap(map);
  actions.forEach((_, i) => assert.equal(map['K' + i], defaults.hid[i]));

  const oldLayout = v1ProfileToLayout(profiles[0]);
  for (const key of oldLayout.board.keys) {
    const index = actions.indexOf(key.action);
    oldLayout.maps.hid[key.id] = index >= 0 ? legacyHid[index] : '禁用';
  }
  // Old stored outputs for A2/A1 on the A1/A2 physical keys: migration must keep
  // the same logical actions (U11 -> A2, U10 -> A1) instead of shifting them.
  oldLayout.maps.hid.U11 = 'Button 6';
  oldLayout.maps.hid.U10 = 'Button 5';
  const state = {
    library: [oldLayout],
    idx: 0,
    draft: JSON.parse(JSON.stringify(oldLayout)),
    applied: { layout: JSON.parse(JSON.stringify(oldLayout)), profile: {} },
    mode: 'hid',
    defaultsV2: true,
  };
  assert.equal(migrateV3State(state), true);
  assert.equal(state.hidMappingVersion, HID_MAPPING_VERSION);
  assert.equal(state.applied.layout.maps.hid.U11, 'Button 2');
  assert.equal(state.draft.maps.hid.U1, '方向帽 上');
  assert.equal(state.draft.maps.hid.U11, 'Button 2');
  assert.equal(state.draft.maps.hid.U10, 'Button 1');
  assert.equal(state.draft.maps.hid.U16, 'Button 12');
  assert.equal(state.draft.maps.hid.SW3, 'Button 15');
  assert.equal(state.library[0].maps.hid.U11, 'Button 2');
  const conv = convertDraftToProfile(
    state.draft,
    { mode: 'hid', lock: false, mix: false, stick: 'dpad', psSwap: false, debounce: 5, sleep: 5 },
    0n,
  );
  assert.equal(conv.canWrite, true, conv.issues.join('\n'));
  assert.deepEqual(bound(conv.profile, 'U11'), ['A2']);
  assert.deepEqual(bound(conv.profile, 'U10'), ['A1']);
  assert.equal(conv.profile.keys.find((k) => k.id === 'U1').action, 'UP');
  assert.equal(conv.profile.keys.find((k) => k.id === 'SW3').action, 'F1');
  const before = JSON.stringify(state.draft.maps.hid);
  assert.equal(migrateV3State(state), false);
  assert.equal(JSON.stringify(state.draft.maps.hid), before);
  assert.equal(state.draft.maps.hid.U11, 'Button 2');
});

import { decodeProfile } from '../web/schema.mjs';
import {
  HitboxHID,
  parseTelemetry,
  TELEMETRY_LENGTH,
  HID_DEVICE_FILTERS,
  WIRELESS_RECEIVER_PID,
  WIRELESS_COMMAND_TIMEOUT_MS,
  COMMAND_TIMEOUT_MS,
} from '../web/webhid.mjs';
import { V3Device } from '../web/v3/transport.mjs';
import { execFileSync } from 'node:child_process';
import { writeFile } from 'node:fs/promises';
for (const [i, name] of ['20cm_nrf', 'promicro'].entries()) {
  test(name + ' compiled pinout, JSON, binary readback and full UF2', async () => {
    const profile = profiles[i],
      hw = encodeHardware(profile),
      layout = layoutMetadata(profile);
    const file = resolve(root, 'build', name);
    await writeFile(file + '.json', layout);
    execFileSync(resolve(root, 'build', 'vector_' + name), [file + '.json', file + '.bin']);
    const page = makePage(hw, layout);
    assert.deepEqual(page, new Uint8Array(await readFile(file + '.bin')));
    const decoded = decodeProfile(page.slice(32, 288 + layout.length));
    assert.deepEqual(validateProfile(decoded), []);
    assert.deepEqual(encodeHardware(decoded), hw);
    assert.deepEqual(layoutMetadata(decoded), layout);
    const app = mockApplication();
    const bytes = completeUF2(app, hw, layout),
      v = new DataView(bytes.buffer);
    for (let b = 0; b < 35; b++) {
      const offset = b * 512;
      const address = b < 3 ? 0x26000 + b * 256 : 0xe9000 + (b - 3) * 256;
      assert.deepEqual(
        Array.from({ length: 8 }, (_, k) => v.getUint32(offset + 4 * k, true)),
        [0xa324655, 0x9e5d5157, 0x2000, address, 256, b, 35, 0xada52840],
      );
      assert.equal(v.getUint32(offset + 508, true), 0xab16f30);
      const expected = new Uint8Array(256).fill(255);
      if (b < 3) expected.set(app.slice(b * 256, b * 256 + 256));
      else if (b < 19) expected.set(page.slice((b - 3) * 256, (b - 2) * 256));
      assert.deepEqual(bytes.slice(offset + 32, offset + 288), expected);
    }
  });
}
test('20cm uses internal RC and only reserves LF pins in crystal mode', () => {
  const p = structuredClone(profiles[0]);
  assert.equal(p.hardware.lf_xtal, false);
  assert.equal(encodeHardware(p)[47], 0);
  for (const pin of ['P0.00', 'P0.01']) {
    p.keys[0].gpio = pin;
    p.hardware.lf_xtal = false;
    assert.deepEqual(validateProfile(p), []);
    p.hardware.lf_xtal = true;
    assert.ok(validateProfile(p).some(e => e.path === 'hardware.lf_xtal'));
  }
});
test('profile safety, geometry, Unicode limit and unassigned switches', () => {
  for (const change of [
    (p) => (p.keys[0].gpio = 'P0.32'),
    (p) => (p.keys[0].gpio = 'P0.18'),
    (p) => {
      p.hardware.lf_xtal = true;
      p.keys[0].gpio = 'P0.00';
    },
    (p) => (p.keys[0].action = 'DOWN'),
    (p) => delete p.keys[0].d,
    (p) => (p.hardware.oled.enabled = true),
    (p) => (p.hardware.defaults.socd = 'last_win'),
    (p) => (p.hardware.defaults.debounce_ms = 0),
    (p) => (p.hardware.rgb.max_ma = 121),
    (p) => (p.meta.extra = '中'.repeat(1200)),
    (p) => (p.hardware.battery = { mode: 'external_ain', pin: 'P0.07' }),
    (p) => (p.hardware.selector.mode = 'gpio'),
    (p) => (p.keys = {}),
    (p) => (p.hardware = null),
  ]) {
    const p = structuredClone(profiles[0]);
    change(p);
    assert.ok(validateProfile(p).length);
    assert.throws(() => encodeHardware(p));
  }
  const p = structuredClone(profiles[0]);
  p.keys[0].gpio = null;
  const data = Uint8Array.of(...encodeHardware(p), ...layoutMetadata(p));
  assert.equal(decodeProfile(data).keys[0].gpio, null);
  assert.ok(validateProfile(p, 1n << 47n).length);
  assert.throws(() => completeUF2(new Uint8Array(8), encodeHardware(p), layoutMetadata(p)));
  assert.equal(makePage(encodeHardware(p), new Uint8Array(3808)).length, 4096);
  assert.throws(() => makePage(encodeHardware(p), new Uint8Array(3809)));
});
test('WebHID host validates sequence, report ID, lengths, generation and changed layout size', async () => {
  const host = new HitboxHID();
  let staged,
    expected,
    active,
    corrupt = false;
  host.device = {
    opened: true,
    async sendReport(id, b) {
      assert.equal(id, 0);
      assert.equal(b.length, 64);
      const v = new DataView(b.buffer);
      const p = b.slice(6, 6 + v.getUint16(4, true)),
        result = new Uint8Array(64),
        r = new DataView(result.buffer);
      result.set([b[0] | 128, b[1]]);
      switch (b[0]) {
        case 1:
          result[4] = 33;
          result[9] = 1;
          result[11] = 1;
          result[12] = 9;
          result[17] = 1;
          r.setUint16(18, active.length - 256, true);
          result[21] = 16;
          break;
        case 2:
          result[4] = p[2];
          result.set(active.slice(v.getUint16(6, true), v.getUint16(6, true) + p[2]), 6);
          break;
        case 3:
          if (p[0] === 0) {
            staged = new Uint8Array(v.getUint16(7, true));
            expected = v.getUint32(9, true);
          }
          if (p[0] === 1) {
            assert.equal(p.length, p[3] + 4);
            staged.set(p.slice(4), v.getUint16(7, true));
          }
          if (p[0] === 2) {
            assert.equal(crc32(staged), expected);
            active = staged;
            if (corrupt) active[42] ^= 1;
            result[4] = 4;
            result[6] = 9;
          }
          break;
        default:
          throw Error('unexpected');
      }
      result[1] ^= 1;
      host.input({ reportId: 0, data: r });
      result[1] ^= 1;
      host.input({ reportId: 0, data: r });
    },
  };
  host.seq = 255;
  for (const p of profiles)
    await host.writeConfig(Uint8Array.of(...encodeHardware(p), ...layoutMetadata(p)));
  corrupt = true;
  await assert.rejects(host.writeConfig(new Uint8Array(4064)), /回读/);
});

import { spawn } from 'node:child_process';
test('production JS host against compiled C HID commands 01 through 08', async () => {
  const child = spawn(resolve(root, 'build/journal_test'), ['--hid']);
  const host = new HitboxHID();
  child.stdout.on('data', (buffer) => {
    assert.equal(buffer.length, 64);
    host.input({ reportId: 0, data: new DataView(buffer.buffer, buffer.byteOffset, 64) });
  });
  host.device = {
    opened: true,
    async sendReport(id, b) {
      assert.equal(id, 0);
      child.stdin.write(b);
    },
  };
  try {
    assert.equal((await host.refresh())[5], 0);
    await assert.rejects(host.readConfig(), /尚未配置/);
    await assert.rejects(host.command(3, Uint8Array.of(2), 4), /设备忙/);
    await assert.rejects(host.command(5, Uint8Array.of(0, 0, 0, 0)), /长度/);
    await assert.rejects(host.command(6, Uint8Array.of(1)), /长度/);
    await assert.rejects(host.command(9), /未知命令/);
    await assert.rejects(host.command(8, Uint8Array.of(0), TELEMETRY_LENGTH), /长度/);
    const telemetry = await host.telemetry();
    assert.equal(host.telemetrySupported, true);
    assert.equal(telemetry.version, 1);
    assert.deepEqual(telemetry.capabilities, {
      mv: true,
      age: true,
      usb: true,
      cellSource: true,
      railSource: false,
      configWrite: true,
    });
    assert.equal(telemetry.valid, true);
    assert.equal(telemetry.fresh, true);
    assert.equal(telemetry.cell, true);
    assert.equal(telemetry.estimateValid, true);
    assert.equal(telemetry.source, 'external_ain');
    assert.equal(telemetry.usbPresent, true);
    assert.equal(telemetry.rawMv, 1905);
    assert.equal(telemetry.mv, 3810);
    assert.equal(telemetry.percent, 65);
    assert.equal(telemetry.sampleSeq, 7);
    assert.equal(telemetry.ageMs, 1234);
    const monitor = await host.monitor(true);
    assert.equal(monitor[2], 4);
    assert.equal(monitor[11], 87);
    await host.monitor(false);
    for (const p of profiles) {
      const data = Uint8Array.of(...encodeHardware(p), ...layoutMetadata(p));
      await host.writeConfig(data);
      assert.deepEqual(await host.readConfig(), data);
      const invalid = data.slice();
      invalid[0] = invalid[1];
      await assert.rejects(host.writeConfig(invalid), /硬件/);
      assert.deepEqual(await host.readConfig(), data);
    }
    const network = await host.radioWrite('12345678', '9a', [4, 42, 72]);
    assert.deepEqual([...network.slice(0, 8)], [120, 86, 52, 18, 154, 4, 42, 72]);
    const auto = await host.radioWrite('12345679');
    await host.erase();
    assert.deepEqual(await host.radioRead(), auto);
    await host.rebootUF2();
  } finally {
    child.stdin.end();
    child.kill();
  }
});

test('wireless CAFE:5287 keeps web timeout above 3 s and rejects reboot, erase and radio locally', async () => {
  assert.equal(WIRELESS_RECEIVER_PID, 0x5287);
  assert.equal(COMMAND_TIMEOUT_MS, 3000);
  assert.ok(WIRELESS_COMMAND_TIMEOUT_MS > 3000, 'wireless signalling timeout must exceed 3 s');
  let sent = 0;
  const host = new HitboxHID();
  host.device = {
    opened: true,
    productId: 0x5287,
    async sendReport() {
      sent++;
    },
  };
  assert.equal(host.wireless, true);
  assert.equal(host.productId, 0x5287);
  assert.equal(host.commandTimeout(), WIRELESS_COMMAND_TIMEOUT_MS);
  assert.ok(host.commandTimeout() > 3000);
  assert.throws(() => host.rebootUF2(), /无线配置模式不支持.*重启/);
  await assert.rejects(host.erase(), /无线配置模式不支持.*擦除/);
  assert.throws(() => host.radioRead(), /无线配置模式不支持.*配对/);
  assert.throws(() => host.radioWrite('12345678', '9a', [4, 42, 72]), /无线配置模式不支持.*配对/);
  assert.throws(() => host.radioWrite('invalid', 'zz', [0, 0, 0]), /无线配置模式不支持/);
  await assert.rejects(host.command(5, Uint8Array.of(0, 0, 0, 0)), /无线配置模式不支持/);
  await assert.rejects(host.command(6, Uint8Array.of(1, 2, 3, 4)), /无线配置模式不支持/);
  await assert.rejects(host.command(7, Uint8Array.of(0)), /无线配置模式不支持/);
  assert.equal(sent, 0, 'unsupported wireless commands must never reach the receiver');

  // Wired devices keep the 3 s timeout and the full command set.
  host.device = {
    opened: true,
    productId: 0x5286,
    async sendReport(id, b) {
      sent++;
      const out = new Uint8Array(64), v = new DataView(out.buffer);
      out.set([b[0] | 128, b[1]]);
      host.input({ reportId: 0, data: v });
    },
  };
  assert.equal(host.wireless, false);
  assert.equal(host.commandTimeout(), 3000);
  await host.rebootUF2();
  assert.equal(sent, 1);

  // Unknown PID / missing productId stays on the wired defaults.
  host.device = { opened: true, async sendReport() {} };
  assert.equal(host.productId, null);
  assert.equal(host.wireless, false);
});

test('wireless timeout reports the NORMAL Left+Right+Up activation combo and 60 s exit', async () => {
  const host = new HitboxHID();
  host.timeoutMs = 25;
  host.device = { opened: true, productId: 0x5287, async sendReport() {} };
  const started = Date.now();
  await assert.rejects(host.command(1), (error) => {
    assert.match(error.message, /超时/);
    assert.match(error.message, /NORMAL/);
    assert.match(error.message, /左\+右\+上/);
    assert.match(error.message, /3 秒/);
    assert.match(error.message, /60 秒/);
    assert.match(error.message, /接 USB 重启/);
    return true;
  });
  assert.ok(Date.now() - started < 3000, 'test override must drive the configured timeout');
});

test('wireless CAFE:5287 forwards 01/02/03/04/08 through compiled C host while 05/06/07 stay blocked', async () => {
  const child = spawn(resolve(root, 'build/journal_test'), ['--hid']);
  const host = new HitboxHID();
  let frames = 0;
  child.stdout.on('data', (buffer) => {
    assert.equal(buffer.length, 64);
    host.input({ reportId: 0, data: new DataView(buffer.buffer, buffer.byteOffset, 64) });
  });
  host.device = {
    opened: true,
    productId: 0x5287,
    addEventListener() {},
    removeEventListener() {},
    async close() {
      this.opened = false;
    },
    async sendReport(id, b) {
      assert.equal(id, 0);
      assert.equal(b.length, 64);
      frames++;
      child.stdin.write(b);
    },
  };
  try {
    assert.equal(host.wireless, true);
    assert.equal((await host.refresh())[5], 0);
    await assert.rejects(host.readConfig(), /尚未配置/);
    const telemetry = await host.telemetry();
    assert.equal(telemetry.version, 1);
    assert.equal(telemetry.source, 'external_ain');
    assert.equal(telemetry.mv, 3810);
    assert.equal(telemetry.percent, 65);
    const monitor = await host.monitor(true);
    assert.equal(monitor[2], 4);
    assert.equal(monitor[11], 87);
    for (const p of profiles) {
      const data = Uint8Array.of(...encodeHardware(p), ...layoutMetadata(p));
      await host.writeConfig(data);
      assert.deepEqual(await host.readConfig(), data);
    }
    const before = frames;
    assert.throws(() => host.rebootUF2(), /无线配置模式不支持/);
    await assert.rejects(host.erase(), /无线配置模式不支持/);
    assert.throws(() => host.radioRead(), /无线配置模式不支持/);
    assert.throws(() => host.radioWrite('12345678', '9a', [4, 42, 72]), /无线配置模式不支持/);
    assert.equal(frames, before, 'rejected commands must not be forwarded to the receiver');
    // The blocked erase/reboot/radio calls must not have touched the keyboard state.
    const last = profiles[1];
    assert.deepEqual(
      await host.readConfig(),
      Uint8Array.of(...encodeHardware(last), ...layoutMetadata(last)),
    );
    await host.monitor(false);
    await host.disconnect();
  } finally {
    child.stdin.end();
    child.kill();
  }
});

test('telemetry parser decodes versioned voltage, validity, source and age', () => {
  const bytes = new Uint8Array(TELEMETRY_LENGTH);
  bytes.set([1, 0x3f, 0x0f, 1, 1, 0xff]);
  const v = new DataView(bytes.buffer);
  v.setUint16(6, 1012, true);
  v.setUint16(8, 5060, true);
  v.setUint16(10, 12, true);
  v.setUint32(12, 0xffffffff, true);
  assert.deepEqual(parseTelemetry(bytes), {
    version: 1,
    capabilities: { mv: true, age: true, usb: true, cellSource: true, railSource: true, configWrite: true },
    valid: true,
    fresh: true,
    cell: true,
    estimateValid: true,
    source: 'internal_vddh',
    usbPresent: true,
    rawMv: 1012,
    mv: 5060,
    percent: null,
    sampleSeq: 12,
    ageMs: null,
  });
  bytes[3] = 0;
  assert.equal(parseTelemetry(bytes).source, 'none');
  bytes[3] = 2;
  bytes[5] = 0;
  const cell = parseTelemetry(bytes);
  assert.equal(cell.source, 'external_ain');
  assert.equal(cell.percent, 0);
  for (const mutate of [
    (b) => (b[0] = 2),
    (b) => (b[3] = 3),
    (b) => (b[4] = 2),
    (b) => (b[5] = 101),
  ]) {
    const bad = new Uint8Array(bytes);
    mutate(bad);
    assert.throws(() => parseTelemetry(bad));
  }
  assert.throws(() => parseTelemetry(new Uint8Array(TELEMETRY_LENGTH - 1)), /长度/);
});

test('telemetry returns null on legacy firmware and keeps old commands working', async () => {
  const host = new HitboxHID();
  host.device = {
    opened: true,
    async sendReport(id, b) {
      const out = new Uint8Array(64),
        v = new DataView(out.buffer);
      out.set([b[0] | 128, b[1]]);
      if (b[0] === 8) out[2] = 5;
      else if (b[0] === 4) {
        out[4] = 12;
        out[6 + 11] = 65;
      } else throw Error('unexpected');
      host.input({ reportId: 0, data: v });
    },
  };
  assert.equal(await host.telemetry(), null);
  assert.equal(host.telemetrySupported, false);
  const monitor = await host.monitor(false);
  assert.equal(monitor.length, 12);
  assert.equal(monitor[11], 65);
});

test('WebHID filters accept composite, wireless and legacy PIDs via vendor usage collection', async () => {
  assert.deepEqual(
    HID_DEVICE_FILTERS.map((f) => [f.vendorId, f.productId, f.usagePage, f.usage]),
    [
      [0xcafe, 0x5287, 0xff00, 1],
      [0xcafe, 0x5286, 0xff00, 1],
      [0xcafe, 0x5285, 0xff00, 1],
      [0xcafe, 0x5284, 0xff00, 1],
    ],
  );
  const previous = Object.getOwnPropertyDescriptor(globalThis, 'navigator');
  try {
    for (const pid of [0x5287, 0x5286, 0x5285, 0x5284]) {
      let requested = null;
      const host = new HitboxHID();
      Object.defineProperty(host, 'device', {
        configurable: true,
        get: () => host._device,
        set: (d) => { host._device = d; },
      });
      Object.defineProperty(globalThis, 'navigator', {
        configurable: true,
        writable: true,
        value: {
          hid: {
            async requestDevice(options) {
              requested = options.filters;
              return [{
                opened: false,
                pid,
                productId: pid,
                async open() { this.opened = true; },
                async close() { this.opened = false; },
                addEventListener() {},
                removeEventListener() {},
                async sendReport(id, frame) {
                  assert.equal(id, 0);
                  assert.equal(frame.length, 64);
                  const out = new Uint8Array(64), v = new DataView(out.buffer);
                  out.set([frame[0] | 128, frame[1]]);
                  if (frame[0] === 1) {
                    out[4] = 33;
                    out[6 + 3] = 1;
                    out[6 + 11] = 1;
                    out[6 + 15] = 16;
                  } else throw Error('unexpected');
                  host.input({ reportId: 0, data: v });
                },
              }];
            },
          },
        },
      });
      // Exercise the real connect() filter/chooser/open/refresh path.
      assert.equal(await host.connect(), true);
      assert.ok(
        requested.some(
          (f) => f.vendorId === 0xcafe && f.productId === pid && f.usagePage === 0xff00 && f.usage === 1,
        ),
      );
      assert.equal(host.device.pid, pid);
      assert.equal(host.wireless, pid === WIRELESS_RECEIVER_PID);
      assert.equal(host.info.length, 33);
      await host.disconnect();
      assert.equal(host.device, null);
    }
  } finally {
    if (previous) Object.defineProperty(globalThis, 'navigator', previous);
    else delete globalThis.navigator;
  }
});

function telemetryBytes(overrides = {}) {
  const {
    version = 1,
    caps = 0x2f,
    validity = 0x0f,
    source = 2,
    usb = 1,
    percent = 65,
    rawMv = 1905,
    mv = 3810,
    seq = 7,
    ageMs = 1234,
  } = overrides;
  const bytes = new Uint8Array(16);
  bytes.set([version, caps, validity, source, usb, percent]);
  const v = new DataView(bytes.buffer);
  v.setUint16(6, rawMv, true);
  v.setUint16(8, mv, true);
  v.setUint16(10, seq, true);
  v.setUint32(12, ageMs, true);
  return bytes;
}

function makeTransportDevice(reply) {
  const device = new V3Device();
  device.hid.info = Uint8Array.from({ length: 33 }, (_, i) =>
    i === 5 ? 1 : i === 24 ? 87 : 0,
  );
  device.hid.device = {
    opened: true,
    async sendReport(id, b) {
      const out = new Uint8Array(64),
        v = new DataView(out.buffer);
      out.set([b[0] | 128, b[1]]);
      const r = reply(b);
      if (Array.isArray(r) || r instanceof Uint8Array) {
        out[4] = r.length;
        out.set(r, 6);
      } else {
        out[2] = r;
      }
      device.hid.input({ reportId: 0, data: v });
    },
  };
  return device;
}

test('v3 transport normalizes versioned telemetry and keeps rail/invalid states honest', async () => {
  const cellDevice = makeTransportDevice(() => telemetryBytes());
  const cell = await cellDevice.readTelemetry();
  assert.equal(cell.available, true);
  assert.equal(cell.version, 1);
  assert.equal(cell.source, 'battery');
  assert.equal(cell.rawSource, 'external_ain');
  assert.equal(cell.valid, true);
  assert.equal(cell.fresh, true);
  assert.equal(cell.cell, true);
  assert.equal(cell.estimateValid, true);
  assert.equal(cell.millivolts, 3810);
  assert.equal(cell.rawMillivolts, 1905);
  assert.equal(cell.calibratedMillivolts, null);
  assert.equal(cell.percent, 65);
  assert.equal(cell.sampleAgeSec, 1);
  assert.equal(cell.sampleAgeMs, 1234);
  assert.equal(cell.sampleSeq, 7);
  assert.equal(cell.usbPresent, true);
  assert.equal(cell.powered, 'usb_vbus');
  assert.equal(cell.capabilities.cellSource, true);
  assert.equal(cell.capabilities.railSource, false);

  const railDevice = makeTransportDevice(() =>
    telemetryBytes({
      caps: 0x37,
      validity: 0x03,
      source: 1,
      usb: 1,
      percent: 0xff,
      rawMv: 1012,
      mv: 5060,
      seq: 9,
      ageMs: 800,
    }),
  );
  const rail = await railDevice.readTelemetry();
  assert.equal(rail.source, 'vddh_rail');
  assert.equal(rail.rawSource, 'internal_vddh');
  assert.equal(rail.valid, true);
  assert.equal(rail.fresh, true);
  assert.equal(rail.cell, false);
  assert.equal(rail.estimateValid, false);
  assert.equal(rail.percent, null);
  assert.equal(rail.millivolts, 5060);
  assert.equal(rail.rawMillivolts, 1012);
  assert.equal(rail.capabilities.railSource, true);

  const staleDevice = makeTransportDevice(() =>
    telemetryBytes({
      validity: 0x05,
      source: 2,
      usb: 1,
      percent: 0xff,
      rawMv: 1850,
      mv: 3700,
      seq: 10,
      ageMs: 21000,
    }),
  );
  const stale = await staleDevice.readTelemetry();
  assert.equal(stale.valid, true);
  assert.equal(stale.fresh, false);
  assert.equal(stale.cell, true);
  assert.equal(stale.estimateValid, false);
  assert.equal(stale.percent, null);
  assert.equal(stale.millivolts, 3700);
  assert.equal(stale.sampleAgeSec, 21);

  const invalidDevice = makeTransportDevice(() =>
    telemetryBytes({
      validity: 0,
      source: 0,
      usb: 1,
      percent: 0xff,
      rawMv: 0,
      mv: 0,
      seq: 11,
      ageMs: 50,
    }),
  );
  const invalid = await invalidDevice.readTelemetry();
  assert.equal(invalid.valid, false);
  assert.equal(invalid.fresh, false);
  assert.equal(invalid.cell, false);
  assert.equal(invalid.estimateValid, false);
  assert.equal(invalid.source, 'none');
  assert.equal(invalid.percent, null);
  assert.equal(invalid.millivolts, null);
  assert.equal(invalid.rawMillivolts, null);
});

test('v3 transport falls back to legacy percentage when command 0x08 is unsupported', async () => {
  const legacyDevice = makeTransportDevice(() => 5);
  const legacy = await legacyDevice.readTelemetry();
  assert.equal(legacy.available, true);
  assert.equal(legacy.version, 0);
  assert.equal(legacy.source, 'legacy_percent');
  assert.equal(legacy.percent, 87);
  assert.equal(legacy.millivolts, null);
  assert.equal(legacy.rawMillivolts, null);
  assert.equal(legacy.calibratedMillivolts, null);
  assert.equal(legacy.sampleAgeSec, null);
});

test('v3 transport exposes wireless receiver mode for CAFE:5287 only', () => {
  const device = new V3Device();
  device.hid.device = { opened: true, productId: 0x5287 };
  assert.equal(device.wireless, true);
  assert.equal(device.productId, 0x5287);
  device.hid.device = { opened: true, productId: 0x5286 };
  assert.equal(device.wireless, false);
  assert.equal(device.productId, 0x5286);
  device.hid.device = { opened: true };
  assert.equal(device.productId, null);
  assert.equal(device.wireless, false);
  device.hid.device = null;
  assert.equal(device.wireless, false);
});

function bound(p,id) {
  const k=p.keys.find(k=>k.id===id);
  return k.outputs ?? [k.action];
}
test('18 physical switches follow the requested XInput map',()=>{
  const p=profiles[0];
  assert.equal(p.hardware.defaults.usb_mode,'xinput');
  assert.deepEqual(Object.fromEntries(p.keys.map(k=>[k.gpio, defaults.x[actions.indexOf(k.action)]])),{
    'P0.29':'十字键 上','P1.15':'十字键 下','P1.13':'十字键 左','P0.31':'十字键 右',
    'P0.20':'X','P1.00':'Y','P0.24':'RB','P0.22':'LB','P0.09':'A','P1.06':'B',
    'P1.04':'RT','P0.11':'LT','P0.02':'LS','P1.11':'RS','P0.10':'LY+',
    'P0.06':'Start','P0.08':'Back','P0.17':'Guide'
  });
});
test('shared buttons, chords, disabled and legacy inputs survive flash encoding',()=>{
  const p=structuredClone(profiles[0]);
  p.keys[0].outputs=['A1','A3','A12'];
  p.keys[1].outputs=['A1'];
  p.keys[2].outputs=[];
  const hw=encodeHardware(p);
  assert.deepEqual([...hw.slice(84,88)],[88,1,1,0]);
  assert.equal(new DataView(hw.buffer).getUint32(88,true),0x8050);
  const decoded=decodeProfile(Uint8Array.of(...hw,...layoutMetadata(p)));
  for(let i=0;i<3;i++)assert.deepEqual(decoded.keys[i].outputs,p.keys[i].outputs);
  assert.deepEqual(encodeHardware(decoded),hw);
  p.keys[0].outputs=['A1','A1'];
  assert.throws(()=>encodeHardware(p));
  assert.ok(encodeHardware(profiles[1]).slice(84).every(b=>b===0));
});
