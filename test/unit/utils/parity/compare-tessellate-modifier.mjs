import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { pathToFileURL } from 'node:url';

const [checkout, probe] = process.argv.slice(2);
const lock = JSON.parse(fs.readFileSync(new URL('../../../../upstream.json', import.meta.url)));
assert.equal(execFileSync('git', ['-C', checkout, 'rev-parse', 'HEAD'], {encoding:'utf8'}).trim(), lock.commit);
const core = pathToFileURL(path.join(checkout, 'build/three.module.js')).href;
const {BufferGeometry, BufferAttribute, InterleavedBuffer, InterleavedBufferAttribute} = await import(core);
const source = fs.readFileSync(path.join(checkout, 'examples/jsm/modifiers/TessellateModifier.js'), 'utf8');
const {TessellateModifier} = await import('data:text/javascript;base64,' +
    Buffer.from(source.replace("from 'three'", 'from ' + JSON.stringify(core))).toString('base64'));

const attr = (width, values, flags = {}) => ({width, values, ...flags});
const ab = [0,0,0, 2,0,0, 1,0.25,0];
const bc = [1,0.25,0, 0,0,0, 2,0,0];
const ac = [0,0,0, 1,0.25,0, 2,0,0];
const square = [0,0,0, 1,0,0, 1,1,0, 0,1,0];
const aux = {
    normal: attr(3, [1,0,0, 0,1,0, 0,0,1, 0,0,-1]),
    color: attr(3, [255,2,83, 18,0,99, 10,127,156, 0,9,10], {bytes:true, normalized:true}),
    uv: attr(2, [0,0,1,0,1,1,0,1]), uv1: attr(2, [2,-3,4,-5,6,-7,8,-9]),
    tangent: attr(4, Array(16).fill(3)), uv2: attr(2, Array(8).fill(9))
};
const rows = [];
const add = (name, pos, extra, options) => rows.push({name, attrs:{position:attr(3,pos), ...extra}, ...options});
for (const [name, p] of Object.entries({ab,bc,ac,
    ab_ac_tie:[0,0,0,2,1,0,2,-1,0], bc_ac_tie:[-1,0,0,1,0,0,0,2,0],
    equilateral:[1,1,0,1,0,1,0,1,1]})) {
    add(name, p, aux, {edge:1, iterations:1});
}
for (const iterations of [-1,0,0.5,1,1.25,2,3,7,'NaN']) {
    add('indexed passes ' + iterations, square, aux, {indices:[0,1,2,0,2,3], edge:0.75, iterations});
}
add('constructor defaults', ab, {});
for (const edge of [2,-2,0,'NaN','Infinity']) add('threshold ' + edge, ab, {}, {edge, iterations:2});
add('independent decisions in one pass', [...ab,0,0,0,0.01,0,0,0,0.01,0], {}, {edge:1,iterations:3});
add('degenerate', Array(9).fill(-1), aux, {edge:0});
add('missing tail', [0,0], {normal:attr(3,[0]), uv:attr(2,[])}, {edge:1,iterations:1});
add('empty with optional attributes', [], aux, {edge:1, iterations:1});
add('empty index', ab, aux, {indices:[], edge:1});
add('out of bounds index', ab, {}, {indices:[0,1,99],edge:1,iterations:2});
add('signed zero and nonfinite', ['-0',1,0,'Infinity','NaN',2,3,4,5], {}, {edge:3,iterations:2});
add('retain precision between passes', [0,0,0,1.00000004,1e-22,0,2.00000009,0,0], {}, {edge:1.00000001,iterations:4});
add('unaligned color item size', ab, {color:attr(4,[3,2,1,8,6,4,2,7,11,9,8,6])}, {edge:1,iterations:1});
for (const indices of [undefined,[0,1,2]]) {
    add('interleaved ' + !!indices, [], {
        position:attr(3,[99,0,0,0, 98,2,0,0, 97,1,0.25,0],{stride:4,offset:1}),
        uv:attr(2,[99,0,0, 98,1,0, 97,1,1],{stride:3,offset:1})
    }, {edge:1,iterations:1,indices});
}
rows.push({name:'missing position',attrs:{}});

const spelling = n => Object.is(n,-0) ? '-0' : Number.isFinite(n) ? n : String(n);
function reference(row) {
    const geometry = new BufferGeometry();
    geometry.name = 'input';
    geometry.addGroup(0,3,2);
    for (const [key, spec] of Object.entries(row.attrs)) {
        const raw = spec.bytes ? Uint8Array.from(spec.values,Number) : Float64Array.from(spec.values,Number);
        const attribute = spec.stride ? new InterleavedBufferAttribute(new InterleavedBuffer(raw,spec.stride),
            spec.width,spec.offset,!!spec.normalized) : new BufferAttribute(raw,spec.width,!!spec.normalized);
        geometry.setAttribute(key,attribute);
    }
    if (row.indices) geometry.setIndex(row.indices);
    const modifier = new TessellateModifier(row.edge === undefined ? undefined : Number(row.edge),
        row.iterations === undefined ? undefined : Number(row.iterations));
    const before = Array.from(geometry.attributes.position?.array ?? [], spelling);
    try {
        const out = modifier.modify(geometry);
        const attrs = {};
        for (const [key, a] of Object.entries(out.attributes))
            attrs[key] = {width:a.itemSize, normalized:a.normalized, type:a.array.constructor.name, values:Array.from(a.array, spelling),
                separateBuffer:a.array.buffer !== geometry.attributes[key].array.buffer};
        const sourceUnchanged = geometry.name === 'input' &&
            JSON.stringify(before) === JSON.stringify(Array.from(geometry.attributes.position.array, spelling));
        return {attrs, sourceUnchanged, fresh:out !== geometry, indexNull:out.index === null, name:out.name, groups:out.groups.length};
    } catch (error) { return error.name; }
}
const lines = execFileSync(path.resolve(probe), [], {
    input:rows.map(row => JSON.stringify(row)).join('\n') + '\n', encoding:'utf8', maxBuffer:16*1024*1024
}).trim().split(/\r?\n/);
assert.equal(lines.length, rows.length);
rows.forEach((row,i) => {
    const expected = reference(row);
    const [typed, managed] = JSON.parse(lines[i]);
    assert.deepEqual(typed, expected, row.name + ' (typed)');
    assert.deepEqual(managed, expected, row.name + ' (managed)');
});
console.log(rows.length + ' TessellateModifier cases matched pinned three.js through both C++ entry points.');
