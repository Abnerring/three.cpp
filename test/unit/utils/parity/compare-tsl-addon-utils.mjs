import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { pathToFileURL } from 'node:url';

const upstream = path.resolve(process.argv[2]);
const binary = process.argv[3] && process.argv[3] !== '--oracle' ? path.resolve(process.argv[3]) : null;
const directory = process.argv[4];
const lock = JSON.parse(fs.readFileSync(new URL('../../../../upstream.json', import.meta.url)));
const gitEnv = { ...process.env };
delete gitEnv.GIT_CONFIG_COUNT;
assert.equal(execFileSync('git', ['-C', upstream, 'rev-parse', 'HEAD'], { encoding: 'utf8', env: gitEnv }).trim(), lock.commit);
const load = file => import(pathToFileURL(path.join(upstream, file)));
// The add-ons resolve three/tsl to this package entry point.
const tsl = await load('build/three.tsl.js');
const { StackNode } = tsl;
const { getGroundProjectedNormal } = await load('examples/jsm/tsl/utils/GroundedSkybox.js');
const { RaymarchingBox } = await load('examples/jsm/tsl/utils/Raymarching.js');
const { softParticles } = await load('examples/jsm/tsl/utils/SoftParticles.js');

const fields = [
    'nodeType', 'node', 'value', 'method', 'op', 'aNode', 'bNode', 'cNode', 'nodes', 'condNode',
    'ifNode', 'elseNode', 'targetNode', 'sourceNode', 'convertTo', 'components', 'intent', 'name',
    'shaderNode', 'rawInputs', 'jsFunc', 'layout', 'params', 'snippet', 'uvNode', 'levelNode'
];
const accessors = new Map([
    [tsl.cameraPosition, '@cameraPosition'], [tsl.cameraNear, '@cameraNear'],
    [tsl.cameraFar, '@cameraFar'], [tsl.positionWorld, '@positionWorld'],
    [tsl.positionView, '@positionView'], [tsl.positionGeometry, '@positionGeometry'],
    [tsl.modelWorldMatrixInverse, '@modelWorldMatrixInverse']
]);

function graph(root) {
    const seen = new Map();
    const objects = [];
    function encode(value) {
        if (accessors.has(value)) return accessors.get(value);
        if (value === undefined) return '@undefined';
        if (typeof value === 'function') {
            return value.isFn ? { fn: encode(value.shaderNode) } : '@function';
        }
        if (value === null || typeof value !== 'object') return value;
        if (value.isDepthTexture) return '@depthTexture';
        if (value.isVector3) return [value.x, value.y, value.z];
        if (seen.has(value)) return { ref: seen.get(value) };
        const ref = seen.size;
        seen.set(value, ref);
        const row = { kind: Array.isArray(value) ? 'array' : value.isNode ? value.type : 'object', entries: [] };
        objects.push(row);
        row.entries = Array.isArray(value) ? value.map(encode) :
            (value.isNode ? fields : Object.keys(value)).filter(key => Object.hasOwn(value, key)).map(key => [key, encode(value[key])]);
        return { ref };
    }
    return { root: encode(root), objects };
}

function find(root, predicate, seen = new Set()) {
    if (!root || (typeof root !== 'object' && typeof root !== 'function') || accessors.has(root) || seen.has(root)) return;
    seen.add(root);
    if (predicate(root)) return root;
    const keys = typeof root === 'function' ? ['shaderNode'] : root.isNode ? fields : Object.keys(root);
    for (const key of keys) {
        if (!Object.hasOwn(root, key)) continue;
        const found = find(root[key], predicate, seen);
        if (found) return found;
    }
}

function stacked(callback) {
    const previous = tsl.getCurrentStack();
    const stack = new StackNode();
    tsl.setCurrentStack(stack);
    try {
        const value = callback();
        return { value, nodes: stack.nodes };
    } finally {
        tsl.setCurrentStack(previous);
    }
}

function evaluate({ kind, mode }) {
    switch (kind) {
    case 'skybox': {
        const radius = tsl.float(mode === 'small' ? 12 : 80);
        const height = tsl.float(mode === 'small' ? 0 : 4.25);
        const invocation = getGroundProjectedNormal(radius, height);
        const result = stacked(() => getGroundProjectedNormal.shaderNode.jsFunc([radius, height]));
        const layers = [];
        let nodes = result.nodes;
        for (let i = 0; i < 3; i++) {
            const branch = find(nodes, value => typeof value.ifNode?.jsFunc === 'function');
            assert(branch, 'ground projection conditional missing');
            nodes = stacked(() => branch.ifNode.jsFunc()).nodes;
            layers.push(nodes);
        }
        return graph({ invocation, result, layers });
    }
    case 'raymarch': {
        const callbacks = [];
        const steps = mode === 'node' ? tsl.float(13) : 7;
        const result = stacked(() => RaymarchingBox(steps, args => {
            callbacks.push(args);
            args.positionRay.y.addAssign(args.stepSize);
        }));
        assert.equal(callbacks.length, 0);
        const loop = find(result.nodes, node => node.type === 'LoopNode');
        assert(loop, 'raymarch loop missing');
        const body = stacked(() => loop.params[1].shaderNode.jsFunc({}));
        assert.equal(callbacks.length, 1);
        const slab = find(result.nodes, node => node.layout?.inputs?.[0]?.name === 'orig');
        assert(slab, 'raymarch intersection shader missing');
        const hit = stacked(() => slab.jsFunc({ orig: tsl.vec3(2, -.5, 1), dir: tsl.vec3(-1, .25, -.125) }));
        return graph({ result, callbacks, body, hit });
    }
    case 'soft': {
        const reads = [];
        const values = { opacity: tsl.float(.75), distance: tsl.float(3.5), contrast: 4, viewportDepth: tsl.float(.25) };
        const params = Object.fromEntries(Object.keys(values).map(key => [key, values[key]]));
        if (mode === 'getters') for (const key of Object.keys(values)) Object.defineProperty(params, key, {
            get() { reads.push(key); return key === 'distance' || key === 'viewportDepth' ? undefined : values[key]; }
        });
        const result = stacked(() => softParticles(mode === 'default' ? undefined : params));
        const curve = find(result.value, node => node.layout?.inputs?.[0]?.name === 'input');
        assert(curve, 'soft particle contrast curve missing');
        const contrast = stacked(() => curve.jsFunc([tsl.float(.625), tsl.float(3)]));
        return graph({ result, reads, contrast });
    }
    default: throw new Error('Unknown TSL addon scenario');
    }
}

const cases = [
    { kind: 'skybox', mode: 'regular' }, { kind: 'skybox', mode: 'small' },
    { kind: 'raymarch', mode: 'number' }, { kind: 'raymarch', mode: 'node' },
    { kind: 'soft', mode: 'default' }, { kind: 'soft', mode: 'explicit' }, { kind: 'soft', mode: 'getters' }
];
function normalizeLayoutNames(graphs) {
    const names = new Map();
    for (const { objects } of graphs) {
        for (const row of objects) {
            if (row.kind !== 'object' || !row.entries.some(([key]) => key === 'inputs')) continue;
            const name = row.entries.find(([key, value]) => key === 'name' && /^fn[0-9]+$/.test(value));
            if (!name) continue;
            // Generated names depend on how many signatures were allocated before importing the add-ons.
            if (!names.has(name[1])) names.set(name[1], `fn${names.size}`);
            name[1] = names.get(name[1]);
        }
    }
    return graphs;
}

const expected = normalizeLayoutNames(cases.map(evaluate));
if (directory) {
    fs.mkdirSync(directory, { recursive: true });
    fs.writeFileSync(path.join(directory, 'input.json'), JSON.stringify(cases));
    fs.writeFileSync(path.join(directory, 'expected.json'), JSON.stringify(expected, null, 2));
}
if (binary) {
    const actual = normalizeLayoutNames(JSON.parse(execFileSync(binary, [], {
        input: JSON.stringify(cases), encoding: 'utf8', maxBuffer: 16 * 1024 * 1024
    })));
    if (directory) fs.writeFileSync(path.join(directory, 'actual.json'), JSON.stringify(actual, null, 2));
    assert.equal(actual.length, expected.length);
    for (let i = 0; i < expected.length; i++) assert.deepEqual(actual[i], expected[i], JSON.stringify(cases[i]));
}
console.log(`TSL addon utilities: ${cases.length} pinned upstream scenarios ${binary ? 'passed' : 'prepared'}`);
