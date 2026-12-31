import { readFile, mkdir, writeFile } from 'node:fs/promises';
import { resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = resolve(fileURLToPath(new URL('..', import.meta.url)));
const out = resolve(process.argv[2] || resolve(root, 'dist/web-configurator'));
await mkdir(out, { recursive: true });
const bin = await readFile(resolve(root, 'dist/v2_tx_nrf52840_universal/v2_tx_nrf52840_universal.bin'));
const presets = {};
for (const name of ['20cm_nrf.json', 'promicro_17key.json'])
  presets[name] = JSON.parse(await readFile(resolve(root, 'profiles', name), 'utf8'));
const schema = await readFile(resolve(root, 'schemas/hitbox-profile-v1.schema.json'), 'utf8');

async function bundleModules(modules) {
  const pieces = [];
  for (const name of modules) {
    let source = await readFile(resolve(root, 'web', name), 'utf8');
    source = source
      .replace(/^import [\s\S]*?from [^\n;]+;\s*$/gm, '')
      .replace(/^export \{[^}]*\};/gm, '')
      .replace(/^export /gm, '');
    pieces.push(source);
  }
  return pieces.join('\n');
}

const csp =
  `<meta http-equiv="Content-Security-Policy" content="default-src 'none'; style-src 'unsafe-inline'; script-src 'unsafe-inline'; base-uri 'none'; form-action 'none'">`;
const prefix = `globalThis.__hitboxSchema=${schema};globalThis.__hitboxPresets=${JSON.stringify(presets)};globalThis.__hitboxBin=Uint8Array.from(atob('${bin.toString('base64')}'),c=>c.charCodeAt(0));`;

// 1. Retained legacy advanced configurator (compatibility / hardware pin & radio tools).
const legacyModules = ['schema.mjs', 'uf2_pack.mjs', 'svg_view.mjs', 'webhid.mjs', 'controls.mjs', 'app.mjs'];
const legacyTemplate = await readFile(resolve(root, 'web/index.html'), 'utf8');
const legacyCss = await readFile(resolve(root, 'web/style.css'), 'utf8');
const legacyCode = await bundleModules(legacyModules);
const legacyHtml = legacyTemplate
  .replace('<head>', () => `<head>${csp}`)
  .replace(/<link rel="stylesheet" href="style\.css"\s*\/?>/, () => `<style>${legacyCss}</style>`)
  .replace(
    '<script type="module" src="app.mjs"></script>',
    () => `<script type="module">${prefix}\n${legacyCode}</script>`,
  );
if (!legacyHtml.includes('__hitboxBin=') || legacyHtml.includes('href="style.css"'))
  throw Error('Incomplete legacy offline bundle');
await writeFile(resolve(out, 'hitbox-advanced-configurator-offline.html'), legacyHtml);

// 2. Default v3 offline configurator. The legacy app is embedded as base64 so the
// single default HTML remains self-contained, and is also emitted separately above.
const v3Modules = ['schema.mjs', 'uf2_pack.mjs', 'webhid.mjs', 'v3/tables.mjs', 'v3/compat.mjs', 'v3/transport.mjs', 'v3/ui.mjs'];
const v3Template = await readFile(resolve(root, 'web/v3/index.html'), 'utf8');
const v3Css = await readFile(resolve(root, 'web/v3/v3.css'), 'utf8');
const embeddedLegacy = Buffer.from(legacyHtml, 'utf8').toString('base64');
const v3Code = await bundleModules(v3Modules);
const v3Html = v3Template
  .replace('<head>', () => `<head>${csp}`)
  .replace(/<link rel="stylesheet" href="v3\.css"\s*\/?>/, () => `<style>${v3Css}</style>`)
  .replace(
    '<script type="module" src="ui.mjs"></script>',
    () =>
      `<script type="module">${prefix}globalThis.__hitboxAdvancedHtmlB64='${embeddedLegacy}';\n${v3Code}</script>`,
  );
if (
  !v3Html.includes('__hitboxBin=') ||
  !v3Html.includes('__hitboxAdvancedHtmlB64=') ||
  v3Html.includes('href="v3.css"') ||
  v3Html.includes('src="ui.mjs"')
)
  throw Error('Incomplete v3 offline bundle');
await writeFile(resolve(out, 'hitbox-configurator-offline.html'), v3Html);
console.log(`Packaged offline configurators in ${out}`);
