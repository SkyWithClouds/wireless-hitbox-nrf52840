import {readFile,mkdir,writeFile,copyFile,cp} from 'node:fs/promises';
import {resolve} from 'node:path';
import {fileURLToPath} from 'node:url';

const root=resolve(fileURLToPath(new URL('..',import.meta.url)));
const out=resolve(process.argv[2]||resolve(root,'dist/web-configurator'));
await mkdir(out,{recursive:true});
for(const name of ['index.html','style.css','app.mjs','schema.mjs','uf2_pack.mjs','webhid.mjs','svg_view.mjs'])
  await copyFile(resolve(root,'web',name),resolve(out,name));
await cp(resolve(root,'schemas'),resolve(out,'schemas'),{recursive:true});
await cp(resolve(root,'profiles'),resolve(out,'profiles'),{recursive:true});
const bin=await readFile(resolve(root,'dist/v2_tx_nrf52840_universal/v2_tx_nrf52840_universal.bin'));
await copyFile(resolve(root,'dist/v2_tx_nrf52840_universal/v2_tx_nrf52840_universal.bin'),resolve(out,'v2_tx_nrf52840_universal.bin'));
const presets={};
for(const name of ['20cm_nrf.json','promicro_17key.json'])presets[name]=JSON.parse(await readFile(resolve(root,'profiles',name),'utf8'));
const schema=await readFile(resolve(root,'schemas/hitbox-profile-v1.schema.json'),'utf8');
const modules=['schema.mjs','uf2_pack.mjs','svg_view.mjs','webhid.mjs','app.mjs'];
const pieces=[];
for(const name of modules){let source=await readFile(resolve(root,'web',name),'utf8');source=source.replace(/^import [\s\S]*?from [^\n;]+;\s*$/gm,'').replace(/^export \{[^}]*\};/gm,'').replace(/^export /gm,'');pieces.push(source);}
const template=await readFile(resolve(root,'web/index.html'),'utf8');
const css=await readFile(resolve(root,'web/style.css'),'utf8');
const html=template.replace('<link rel="stylesheet" href="style.css">',`<style>${css}</style>`)
  .replace('<script type="module" src="app.mjs"></script>',()=>`<script type="module">globalThis.__hitboxSchema=${schema};globalThis.__hitboxPresets=${JSON.stringify(presets)};globalThis.__hitboxBin=Uint8Array.from(atob('${bin.toString('base64')}'),c=>c.charCodeAt(0));\n${pieces.join('\n')}</script>`);
await writeFile(resolve(out,'hitbox-configurator-offline.html'),html);
console.log(`Packaged source and standalone offline configurator in ${out}`);
