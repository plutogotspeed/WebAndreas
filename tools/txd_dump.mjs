// Dump a TXD through the WASM decoder: node tools/txd_dump.mjs <file.txd>
import { readFileSync } from 'node:fs';
import createSAEngine from '../engine/sa-engine.js';

const engine = await createSAEngine();
engine._sa_init(640, 480);
const bytes = readFileSync(process.argv[2]);
const ptr = engine._malloc(bytes.length);
engine.HEAPU8.set(bytes, ptr);
const n = engine._sa_load_txd(ptr, bytes.length);
engine._free(ptr);
console.log(`${process.argv[2]}: ${n} textures`);
for (let i = 0; i < engine._sa_texture_count(); i++) {
  const name = engine.UTF8ToString(engine._sa_texture_name(i));
  console.log(`  [${i}] ${name} ${engine._sa_texture_width(i)}x${engine._sa_texture_height(i)}`);
}
