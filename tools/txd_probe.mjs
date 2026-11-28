// Quick RenderWare TXD structure probe (dev tool, not part of the port).
import { readFileSync } from 'node:fs';

const D3D_FMT = {
  0x31545844: 'DXT1', 0x33545844: 'DXT3', 0x35545844: 'DXT5',
  0x15: 'A1R5G5B5', 0x16: 'X1R5G5B5', 0x21: 'R5G6B5', 0x22: 'A8R8G8B8', 0x23: 'X8R8G8B8',
};

function walk(buf, start, end, depth = 0) {
  let off = start;
  while (off + 12 <= end) {
    const type = buf.readUInt32LE(off);
    const size = buf.readUInt32LE(off + 4);
    const body = off + 12;
    const pad = `  `.repeat(depth);
    if (type === 0x16) {
      console.log(`${pad}TextureDictionary (0x16) size=${size}`);
      walk(buf, body, body + size, depth + 1);
    } else if (type === 0x15) {
      const p = body;
      const name = buf.toString('latin1', p + 8, p + 8 + 32).replace(/\0.*$/, '');
      const mask = buf.toString('latin1', p + 40, p + 40 + 32).replace(/\0.*$/, '');
      const rasterFormat = buf.readUInt32LE(p + 72);
      const d3d = buf.readUInt32LE(p + 76);
      const w = buf.readUInt16LE(p + 80);
      const h = buf.readUInt16LE(p + 82);
      const depthBits = buf.readUInt8(p + 84);
      const levels = buf.readUInt8(p + 85);
      const rasterType = buf.readUInt8(p + 86);
      const compression = buf.readUInt8(p + 87);
      // struct sits at body+0 ... rasterFormat at +72 means struct base is body? RW rox: platformId(4),
      // filterMode(4), name(32), mask(32) => 72, ok.
      console.log(`${pad}TextureNative name=${JSON.stringify(name)} mask=${JSON.stringify(mask)} ` +
        `fmt=0x${d3d.toString(16)}(${D3D_FMT[d3d] ?? '?'}) rasterFmt=0x${rasterFormat.toString(16)} ` +
        `${w}x${h} depth=${depthBits} levels=${levels} type=${rasterType} comp=${compression}`);
      // mipmaps: level sizes u32[levels] then data
      let q = p + 88;
      const sizes = [];
      for (let i = 0; i < levels; i++) { sizes.push(buf.readUInt32LE(q)); q += 4; }
      console.log(`${pad}  mip sizes = [${sizes.join(', ')}] first bytes @${q}: ` +
        buf.subarray(q, q + 8).toString('hex'));
      off = body + size;
      continue;
    } else {
      console.log(`${pad}chunk 0x${type.toString(16)} size=${size}`);
      walk(buf, body, body + size, depth + 1);
    }
    off = body + size;
  }
}

const file = process.argv[2];
const buf = readFileSync(file);
console.log(`${file}: ${buf.length} bytes, magic=0x${buf.readUInt32LE(0).toString(16)}`);
walk(buf, 0, buf.length);
