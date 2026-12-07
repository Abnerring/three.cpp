import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { pathToFileURL } from 'node:url';

const [checkout, probe] = process.argv.slice(2);
const lock = JSON.parse(fs.readFileSync(new URL('../../../../upstream.json', import.meta.url)));
const git = args => execFileSync('git', ['-C', checkout, ...args], { encoding: 'utf8' }).trim();
assert.equal(git(['rev-parse', 'HEAD']), lock.commit);
assert.equal(git(['status', '--short', '--', 'package.json', 'src', 'build', 'examples/jsm/modifiers/SimplifyModifier.js',
    'examples/jsm/utils/BufferGeometryUtils.js', 'examples/jsm/libs/meshopt_simplifier.module.js']), '');
const upstream = relative => import(pathToFileURL(path.resolve(checkout, relative)).href);
const { BufferGeometry, BufferAttribute, InterleavedBuffer, InterleavedBufferAttribute, Float16BufferAttribute } =
    await upstream('build/three.module.js');
const { SimplifyModifier } = await upstream('examples/jsm/modifiers/SimplifyModifier.js');

const attr = (width, values, type = 'Float32Array', extra = {}) => ({ width, values, type, ...extra });
const indices = (values, type = 'Uint16Array', extra = {}) => ({ values, type, ...extra });
const rows = [];
const triangle = [0, 0, 0, 3, 0, 0, 0, 2, 0];
const triangleAttrs = { position: attr(3, triangle) };
const indexedTriangle = { attrs: triangleAttrs, indices: indices([0, 1, 2]), remove: 1 };
const add = (name, spec) => rows.push({ name, ...spec });
add('single triangle', indexedTriangle);
add('no reduction still drops unreferenced vertices', {
    attrs: { position: attr(3, [8, 9, 8, ...triangle, 0, 20, 0]),
        color: attr(3, [0, 0, 0, 255, 0, 0, 1, 120, 250, 31, 255, 156, 5, 5, 5], 'Uint8ClampedArray', { normalized: true }),
        custom: attr(1, [9, -0, 2, 3, 4], 'Float64Array') },
    indices: indices([3, 1, 2], 'Uint32Array'), remove: 0
});
for (const type of ['Uint16Array', 'Int16Array', 'Uint32Array', 'Int32Array']) {
    add(`index constructor and view offset ${type}`, { ...indexedTriangle, indices: indices([99, 2, 1, 0], type, { slice: 1 }) });
}

function grid(width, height) {
    const position = [], normal = [], uv = [], custom = [], faces = [];
    for (let y = 0; y < height; y++) {
        for (let x = 0; x < width; x++) {
            const j = y * width + x;
            position.push(x, y, ((x*x + y*3 + x*y*7) % 17) / 19);
            normal.push(x % 3 - 1, y % 3 - 1, 1);
            uv.push(x / width, y / height);
            custom.push(j, -j);
            if (x + 1 < width && y + 1 < height) faces.push(j, j + 1, j + width, j + 1, j + width + 1, j + width);
        }
    }
    return { position, normal, uv, custom, faces };
}
const gridData = grid(7, 6);
const channels = {
    position: attr(3, gridData.position),
    normal: attr(3, gridData.normal),
    uv: attr(2, gridData.uv),
    custom: attr(2, gridData.custom, 'Int16Array', { normalized: true })
};
add('minimum target with positive infinity', { attrs: channels, indices: indices(gridData.faces), remove: 'Infinity' });
for (const metric of ['neither', 'normal', 'uv', 'both']) {
    const attrs = { position: channels.position, custom: channels.custom };
    if (metric === 'normal' || metric === 'both') attrs.normal = channels.normal;
    if (metric === 'uv' || metric === 'both') attrs.uv = channels.uv;
    for (const remove of [-2, 7.5, 21, 70]) add(`${metric} metric, count ${remove}`, { attrs, indices: indices(gridData.faces), remove });
}
const normalQuantized = gridData.normal.map(v => Math.round(v * 127));
const uvQuantized = gridData.uv.map(v => Math.round(v * 127));
const packed = [];
for (let i = 0; i < gridData.position.length / 3; ++i) {
    packed.push(...gridData.position.slice(i * 3, i * 3 + 3).map(v => Math.round(v * 1000)),
        ...normalQuantized.slice(i * 3, i * 3 + 3), ...uvQuantized.slice(i * 2, i * 2 + 2));
}
const interleavedAttrs = {
    position: { width: 3, buffer: 'shared', offset: 0 },
    normal: { width: 3, buffer: 'shared', offset: 3, normalized: true },
    uv: { width: 2, buffer: 'shared', offset: 6, normalized: true },
    flag: attr(1, Array(gridData.position.length / 3).fill(7), 'Uint8Array')
};
add('interleaved positions, normalized normals and uvs', { attrs: interleavedAttrs,
    buffers: { shared: { type: 'Int16Array', values: packed, stride: 8 } }, indices: indices(gridData.faces), remove: 21 });
add('nonindexed interleaved vertex welding', { attrs: { position: interleavedAttrs.position, normal: interleavedAttrs.normal, uv: interleavedAttrs.uv },
    buffers: { shared: { type: 'Int16Array', values: gridData.faces.flatMap(i => packed.slice(i * 8, i * 8 + 8)), stride: 8 } }, remove: 21 });
add('nonindexed attributes weld into shared vertices', { attrs: Object.fromEntries(Object.entries(channels).map(([name, a]) =>
    [name, { ...a, values: gridData.faces.flatMap(i => a.values.slice(i * a.width, i * a.width + a.width)) }])), remove: 21 });
add('nonindexed distinct attributes preserve separate vertices', { attrs: {
    position: attr(3, [...triangle, ...triangle.map((v, i) => i === 0 ? v + 0.000001 : v)]),
    tag: attr(1, [1, 1, 1, 2, 1, 1], 'Uint8Array') }, remove: 0 });
const morphVertices = [[0, 0], [3, 0], [0, 2], [0, 2], [3, 0], [3, 2]];
const morphFixture = {
    attrs: { position: { width: 3, buffer: 'shared', offset: 0 } },
    buffers: { shared: { type: 'Float32Array', stride: 6,
        values: morphVertices.flatMap(([x, y], i) => [x, y, 0, x, y, i + 1]) } },
    morphs: { position: [
        { width: 3, buffer: 'shared', offset: 3 },
        attr(3, morphVertices.flatMap(([x, y], i) => [x, y, i + 10]))
    ] },
    morphTargetsRelative: true,
    remove: 0
};
add('nonindexed morph targets remap during welding', { ...morphFixture, observeWeldedMorphs: true });
add('morph target map override rejects asynchronously', { ...morphFixture, rejectMorphMap: true });
add('half float position metric and base attribute output', { attrs: {
    position: attr(3, [0, 0, 0, 15360, 0, 0, 0, 16384, 0], 'Uint16Array', { half: true }) }, indices: indices([0, 2, 1]), remove: 0 });
add('deferred access observes changed geometry', { attrs: channels, indices: indices(gridData.faces), remove: 17, updatePosition: [12, 9] });
add('missing position', { indices: indices([0, 1, 2]), attrs: {}, remove: 0 });
add('missing position before welding', { attrs: {}, remove: 0 });
add('empty indexed buffer', { attrs: triangleAttrs, indices: indices([]), remove: 1 });
add('empty nonindexed buffer', { attrs: { position: attr(3, []) }, remove: 1 });
add('nontriangular index count', { attrs: triangleAttrs, indices: indices([0, 1, 2, 2]), remove: 1 });
add('unsupported Uint8 index', { attrs: triangleAttrs, indices: indices([0, 1, 2], 'Uint8Array'), remove: 1 });
add('undefined count', { attrs: triangleAttrs, indices: indices([0, 1, 2]) });
add('nonnumeric count', { ...indexedTriangle, remove: 'NaN' });

function encodeAttribute(attribute) {
    return { type: attribute.array.constructor.name, values: Array.from(attribute.array,
        value => Object.is(value, -0) ? '-0' : Number.isFinite(value) ? value : String(value)),
        width: attribute.itemSize, normalized: !!attribute.normalized, name: attribute.name,
        usage: attribute.usage ?? null, interleaved: !!attribute.isInterleavedBufferAttribute, half: !!attribute.isFloat16BufferAttribute };
}
function encodeGeometry(geometry) {
    return { index: geometry.index ? encodeAttribute(geometry.index) : null, name: geometry.name,
        attrs: Object.fromEntries(Object.entries(geometry.attributes).map(([name, attr]) => [name, encodeAttribute(attr)])),
        morphs: Object.fromEntries(Object.entries(geometry.morphAttributes).map(([name, targets]) =>
            [name, Array.from(targets, encodeAttribute)])),
        morphTargetsRelative: geometry.morphTargetsRelative };
}
async function expected(row, managed) {
    const input = new BufferGeometry();
    const buffers = Object.fromEntries(Object.entries(row.buffers ?? {}).map(([name, a]) =>
        [name, new InterleavedBuffer(new globalThis[a.type](a.values), a.stride)]));
    const createAttribute = a => {
        let attribute;
        if (a.buffer) attribute = new InterleavedBufferAttribute(buffers[a.buffer], a.width, a.offset, a.normalized);
        else {
            const Constructor = a.half ? Float16BufferAttribute : BufferAttribute;
            attribute = new Constructor(new globalThis[a.type](a.values), a.width, a.normalized);
            attribute.setUsage(35048);
        }
        attribute.name = 'source';
        return attribute;
    };
    for (const [name, a] of Object.entries(row.attrs)) input.setAttribute(name, createAttribute(a));
    for (const [name, specs] of Object.entries(row.morphs ?? {})) {
        const targets = specs.map(createAttribute);
        if (managed && row.rejectMorphMap) targets.map = function() { throw new TypeError('morph target map rejected'); };
        input.morphAttributes[name] = targets;
    }
    input.morphTargetsRelative = !!row.morphTargetsRelative;
    if (row.indices) {
        const spec = row.indices;
        const source = new globalThis[spec.type](spec.values);
        input.setIndex(new BufferAttribute(spec.slice === undefined ? source : source.subarray(spec.slice), 1));
    }
    input.name = 'input';
    const getIndex = input.getIndex;
    let touched = false;
    input.getIndex = function() { touched = true; return getIndex.call(this); };
    let welded;
    if (managed && row.observeWeldedMorphs) {
        const clone = input.clone;
        input.clone = function() { welded = clone.call(this); return welded; };
    }
    const pending = new SimplifyModifier().modify(input, row.remove);
    const deferred = !touched;
    if (row.updatePosition) input.getAttribute('position').setZ(...row.updatePosition);
    const before = JSON.stringify(encodeGeometry(input));
    const unchanged = () => before === JSON.stringify(encodeGeometry(input));
    try {
        const output = await pending;
        const result = { sourceUnchanged: unchanged(), deferred, fresh: output !== input,
            freshBuffers: (!input.index || input.index.array.buffer !== output.index.array.buffer) &&
                Object.entries(output.attributes).every(([name, a]) => a.array.buffer !== input.attributes[name].array.buffer),
            result: encodeGeometry(output) };
        if (welded) {
            result.welded = { ...encodeGeometry(welded),
                sharedMorphBuffer: welded.getAttribute('position').data === welded.morphAttributes.position[0].data };
        }
        return result;
    } catch (error) {
        return { sourceUnchanged: unchanged(), deferred, error: { name: error.name, message: error.message } };
    }
}

const references = await Promise.all(rows.map(async row => {
    const managed = await expected(row, true);
    const typed = row.observeWeldedMorphs || row.rejectMorphMap ? await expected(row, false) : managed;
    return [typed, managed];
}));
// JSON.stringify canonicalizes negative zero. Pass it as a numeric string to the C++ typed array constructors.
const input = rows.map(row => JSON.stringify(row, (_, value) => Object.is(value, -0) ? '-0' : value)).join('\n') + '\n';
const text = execFileSync(probe, { encoding: 'utf8', input,
    timeout: 120_000, maxBuffer: 10 * 1024 * 1024 });
const outputs = text.trim().split(/\r?\n/).map(line => JSON.parse(line));
assert.equal(outputs.length, rows.length);
for (let i = 0; i < rows.length; i++) {
    assert.deepEqual(outputs[i][0], references[i][0], `typed ${rows[i].name}`);
    assert.deepEqual(outputs[i][1], references[i][1], `managed ${rows[i].name}`);
}
console.log(`SimplifyModifier matches pinned three.js for ${rows.length} cases with typed and managed input.`);
