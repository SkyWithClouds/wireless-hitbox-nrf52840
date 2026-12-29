import { chromium } from 'playwright-core';
import { pathToFileURL } from 'node:url';
import assert from 'node:assert/strict';
import { readFile, writeFile, mkdir, copyFile, mkdtemp } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { inspectUF2 } from '../web/uf2_pack.mjs';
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
  page.on('request', request => {
    if (!request.url().startsWith('blob:')) requests.push(request.url());
  });
  await page.goto(standalone);
  page.setDefaultTimeout(5000);
  await page.waitForSelector('.key');
  assert.equal(await page.evaluate(()=>getComputedStyle(document.body).backgroundColor),'rgb(11, 16, 22)');
  assert.equal(await page.locator('script[src],link[rel=stylesheet]').count(),0);
  assert.equal(await page.locator('.key').count(), 19);
  await mkdir('dist/configured',{recursive:true});
  const app = await readFile('dist/v2_tx_nrf52840_universal/v2_tx_nrf52840_universal.bin');
  const blocks = Math.ceil(app.length / 256);
  for (const other of ['v2_rx_nrf52840_bridge', 'v2_tx_nrf52840']) {
    const raw = await readFile('dist/' + other + '/' + other + '.bin');
    const { checkUniversalBin } = await import('../web/uf2_pack.mjs');
    assert.throws(() => checkUniversalBin(raw), /标识/);
  }
  async function exportPreset(name) {
    await page.click('[data-tab=device]');
    const [download] = await Promise.all([page.waitForEvent('download'),page.click('#download-uf2')]);
    const raw = await readFile(await download.path());
    const rows = inspectUF2(raw);
    assert.equal(rows.length,blocks+32);
    const payload = Buffer.concat(rows.map((row,i)=>{
      assert.equal(row.address,i<blocks?0x26000+i*256:0xe9000+(i-blocks)*256);
      assert.equal(row.size,256);
      assert.equal(row.family,0xada52840);
      assert.equal(row.number,i);
      assert.equal(row.total,rows.length);
      assert.equal(raw.readUInt32LE(i*512+8),0x2000);
      return raw.subarray(i*512+32,i*512+288);
    }));
    assert.deepEqual(payload.subarray(0,app.length),app);
    assert.ok(payload.subarray(app.length,blocks*256).every(x=>x===255));
    assert.deepEqual(payload.subarray(-8192,-4096),await readFile('build/'+name+'.bin'));
    assert.ok(payload.subarray(-4096).every(x=>x===255));
    await writeFile('dist/configured/'+name+'_configured.uf2',raw);
  }
  await page.screenshot({ path: 'evidence/20cm.png', fullPage: true });
  await exportPreset('20cm_nrf');
  await page.click('[data-tab=key]');
  await page.locator('[data-slot="18"] rect').click();
  assert.equal(await page.inputValue('[data-key=action]'), 'F1');
  await page.selectOption('[data-key=gpio]', 'P1.11');
  assert.match(await page.innerText('#errors'), /冲突/);
  await page.click('[data-preset="promicro_17key.json"]');
  assert.equal(await page.locator('.key').count(), 17);
  await page.click('[data-tab=hardware]');
  assert.equal(await page.inputValue('[data-hw=rgb_count]'), '4');
  await exportPreset('promicro');
  await page.click('[data-tab=key]');
  await page.locator('[data-slot="2"] circle').click();
  await page.waitForTimeout(2800);
  await page.setViewportSize({ width: 390, height: 844 });
  await page.screenshot({ path: 'evidence/mobile.png', fullPage: true });
  assert.equal(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth), true);
  assert.deepEqual(requests, [standalone]);
  assert.deepEqual(errors, []);
  console.log('Offline Chromium: 19/17 keys, conflict, mobile and bundled UF2 export passed');
} finally {
  await browser.close();
}
