const MAGIC0 = 0x0a324655,
  MAGIC1 = 0x9e5d5157,
  END = 0x0ab16f30,
  FAMILY = 0xada52840;
export function crc32(bytes) {
  let crc = 0xffffffff;
  for (const byte of bytes) {
    crc ^= byte;
    for (let b = 0; b < 8; b++) crc = (crc >>> 1) ^ (-(crc & 1) & 0xedb88320);
  }
  return ~crc >>> 0;
}
export function makePage(hw, layout, generation = 1) {
  if (hw.length !== 256 || layout.length > 3808) throw new Error('配置长度无效');
  const page = new Uint8Array(4096);
  page.fill(0xff);
  const view = new DataView(page.buffer);
  view.setUint32(0, 0x31434248, true);
  view.setUint16(4, 1, true);
  view.setUint16(6, 256, true);
  view.setUint32(8, generation >>> 0, true);
  view.setUint16(12, layout.length, true);
  view.setUint16(14, 0, true);
  page.set(hw, 32);
  page.set(layout, 288);
  view.setUint32(16, crc32(page.subarray(32, 288 + layout.length)), true);
  page.fill(0, 20, 32);
  return page;
}
export function packUF2(segments) {
  const blocks = [];
  for (const { address, data } of segments) {
    if (address % 256) throw new Error('UF2 segment 地址必须 256 字节对齐');
    for (let off = 0; off < data.length; off += 256)
      blocks.push({ address: address + off, data: data.subarray(off, off + 256) });
  }
  const output = new Uint8Array(blocks.length * 512),
    view = new DataView(output.buffer),
    total = blocks.length;
  blocks.forEach((block, index) => {
    const o = index * 512;
    view.setUint32(o, MAGIC0, true);
    view.setUint32(o + 4, MAGIC1, true);
    view.setUint32(o + 8, 0x2000, true);
    view.setUint32(o + 12, block.address, true);
    view.setUint32(o + 16, 256, true);
    view.setUint32(o + 20, index, true);
    view.setUint32(o + 24, total, true);
    view.setUint32(o + 28, FAMILY, true);
    output.fill(0xff, o + 32, o + 288);
    output.set(block.data, o + 32);
    view.setUint32(o + 508, END, true);
  });
  return output;
}
export function checkUniversalBin(app) {
  if (!(app instanceof Uint8Array) || app.length < 0x10c) throw Error('BIN 文件为空或被截断');
  const v = new DataView(app.buffer, app.byteOffset, app.byteLength);
  const sp = v.getUint32(0, true),
    reset = v.getUint32(4, true);
  if (
    sp <= 0x20000000 ||
    sp > 0x20040000 ||
    sp & 7 ||
    !(reset & 1) ||
    reset - 1 < 0x26000 ||
    reset - 1 >= 0x26000 + app.length
  )
    throw Error('BIN 启动向量不属于目标应用区');
  if (app.length > 0xc3000) throw new Error('应用超出 0xE9000 配置页边界');
  if (v.getUint32(0x100, true) !== 0x54554248 || v.getUint32(0x104, true) !== 0x31305658)
    throw Error('缺少 Universal TX v1 标识，请使用配套 BIN');
  if (v.getUint32(0x108, true) !== app.length) throw Error('Universal TX BIN 长度不符');
}
export function completeUF2(app, hw, layout) {
  checkUniversalBin(app);
  return packUF2([
    { address: 0x26000, data: app },
    { address: 0xe9000, data: makePage(hw, layout, 1) },
    { address: 0xea000, data: new Uint8Array(4096).fill(0xff) },
  ]);
}
export function inspectUF2(bytes) {
  if (bytes.length % 512) throw new Error('UF2 文件长度无效');
  const v = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength),
    blocks = [];
  for (let o = 0; o < bytes.length; o += 512) {
    if (
      v.getUint32(o, true) !== MAGIC0 ||
      v.getUint32(o + 4, true) !== MAGIC1 ||
      v.getUint32(o + 508, true) !== END
    )
      throw new Error('UF2 block magic 错误');
    blocks.push({
      address: v.getUint32(o + 12, true),
      size: v.getUint32(o + 16, true),
      number: v.getUint32(o + 20, true),
      total: v.getUint32(o + 24, true),
      family: v.getUint32(o + 28, true),
    });
  }
  return blocks;
}
