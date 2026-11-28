// Probes the retail audio track tables (audio/config/TrakLkup.dat,
// StrmPaks.dat) and checks that a track's payload really is an XOR-encrypted
// RIFF WAVE at the offset CAETrackLoader::GetDataStream computes.
//
//   node tools/track_probe.mjs [gameDir] [trackId ...]
import { readFileSync, openSync, readSync, closeSync } from 'node:fs';
import path from 'node:path';

const gameDir = process.argv[2] ?? path.resolve(import.meta.dirname, '..', '..');
const trackIds = process.argv.slice(3).map(Number);

// CAEStreamTransformer::Initialise (0x4F1750)
const TABLE = Uint8Array.from([0xEA, 0x3A, 0xC4, 0xA1, 0x9A, 0xA8, 0x14, 0xF3,
                               0x48, 0xB0, 0xD7, 0x23, 0x9D, 0xE8, 0xFF, 0xF1]);
const XOR = (buf, base) => { for (let i = 0; i < buf.length; i++) buf[i] ^= TABLE[(base + i) & 0xF]; };

const packs = readFileSync(path.join(gameDir, 'audio/config/StrmPaks.dat'));
const packNames = [];
// StreamPack = char name[16]; the table has an empty slot at index 2, so do not
// stop at the first blank entry.
for (let o = 0; o + 16 <= packs.length; o += 16) {
    packNames.push(packs.subarray(o, o + 16).toString('latin1').replace(/\0.*$/, ''));
}
console.log('packs:', packNames.map((n, i) => `${i}:${n || '<empty>'}`).join(' '));

const lkup = readFileSync(path.join(gameDir, 'audio/config/TrakLkup.dat'));
const TRACK_LOOKUP_SIZE = 12;
const trackCount = lkup.length / TRACK_LOOKUP_SIZE;
console.log(`TrakLkup.dat ${lkup.length} bytes -> ${trackCount} tracks`);

const TRACK_INFO_SIZE = 0x1F84;
const track = (id) => ({
    packId: lkup[id * TRACK_LOOKUP_SIZE],
    offset: lkup.readUInt32LE(id * TRACK_LOOKUP_SIZE + 4),
    size: lkup.readUInt32LE(id * TRACK_LOOKUP_SIZE + 8),
});

const probe = (id) => {
    const t = track(id);
    const file = path.join(gameDir, 'audio/streams', packNames[t.packId]);
    const fd = openSync(file, 'r');
    for (const [label, start] of [['offset+info', t.offset + TRACK_INFO_SIZE], ['offset', t.offset]]) {
        const buf = Buffer.alloc(12);
        readSync(fd, buf, 0, 12, start);
        const copy = Buffer.from(buf);
        XOR(copy, start);
        const magic = copy.subarray(0, 4).toString('latin1');
        const extra = magic === 'RIFF'
            ? ` ch=${copy.readUInt16LE(10)} rate=${copy.readUInt32LE(12) & 0xffffffff}`
            : ` raw=${buf.toString('hex')} xor=${copy.toString('hex')}`;
        console.log(`  track ${id} ${label.padEnd(11)} @${start} -> ${JSON.stringify(magic)}${extra}`);
    }
    closeSync(fd);
    return t;
};

for (const id of trackIds.length ? trackIds : [231, 513, 60]) {
    const t = track(id);
    console.log(`track ${id}: pack ${t.packId} "${packNames[t.packId]}" offset ${t.offset} size ${t.size}`);
    probe(id);
}
