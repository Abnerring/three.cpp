import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import path from 'node:path';
import { pathToFileURL } from 'node:url';

const [checkout, probe] = process.argv.slice(2);
assert(checkout && probe, 'Expected the pinned checkout and a probe executable (or --oracle-only)');
const lock = JSON.parse(readFileSync(new URL('../../../../upstream.json', import.meta.url)));
const git = (...args) => execFileSync('git', ['-C', checkout, ...args], { encoding: 'utf8' }).trim();
const modulePath = 'examples/jsm/loaders/materialx/MaterialXArchive.js';
const libraryPath = 'examples/jsm/libs/fflate.module.js';
assert.equal(git('rev-parse', 'HEAD'), lock.commit);
assert.equal(git('status', '--porcelain', '--', modulePath, libraryPath), '');
const load = p => import(pathToFileURL(path.resolve(checkout, p)));
const { zipSync } = await load(libraryPath);
const { isZipBuffer, readMtlxArchive, createArchiveResolver } = await load(modulePath);
const xml = new TextEncoder().encode('\ufeff<materialx>铜🌿</materialx>');
const png = Buffer.from('iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mP8/x8AAwMCAO+j5ZkAAAAASUVORK5CYII=', 'base64');
const entries = {
    './\\Folder/main.MTLX': xml,
    'first/textures/测 试.png': png,
    'second/textures/测 试.png': Uint8Array.of(2, 129),
    'textures%2Fliteral': Uint8Array.of(255, 0, 16),
    'empty.dat': new Uint8Array(),
    'large.bin': Uint8Array.from({ length: 8192 }, (_, i) => (i * i + (i >> 5)) & 255),
    './nested/../relative': Uint8Array.of(9),
};
const hex = b => Buffer.from(b).toString('hex');
const pathOfPng = 'first/textures/测 试.png';
const ops = [
    { uri: 'textures/%E6%B5%8B%20%E8%AF%95.png' }, { uri: 'textures/%E6%B5%8B%20%E8%AF%95.png' },
    { image: 0 }, { change: pathOfPng }, { uri: 'textures/%E6%B5%8B%20%E8%AF%95.png' },
    { uri: pathOfPng }, { uri: '/second\\textures/测 试.png' }, { uri: 'textures%2Fliteral' },
    { uri: 'textures%2fliteral' }, { uri: '' }, { uri: './empty.dat' }, { uri: 'large.bin' },
    { uri: 'nested/../relative' }, { uri: 'absent' }, { uri: '%ED%A0%80' }, { uri: '%' },
    { uri: '%C0%80' }, { uri: '%F0%90%80' }, { uri: '%41%ZZ' },
    { dispose: true }, { alive: 0 }, { dispose: true }, { uri: pathOfPng }, { alive: 8 },
];
const zip = (entries, level) => Buffer.from(zipSync(entries, { level, mtime: new Date(2020, 0, 1) }));
const ordinary = zip(entries, 6);
function withZip64End(buf) {
    const eocd = buf.length - 22, extended = Buffer.alloc(56), locator = Buffer.alloc(20);
    extended.writeUInt32LE(0x06064b50); extended.writeBigUInt64LE(44n, 4);
    extended.writeBigUInt64LE(BigInt(buf.readUInt16LE(eocd + 10)), 32);
    extended.writeBigUInt64LE(BigInt(buf.readUInt32LE(eocd + 16)), 48);
    locator.writeUInt32LE(0x07064b50); locator.writeBigUInt64LE(BigInt(eocd), 8);
    return Buffer.concat([buf.subarray(0, eocd), extended, locator, buf.subarray(eocd)]);
}
const method = Buffer.from(ordinary);
method.writeUInt16LE(91, method.readUInt32LE(method.length - 6) + 10);
const duplicate = zip({ 'a.mtlx': xml, 'b.mtlx': new TextEncoder().encode('replacement') }, 0);
for (let at = duplicate.indexOf('b.mtlx'); at >= 0; at = duplicate.indexOf('b.mtlx', at + 6))
    duplicate.write('a.mtlx', at);
const latin1 = zip({ 't.mtlx': xml, 'p.bin': png }, 0);
for (let at = latin1.indexOf('p.bin'); at >= 0; at = latin1.indexOf('p.bin', at + 5)) latin1[at] = 0xe9;
const cases = [
    ...[0, 1, 6, 9].map((level, i) => ({ hex: hex(zip(entries, level)), mode: ['typed','buffer','view','array'][i], ops })),
    ...['buffer', 'view'].map(mode => ({ hex: hex(ordinary), mode, viaTransport: true, ops: [] })),
    { hex: hex(withZip64End(ordinary)), ops: [{ uri: 'large.bin' }] },
    { hex: hex(duplicate), ops: [{ uri: 'a.mtlx' }] },
    { hex: hex(latin1), ops: [{ uri: '%C3%A9.bin' }] },
    { hex: hex(zip({ noxml: png }, 0)), ops: [] },
    { hex: hex(zip({ './one.mtlx': xml, 'one.mtlx': xml }, 0)), ops: [] },
    { hex: hex(zip({ 'zero.mtlx': new Uint8Array() }, 0)), ops: [] },
    { hex: hex(zip({ 'badtext.mtlx': Uint8Array.of(0xef, 0xbb, 0xbf, 0xe2, 0x80, 0x61, 0xe0, 0x80, 0xed, 0xa0) }, 0)), ops: [] },
    { hex: hex(method), ops: [] }, { hex: '504b0000', ops: [] }, { hex: '', ops: [] },
    ...['504b', '504baa', '504bffff', '00504b50'].map(hex => ({ hex, sniffOnly: true })),
    ...['<materialx/>', null].map(literal => ({ literal, sniffOnly: true })),
];
const stats = bytes => [bytes.length, bytes.reduce((hash, byte) => Math.imul(hash ^ byte, 16777619) >>> 0, 2166136261)];
const failure = e => ({ error: { name: e.name, message: e.message, ...(e.code !== undefined ? { code: e.code } : {}) } });
const read = async url => new Uint8Array(await (await fetch(url)).arrayBuffer());
async function oracle(row) {
    let input = Uint8Array.from(Buffer.from(row.hex ?? '', 'hex'));
    if (Object.hasOwn(row, 'literal')) input = row.literal;
    if (row.mode === 'buffer') input = input.buffer;
    if (row.mode === 'array') input = [...input];
    if (row.mode === 'view') input = Uint8Array.of(0xde, ...input, 0xad).subarray(1, -1);
    if (row.viaTransport) input = await new Response(input).arrayBuffer();
    const out = { zip: isZipBuffer(input) };
    if (row.sniffOnly) return out;
    try {
        const { mtlxPath, text, files } = readMtlxArchive(input);
        out.text = text; out.path = mtlxPath;
        out.files = [...files].map(([name, bytes]) => [name, stats(bytes)]);
        const urls = [], r = createArchiveResolver(files);
        out.actions = [];
        try {
            for (const op of row.ops) {
                try {
                    if ('uri' in op) {
                        const url = r.resolve(op.uri);
                        if (url === null) { out.actions.push(null); continue; }
                        assert(url.startsWith('blob:'));
                        if (!urls.includes(url)) urls.push(url);
                        out.actions.push([urls.indexOf(url), stats(await read(url))]);
                    } else if ('alive' in op) {
                        try { await read(urls[op.alive]); out.actions.push(true); }
                        catch { out.actions.push(false); }
                    } else if ('change' in op) {
                        files.get(op.change)[0] = 0x37; out.actions.push('changed');
                    } else if ('image' in op) {
                        const bytes = stats(await read(urls[op.image]));
                        out.actions.push([bytes, bytes, true]);
                    } else { r.dispose(); out.actions.push('disposed'); }
                } catch (e) { out.actions.push(failure(e)); }
            }
        } finally { r.dispose(); }
    } catch (e) { out.failure = failure(e); }
    return out;
}
const expected = [];
for (const row of cases) expected.push(await oracle(row));
assert.equal(expected[0].path, 'Folder/main.MTLX');
assert.equal(expected[0].actions[20], false);
assert.equal(expected[0].actions.at(-1), true);
if (probe !== '--oracle-only') {
    const stdout = execFileSync(path.resolve(probe), { encoding: 'utf8', input: JSON.stringify(cases), maxBuffer: 8 << 20 });
    const actual = JSON.parse(stdout.trim().split(/\r?\n/).at(-1));
    assert.equal(actual.length, expected.length);
    for (const [i, row] of expected.entries()) assert.deepEqual(actual[i], row, 'Archive case ' + i);
}
console.log('MaterialXArchive ' + (probe === '--oracle-only' ? 'upstream' : 'native parity') + ' passed ' +
    cases.length + ' archive cases and ' + expected.reduce((n, r) => n + (r.actions?.length ?? 0), 0) + ' resolver operations.');
