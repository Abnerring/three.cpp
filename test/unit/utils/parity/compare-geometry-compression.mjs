import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { pathToFileURL } from 'node:url';

const [ checkout, probe ] = process.argv.slice(2);
const lock = JSON.parse(fs.readFileSync(new URL('../../../../upstream.json', import.meta.url)));
assert.equal(execFileSync('git', ['-C', checkout, 'rev-parse', 'HEAD'], { encoding: 'utf8' }).trim(), lock.commit);
const core = pathToFileURL(path.join(checkout, 'build/three.module.js')).href;
const { BufferGeometry, BufferAttribute, GLBufferAttribute, InterleavedBuffer, InterleavedBufferAttribute } = await import(core);
const source = fs.readFileSync(path.join(checkout, 'examples/jsm/utils/GeometryCompressionUtils.js'), 'utf8');
const utils = await import('data:text/javascript;base64,' + Buffer.from(source.replace("from 'three'", 'from ' + JSON.stringify(core))).toString('base64'));

const cases = [];
const add = (key, method, mode, size, values = []) => cases.push({ key, method, mode, size, values });
const normal = [0,0,1, 1,0,0, -1,0,0, -0,-0,-1, 0,0,0, 0.5,-0.4,-0.12, -0.9,0.1,0.2];
let seed = 81727;
for (let i = 0; i < 600; i++) {
    seed = (Math.imul(1664525, seed) + 1013904223) >>> 0;
    normal.push(seed / 2 ** 31 - 1);
}
for (const method of ['DEFAULT', 'ANGLES', 'OCT1Byte', 'OCT2Byte']) {
    add('normal', method, 'ordinary', 3, normal);
    add('normal', method, 'ordinary', 3, [NaN, Infinity, -Infinity, 1e24, 1e-22, -0.999999999999]);
    add('normal', method, 'ordinary', 2, [1, -.5, 0, 1, 0]);
    add('normal', method, 'ordinary', 4, [1, -.5, 0, 1, 0, -.7, -1]);
    add('normal', method, 'ordinary', 3);
    add('normal', method, 'shrinking', 3, [0,0,1,1,1,1]);
}
add('normal', 'DEFAULT', 'strings', 3, [0,-1,1]);
add('normal', 'ANGLES', 'strings', 3, [0,0,1]);
add('uv', 'omitted', 'strings', 2, [-1,1]);
add('uv', 'omitted', 'shrinking', 2, [0,1,1,1]);
add('uv', 'omitted', 'shrinking', 2, [2,1,1,1]);
add('position', 'omitted', 'shrinking', 3, [0,0,0,1,1,1]);
add('normal', 'unknown', 'ordinary', 3, normal.slice(0,9));
add('normal', 'omitted', 'ordinary', 3, normal.slice(0,9));
add('normal', 'unknown', 'gpu', 3);
for (const [key, width] of [['normal',3], ['position',3], ['uv',2]]) {
    add(key, 'DEFAULT', 'missing', width);
    add(key, 'DEFAULT', 'gpu', width);
    add(key, 'DEFAULT', 'packed', width, [0,0,0,0,0,0]);
    add(key, 'DEFAULT', 'interleaved', width, [-1,0,0,1,3,0,-1,0]);
    add(key, 'DEFAULT', 'interleaved64', width, [-1,0,0,1,3,0,-1,0]);
}
for (const type of ['normal', 'position', 'uv']) {
    add(type, 'DEFAULT', 'ordinary', type === 'uv' ? 2 : 3, [0,0,0,0,0,0]);
}
for (const sample of [[],[-1,1,0,0.5,-0.9999,0.9], [-1,1,0], [-2,0,3,0,5,0],
    [-2,7,4,1,7,8,4,7,12], [1000000.01,2.00000001,1.9999999,-3.123456789],
    [0,1,NaN,3,Infinity,-Infinity],[1e30,-1e30,4,-6,7,8]]) {
    add('uv','omitted','ordinary',2,sample);
    add('position','omitted','ordinary',3,sample);
}

function reference({key, method, mode, size, values}) {
    const g = new BufferGeometry();
    let old = mode === 'missing' ? undefined : mode === 'gpu'
        ? new GLBufferAttribute({},5126,size,4,1)
        : mode.startsWith('interleaved') ? new InterleavedBufferAttribute(
            new InterleavedBuffer(mode === 'interleaved64' ? new Float64Array(values) : new Float32Array(values),4),size,1,true)
        : new BufferAttribute(new Float64Array(values),size);
    if (mode === 'strings' || mode === 'shrinking') {
        const array = Object.assign({}, mode === 'strings' ? values.map(String) : values);
        let remaining = values.length;
        Object.defineProperty(array, 'length', mode === 'strings' ? {value: remaining} : {
            get() { const prior = remaining; remaining = 0; return prior; }
        });
        old = {array, itemSize:size, count:values.length / size};
        if (key === 'position') { g.boundingBox = {}; g.boundingSphere = {}; }
    }
    if (old) g.setAttribute(key,old);
    if (mode === 'packed') old.isPacked = 'yes';
    const run = () => key === 'normal' ? utils.compressNormals(g,method === 'omitted' ? undefined : method)
        : key === 'uv' ? utils.compressUvs(g) : utils.compressPositions(g);
    const warnings = [];
    console.error = (message) => {
        if (typeof message === 'string' && (message.startsWith('THREE.GeometryCompressionUtils.') || message.startsWith('Unrecognized encoding'))) warnings.push(message);
    };
    try { run(); } catch (e) { console.error = previous; return { error:e.name, warnings }; }
    const packed = g.attributes[key];
    const result = { error:'',warnings,original:packed === old, packed:!!packed.isPacked, version:packed.version ?? null,
        bytes:packed.bytes ?? null,itemSize:packed.itemSize, normalized:!!packed.normalized, method:packed.packingMethod ?? null };
    if (packed.array !== undefined) {
        result.type = packed.array.constructor.name;
        result.array = Array.from(packed.array);
    }
    run();
    result.repeatIdentity = g.attributes[key] === packed;
    result.repeatVersion = packed.version ?? null;
    console.error = previous;
    return JSON.parse(JSON.stringify(result));
}
const emit = n => Object.is(n, -0) ? '-0' : String(n);
const input = cases.map(c => [c.key,c.method,c.mode,c.size,...c.values.map(emit)].join(' ')).join('\n') + '\n';
const previous = console.error;
let expected;
try {
    console.error = () => {};
    expected = cases.map(reference);
} finally { console.error = previous; }
const actual = JSON.parse(execFileSync(path.resolve(probe), [], {input, encoding:'utf8'}));
assert.equal(actual.length,cases.length);
for (let i=0;i<cases.length;i++) {
    assert.deepEqual(actual[i],expected[i],`case ${i}: ${cases[i].key} ${cases[i].method} ${cases[i].mode}`);
}
console.log(`${cases.length} geometry compression cases matched pinned three.js.`);
