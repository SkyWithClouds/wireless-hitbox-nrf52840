import { chromium } from 'playwright-core';
import { pathToFileURL } from 'node:url';
import assert from 'node:assert/strict';
import { readFile, writeFile, mkdir, copyFile, mkdtemp } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { spawn } from 'node:child_process';
import { checkUniversalBin, inspectUF2 } from '../web/uf2_pack.mjs';
const browser = await chromium.launch({ executablePath: process.env.CHROME_BIN });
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
  const file = join(await mkdtemp(join(tmpdir(), 'hitbox-')), '离线 配置器.html');
  await copyFile('dist/web-configurator/hitbox-configurator-offline.html', file);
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
  assert.equal(await page.locator('.key').count(), 19);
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
    const [download] = await Promise.all([page.waitForEvent('download'), page.click('#download-uf2')]);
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
  await page.fill('#search', 'U11');
  assert.equal(await page.locator('#rows > div').count(), 1);
  await page.selectOption('#rows [aria-label="U11 action"]', 'A2');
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
  console.log('Offline Chromium: 19/17 keys, conflict, mobile and bundled UF2 export passed');
} finally {
  await browser.close();
}

// Exercise the actual local HTML against the host build of the firmware.
// Use simulated transport, GPIO input and Flash storage in place of hardware.
async function exerciseDevice(page) {
  const device = spawn('build/journal_test', ['--hid']);
  const reports = device.stdout[Symbol.asyncIterator]();
  let samples = 0;
  try {
    await page.exposeFunction('transferHid', async (id, bytes) => {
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
      Object.defineProperty(navigator, 'hid', {
        value: {
          requestDevice: async ({ filters }) => (filters[0].usagePage === 0xff00 ? [fake] : []),
        },
      });
    });
    page.on('dialog', (dialog) => dialog.accept());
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
    console.log('Browser / simulated HID / C: capture, highlight, write, read and erase passed');
  } finally {
    device.stdin.end();
    device.kill();
  }
}
