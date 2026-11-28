// Probe american.gxt: chunk layout + which key-hash resolves known keys.
import { readFileSync } from 'node:fs';
const b = readFileSync(process.argv[2]);
console.log('version/encoding:', b.readUInt16LE(0), b.readUInt16LE(2), 'size', b.length);
// walk chunks: magic[4], size u32
let p = 4, chunks = {};
while (p + 8 <= b.length) {
  const magic = b.toString('latin1', p, p + 4);
  const size = b.readUInt32LE(p + 4);
  if (size > b.length) { console.log('bad chunk at', p, magic, size); break; }
  console.log(`chunk ${magic} @${p} size=${size}`);
  chunks[magic] = { start: p + 8, size };
  p += 8 + size + ((size & 1) ? 0 : 0);
}
const tkey = chunks['TKEY'], tdat = chunks['TDAT'];
if (!tkey) process.exit(1);
console.log('TKEY/8 =', tkey.size / 8, 'remainder', tkey.size % 8);
const n = Math.floor(tkey.size / 8);
const entries = [];
for (let i = 0; i < n; i++) {
  const o = tkey.start + i * 8;
  entries.push({ off: b.readUInt32LE(o), hash: b.readUInt32LE(o + 4) });
}
const sorted = entries.every((e, i) => i === 0 || entries[i - 1].hash <= e.hash);
console.log('first 3:', entries.slice(0, 3), 'sorted?', sorted);
const readStr = (off) => {
  let s = '';
  for (let i = tdat.start + off; i + 1 < tdat.start + tdat.size; i += 2) {
    const c = b.readUInt16LE(i);
    if (!c) break;
    s += String.fromCharCode(c);
  }
  return s;
};
const cands = {
  shift8: (s) => { let h = 0; for (const ch of s.toUpperCase()) h = (h << 8) + ch.charCodeAt(0); return h >>> 0; },
  mul33: (s) => { let h = 5381; for (const ch of s.toUpperCase()) h = (h * 33 + ch.charCodeAt(0)) >>> 0; return h; },
  mul11: (s) => { let h = 0; for (const ch of s.toUpperCase()) h = (ch.charCodeAt(0) + (h << 8) + (h << 3) + (h << 1)) >>> 0; return h; },
  joaat: (s) => { let h = 0; for (const ch of s.toUpperCase()) { h = (h + ch.charCodeAt(0)) >>> 0; h = (h + (h << 10)) >>> 0; h ^= h >>> 6; } h = (h + (h << 3)) >>> 0; h ^= h >>> 11; h = (h + (h << 15)) >>> 0; return h >>> 0; },
  jamcrc: (s) => { let c = 0xFFFFFFFF; for (const ch of s.toUpperCase()) { c ^= ch.charCodeAt(0) & 0xFF; for (let k = 0; k < 8; k++) c = (c & 1) ? ((c >>> 1) ^ 0xEDB88320) : (c >>> 1); } return c >>> 0; },
  joaatLower: (s) => { let h = 0; for (const ch of s.toLowerCase()) { h = (h + ch.charCodeAt(0)) >>> 0; h = (h + (h << 10)) >>> 0; h ^= h >>> 6; } h = (h + (h << 3)) >>> 0; h ^= h >>> 11; h = (h + (h << 15)) >>> 0; return h >>> 0; },
};
for (const [name, fn] of Object.entries(cands)) {
  const want = fn('FEM_MM');
  const hit = entries.find((e) => e.hash === want);
  console.log(name, 'FEM_MM hash', want, '->', hit ? JSON.stringify(readStr(hit.off)) : 'MISS');
}
