import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import path from 'node:path';
import { pathToFileURL } from 'node:url';

const [upstream, probe] = process.argv.slice(2);
const lock = JSON.parse(readFileSync(new URL('../../../../upstream.json', import.meta.url)));
assert.equal(execFileSync('git', ['-C', upstream, 'rev-parse', 'HEAD'], { encoding: 'utf8' }).trim(), lock.commit);
const load = name => import(pathToFileURL(path.join(upstream, 'src', name + '.js')));
const { default: Info } = await load('renderers/common/Info');
const C = await load('constants');
const { setConsoleFunction } = await load('utils');
const messages = [];
setConsoleFunction((...args) => messages.push(args));
const textures = [];
for (const type of [C.ByteType, C.UnsignedByteType, C.ShortType, C.UnsignedShortType, C.HalfFloatType,
    C.IntType, C.UnsignedIntType, C.FloatType, C.UnsignedShort4444Type, C.UnsignedShort5551Type,
    C.UnsignedInt248Type, C.UnsignedInt5999Type, C.UnsignedInt101111Type, -42]) {
    for (const format of [C.AlphaFormat, C.RedFormat, C.RedIntegerFormat, C.DepthFormat, C.DepthStencilFormat,
        C.RGFormat, C.RGIntegerFormat, C.RGBFormat, C.RGBIntegerFormat, C.RGBAFormat, -42])
        textures.push({ width: 7, height: 3, depth: 2, type, format });
}
textures.push({}, { isCompressedTexture: true, width: 32, height: 64, isCubeTexture: true },
    { width: 16, height: 8, generateMipmaps: true, isCubeTexture: true, depth: 11 },
    { width: 0, height: 0, depth: 0, generateMipmaps: true, mipmaps: [] },
    { width: 7, height: 9, isCubeTexture: true, mipmaps: [{ data: { byteLength: 11 } }, {}, { width: 3, height: 2 }] },
    { width: 4294967297, height: 3, mipmaps: Array.from({ length: 33 }, () => ({})) },
    { width: 2, height: 4, generateMipmaps: true, mipmaps: [{}, { data: { byteLength: 5 } }] });
const objects = [
    { isMesh: true, isLine: true }, { isSprite: true }, { isPoints: true, isLineSegments: true },
    { isLineSegments: true, isLine: true }, { isLine: true }, {},
    { isInterleavedBufferAttribute: true, data: { array: { byteLength: 56 } } },
    { count: 5, itemSize: 3 }, { array: { byteLength: 12 }, count: 900, itemSize: 3 },
    { count: 0, itemSize: 3 }, { maxByteLength: 96 }, { byteLength: 48 }, { code: 'hello🌍' },
    { width: 8, height: 5, isCubeTexture: true, generateMipmaps: true },
];
const steps = [];
const step = (method, id, ...args) => steps.push({ method, id, args });
for (let i = 0; i < 6; i++) step('update', i, 7, 2);
step('update', 4, 0, 4);
steps.push({ set: { frame: 8, autoReset: false, calls: 17, 'render.calls': 12, 'render.frameCalls': 6,
    'render.timestamp': 0.56, 'compute.calls': 5, 'compute.frameCalls': 1, 'compute.timestamp': 0.3 } });
step('reset');
for (const [method, id] of [['createAttribute', 6], ['createIndexAttribute', 7], ['createStorageAttribute', 8],
    ['createIndirectStorageAttribute', 9], ['createReadbackBuffer', 10], ['createUniformBuffer', 11],
    ['createProgram', 12], ['createTexture', 13]]) step(method, id);
for (const id of [6, 7, 8, 9]) step('destroyAttribute', id);
for (const [method, id] of [['destroyReadbackBuffer', 10], ['destroyUniformBuffer', 11],
    ['destroyProgram', 12], ['destroyTexture', 13], ['destroyAttribute', 6]])
    for (let i = 0; i < 2; i++) step(method, id);
step('createProgram', 12);
step('createProgram', 12);
step('destroyProgram', 12);
step('createReadbackBuffer', 10);
steps.push({ set: { 'memory.custom': 81, 'render.frameCalls': 4 } });
step('dispose');
step('destroyReadbackBuffer', 10);
steps.push({ overrideReset: true });
step('dispose');

const info = new Info(), other = new Info();
const keys = ['render', 'compute', 'memory', 'memoryMap'];
function snapshot() {
    return { autoReset: info.autoReset, frame: info.frame, calls: info.calls,
        render: { ...info.render }, compute: { ...info.compute }, memory: { ...info.memory } };
}
const expected = { messages, default: snapshot(), keys: Object.keys(info), weakMap: info.memoryMap instanceof WeakMap,
    separate: Object.fromEntries(keys.map(key => [key, info[key] !== other[key]])),
    sizes: textures.map(texture => info._getTextureMemorySize(texture)), methods: {} };
for (const key of Object.getOwnPropertyNames(Info.prototype)) {
    const { value, writable, enumerable, configurable } = Object.getOwnPropertyDescriptor(Info.prototype, key);
    expected.methods[key] = { name: value.name, length: value.length, writable, enumerable, configurable,
        source: Function.prototype.toString.call(value).replace(/\r?\n/g, '\r\n') };
}
expected.records = steps.map(step => {
    const record = {};
    const { memory, memoryMap } = info;
    const resource = objects[step.id];
    if (step.set) {
        for (const [name, value] of Object.entries(step.set)) {
            const [field, prop] = name.split('.');
            if (prop !== undefined) info[field][prop] = value;
            else info[field] = value;
        }
    } else if (step.overrideReset) {
        info.reset = function () { this.render.drawCalls = 73; };
    } else {
        const args = step.id === undefined ? [] : [resource];
        try { record.value = info[step.method](...args, ...step.args); }
        catch (error) { record.error = error.name; }
    }
    record.state = snapshot();
    record.sameMap = memoryMap === info.memoryMap;
    record.sameMemory = memory === info.memory;
    if (step.id !== undefined) record.entry = info.memoryMap.get(resource);
    return record;
});

const actual = JSON.parse(execFileSync(probe, [], { encoding: 'utf8', input: JSON.stringify({ objects, textures, steps }) }));
for (const [key, expectedValue] of Object.entries(expected)) {
    if (key === 'records') {
        assert.equal(actual.records.length, steps.length);
        for (const [i, record] of expected.records.entries())
            assert.deepEqual(actual.records[i], JSON.parse(JSON.stringify(record)), JSON.stringify(steps[i]));
    } else assert.deepEqual(actual[key], expectedValue, key);
}
console.log('Info matched three.js for %d texture estimates and %d rendering and memory operations.', textures.length, steps.length);
