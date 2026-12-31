import { chromium } from 'playwright-core';
import { pathToFileURL } from 'node:url';
import assert from 'node:assert/strict';
import { readFile, writeFile, mkdir, copyFile, mkdtemp } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { spawn } from 'node:child_process';
import { checkUniversalBin, inspectUF2 } from '../web/uf2_pack.mjs';
import { decodeProfile } from '../web/schema.mjs';
const browser = await chromium.launch({ executablePath: process.env.CHROME_BIN });
async function waitFor(page, predicate, timeout = 5000) {
  const deadline = Date.now() + timeout;
  for (;;) {
    if (await page.evaluate(predicate)) return;
    if (Date.now() >= deadline) throw Error('等待页面条件超时');
    await new Promise((resolve) => setTimeout(resolve, 25));
  }
}
try {
  const page = await browser.newPage({ viewport: { width: 1440, height: 960 }, offline: true });
  const errors = [];
  page.on('pageerror', (e) => {
    errors.push(e);
    console.error(e);
  });
  page.on('console', (msg) => {
    if (msg.type() === 'error') console.error(msg.text());
  });
  const dialogs = [];
  page.on('dialog', (dialog) => {
    dialogs.push(dialog.message());
    dialog.accept();
  });
  const file = join(await mkdtemp(join(tmpdir(), 'hitbox-')), '离线 配置器.html');
  await copyFile('dist/web-configurator/hitbox-advanced-configurator-offline.html', file);
  const standalone = pathToFileURL(file).href;
  const requests = [];
  page.on('request', (request) => {
    if (!request.url().startsWith('blob:')) requests.push(request.url());
  });
  await page.goto(standalone);
  page.setDefaultTimeout(5000);
  await page.waitForSelector('.key');
  assert.equal(await page.evaluate(() => getComputedStyle(document.body).backgroundColor), 'rgb(244, 246, 249)');
  assert.equal(await page.locator('script[src],link[rel=stylesheet]').count(), 0);
  assert.equal(await page.locator('.key').count(), 18);
  await mkdir('dist/configured', { recursive: true });
  const app = await readFile('dist/v2_tx_nrf52840_universal/v2_tx_nrf52840_universal.bin');
  const blocks = Math.ceil(app.length / 256);
  for (const other of ['v2_rx_nrf52840_bridge', 'v2_tx_nrf52840']) {
    const raw = await readFile('dist/' + other + '/' + other + '.bin');
    assert.throws(() => checkUniversalBin(raw), /标识/);
  }
  async function exportPreset(name) {
    const collidingPins = await page.locator('.pin-label').evaluateAll((labels) => {
      const boxes = labels.map((el) => el.getBoundingClientRect());
      return boxes.some((a, i) =>
        boxes
          .slice(i + 1)
          .some((b) => a.right > b.left && b.right > a.left && a.top < b.bottom && b.top < a.bottom),
      );
    });
    assert.equal(collidingPins, false, name + ' pin labels overlap');
    await page.click('[data-tab=device]');
    await page.click('#device-editor [data-open=firmware]');
    const dialogStart = dialogs.length;
    const [download] = await Promise.all([page.waitForEvent('download'), page.click('#download-uf2')]);
    const exportDialogs = dialogs.slice(dialogStart);
    const niceNanoWarning = exportDialogs.find((m) => /nice!nano/.test(m));
    if (name === '20cm_nrf') {
      assert.ok(niceNanoWarning, '20cm configured UF2 export must warn about nice!nano 0.6.0');
      assert.match(niceNanoWarning, /0\.6\.0/);
      assert.match(niceNanoWarning, /0xE9000/);
      assert.match(niceNanoWarning, /可写范围/);
      assert.match(niceNanoWarning, /普通/);
      assert.match(niceNanoWarning, /网页写入/);
    } else assert.equal(niceNanoWarning, undefined, 'other boards must not see the 20cm warning');
    await page.click('#firmware .close');
    const raw = await readFile(await download.path());
    const rows = inspectUF2(raw);
    assert.equal(rows.length, blocks + 32);
    const payload = Buffer.concat(
      rows.map((row, i) => {
        assert.equal(row.address, i < blocks ? 0x26000 + i * 256 : 0xe9000 + (i - blocks) * 256);
        assert.equal(row.size, 256);
        assert.equal(row.family, 0xada52840);
        assert.equal(row.number, i);
        assert.equal(row.total, rows.length);
        assert.equal(raw.readUInt32LE(i * 512 + 8), 0x2000);
        return raw.subarray(i * 512 + 32, i * 512 + 288);
      }),
    );
    assert.deepEqual(payload.subarray(0, app.length), app);
    assert.ok(payload.subarray(app.length, blocks * 256).every((x) => x === 255));
    assert.deepEqual(payload.subarray(-8192, -4096), await readFile('build/' + name + '.bin'));
    assert.ok(payload.subarray(-4096).every((x) => x === 255));
    await writeFile('dist/configured/' + name + '_configured.uf2', raw);
  }
  await page.screenshot({ path: 'evidence/20cm.png', fullPage: true });
  assert.equal(await page.inputValue('[data-hw=lf_xtal]'), 'false');
  await page.click('[data-tab=hardware]');
  await page.selectOption('[data-hw=lf_xtal]', 'true');
  await page.waitForSelector('#clock-warning');
  await page.click('#use-rc');
  assert.ok(await page.isHidden('#clock-warning'));
  await page.click('[data-tab=key]');
  await page.click('#dark');
  assert.equal(await page.evaluate(() => getComputedStyle(document.body).backgroundColor), 'rgb(11, 16, 22)');
  await page.screenshot({ path: 'evidence/dark.png', fullPage: true });
  await page.click('#dark');
  await page.click('[data-view=mapping]');
  await page.screenshot({ path: 'evidence/pins.png', fullPage: true });
  assert.ok(await page.locator('#mapping').evaluate(el => el.scrollHeight <= el.clientHeight));
  await page.fill('#search', 'U15');
  assert.equal(await page.locator('#rows > div').count(), 1);
  await page.selectOption('#rows [aria-label="U15 action"]', 'A2');
  assert.equal(await page.inputValue('[data-key=action]'), 'A2');
  await page.click('#undo');
  assert.equal(await page.inputValue('[data-key=action]'), 'A1');
  await page.click('#redo');
  assert.equal(await page.inputValue('[data-key=action]'), 'A2');
  await page.click('#restore');
  assert.equal(await page.inputValue('[data-key=action]'), 'A1');
  await page.click('[data-view=viewer]');
  assert.equal(await page.locator('#pads button').count(), 48);
  await page.click('[data-view=layout]');
  await page.click('.profile-row [data-open=profiles]');
  await page.click('#save-local');
  await page.click('#slots button:first-child');
  await page.click('[data-preset="20cm_nrf.json"]');
  await exportPreset('20cm_nrf');
  await page.click('[data-tab=key]');
  await page.locator('[data-slot="18"] rect').click();
  assert.equal(await page.inputValue('[data-key=action]'), 'F1');
  await page.selectOption('[data-key=gpio]', 'P1.11');
  assert.match(await page.innerText('#errors'), /冲突/);
  assert.ok(await page.isDisabled('#download-uf2'));
  await page.click('#undo');
  await page.click('[data-preset="promicro_17key.json"]');
  assert.equal(await page.locator('.key').count(), 17);
  await page.click('[data-tab=hardware]');
  assert.equal(await page.inputValue('[data-hw=rgb_count]'), '4');
  await exportPreset('promicro');
  await page.click('[data-tab=key]');
  await page.getByRole('button', {name: 'L LEFT', exact:true}).click();
  await page.waitForTimeout(2800);
  await page.setViewportSize({ width: 390, height: 844 });
  await page.screenshot({ path: 'evidence/mobile.png', fullPage: true });
  assert.equal(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth), true);
  await page.click('#zoom');
  assert.ok(await page.locator('.viewport').evaluate(el => el.scrollWidth >= 2 * el.clientWidth));
  assert.equal(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth), true);
  await page.screenshot({path:'evidence/mobile-zoom.png',fullPage:true});
  await page.click('#zoom');
  await page.setViewportSize({ width: 1440, height: 960 });
  await page.setInputFiles('#file', 'profiles/20cm_nrf.json');
  await page.waitForSelector('[data-slot="18"]');
  const [json] = await Promise.all([page.waitForEvent('download'), page.click('#export')]);
  assert.deepEqual(
    JSON.parse(await readFile(await json.path())),
    JSON.parse(await readFile('profiles/20cm_nrf.json')),
  );
  await exerciseDevice(page);
  assert.deepEqual(requests, [standalone]);
  assert.deepEqual(errors, []);
  console.log('Offline Chromium: 18/17 keys, conflict, mobile and bundled UF2 export passed');
  await exerciseV3(browser);
  await exerciseV3Wireless(browser);
} finally {
  await browser.close();
}

// Exercise the actual local HTML against the host build of the firmware.
// Use simulated transport, GPIO input and Flash storage in place of hardware.
async function exerciseDevice(page) {
  const device = spawn('build/journal_test', ['--hid']);
  const reports = device.stdout[Symbol.asyncIterator]();
  let samples = 0;
  const sentCommands = [];
  try {
    await page.exposeFunction('transferHid', async (id, bytes) => {
      assert.equal(id, 0);
      assert.equal(bytes.length, 64);
      sentCommands.push(bytes[0]);
      device.stdin.write(Buffer.from(bytes));
      const frame = (await reports.next()).value;
      assert.equal(frame.length, 64);
      if (bytes[0] === 4 && bytes[6] && ++samples >= 4) frame[10] &= ~(1 << 7);
      return Array.from(frame);
    });
    await page.evaluate(() => {
      const fake = Object.assign(new EventTarget(), {
        productName: 'Simulated Universal Hitbox TX',
        async open() {
          this.opened = true;
        },
        async close() {
          this.opened = false;
        },
        async sendReport(id, report) {
          const reply = Uint8Array.from(await window.transferHid(id, Array.from(report)));
          this.dispatchEvent(
            Object.assign(new Event('inputreport'), {
              reportId: 0,
              data: new DataView(reply.buffer),
            }),
          );
        },
      });
      window.__legacyFake = fake;
      Object.defineProperty(navigator, 'hid', {
        value: {
          requestDevice: async ({ filters }) => (filters[0].usagePage === 0xff00 ? [fake] : []),
        },
      });
    });
    await page.click('#connect');
    await page.locator('#toast').filter({ hasText: '安全未配置' }).waitFor({ state: 'attached' });
    await page.click('[data-slot="18"] rect');
    await page.click('#capture');
    await page.locator('[data-slot="18"] .pin-label').filter({ hasText: 'P0.07' }).waitFor();
    assert.equal(await page.inputValue('[data-key=gpio]'), 'P0.07');
    assert.ok(samples >= 5);
    await page.waitForSelector('.key.pressed[data-slot="18"]');
    await page.click('[data-tab=device]');
    await page.click('#monitor');
    await page.click('#save-device');
    await page.locator('#toast').filter({ hasText: '逐字节回读完成' }).waitFor({ state: 'attached' });
    await page.click('[data-preset="promicro_17key.json"]');
    await page.click('#read-device');
    await page.waitForSelector('[data-slot="18"]');
    assert.equal(await page.textContent('[data-slot="18"] .pin-label'), 'P0.07');
    await page.click('[data-view=viewer]');
    await page.click('[data-tab=device]');
    await page.click('#monitor');
    await page.waitForSelector('#pads .low');
    await page.waitForSelector('#log span');
    await page.click('#monitor');
    await page.click('#erase');
    await page.locator('#toast').filter({ hasText: '已擦除' }).waitFor({ state: 'attached' });
    await page.click('#connect');
    await page.locator('#status-text').filter({ hasText: '设备未连接' }).waitFor();
    assert.equal(await page.innerText('#status-text'), '设备未连接');

    // Wireless XInput receiver CAFE:5287: read/write/monitor still work through
    // the forwarded commands, while reboot/erase/radio stay unreachable.
    await page.evaluate(() => {
      window.__legacyFake.productId = 0x5287;
      window.__legacyFake.productName = 'Simulated CAFE:5287 Wireless XInput';
    });
    sentCommands.length = 0;
    await page.click('#connect');
    await waitFor(page, () => document.querySelector('#status-text')?.textContent.includes('无线接收器'));
    await waitFor(page, () => !document.querySelector('#wireless-note').hidden);
    const wirelessNote = await page.innerText('#wireless-note');
    assert.match(wirelessNote, /CAFE:5287/);
    assert.match(wirelessNote, /固定为 XInput/);
    assert.match(wirelessNote, /NORMAL/);
    assert.match(wirelessNote, /左\+右\+上/);
    assert.match(wirelessNote, /3 秒/);
    assert.match(wirelessNote, /60 秒/);
    assert.match(wirelessNote, /退出后新配置生效/);
    assert.match(wirelessNote, /不支持重启、擦除或修改配对/);
    assert.match(wirelessNote, /无加密/);
    assert.equal(await page.isDisabled('#reboot'), true);
    assert.equal(await page.isDisabled('#erase'), true);
    assert.equal(await page.isDisabled('#radio-read'), true);
    assert.equal(await page.isDisabled('#radio-save'), true);
    assert.equal(await page.isDisabled('#save-device'), false);
    assert.equal(await page.isDisabled('#read-device'), false);
    assert.equal(await page.evaluate(() => document.querySelector('#radio-wireless').hidden), false);
    await page.click('#save-device');
    await page.locator('#toast').filter({ hasText: '退出配置模式' }).waitFor({ state: 'attached' });
    assert.ok(sentCommands.includes(3), 'wireless write command 3 must be forwarded');
    assert.ok(sentCommands.includes(2), 'wireless read-back command 2 must be forwarded');
    assert.equal(sentCommands.some((c) => [5, 6, 7].includes(c)), false);
    await page.click('#connect');
    await waitFor(page, () => document.querySelector('#status-text')?.textContent === '设备未连接');
    assert.equal(await page.isHidden('#wireless-note'), true);
    assert.equal(await page.evaluate(() => document.querySelector('#radio-wireless').hidden), true);
    await page.evaluate(() => {
      delete window.__legacyFake.productId;
      window.__legacyFake.productName = 'Simulated Universal Hitbox TX';
    });
    console.log('Browser / simulated HID / C: capture, highlight, write, read and erase passed');
  } finally {
    device.stdin.end();
    device.kill();
  }
}

// v3 is the default offline entry. Exercise previews, v1 logical-action
// conversion, offline UF2/JSON export, and real WebHID write/read/monitor
// against the host build of the firmware.
async function exerciseV3(browser) {
  const page = await browser.newPage({ viewport: { width: 1440, height: 960 }, offline: true });
  const errors = [];
  page.on('pageerror', (e) => {
    errors.push(e);
    console.error(e);
  });
  const dialogs = [];
  page.on('dialog', (dialog) => {
    dialogs.push(dialog.message());
    dialog.accept();
  });
  const file = join(await mkdtemp(join(tmpdir(), 'hitbox-v3-')), '离线 v3 配置器.html');
  await copyFile('dist/web-configurator/hitbox-configurator-offline.html', file);
  const standalone = pathToFileURL(file).href;
  const requests = [];
  let downloads = 0;
  page.on('download', () => downloads++);
  page.on('request', (request) => {
    if (!request.url().startsWith('blob:')) requests.push(request.url());
  });
  await page.goto(standalone);
  page.setDefaultTimeout(5000);
  await page.waitForSelector('.key');
  assert.equal(await page.locator('script[src],link[rel=stylesheet]').count(), 0);
  assert.equal(await page.locator('.key').count(), 18);
  assert.equal(await page.locator('#connection').count(), 0);
  assert.match(await page.innerText('#connStatus'), /设备未连接/);
  assert.ok(await page.evaluate(() => (globalThis.__hitboxAdvancedHtmlB64 || '').length > 1000));
  assert.equal(await page.evaluate(() => document.querySelectorAll('script[src],link[rel=stylesheet]').length), 0);
  const settingsText = await page.innerText('#page');
  assert.match(settingsText, /无线配置（测试版，CAFE:5287 接收器）/);
  assert.match(settingsText, /左\+右\+上 3 秒/);
  assert.match(settingsText, /60 秒无新命令/);
  assert.match(settingsText, /不支持重启、擦除或修改配对/);

  // Official ProMicro preset + return to 20cm.
  await page.selectOption('#layout', '2');
  await page.waitForSelector('#modal[open]');
  await page.click('#modal [data-do=ok]');
  await waitFor(page, () => document.querySelectorAll('.key').length === 17);
  await page.selectOption('#layout', '0');
  await page.waitForSelector('#modal[open]');
  await page.click('#modal [data-do=ok]');
  await waitFor(page, () => document.querySelectorAll('.key').length === 18);

  // Host/keyboard modes are preview-only: they must block both device writes and UF2 export.
  async function assertPreviewBlocked(mode) {
    await page.selectOption('#mode', mode);
    const notice = await page.innerText('.preview');
    assert.match(notice, /仅预览/);
    assert.match(notice, /不能写入 v1 设备或生成 UF2/);
    assert.equal(await page.isDisabled('#apply'), true);
    assert.match(await page.innerText('#dock'), /仅预览/);
    const before = downloads;
    await page.click('#menu summary');
    await page.click('[data-do="uf2"]');
    await page.waitForSelector('#modal[open]');
    const blocked = await page.innerText('#modal');
    assert.match(blocked, /无法生成离线 UF2/);
    assert.match(blocked, /仅预览/);
    await page.click('#modal [data-do="cancel"]');
    await waitFor(page, () => !document.querySelector('#modal').open);
    assert.equal(downloads, before);
  }
  await assertPreviewBlocked('ps4');
  await assertPreviewBlocked('km');
  // Preview state must not leak into normal mode: export/download path is available again.
  await page.selectOption('#mode', 'x');
  assert.equal(await page.locator('.preview').count(), 0);
  assert.equal(await page.innerText('#dock').then((t) => /仅预览/.test(t)), false);

  // LP and MK can share B without swapping either physical switch.
  await page.locator('.key[data-id="U11"]').click();
  await page.selectOption('#binding', 'B');
  assert.equal(await page.locator('#modal[open]').count(), 0);
  await page.locator('.combo-out[value="X"]').check();
  assert.equal(await page.locator('.combo-out:checked').count(), 2);
  await page.locator('.combo-out[value="X"]').uncheck();
  assert.equal(await page.inputValue('#binding'), 'B');
  await page.click('#dock [data-do=save]');
  await page.waitForSelector('#modal[open]');
  await page.click('#modal [data-do=replace]');
  await waitFor(page, () => !document.querySelector('#modal').open);
  assert.match(await page.innerText('#dock'), /本地已保存/);

  const app = await readFile('dist/v2_tx_nrf52840_universal/v2_tx_nrf52840_universal.bin');
  const blocks = Math.ceil(app.length / 256);
  const uf2DialogStart = dialogs.length;
  const [uf2Download] = await Promise.all([
    page.waitForEvent('download'),
    (async () => {
      await page.click('#menu summary');
      await page.click('[data-do="uf2"]');
    })(),
  ]);
  const niceNano20cm = dialogs.slice(uf2DialogStart).find((m) => /nice!nano/.test(m));
  assert.ok(niceNano20cm, 'v3 20cm configured UF2 export must warn about nice!nano 0.6.0');
  assert.match(niceNano20cm, /0\.6\.0/);
  assert.match(niceNano20cm, /0xE9000/);
  assert.match(niceNano20cm, /可写范围/);
  assert.match(niceNano20cm, /普通/);
  assert.match(niceNano20cm, /网页写入/);
  const uf2 = await readFile(await uf2Download.path());
  const rows = inspectUF2(uf2);
  assert.equal(rows.length, blocks + 32);
  const slotPage = Buffer.concat(
    rows.slice(blocks, blocks + 16).map((row, i) => {
      assert.equal(row.address, 0xe9000 + i * 256);
      const offset = (blocks + i) * 512;
      return uf2.subarray(offset + 32, offset + 288);
    }),
  );
  const layoutLen = slotPage.readUInt16LE(12);
  const payload = slotPage.subarray(32, 32 + 256 + layoutLen);
  const converted = decodeProfile(payload);
  const official20 = JSON.parse(await readFile('profiles/20cm_nrf.json', 'utf8'));
  const original = Object.fromEntries(official20.keys.map((k) => [k.id, k]));
  const convertedById = Object.fromEntries(converted.keys.map((k) => [k.id, k]));
  assert.equal(converted.keys.length, 18);
  assert.deepEqual(convertedById.U11.outputs,['A2']);
  assert.equal(convertedById.U10.action, 'A4');
  assert.equal(convertedById.U14.action, 'A2');
  assert.equal(converted.hardware.defaults.usb_mode, 'xinput');
  for (const key of official20.keys) {
    if (key.id === 'U11' || key.id === 'U10') continue;
    assert.equal(convertedById[key.id].action, key.action);
  }
  for (const key of converted.keys) assert.equal(key.gpio, original[key.id].gpio);

  const [jsonDownload] = await Promise.all([
    page.waitForEvent('download'),
    (async () => {
      await page.click('#menu summary');
      await page.click('[data-do="backup"]');
    })(),
  ]);
  const exported = JSON.parse(await readFile(await jsonDownload.path(), 'utf8'));
  assert.equal(exported.schema, 'hitbox-profile/v1');
  assert.deepEqual(exported.keys.find((k) => k.id === 'U11').outputs, ['A2']);

  // Importing official JSON back and saving locally restores default mapping.
  await page.setInputFiles('#v3file', 'profiles/20cm_nrf.json');
  await page.locator('.key[data-id="U11"]').click();
  await waitFor(page, () => document.querySelector('#binding')?.value === 'X');
  await page.click('#dock [data-do=save]');
  await page.waitForSelector('#modal[open]');
  await page.click('#modal [data-do=replace]');
  await waitFor(page, () => !document.querySelector('#modal').open);

  // 天刃星 Pro has no GPIO wiring: preview only, blocked for UF2/apply.
  await page.selectOption('#layout', '1');
  await page.waitForSelector('#modal[open]');
  await page.click('#modal [data-do=ok]');
  await waitFor(page, () => document.querySelectorAll('.key').length === 22);
  assert.match(await page.innerText('#dock'), /未分配 GPIO/);
  assert.equal(await page.isDisabled('#apply'), true);
  await page.click('#menu summary');
  await page.click('[data-do="uf2"]');
  await page.waitForSelector('#modal[open]');
  assert.match(await page.innerText('#modal'), /无法生成离线 UF2/);
  assert.match(await page.innerText('#modal'), /未分配 GPIO/);
  await page.locator('#modal [data-do="cancel"]').first().click();
  await waitFor(page, () => !document.querySelector('#modal').open);
  await page.selectOption('#layout', '0');
  await page.waitForSelector('#modal[open]');
  await page.click('#modal [data-do=ok]');
  await waitFor(page, () => document.querySelectorAll('.key').length === 18);

  // Real WebHID transport against the C firmware host build.
  let device = spawn('build/journal_test', ['--hid']);
  let reports = device.stdout[Symbol.asyncIterator]();
  const children = [device];
  let samples = 0;
  try {
    await page.exposeFunction('transferV3Hid', async (id, bytes) => {
      assert.equal(id, 0);
      assert.equal(bytes.length, 64);
      device.stdin.write(Buffer.from(bytes));
      const frame = (await reports.next()).value;
      assert.equal(frame.length, 64);
      if (bytes[0] === 4 && bytes[6] && ++samples >= 4) frame[10] &= ~(1 << 7);
      return Array.from(frame);
    });
    await page.evaluate(() => {
      const fake = Object.assign(new EventTarget(), {
        productName: 'Simulated V3 Universal Hitbox TX', productId: 0x5286,
        async open() {
          this.opened = true;
        },
        async close() {
          this.opened = false;
        },
        async sendReport(id, report) {
          const reply = Uint8Array.from(await window.transferV3Hid(id, Array.from(report)));
          this.dispatchEvent(
            Object.assign(new Event('inputreport'), {
              reportId: 0,
              data: new DataView(reply.buffer),
            }),
          );
        },
      });
      Object.defineProperty(navigator, 'hid', {
        value: {
          requestDevice: async ({ filters }) => (filters[0].usagePage === 0xff00 ? [fake] : []),
        },
      });
    });
    await page.click('#connectBtn');
    await waitFor(page, () => document.querySelector('#connStatus')?.textContent.includes('已连接'));
    assert.match(await page.innerText('#connectBtn'), /断开连接/);

    await page.locator('.key[data-id="U11"]').click();
    await page.selectOption('#binding', 'B');
    await page.locator('.combo-out[value="X"]').check();
    await page.screenshot({path:'evidence/xinput-combo.png',fullPage:true});
    assert.equal(await page.locator('.combo-out:checked').count(), 2);
    assert.equal(await page.isDisabled('#apply'), false);
    await page.click('#apply');
    await page.waitForSelector('#modal[open]');
    const applyText = await page.innerText('#modal');
    assert.match(applyText, /不会更改接收器 USB 输出模式/);
    assert.match(applyText, /A2/);
    await page.click('#modal [data-do=commit]');
    await waitFor(page, () => document.querySelector('#toast')?.textContent.includes('逐字节回读与校验完成'));
    await waitFor(page, () => !document.querySelector('#modal').open);
    assert.match(await page.innerText('#dock'), /与设备一致/);
    assert.equal(await page.isDisabled('#apply'), true);

    // Explicit read-back into the editor.
    await page.click('#menu summary');
    await page.click('[data-do="readDevice"]');
    await waitFor(page, () => document.querySelector('#toast')?.textContent.includes('已读取设备配置到编辑稿'));
    await page.locator('.key[data-id="U11"]').click();
    assert.deepEqual(await page.locator('.combo-out:checked').evaluateAll(els=>els.map(el=>el.value).sort()),['B','X']);

    // Versioned telemetry reports real mV, percent, validity, source and sample age.
    await page.evaluate(() => {
      const panel = document.querySelector('#system');
      if (panel) panel.open = true;
    });
    await waitFor(page, () => document.querySelector('#reading')?.textContent.includes('3.810 V'));
    const reading = await page.innerText('#reading');
    assert.match(reading, /3\.810 V/);
    assert.match(reading, /约 65%/);
    assert.match(reading, /1 秒前/);
    assert.match(reading, /电池采样（外部 AIN 分压）/);
    assert.match(await page.innerText('#system'), /设备遥测 v1/);
    await page.waitForSelector('#curve polyline');

    // Real-device monitor in both test view and pin viewer.
    await page.click('[data-do="view-1"]');
    await page.waitForSelector('#realInfo');
    await page.click('[data-do="monitor"]');
    await waitFor(page, () => {
      const e = document.querySelector('#realInfo');
      return e && /真机/.test(e.textContent) && /F1/.test(e.textContent) && /FN1/.test(e.textContent);
    });
    await page.click('[data-do="monitor"]');
    await waitFor(page, () =>
      Array.from(document.querySelectorAll('[data-do="monitor"]')).every((b) => !/停止真机监测/.test(b.textContent)),
    );
    await page.click('[data-do="view-4"]');
    await page.click('[data-do="view-3"]');
    await page.waitForSelector('.pins button[data-pin="P0.07"]');
    await page.click('[data-do="monitor"]');
    await page.waitForSelector('.pins button[data-pin="P0.07"].on');
    assert.match(await page.innerText('#realInfo'), /真机/);
    await page.click('[data-do="monitor"]');
    await waitFor(page, () =>
      Array.from(document.querySelectorAll('[data-do="monitor"]')).every((b) => !/停止真机监测/.test(b.textContent)),
    );

    // Disabling a key uses a zero mask and leaves the GPIO assigned.
    await page.click('[data-do="view-0"]');
    await page.selectOption('#mode', 'hid');
    await page.locator('.key[data-id="U11"]').click();
    await page.click('[data-do="disable"]');
    assert.equal(await page.locator('.combo-out:checked').count(),0);
    assert.equal(await page.isDisabled('#apply'), false);
    await page.click('#menu summary');
    await page.click('[data-do="readDevice"]');
    await waitFor(page, () => /与设备一致/.test(document.querySelector('#dock')?.textContent || ''));

    await page.click('#connectBtn');
    await waitFor(page, () => document.querySelector('#connStatus')?.textContent.includes('未连接'));
    assert.match(await page.innerText('#connectBtn'), /连接设备/);

    // Old firmware without command 0x08 falls back to legacy percentage only, never fake mV.
    device = spawn('build/journal_test', ['--hid', '--legacy']);
    reports = device.stdout[Symbol.asyncIterator]();
    children.push(device);
    await page.evaluate(() => {
      const panel = document.querySelector('#system');
      if (panel) panel.open = true;
    });
    await page.click('#connectBtn');
    await waitFor(page, () => document.querySelector('#connStatus')?.textContent.includes('已连接'));
    await waitFor(page, () => document.querySelector('#reading')?.textContent.includes('87%'));
    const legacyReading = await page.innerText('#reading');
    assert.match(legacyReading, /87%/);
    assert.match(legacyReading, /—/);
    assert.match(await page.innerText('#system'), /旧 WebHID 0x01|旧接口/);
    assert.equal(await page.locator('#curve polyline').count(), 0);
    await page.click('#connectBtn');
    await waitFor(page, () => document.querySelector('#connStatus')?.textContent.includes('未连接'));

    assert.deepEqual(requests, [standalone]);
    assert.deepEqual(errors, []);
    console.log('v3 Chromium: presets, preview guards, v1 action conversion, UF2/JSON and WebHID read/write/monitor/telemetry passed');
  } finally {
    for (const child of children) {
      child.stdin.end();
      child.kill();
    }
    await page.close();
  }
}
// Wireless XInput receiver CAFE:5287: the same v3 configuration flow over the
// forwarded 0x01/0x02/0x03/0x04/0x08 commands, local rejection of 0x05..0x07,
// wireless-specific notices and the >3 s signalling timeout guidance.
async function exerciseV3Wireless(browser) {
  const page = await browser.newPage({ viewport: { width: 1440, height: 960 }, offline: true });
  const errors = [];
  page.on('pageerror', (e) => {
    errors.push(e);
    console.error(e);
  });
  page.on('dialog', (dialog) => dialog.accept());
  const file = join(await mkdtemp(join(tmpdir(), 'hitbox-v3-wireless-')), '离线 v3 配置器.html');
  await copyFile('dist/web-configurator/hitbox-configurator-offline.html', file);
  const standalone = pathToFileURL(file).href;
  const requests = [];
  page.on('request', (request) => {
    if (!request.url().startsWith('blob:')) requests.push(request.url());
  });
  const device = spawn('build/journal_test', ['--hid']);
  const reports = device.stdout[Symbol.asyncIterator]();
  const commands = [];
  try {
    await page.exposeFunction('transferWirelessHid', async (id, bytes) => {
      assert.equal(id, 0);
      assert.equal(bytes.length, 64);
      commands.push(bytes[0]);
      device.stdin.write(Buffer.from(bytes));
      const frame = (await reports.next()).value;
      assert.equal(frame.length, 64);
      return Array.from(frame);
    });
    await page.goto(standalone);
    page.setDefaultTimeout(5000);
    await page.waitForSelector('.key');
    await page.evaluate(() => {
      const fake = Object.assign(new EventTarget(), {
        productName: 'Simulated CAFE:5287 Wireless XInput',
        vendorId: 0xcafe,
        productId: 0x5287,
        opened: false,
        async open() {
          this.opened = true;
        },
        async close() {
          this.opened = false;
        },
        async sendReport(id, report) {
          if (globalThis.__dropWireless) return;
          const reply = Uint8Array.from(await window.transferWirelessHid(id, Array.from(report)));
          this.dispatchEvent(
            Object.assign(new Event('inputreport'), {
              reportId: 0,
              data: new DataView(reply.buffer),
            }),
          );
        },
      });
      globalThis.__dropWireless = false;
      Object.defineProperty(navigator, 'hid', {
        configurable: true,
        value: {
          requestDevice: async ({ filters }) =>
            filters[0]?.usagePage === 0xff00 ? [fake] : [],
          addEventListener() {},
          removeEventListener() {},
        },
      });
    });

    // Connect: CAFE:5287 notice, forwarded info + telemetry, no background polling.
    await page.click('#connectBtn');
    await waitFor(page, () => document.querySelector('#connStatus')?.textContent.includes('已连接'));
    assert.match(await page.innerText('#connStatus'), /无线 XInput 接收器/);
    await waitFor(
      page,
      () =>
        !document.querySelector('#wiredNotice')?.hidden &&
        /CAFE:5287/.test(document.querySelector('#wiredNotice')?.textContent || ''),
    );
    const notice = await page.innerText('#wiredNotice');
    assert.match(notice, /输出固定为 XInput/);
    assert.match(notice, /网页不可更改/);
    assert.match(notice, /NORMAL/);
    assert.match(notice, /左\+右\+上 3 秒/);
    assert.match(notice, /60 秒无新命令/);
    assert.match(notice, /退出后新配置生效/);
    assert.match(notice, /不支持重启、擦除或修改配对/);
    assert.match(notice, /无加密/);
    await page.evaluate(() => {
      const panel = document.querySelector('#system');
      if (panel) panel.open = true;
    });
    await waitFor(page, () => document.querySelector('#reading')?.textContent.includes('3.810 V'));
    assert.match(await page.innerText('#system'), /设备遥测 v1/);
    await page.waitForTimeout(600);
    assert.deepEqual(commands, [1, 8], 'wireless connect must not start 5 s telemetry polling');

    // Apply dialog explains fixed-XInput receiver vs optional TX-direct USB mode.
    await page.click('#apply');
    await page.waitForSelector('#modal[open]');
    const applyText = await page.innerText('#modal');
    assert.match(applyText, /输出固定为 XInput/);
    assert.match(applyText, /不会随本配置改变/);
    assert.match(applyText, /左\+右\+上 3 秒/);
    assert.match(applyText, /60 秒无新命令/);
    assert.match(applyText, /不支持重启、擦除或修改配对/);
    assert.match(applyText, /无加密/);
    await page.click('#modal [data-do=commit]');
    await waitFor(page, () =>
      document.querySelector('#toast')?.textContent.includes('逐字节回读与校验完成'),
    );
    const writeToast = await page.innerText('#toast');
    assert.match(writeToast, /退出配置模式后生效/);
    assert.match(writeToast, /60 秒无新命令/);
    await waitFor(page, () => !document.querySelector('#modal').open);
    await waitFor(page, () => /与设备一致/.test(document.querySelector('#dock')?.textContent || ''));
    assert.ok(commands.includes(3), 'write command 3 must be forwarded');
    assert.ok(commands.includes(2), 'read-back command 2 must be forwarded');
    assert.equal(commands.some((c) => [5, 6, 7].includes(c)), false);

    // Manual telemetry refresh still works and is explicit about extending the session.
    await page.evaluate(() => {
      const panel = document.querySelector('#system');
      if (panel) panel.open = true;
    });
    const beforeTelemetry = commands.length;
    await page.click('[data-do="telemetry"]');
    await waitFor(page, () => document.querySelector('#toast')?.textContent.includes('已刷新无线遥测'));
    assert.ok(commands.length > beforeTelemetry);
    assert.equal(commands.at(-1), 8);

    // Explicit read-back into the editor and real-device monitor over the wireless path.
    await page.click('#menu summary');
    await page.click('[data-do="readDevice"]');
    await waitFor(page, () =>
      document.querySelector('#toast')?.textContent.includes('已读取设备配置到编辑稿'),
    );
    await page.click('[data-do="view-1"]');
    await page.waitForSelector('#realInfo');
    await page.click('[data-do="monitor"]');
    await waitFor(page, () => {
      const e = document.querySelector('#realInfo');
      return e && /真机/.test(e.textContent) && /F1/.test(e.textContent);
    });
    await page.click('[data-do="monitor"]');
    await waitFor(page, () =>
      Array.from(document.querySelectorAll('[data-do="monitor"]')).every(
        (b) => !/停止真机监测/.test(b.textContent),
      ),
    );
    await page.click('[data-do="view-0"]');

    // Disconnect ends the session (new config takes effect after 60 s idle or reboot).
    await page.click('#connectBtn');
    await waitFor(page, () => document.querySelector('#connStatus')?.textContent.includes('未连接'));
    await waitFor(page, () => /已断开无线配置会话/.test(document.querySelector('#toast')?.textContent || ''));
    assert.match(await page.innerText('#toast'), /60 秒无新命令/);
    assert.equal(await page.evaluate(() => document.querySelector('#wiredNotice').hidden), true);
    assert.equal(commands.some((c) => [5, 6, 7].includes(c)), false);

    // Reconnect: the keyboard configuration was really stored and survives the session.
    await page.click('#connectBtn');
    await waitFor(page, () => document.querySelector('#connStatus')?.textContent.includes('已连接'));
    await waitFor(page, () =>
      document.querySelector('#toast')?.textContent.includes('已连接并读取设备当前配置'),
    );
    await waitFor(page, () => /与设备一致|设备读取/.test(document.querySelector('#dock')?.textContent || ''));
    await page.click('#connectBtn');
    await waitFor(page, () => document.querySelector('#connStatus')?.textContent.includes('未连接'));

    // Unresponsive keyboard (not activated / out of range): the web timeout stays
    // above 3 s and the persistent notice repeats the activation combo and 60 s exit.
    await page.evaluate(() => {
      globalThis.__dropWireless = true;
    });
    const startedAt = Date.now();
    await page.click('#connectBtn');
    await waitFor(
      page,
      () => /无线配置响应超时/.test(document.querySelector('#toast')?.textContent || ''),
      9000,
    );
    const elapsed = Date.now() - startedAt;
    assert.ok(elapsed >= 3000, 'wireless signalling timeout must exceed 3 s (got ' + elapsed + ' ms)');
    const timeoutToast = await page.innerText('#toast');
    assert.match(timeoutToast, /NORMAL/);
    assert.match(timeoutToast, /左\+右\+上 3 秒/);
    assert.match(timeoutToast, /60 秒/);
    await waitFor(
      page,
      () =>
        !document.querySelector('#wiredNotice')?.hidden &&
        /无线配置响应超时/.test(document.querySelector('#wiredNotice').textContent || ''),
    );
    const timeoutNotice = await page.innerText('#wiredNotice');
    assert.match(timeoutNotice, /NORMAL/);
    assert.match(timeoutNotice, /左\+右\+上 3 秒/);
    assert.match(timeoutNotice, /60 秒/);
    assert.match(await page.innerText('#connStatus'), /未连接/);
    assert.match(await page.innerText('#connectBtn'), /连接设备/);

    assert.deepEqual(requests, [standalone]);
    assert.deepEqual(errors, []);
    console.log(
      'v3 wireless Chromium: CAFE:5287 read/write/read-back/monitor/telemetry, blocked 05/06/07 and >3 s timeout guidance passed',
    );
  } finally {
    device.stdin.end();
    device.kill();
    await page.close();
  }
}
