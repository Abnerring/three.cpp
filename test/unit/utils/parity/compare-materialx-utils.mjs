import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import path from 'node:path';
import { pathToFileURL } from 'node:url';

const [upstream, probe] = process.argv.slice(2);
const lock = JSON.parse(readFileSync(new URL('../../../../upstream.json', import.meta.url)));
assert.equal(execFileSync('git', ['-C', upstream, 'rev-parse', 'HEAD'], { encoding: 'utf8' }).trim(), lock.commit);
const load = file => import(pathToFileURL(path.resolve(upstream, file)));
const utils = await load('examples/jsm/loaders/materialx/MaterialXUtils.js');
const tsl = await load('build/three.tsl.js');

function decode({ fixture, value }) {
    switch (fixture) {
        case 'NaN': return NaN;
        case '-0': return -0;
        case 'symbol': return Symbol('value');
        case 'boxed': return Object(value);
        case 'float': return tsl.float(4);
        case 'bool': return tsl.bool(true);
        case 'comparison': return tsl.float(4).lessThan(5);
        case 'vec4': return tsl.vec4(1, 2, 3, 4);
        default: return value;
    }
}

function literal(value) {
    if (value === undefined) return '#undefined';
    if (typeof value === 'symbol') return '#symbol';
    if (Number.isNaN(value)) return '#NaN';
    if (Object.is(value, -0)) return '#-0';
    return value;
}

function graph(node, input) {
    if (input && typeof input === 'object' && node === input) return '#input';
    if (node === null || typeof node !== 'object') return literal(node);
    const child = value => graph(value, input);
    switch (node.type) {
        case 'VarNode': return [node.type, node.intent, child(node.node)];
        case 'OperatorNode': return [node.type, node.op, child(node.aNode), child(node.bNode)];
        case 'ConstNode': return [node.type, node.nodeType, literal(node.value)];
        case 'ArrayElementNode': return [node.type, child(node.node), child(node.indexNode)];
        case 'JoinNode': return [node.type, node.nodeType, node.nodes.map(child)];
        default: throw new Error('Unknown graph node: ' + node.type);
    }
}

function wrapping() {
    const modes = utils.TEXTURE_ADDRESS_MODE_WRAPPING;
    const keys = Object.entries(modes);
    const original = modes.clamp;
    const originalPrototype = Object.getPrototypeOf(modes);
    try {
        delete modes.clamp;
        modes.custom = false;
        Object.setPrototypeOf(modes, Object.assign(Object.create(originalPrototype), { inherited: false }));
        return [keys, modes === utils.TEXTURE_ADDRESS_MODE_WRAPPING,
            ...[' CLAMP ', ' CuSTOM ', ' INHERITED '].map(utils.resolveTextureAddressMode)];
    } finally {
        Object.setPrototypeOf(modes, originalPrototype);
        modes.clamp = original;
        delete modes.custom;
    }
}

function expected(request) {
    const value = decode(request);
    switch (request.op) {
        case 'components': return utils.getComponentCountForType(value);
        case 'address': return utils.resolveTextureAddressMode(value);
        case 'space': {
            const result = utils.normalizeSpaceName(value, request.fallback);
            return [literal(result), result === request.fallback];
        }
        case 'is': return literal(utils.isBooleanNode(value));
        case 'bool': return graph(utils.toBooleanNode(value), value);
        case 'vec3': return graph(utils.toVec3Channels(value), value);
        case 'receiver': {
            const input = { notEqual(zero) { return [this === input, graph(zero)]; } };
            return utils.toBooleanNode(input);
        }
        case 'wrapping': return wrapping();
        default: throw new Error('Unknown operation: ' + request.op);
    }
}

const inputs = [];
const cases = (op, values) => inputs.push(...values.map(value => ({ op, value })));
cases('address', [undefined, null, false, 0, {}, '', ' \t ', 'constant', ' CLAMP ', 'pEriODIC',
    '\u00a0MiRRor\ufeff', 'repeat', 'constructor', '__proto__', 'toString', 'UNKNOWN']);
cases('components', [undefined, null, false, 2, {}, 'vector2', 'vector3', 'vector4',
    'color3', 'color4', 'color2', 'float', '', ' Vector2 ', 'VECTOR3']);
for (const fallback of [undefined, null, false, 0, '', 'local', { original: true }]) {
    for (const value of [undefined, null, false, 0, {}, '', ' \r\n ', 'unknown', ' WORLD ',
        '\u2002ObJeCt\u2028', ' MoDeL\ufeff']) inputs.push({ op: 'space', value, fallback });
}
const values = [undefined, null, false, true, 0, 4, -3, '', 'x', [], {},
    { nodeType: 'bool' }, { nodeType: 'BOOL' }, { isOperatorNode: 0 }, { isOperatorNode: '' },
    { isOperatorNode: false, op: '==' }, ...['&&', '||', '^^', '!', '==', '!=', '<', '>', '<=', '>=',
        '+', '===', null, {}].map(op => ({ nodeType: null, isOperatorNode: 1, op }))];
for (const op of ['is', 'bool']) {
    cases(op, values);
    for (const fixture of ['NaN', '-0', 'symbol', 'float', 'bool', 'comparison']) inputs.push({ op, fixture });
}
for (const op of ['address', 'components', 'space', 'is', 'bool'])
    inputs.push({ op, fixture: 'boxed', value: 'model' });
inputs.push({ op: 'vec3', fixture: 'vec4' }, { op: 'vec3', fixture: 'float' }, { op: 'vec3', value: 7 },
    { op: 'receiver' }, { op: 'wrapping' });

const lines = execFileSync(path.resolve(probe), [], {
    input: inputs.map(input => JSON.stringify(input)).join('\n') + '\n', encoding: 'utf8',
}).trim().split('\n');
assert.equal(lines.length, inputs.length);
for (const [i, request] of inputs.entries()) {
    let result;
    try {
        result = expected(request);
    } catch (error) {
        if (!(error instanceof TypeError)) throw error;
        result = '#TypeError';
    }
    assert.deepEqual(JSON.parse(lines[i]), result, JSON.stringify(request));
}
console.log(`MaterialX utility values, wrapping modes and TSL graphs match three.js in ${inputs.length} checks.`);
