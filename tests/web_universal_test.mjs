import test from 'node:test';
import assert from 'node:assert/strict';
import {readFile} from 'node:fs/promises';
import {fileURLToPath} from 'node:url';
import {dirname,resolve} from 'node:path';
import {validateProfile,encodeHardware,layoutMetadata} from '../web/schema.mjs';
import {makePage,completeUF2,inspectUF2,crc32} from '../web/uf2_pack.mjs';

const root=resolve(dirname(fileURLToPath(import.meta.url)),'..');
const profiles=[];
for(const name of ['20cm_nrf.json','promicro_17key.json']) profiles.push(JSON.parse(await readFile(resolve(root,'profiles',name),'utf8')));

test('built-in profiles pass shared hardware validation and retain required dimensions',()=>{
  assert.deepEqual(profiles.map(p=>p.keys.length),[19,17]);
  assert.equal(profiles[0].layout.board.width,200); assert.equal(profiles[0].layout.board.height,100);
  for(const profile of profiles) assert.deepEqual(validateProfile(profile),[]);
});

test('JavaScript hardware page exactly matches the C-generated 4096-byte vector',async()=>{
  const path=process.env.C_VECTOR_PATH || process.argv.find(x=>x.startsWith('--c-vector='))?.slice('--c-vector='.length);
  assert.ok(path,'run CTest first and pass --c-vector=<path>');
  const c=await readFile(path); assert.equal(c.length,4096);
  const hw=new Uint8Array(256); hw.fill(0);
  for(let i=0;i<23;i++) hw[i]=255;
  for(const offset of [52,53,56,60,62,63,64,66]) hw[offset]=255;
  for(let i=0;i<8;i++) hw[23+i]=0;
  hw[46]=1; hw[54]=0; hw[58]=3; hw[61]=0; hw[65]=0; hw[67]=0; hw[82]=5;
  const layout=new TextEncoder().encode('{"meta":{},"layout":{},"keys":[]}');
  assert.deepEqual(makePage(hw,layout,0xffffffff),new Uint8Array(c));
  assert.equal(crc32(new TextEncoder().encode('123456789')),0xcbf43926);
});

test('offline UF2 includes the application, configured Slot A and erased Slot B',()=>{
  const hw=encodeHardware(profiles[0]), layout=layoutMetadata(profiles[0]);
  const app=new Uint8Array(513); app.set([0,0,4,0x20,1,0x60,2,0]);
  const uf2=completeUF2(app,hw,layout), blocks=inspectUF2(uf2);
  assert.equal(blocks.length,Math.ceil(app.length/256)+32);
  assert.equal(blocks[0].address,0x26000);
  assert.ok(blocks.some(b=>b.address===0xe9000));
  assert.ok(blocks.some(b=>b.address===0xea000));
  assert.ok(blocks.every(b=>b.family===0xada52840&&b.size===256&&b.total===blocks.length));
  const slotA=new DataView(uf2.buffer,uf2.byteOffset+blocks.findIndex(b=>b.address===0xe9000)*512,512);
  assert.equal(slotA.getUint32(32,true),0x31434248);
  const slotBIndex=blocks.findIndex(b=>b.address===0xea000);
  assert.ok(uf2.subarray(slotBIndex*512+32,slotBIndex*512+288).every(b=>b===0xff));
  assert.throws(()=>completeUF2(new Uint8Array(0xc3001),hw,layout));
});

test('duplicate GPIO and illegal AIN assignments are rejected with field paths',()=>{
  const p=structuredClone(profiles[0]); p.keys[1].gpio=p.keys[0].gpio;
  assert.ok(validateProfile(p).some(e=>e.path==='keys[1].gpio'&&e.message.includes('冲突')));
  const q=structuredClone(profiles[1]); q.hardware.selector.mode_ain_pin='P0.06';
  assert.ok(validateProfile(q).some(e=>e.path==='hardware.selector.mode_ain_pin'));
});
