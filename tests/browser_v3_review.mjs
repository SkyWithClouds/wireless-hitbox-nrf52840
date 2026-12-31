import { chromium } from 'playwright-core';
import { pathToFileURL } from 'node:url';
import assert from 'node:assert/strict';
import { readFile, writeFile, copyFile, mkdtemp } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { spawn } from 'node:child_process';
import { actions } from '../web/schema.mjs';
import { v1ProfileToLayout } from '../web/v3/compat.mjs';
import { hid, legacyHid, HID_MAPPING_VERSION } from '../web/v3/tables.mjs';

// Node-side bounded polling via page.evaluate keeps the shipped strict CSP intact.
async function waitFor(page, predicate, timeout = 5000) {
  const deadline = Date.now() + timeout;
  for (;;) {
    if (await page.evaluate(predicate)) return;
    if (Date.now() >= deadline) throw Error('等待页面条件超时');
    await new Promise((resolve) => setTimeout(resolve, 25));
  }
}

// Standalone regression coverage for the approved UI-review fixes:
// 1) advanced debounce/sleep defaults survive import, local save, layout
//    switching and export/write;
// 2) hardware/geometry differences are included in device diffs and apply;
// 3) a failed config read on reconnect invalidates the previous applied snapshot.
// It is exported for integration from tests/browser.mjs and can also be run directly.
export async function exerciseV3Review(browser) {
  const page = await browser.newPage({ viewport: { width: 1440, height: 960 }, offline: true });
  const errors = [];
  page.on('pageerror', (e) => {
    errors.push(e);
    console.error(e);
  });
  page.on('dialog', (dialog) => dialog.accept());
  const dir = await mkdtemp(join(tmpdir(), 'hitbox-v3-review-'));
  const file = join(dir, '离线 v3 配置器.html');
  await copyFile('dist/web-configurator/hitbox-configurator-offline.html', file);
  const standalone = pathToFileURL(file).href;
  const requests = [];
  page.on('request', (request) => {
    if (!request.url().startsWith('blob:')) requests.push(request.url());
  });

  const base = JSON.parse(await readFile('profiles/20cm_nrf.json', 'utf8'));
  base.hardware.defaults.debounce_ms = 8;
  base.hardware.defaults.deep_sleep_min = 15;
  const basePath = join(dir, '20cm-8ms-15min.json');
  await writeFile(basePath, JSON.stringify(base, null, 2));
  const variant = JSON.parse(JSON.stringify(base));
  variant.hardware.pull = 'external_pullup';
  const variantPath = join(dir, '20cm-external-pull.json');
  await writeFile(variantPath, JSON.stringify(variant, null, 2));

  const device = spawn('build/journal_test', ['--hid']);
  const reports = device.stdout[Symbol.asyncIterator]();
  try {
    await page.goto(standalone);
    page.setDefaultTimeout(5000);
    await page.waitForSelector('.key');

    // Generic HID mode labels, direction/button numbering and click-to-export mapping.
    const modeLabels = await page.$$eval('#mode option', (options) =>
      Object.fromEntries(options.map((o) => [o.value, o.textContent])),
    );
    assert.match(modeLabels.hid, /Generic HID/);
    assert.match(modeLabels.hid, /有线/);
    assert.match(modeLabels.hid, /接收器/);
    assert.match(modeLabels.x, /XInput/);
    assert.match(modeLabels.x, /仅映射参考/);
    await page.selectOption('#mode', 'hid');
    const hidSettings = await page.innerText('.topSettings');
    assert.match(hidSettings, /Generic HID/);
    assert.match(hidSettings, /A1–A14/);
    assert.match(hidSettings, /Button 1–14/);
    assert.match(hidSettings, /F1–F5/);
    assert.match(hidSettings, /Button 15–19/);
    await page.locator('.key[data-id="U5"]').click();
    assert.equal(await page.inputValue('#binding'), '方向帽 上');
    assert.deepEqual(await page.$$eval('#binding option', (els) => els.map((e) => e.value)), [...hid, '禁用']);
    await page.locator('.key[data-id="U4"]').click();
    assert.equal(await page.inputValue('#binding'), '方向帽 下');
    await page.locator('.key[data-id="U11"]').click();
    assert.equal(await page.inputValue('#binding'), 'Button 1');
    await page.locator('.key[data-id="U16"]').click();
    assert.equal(await page.inputValue('#binding'), 'Button 12');
    await page.locator('.key[data-id="SW3"]').click();
    assert.equal(await page.inputValue('#binding'), 'Button 15');
    await page.locator('.key[data-id="SW2"]').click();
    assert.equal(await page.inputValue('#binding'), 'Button 17');

    // Simulation: A1+A2 are Buttons 1+2 and must both stay pressed; opposite hat directions neutralize.
    await page.click('[data-do="view-1"]');
    await page.waitForSelector('#latch');
    await page.check('#latch');
    await page.locator('.key[data-id="U11"]').click();
    await page.locator('.key[data-id="U10"]').click();
    await waitFor(
      page,
      () =>
        /Button 1/.test(document.querySelector('#feedback')?.textContent || '') &&
        /Button 2/.test(document.querySelector('#feedback')?.textContent || ''),
    );
    const together = await page.innerText('#feedback');
    assert.match(together, /Button 1/);
    assert.match(together, /Button 2/);
    assert.doesNotMatch(together, /相反方向回中/);
    await page.click('[data-do="release"]');
    await page.locator('.key[data-id="U5"]').click();
    await page.locator('.key[data-id="U4"]').click();
    await waitFor(page, () => /相反方向回中/.test(document.querySelector('#feedback')?.textContent || ''));
    const opposite = await page.innerText('#feedback');
    assert.match(opposite, /相反方向回中/);
    assert.doesNotMatch(opposite, /方向帽/);
    await page.click('[data-do="release"]');
    await page.click('[data-do="view-0"]');

    // Clicking a mapping and exporting JSON preserves the logical action numbering.
    await page.locator('.key[data-id="U11"]').click();
    await page.selectOption('#binding', 'Button 14');
    await waitFor(page, () => document.querySelector('#binding')?.value === 'Button 14');
    assert.equal(await page.locator('#modal[open]').count(), 0);
    const [clickDownload] = await Promise.all([
      page.waitForEvent('download'),
      (async () => {
        await page.click('#menu summary');
        await page.click('[data-do="backup"]');
      })(),
    ]);
    const clickExported = JSON.parse(await readFile(await clickDownload.path(), 'utf8'));
    assert.equal(clickExported.keys.find((k) => k.id === 'U11').action, 'A14');
    assert.equal(clickExported.keys.find((k) => k.id === 'U10').action, 'A2');
    assert.equal(clickExported.keys.find((k) => k.id === 'U5').action, 'UP');
    assert.equal(clickExported.keys.find((k) => k.id === 'SW3').action, 'F1');

    // Legacy local storage: keep real logical actions, migrate layouts and draft once.
    const oldLayout = v1ProfileToLayout(base);
    for (const key of oldLayout.board.keys) {
      const index = actions.indexOf(key.action);
      oldLayout.maps.hid[key.id] = index >= 0 ? legacyHid[index] : '禁用';
    }
    oldLayout.maps.hid.U11 = 'Button 6';
    oldLayout.maps.hid.U10 = 'Button 5';
    const oldLayoutB = JSON.parse(JSON.stringify(oldLayout));
    oldLayoutB.name = '旧存档副本';
    const oldState = {
      library: [oldLayout, oldLayoutB],
      idx: 0,
      draft: JSON.parse(JSON.stringify(oldLayout)),
      mode: 'hid',
      lock: false,
      speed: 5,
      unit: 'default',
      curve: [3300, 3500, 3650, 3750, 3850, 4000, 4200],
      route: 'auto',
      sleep: 15,
      stick: 'dpad',
      debounce: 8,
      psSwap: false,
      mix: false,
      applied: null,
      defaultsV2: true,
    };
    const storageKey = 'hitbox.configurator.v3.state';
    await page.evaluate(([key, value]) => localStorage.setItem(key, value), [
      storageKey,
      JSON.stringify(oldState),
    ]);
    await page.reload();
    await page.waitForSelector('.key');
    await page.locator('.key[data-id="U11"]').click();
    assert.equal(await page.inputValue('#binding'), 'Button 2');
    await page.locator('.key[data-id="U10"]').click();
    assert.equal(await page.inputValue('#binding'), 'Button 1');
    await page.locator('.key[data-id="U5"]').click();
    assert.equal(await page.inputValue('#binding'), '方向帽 上');
    await page.locator('.key[data-id="SW3"]').click();
    assert.equal(await page.inputValue('#binding'), 'Button 15');
    assert.equal(
      await page.evaluate((key) => JSON.parse(localStorage.getItem(key)).hidMappingVersion, storageKey),
      HID_MAPPING_VERSION,
    );
    // Reload again without clearing storage: migration must not run twice.
    await page.reload();
    await page.waitForSelector('.key');
    await page.locator('.key[data-id="U11"]').click();
    assert.equal(await page.inputValue('#binding'), 'Button 2');
    // Saved library layouts are migrated as well as the draft.
    await page.selectOption('#layout', '1');
    await page.waitForSelector('#modal[open]');
    await page.click('#modal [data-do=ok]');
    await waitFor(page, () => document.querySelectorAll('.key').length === 19);
    await page.locator('.key[data-id="U11"]').click();
    assert.equal(await page.inputValue('#binding'), 'Button 2');
    const [oldDownload] = await Promise.all([
      page.waitForEvent('download'),
      (async () => {
        await page.click('#menu summary');
        await page.click('[data-do="backup"]');
      })(),
    ]);
    const oldExported = JSON.parse(await readFile(await oldDownload.path(), 'utf8'));
    assert.equal(oldExported.keys.find((k) => k.id === 'U11').action, 'A2');
    assert.equal(oldExported.keys.find((k) => k.id === 'U10').action, 'A1');
    assert.equal(oldExported.keys.find((k) => k.id === 'SW3').action, 'F1');

    // Restore a clean page for the existing defaults/device tests below.
    await page.evaluate(() => localStorage.clear());
    await page.reload();
    await page.waitForSelector('.key');
    page.setDefaultTimeout(5000);

    // Imported advanced defaults must be shown in the UI, exported and saved locally.
    await page.setInputFiles('#v3file', basePath);
    await waitFor(page, 
      () =>
        document.querySelector('#debounce')?.value === '8' &&
        document.querySelector('#sleep')?.value === '15',
    );
    await page.click('#dock [data-do="save"]');
    await page.waitForSelector('#modal[open]');
    const saveSummary = await page.innerText('#modal');
    assert.match(saveSummary, /消抖时间/);
    assert.match(saveSummary, /8 ms/);
    assert.match(saveSummary, /休眠时间/);
    assert.match(saveSummary, /15 分钟/);
    await page.click('#modal [data-do="replace"]');
    await waitFor(page, () => !document.querySelector('#modal').open);
    assert.match(await page.innerText('#dock'), /本地已保存/);

    let [download] = await Promise.all([
      page.waitForEvent('download'),
      (async () => {
        await page.click('#menu summary');
        await page.click('[data-do="backup"]');
      })(),
    ]);
    let exported = JSON.parse(await readFile(await download.path(), 'utf8'));
    assert.equal(exported.hardware.defaults.debounce_ms, 8);
    assert.equal(exported.hardware.defaults.deep_sleep_min, 15);

    // Switching layouts must restore each layout's own saved defaults.
    await page.selectOption('#layout', '2');
    await page.waitForSelector('#modal[open]');
    await page.click('#modal [data-do=ok]');
    await waitFor(page, () => document.querySelectorAll('.key').length === 17);
    assert.equal(await page.inputValue('#debounce'), '5');
    assert.equal(await page.inputValue('#sleep'), '5');
    await page.selectOption('#layout', '0');
    await page.waitForSelector('#modal[open]');
    await page.click('#modal [data-do=ok]');
    await waitFor(page, () => document.querySelectorAll('.key').length === 19);
    assert.equal(await page.inputValue('#debounce'), '8');
    assert.equal(await page.inputValue('#sleep'), '15');

    // Real WebHID write/read-back through the firmware host build.
    await page.exposeFunction('transferReviewHid', async (id, bytes) => {
      assert.equal(id, 0);
      assert.equal(bytes.length, 64);
      device.stdin.write(Buffer.from(bytes));
      const frame = (await reports.next()).value;
      assert.equal(frame.length, 64);
      return Array.from(frame);
    });
    await page.evaluate(() => {
      const journal = Object.assign(new EventTarget(), {
        productName: 'Review Journal Device A',
        vendorId: 0xcafe,
        productId: 0x5285,
        opened: false,
        async open() {
          this.opened = true;
        },
        async close() {
          this.opened = false;
        },
        async sendReport(id, report) {
          const reply = Uint8Array.from(
            await window.transferReviewHid(id, Array.from(report)),
          );
          this.dispatchEvent(
            Object.assign(new Event('inputreport'), {
              reportId: 0,
              data: new DataView(reply.buffer),
            }),
          );
        },
      });
      const failing = Object.assign(new EventTarget(), {
        productName: 'Review Read-Fail Device B',
        vendorId: 0xcafe,
        productId: 0x5284,
        opened: false,
        async open() {
          this.opened = true;
        },
        async close() {
          this.opened = false;
        },
        async sendReport(id, report) {
          const req = Uint8Array.from(report);
          const frame = new Uint8Array(64);
          frame[0] = req[0] | 128;
          frame[1] = req[1];
          if (req[0] === 1) {
            const info = new Uint8Array(33);
            info[3] = 1;
            info[5] = 1;
            info[10] = 0;
            info[11] = 1;
            info[12] = 32;
            info[13] = 0;
            info[14] = 0;
            info[15] = 16;
            info[24] = 87;
            frame[2] = 0;
            frame[4] = 33;
            frame[5] = 0;
            frame.set(info, 6);
          } else if (req[0] === 2) {
            frame[2] = 2;
          } else {
            frame[2] = 5;
          }
          this.dispatchEvent(
            Object.assign(new Event('inputreport'), {
              reportId: 0,
              data: new DataView(frame.buffer),
            }),
          );
        },
      });
      globalThis.__reviewUseFail = false;
      Object.defineProperty(navigator, 'hid', {
        configurable: true,
        value: {
          requestDevice: async ({ filters }) =>
            filters[0]?.usagePage === 0xff00
              ? [globalThis.__reviewUseFail ? failing : journal]
              : [],
          addEventListener() {},
          removeEventListener() {},
        },
      });
    });
    await page.click('#connectBtn');
    await waitFor(page, () =>
      document.querySelector('#connStatus')?.textContent.includes('已连接'),
    );
    await waitFor(
      page,
      () =>
        !document.querySelector('#wiredNotice')?.hidden &&
        /Generic HID/.test(document.querySelector('#wiredNotice')?.textContent || ''),
    );
    const wiredNotice = await page.innerText('#wiredNotice');
    assert.match(wiredNotice, /5285/);
    assert.match(wiredNotice, /实际有线协议/);
    assert.match(wiredNotice, /Generic HID/);
    assert.match(wiredNotice, /Button 1–14/);
    assert.match(wiredNotice, /Button 15–19/);
    assert.match(wiredNotice, /XInput 仅作映射参考/);
    assert.doesNotMatch(wiredNotice, /游戏模式/);
    assert.match(await page.innerText('#connStatus'), /实际有线协议 Generic HID/);
    await page.click('#apply');
    await page.waitForSelector('#modal[open]');
    await page.click('#modal [data-do=commit]');
    await waitFor(page, () =>
      document.querySelector('#toast')?.textContent.includes('逐字节回读与校验完成'),
    );
    await waitFor(page, () => !document.querySelector('#modal').open);
    await waitFor(page, () =>
      document.querySelector('#dock')?.textContent.includes('与设备一致'),
    );

    // Read the device configuration back into the editor and re-export: defaults must persist.
    await page.click('#menu summary');
    await page.click('[data-do="readDevice"]');
    await waitFor(page, () =>
      document.querySelector('#toast')?.textContent.includes('已读取设备配置到编辑稿'),
    );
    assert.equal(await page.inputValue('#debounce'), '8');
    assert.equal(await page.inputValue('#sleep'), '15');
    [download] = await Promise.all([
      page.waitForEvent('download'),
      (async () => {
        await page.click('#menu summary');
        await page.click('[data-do="backup"]');
      })(),
    ]);
    exported = JSON.parse(await readFile(await download.path(), 'utf8'));
    assert.equal(exported.hardware.defaults.debounce_ms, 8);
    assert.equal(exported.hardware.defaults.deep_sleep_min, 15);

    // Same keys and defaults, different hardware: must show a hardware diff and allow apply.
    await page.setInputFiles('#v3file', variantPath);
    await waitFor(page, 
      () =>
        /有 \d+ 项待应用/.test(document.querySelector('#dock')?.textContent || '') &&
        document.querySelector('#debounce')?.value === '8' &&
        document.querySelector('#sleep')?.value === '15',
    );
    assert.equal(await page.isDisabled('#apply'), false);
    await page.click('#dock [data-do="inspect"]');
    await page.waitForSelector('#modal[open]');
    assert.match(await page.innerText('#modal'), /硬件/);
    await page.locator('#modal [data-do="cancel"]').first().click();
    await waitFor(page, () => !document.querySelector('#modal').open);
    await page.click('#apply');
    await page.waitForSelector('#modal[open]');
    await page.click('#modal [data-do="commit"]');
    await waitFor(page, () =>
      document.querySelector('#toast')?.textContent.includes('逐字节回读与校验完成'),
    );
    await waitFor(page, () => !document.querySelector('#modal').open);
    await waitFor(page, () =>
      document.querySelector('#dock')?.textContent.includes('与设备一致'),
    );

    // Reconnect to a device whose config read fails: previous applied snapshot must be invalidated.
    await page.click('#connectBtn');
    await waitFor(page, () =>
      document.querySelector('#connStatus')?.textContent.includes('未连接'),
    );
    await page.evaluate(() => {
      globalThis.__reviewUseFail = true;
    });
    await page.click('#connectBtn');
    await waitFor(page, () =>
      document.querySelector('#connStatus')?.textContent.includes('已连接'),
    );
    await waitFor(
      page,
      () =>
        !document.querySelector('#wiredNotice')?.hidden &&
        /5284/.test(document.querySelector('#wiredNotice')?.textContent || ''),
    );
    const legacyNotice = await page.innerText('#wiredNotice');
    assert.match(legacyNotice, /5284/);
    assert.doesNotMatch(legacyNotice, /Generic HID/);
    assert.doesNotMatch(legacyNotice, /游戏/);
    assert.doesNotMatch(await page.innerText('#connStatus'), /Generic HID/);
    await waitFor(page, () =>
      document.querySelector('#toast')?.textContent.includes('读取配置失败'),
    );
    const dock = await page.innerText('#dock');
    assert.match(dock, /待写入设备配置/);
    assert.doesNotMatch(dock, /与设备一致/);
    assert.equal(await page.isDisabled('#apply'), false);
    assert.match(dock, /写入设备配置/);

    await page.click('#connectBtn');
    await waitFor(page, () =>
      document.querySelector('#connStatus')?.textContent.includes('未连接'),
    );
    assert.ok(requests.length >= 1 && requests.every((url) => url === standalone));
    assert.deepEqual(errors, []);
    console.log('v3 review Chromium: Generic HID mapping/migration, defaults round-trip, layout switch, hardware diff and failed-reconnect invalidation passed');
  } finally {
    device.stdin.end();
    device.kill();
    await page.close();
  }
}

if (process.argv[1] && pathToFileURL(process.argv[1]).href === import.meta.url) {
  const browser = await chromium.launch({ executablePath: process.env.CHROME_BIN });
  try {
    await exerciseV3Review(browser);
  } finally {
    await browser.close();
  }
}
