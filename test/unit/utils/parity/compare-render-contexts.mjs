import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import path from 'node:path';
import { pathToFileURL } from 'node:url';

const [upstream, probe] = process.argv.slice(2);
const lock = JSON.parse(readFileSync(new URL('../../../../upstream.json', import.meta.url), 'utf8'));
assert.equal(execFileSync('git', ['-C', upstream, 'rev-parse', 'HEAD'], { encoding: 'utf8' }).trim(), lock.commit);
const load = name => import(pathToFileURL(path.join(upstream, 'src/renderers/common', name + '.js')));
const { default: RenderContext, getCacheKey } = await load('RenderContext');
const { default: RenderContexts } = await load('RenderContexts');
const { default: ClippingContext } = await load('ClippingContext');
const math = name => import(pathToFileURL(path.join(upstream, 'src/math', name + '.js')));
const { Matrix4 } = await math('Matrix4');
const { Plane } = await math('Plane');
const { Vector3 } = await math('Vector3');

const context = new RenderContext();
const other = new RenderContext();
const fields = { ...context };
for (const key of ['viewportValue', 'scissorValue']) fields[key] = [context[key].isVector4, context[key].toArray()];
const defaults = {
    fields, keys: Object.keys(context), nextId: other.id,
    separateValues: [
        context.clearColorValue !== other.clearColorValue, context.viewportValue !== other.viewportValue,
        context.scissorValue !== other.scissorValue, context.viewportValue !== context.scissorValue
    ]
};

const hashes = [];
for (const [activeCubeFace, activeMipmapLevel] of [[0, 0], [1, 0], [0, 1], [5, 3]]) {
    for (const ids of [null, [], [7], [7, 9], [9, 7], [7, 7], [4294967297, 12]]) {
        hashes.push({ activeCubeFace, activeMipmapLevel, textures: ids?.map(id => ({ id })) ?? null });
    }
}
const attempt = fn => {
    try { return fn(); } catch (error) { return error.name; }
};
const expectedHashes = hashes.map(input => {
    Object.assign(context, input);
    return [attempt(() => context.getCacheKey()), attempt(() => getCacheKey(context))];
});

const base = { texture: { format: 1023, type: 1009 }, textures: [{ id: 9 }], samples: 0,
    depthBuffer: true, stencilBuffer: false };
const targets = [
    null, base,
    { ...base, texture: { ...base.texture }, textures: [{ id: 37 }], width: 2048 },
    { ...base, samples: 4 }, { ...base, textures: [{ id: 9 }, { id: 10 }] },
    { ...base, texture: { ...base.texture, format: 1028 } },
    { ...base, texture: { ...base.texture, type: 1016 } },
    { ...base, depthBuffer: false }, { ...base, stencilBuffer: true },
    { ...base, texture: null, textures: [] }
];
const mrts = [null, { id: 8 }, { id: 12 }, { id: 8 }];
const steps = [];
function get(args, editPrevious, setSamples) {
    steps.push({ args, clearDepth: steps.length % 4 / 4, clearStencil: 11 + steps.length, editPrevious, setSamples });
}
get([]);
get([0, 0, 0], { sampleCount: 7, clearColor: false });
get([0, 0, 1]);   // A nested pass has its own mutable context.
get([]);
get([1]);
get([2], { sampleCount: 7, clearColor: false });
get([1, 1, 0]);
get([2, 3, 0]);   // Matching MRT ids reuse the original MRT object.
get([1, 2, 0]);
get([1, 1, 2]);
get([1, 1, 0]);
for (let i = 3; i < targets.length; ++i) get([i]);
get([3]);
get([1]);
get([1], undefined, 4);
get([1], undefined, 0);
steps.push({ dispose: true });
get([1]);
get([]);

const renderer = {
    getClearDepth() { return this.clearDepth; },
    getClearStencil() { return this.clearStencil; }
};
const manager = new RenderContexts(renderer);
const cache = { ownsRenderer: manager.renderer === renderer, keys: Object.keys(manager) };
let previous;
cache.observations = steps.map(step => {
    if (step.dispose) {
        const oldCache = manager._renderContexts;
        manager.dispose();
        return [oldCache === manager._renderContexts, Object.keys(manager._renderContexts), Object.keys(oldCache)];
    }
    if (step.editPrevious) Object.assign(previous, step.editPrevious);
    renderer.clearDepth = step.clearDepth;
    renderer.clearStencil = step.clearStencil;
    const args = step.args.map((value, i) => i === 0 ? targets[value] : i === 1 ? mrts[value] : value);
    if (step.setSamples !== undefined) args[0].samples = step.setSamples;
    const current = manager.get(...args);
    const state = [current.id, current === previous, mrts.indexOf(current.mrt), current.sampleCount,
        current.clearDepthValue, current.clearStencilValue, current.clearColor];
    previous = current;
    return state;
});
cache.cacheKeys = Object.keys(manager._renderContexts);

const clipping = {
    // Rotation, nonuniform scale and translation exercise the inverse transpose used for normals.
    matrix: [0, -2, 0, 3, 4, 0, 0, -2, 0, 0, .5, 5, 0, 0, 0, 1],
    groups: [
        [[1, 0, 0, -4]], [[.6, .8, 0, 2]], [[0, 0, 1, 3]], []
    ],
    steps: [
        { parent: 'root', group: 0, save: 'a' },
        { parent: 'a', group: 1, save: 'b', intersection: true },
        { parent: 'a', group: 1, planes: [[.6, .8, 0, 7]] },
        { parent: 'root', group: 0, planes: [[1, 0, 0, -4], [0, 1, 0, 3]] },
        { parent: 'a', group: 1 },
        { parent: 'a', group: 1, intersection: false },
        { parent: 'a', group: 1, intersection: true },
        { parent: 'b', group: 3, save: 'empty' },
        { parent: 'b', group: 3, intersection: true },
        { parent: 'root', group: 0, shadow: true },
        { parent: 'root', group: 2, shadows: true, save: 'shadowChild' },
        { parent: 'shadowChild', group: 1 },
        { parent: 'root', group: 0, shadows: true },
        { parent: 'root', group: 2, shadow: false },
        { parent: 'root', group: 1 }
    ]
};

function clippingReference({ matrix, groups: inputs, steps }) {
    const makePlanes = inputs => inputs.map(([x, y, z, w]) => new Plane(new Vector3(x, y, z), w));
    const groups = inputs.map(input => ({ clipIntersection: false, clipShadows: false, clippingPlanes: makePlanes(input) }));
    const camera = { matrixWorldInverse: new Matrix4().set(...matrix) };
    const root = new ClippingContext();
    const contexts = { root };
    const scene = { overrideMaterial: null };
    root.updateGlobal(scene, camera);
    const identity = new Map();
    function planes(values) {
        return values.map(value => {
            if (!identity.has(value)) identity.set(value, identity.size);
            return [identity.get(value), value.toArray()];
        });
    }
    const result = {
        view: root.viewMatrix.toArray(), normal: root.viewNormalMatrix.toArray(), records: []
    };
    for (const step of steps) {
        if ('shadow' in step) {
            scene.overrideMaterial = step.shadow ? { isShadowPassMaterial: true } : null;
            root.updateGlobal(scene, camera);
        }
        const parent = contexts[step.parent], group = groups[step.group];
        if ('intersection' in step) group.clipIntersection = step.intersection;
        if ('shadows' in step) group.clipShadows = step.shadows;
        if (step.planes) group.clippingPlanes = makePlanes(step.planes);
        const c = parent.getGroupContext(group);
        if (step.save) contexts[step.save] = c;
        result.records.push({
            id: c.id, version: c.version, parentVersion: c.parentVersion, key: c.cacheKey,
            intersection: c.clipIntersection, shadow: c.shadowPass, unionCount: c.unionClippingCount,
            returnedParent: c === parent, cached: root.clippingGroupContexts.get(group) === c,
            sharesView: c.viewMatrix === root.viewMatrix, sharesNormal: c.viewNormalMatrix === root.viewNormalMatrix,
            sharesCache: c.clippingGroupContexts === root.clippingGroupContexts,
            intersections: planes(c.intersectionPlanes), unions: planes(c.unionPlanes)
        });
    }
    return result;
}
const expectedClipping = clippingReference(clipping);
// The transformed plane x=4 becomes y=14, with the negated normal stored for the shader.
assert.deepEqual(JSON.parse(JSON.stringify(expectedClipping.records[0].unions[0][1])), [0, -1, 0, -14]);
assert.equal(expectedClipping.records[2].version, expectedClipping.records[1].version);
assert.equal(expectedClipping.records[9].returnedParent, true);

const result = JSON.parse(execFileSync(probe, [], {
    input: JSON.stringify({ hashes, targets, mrts, steps, clipping }), encoding: 'utf8'
}));
assert.deepEqual(result.defaults, defaults, 'RenderContext fields and per-instance values');
assert.equal(result.hashes.length, expectedHashes.length);
for (const [i, input] of hashes.entries()) assert.deepEqual(result.hashes[i], expectedHashes[i], JSON.stringify(input));
assert.deepEqual(result.cache, cache, 'RenderContexts cache, clear values, recursion and disposal');
assert.deepEqual(result.clipping.view, JSON.parse(JSON.stringify(expectedClipping.view)));
assert.deepEqual(result.clipping.normal, JSON.parse(JSON.stringify(expectedClipping.normal)));
assert.equal(result.clipping.records.length, clipping.steps.length);
for (const [i, reference] of expectedClipping.records.entries()) {
    const { intersections, unions, ...state } = result.clipping.records[i];
    const { intersections: expectedI, unions: expectedU, ...expectedState } = reference;
    assert.deepEqual(state, expectedState, JSON.stringify(clipping.steps[i]));
    for (const [actual, expected] of [[intersections, expectedI], [unions, expectedU]]) {
        assert.equal(actual.length, expected.length);
        for (const [j, [identity, v]] of actual.entries()) {
            assert.equal(identity, expected[j][0], 'plane object identity at step ' + i);
            assert.equal(v.length, 4);
            for (let n = 0; n < 4; n++) assert.ok(Math.abs(v[n] - expected[j][1][n]) < 1e-12,
                'plane coefficient at step ' + i + ', plane ' + j + ', component ' + n);
        }
    }
}
console.log('RenderContext defaults, %d attachment hashes, %d cache operations and %d clipping operations matched three.js.',
    hashes.length, steps.length, clipping.steps.length);
