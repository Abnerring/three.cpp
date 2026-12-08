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
const { Data3DTexture, Node, SampleNode, Texture, Vector2 } = await load('build/three.webgpu.js');
const dots = await load('examples/jsm/tsl/display/DotScreenNode.js');
assert.deepEqual(Object.keys(dots), ['default', 'dotScreen']);
const shifts = await load('examples/jsm/tsl/display/RGBShiftNode.js');
assert.deepEqual(Object.keys(shifts), ['default', 'rgbShift']);
const aberrations = await load('examples/jsm/tsl/display/ChromaticAberrationNode.js');
const sobelModule = await load('examples/jsm/tsl/display/SobelOperatorNode.js');
assert.deepEqual(Object.keys(sobelModule), ['default', 'sobel']);
const sharpenModule = await load('examples/jsm/tsl/display/SharpenNode.js');
assert.deepEqual(Object.keys(sharpenModule), ['default', 'sharpen']);
const films = await load('examples/jsm/tsl/display/FilmNode.js');
assert.deepEqual(Object.keys(films), ['default', 'film']);
const luts = await load('examples/jsm/tsl/display/Lut3DNode.js');
assert.deepEqual(Object.keys(luts), ['default', 'lut3D']);
const crt = await load('examples/jsm/tsl/display/CRT.js');
assert.deepEqual(Object.keys(crt), ['barrelMask', 'barrelUV', 'colorBleeding', 'scanlines', 'vignette']);
const transitions = await load('examples/jsm/tsl/display/TransitionNode.js');
assert.deepEqual(Object.keys(transitions), ['default', 'transition']);
const displays = {};
for (const [file, name] of [['Shape', 'circle'], ['MotionBlur', 'motionBlur'], ['lensDirt', 'lensDirt'], ['hashBlur', 'hashBlur'], ['boxBlur', 'boxBlur'], ['radialBlur', 'radialBlur']]) {
    const module = await load('examples/jsm/tsl/display/' + file + '.js');
    assert.deepEqual(Object.keys(module), [name]);
    displays[name] = module[name];
}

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

function graph(root, display = false, sampleMode = false) {
    const nodeFields = display ? [...fields, 'attributeName', 'textureNode', 'referenceNode', '_value', 'readOnly', 'indexNode'] : fields;
    if (sampleMode) nodeFields.push('sampler');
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
        if (display && value === tsl.screenSize) return '@screenSize';
        if (display && value === tsl.screenCoordinate) return '@screenCoordinate';
        if (display && value.isTexture) return '@texture/' + value.name;
        if (display && value.isVector2) return [value.x, value.y];
        if (value.isVector3) return [value.x, value.y, value.z];
        if (seen.has(value)) return { ref: seen.get(value) };
        const ref = seen.size;
        seen.set(value, ref);
        const row = { kind: Array.isArray(value) ? 'array' : value.isNode ? value.type : 'object', entries: [] };
        objects.push(row);
        row.entries = Array.isArray(value) ? value.map(encode) :
            (value.isNode ? nodeFields : Object.keys(value)).filter(key => Object.hasOwn(value, key)).map(key => [key, encode(value[key])]);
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

function dotScreenEffect(mode) {
    const {default: DotScreenNode, dotScreen} = dots;
    const color = tsl.vec4(.18, .39, .74, .61);
    const suppliedAngle = tsl.float(-.37), suppliedScale = tsl.float(2.75);
    const effect = mode === 'nodes' ? new DotScreenNode(color, suppliedAngle, suppliedScale) :
        mode === 'partial' ? dotScreen(color, undefined, 0) : dotScreen(color);
    const output = {
        classInfo: [DotScreenNode.type, DotScreenNode.length, dotScreen.length,
            effect instanceof DotScreenNode, effect instanceof Node, effect.nodeType],
        identity: [effect.inputNode === color, effect.angle === suppliedAngle, effect.scale === suppliedScale,
            new DotScreenNode(.125).inputNode === .125, dotScreen(.125).inputNode === tsl.nodeObject(.125)],
        angle: effect.angle, scale: effect.scale, input: color
    };
    const invocation = effect.setup();
    if (mode === 'changed') effect.inputNode = tsl.vec4(.07, .81, .48, .13);
    const result = stacked(() => invocation.node.shaderNode.jsFunc());
    const nested = find(result.value, item => item.isShaderCallNodeInternal);
    assert(nested, 'DotScreenNode pattern call missing');
    if (mode === 'changed') {
        effect.angle = suppliedAngle;
        effect.scale = suppliedScale;
    }
    output.invocation = invocation;
    output.result = result;
    output.pattern = stacked(() => nested.shaderNode.jsFunc());
    return graph(output, true);
}

function texture(name, uv) {
    const image = new Texture();
    image.name = name;
    return tsl.texture(image, uv);
}

function chromaticAberrationEffect(mode) {
    const {default: ChromaticAberrationNode, chromaticAberration} = aberrations;
    const coord = tsl.vec2(.125, .875);
    const original = texture('original', mode === 'default' ? undefined : coord);
    const strength = tsl.float(-.25), center = tsl.vec2(.3, .65), scale = tsl.float(1.75);
    const calls = [];
    let source = original;
    if (mode === 'converted') source = tsl.vec4(.18, .39, .74, .61);
    if (mode === 'pass') source = { isPassNode: true, getTextureNode() { calls.push('getTextureNode'); return original; } };
    if (mode === 'sample' || mode === 'changed') source = new tsl.SampleNode(uv => { calls.push(uv); return original.sample(uv); }, coord);
    const effect = mode === 'nodes' ? new ChromaticAberrationNode(source, strength, center, scale) :
        mode === 'default' ? chromaticAberration(source) :
        mode === 'values' ? chromaticAberration(source, 0, new Vector2(.25, .75), 0) :
        chromaticAberration(source, undefined, center);
    const selected = effect.textureNode;
    const missing = new ChromaticAberrationNode(source);
    const out = {
        exports: Object.getOwnPropertyNames(aberrations),
        classInfo: [ChromaticAberrationNode.type, ChromaticAberrationNode.length, chromaticAberration.length,
            effect.setup.length, effect instanceof ChromaticAberrationNode, effect instanceof Node, effect.nodeType],
        identity: [selected === source, selected === original, missing.textureNode === source,
            effect.strengthNode === strength, effect.centerNode === center, effect.scaleNode === scale],
        constructorOmissions: [missing.strengthNode, missing.centerNode, missing.scaleNode],
        coord, parameters: [effect.strengthNode, effect.centerNode, effect.scaleNode], texture: selected
    };
    const invocation = effect.setup();
    if (mode === 'changed') {
        effect.textureNode = texture('replacement');
        selected.uvNode = tsl.vec2(.25, .5);
        effect.strengthNode = strength;
        effect.centerNode = tsl.vec2(.4, .5);
        effect.scaleNode = scale;
    }
    out.invocation = invocation;
    const outer = invocation.node.shaderNode;
    out.output = stacked(() => outer.jsFunc());
    const apply = out.output.value.node;
    const inner = apply.shaderNode;
    try {
        out.result = stacked(() => inner.jsFunc(apply.rawInputs));
    } catch (error) {
        if (mode !== 'default' || !(error instanceof TypeError)) throw error;
        out.error = error.name;
    }
    if (mode === 'default') {
        assert.equal(effect.centerNode, null);
        assert.equal(out.error, 'TypeError');
    }
    if (mode === 'nodes') {
        out.sources = [chromaticAberration, outer.jsFunc, inner.jsFunc]
            .map(fn => fn.toString().replace(/\r?\n/g, '\r\n'));
    }
    out.calls = calls;
    if (mode === 'pass') assert.deepEqual(calls, ['getTextureNode']);
    if (mode === 'sample' || mode === 'changed') {
        assert.equal(calls.length, 4);
        assert.equal(calls[3], coord);
    }
    if (mode === 'changed') {
        assert.equal(apply.rawInputs[0], coord);
        assert.deepEqual(apply.rawInputs.slice(1), [effect.strengthNode, effect.centerNode, effect.scaleNode]);
    }
    return graph(out, true);
}

function rgbShiftEffect(mode) {
    const {default: RGBShiftNode, rgbShift} = shifts;
    const coord = tsl.vec2(.125, .875);
    const original = texture('original', mode === 'default' ? undefined : coord);
    const amount = tsl.float(-.25), angle = tsl.float(.375);
    const calls = [];
    let source = original;
    if (mode === 'converted') source = tsl.vec4(.18, .39, .74, .61);
    if (mode === 'pass') source = { isPassNode: true, getTextureNode() { calls.push('getTextureNode'); return original; } };
    if (mode === 'sample') source = new tsl.SampleNode(uv => { calls.push(uv); return original.sample(uv); }, coord);
    const effect = mode === 'nodes' ? new RGBShiftNode(source, amount, angle) :
        mode === 'zero' ? rgbShift(source, 0, undefined) : rgbShift(source);
    const selected = effect.textureNode;
    const out = {
        classInfo: [RGBShiftNode.type, RGBShiftNode.length, rgbShift.length, effect instanceof RGBShiftNode,
            effect instanceof Node, effect.nodeType],
        identity: [selected === source, selected === original, new RGBShiftNode(source).textureNode === source,
            effect.amount === amount, effect.angle === angle],
        coord, amount: effect.amount, angle: effect.angle, texture: selected
    };
    const invocation = effect.setup();
    if (mode === 'changed') {
        effect.textureNode = texture('replacement');
        original.uvNode = tsl.vec2(.25, .5);
        effect.amount = amount;
        effect.angle = angle;
    }
    out.invocation = invocation;
    out.result = stacked(() => invocation.node.shaderNode.jsFunc());
    out.calls = calls;
    if (mode === 'pass') assert.deepEqual(calls, ['getTextureNode']);
    if (mode === 'sample') {
        assert.equal(calls.length, 3);
        assert.equal(calls[1], coord);
    }
    return graph(out, true);
}

function sharpenEffect(mode) {
    const { default: SharpenNode, sharpen } = sharpenModule;
    const original = texture('original', tsl.vec2(.125, .875));
    const amount = tsl.float(.75), denoise = tsl.bool(true);
    const source = mode === 'converted' ? tsl.vec4(.15, .35, .7, .6) : original;
    const effect = mode === 'nodes' ? new SharpenNode(source, amount, denoise) :
        mode === 'zero' ? sharpen(source, 0, true) : sharpen(source);
    const selected = effect.textureNode;
    const target = effect._renderTarget, output = effect.getTextureNode();
    const out = {
        classInfo: [SharpenNode.type, SharpenNode.length, sharpen.length, effect instanceof SharpenNode,
            effect instanceof Node, effect.nodeType, effect.isSharpenNode, effect.updateBeforeType],
        target: [target.width, target.height, target.depthBuffer, target.texture.type, target.texture.name,
            output.isPassTextureNode, output.passNode === effect, output.value === target.texture, effect._material === null],
        identity: [selected === source, selected.isRTTNode, new SharpenNode(source).textureNode === source,
            effect.sharpness === amount, effect.denoise === denoise],
        sharpness: effect.sharpness, denoise: effect.denoise
    };
    const events = [];
    const listen = (object, label) => object.addEventListener('dispose', () => events.push(label));
    listen(effect, 'node');
    listen(target, 'target');
    if (mode === 'default') effect.dispose();
    effect.setSize(7, 3);
    effect.setSize(7, 3);
    out.size = [target.width, target.height, effect.getTextureNode() === output];

    const properties = {}, builder = {
        context: {},
        getSharedContext() { return this.context; },
        getNodeProperties(node) { assert.equal(node, effect); return properties; }
    };
    const firstOutput = effect.setup(builder);
    const material = effect._material, first = material.fragmentNode;
    listen(material, 'material');
    out.first = [firstOutput === output, properties.textureNode === selected, material.name, material.version,
        material.isNodeMaterial, material.contextNode.value === builder.context];
    if (mode === 'changed') {
        effect.textureNode = texture('replacement');
        original.value = texture('mutated').value;
        effect.sharpness = amount;
        effect.denoise = denoise;
        builder.context = {};
        const again = effect.setup(builder);
        const next = material.fragmentNode;
        out.second = [again === output, effect._material === material, next === first,
            properties.textureNode === effect.textureNode, material.version, material.contextNode.value === builder.context];
        out.secondGraph = stacked(() => next.node.shaderNode.jsFunc());
    }
    out.firstGraph = stacked(() => first.node.shaderNode.jsFunc());
    effect.dispose();
    out.events = events;
    return graph(out, true, true);
}

function sobelEffect(mode) {
    const {default: SobelOperatorNode, sobel} = sobelModule;
    const coord = tsl.vec2(.125, .875);
    const original = texture('original', mode === 'default' ? undefined : coord);
    original.value.image = {width: 8, height: 4};
    const calls = [];
    let source = original;
    if (mode === 'converted') source = tsl.vec4(.18, .39, .74, .61);
    if (mode === 'pass') source = { isPassNode: true, getTextureNode() { calls.push('getTextureNode'); return original; } };
    if (mode === 'sample') source = new tsl.SampleNode(uv => { calls.push(uv); return original.sample(uv); }, coord);
    const effect = mode === 'explicit' ? new SobelOperatorNode(source) : sobel(source);
    const selected = effect.textureNode;
    const uniform = effect._invSize;
    const value = uniform.value;
    const out = {
        classInfo: [SobelOperatorNode.type, SobelOperatorNode.length, sobel.length, effect instanceof SobelOperatorNode,
            effect instanceof Node, effect.nodeType, effect.updateBeforeType, effect.setup.length, effect.updateBefore.length],
        identity: [selected === source, selected === original, new SobelOperatorNode(source).textureNode === source,
            new SobelOperatorNode(source)._invSize !== uniform],
        sizes: [[value.x, value.y]], coord, texture: selected
    };
    if (mode === 'sample') {
        assert.throws(() => effect.updateBefore(), TypeError);
    } else {
        out.sizes.push(effect.updateBefore() === undefined, [value.x, value.y]);
    }
    const invocation = effect.setup();
    if (mode === 'changed') {
        effect.textureNode = texture('replacement');
        original.uvNode = tsl.vec2(.25, .5);
        effect.textureNode.value.image = {width: 16, height: 2};
        effect.updateBefore();
        out.sizes.push([value.x, value.y], effect._invSize === uniform, effect._invSize.value === value);
        effect._invSize = tsl.uniform(tsl.vec2(.75, .375).value);
    }
    out.uniform = effect._invSize;
    out.invocation = invocation;
    out.result = stacked(() => invocation.node.shaderNode.jsFunc());
    out.calls = calls;
    if (mode === 'sample') assert.equal(calls.length, 9);
    if (mode === 'pass') assert.deepEqual(calls, ['getTextureNode']);
    return graph(out, true);
}

function displayEffect(kind, mode) {
    const args = [];
    const coord = tsl.vec2(.125, .875);
    if (kind === 'circle') {
        if (mode === 'partial') args.push(undefined, tsl.float(.25));
        if (mode === 'explicit') args.push(tsl.float(.8), tsl.float(0), coord);
    } else if (kind === 'motionBlur') {
        args.push(texture('source'), tsl.vec2(.25, -.125));
        if (mode === 'explicit') args.push(tsl.int(5));
    } else if (kind === 'boxBlur') {
        args.push(mode === 'converted' ? tsl.vec4(.1, .2, .3, .5) : texture('source', mode === 'explicit' ? coord : undefined));
        if (mode === 'explicit') args.push({ size: tsl.int(2), separation: tsl.int(3) });
        if (mode === 'premultiplied') args.push({ premultipliedAlpha: true });
        if (mode === 'zero') args.push({ size: 0, separation: -2 });
    } else if (kind === 'radialBlur') {
        args.push(mode === 'converted' ? tsl.vec4(.1, .2, .3, .5) : texture('source', mode === 'explicit' ? coord : undefined));
        if (mode === 'explicit') args.push({ center: tsl.vec2(.25, .75), weight: tsl.float(.7), decay: tsl.float(.6),
            count: tsl.int(5), exposure: tsl.float(1.25) });
        if (mode === 'premultiplied') args.push({ count: 4, premultipliedAlpha: 1 });
        if (mode === 'zero') args.push({ count: 0, weight: 0, exposure: 0 });
    } else if (kind === 'hashBlur') {
        args.push(mode === 'converted' ? tsl.vec4(.1, .2, .3, .5) : texture('source', mode === 'explicit' ? coord : undefined));
        if (mode === 'explicit') args.push(tsl.float(.375), { repeats: tsl.float(6) });
        if (mode === 'premultiplied') args.push(undefined, { repeats: 4, premultipliedAlpha: true });
        if (mode === 'zero') args.push(tsl.float(0), { repeats: 0, premultipliedAlpha: false });
    } else {
        const source = mode === 'converted' ? tsl.vec4(.1, .2, .3, 1) :
            texture('source', mode === 'explicit' ? coord : undefined);
        args.push(source, texture('dirt'));
        if (mode === 'explicit') args.push(tsl.float(.375));
    }
    const fn = displays[kind];
    const invocation = fn(...args);
    const result = stacked(() => fn.shaderNode.jsFunc(args));
    const output = { invocation, result };
    if (kind === 'motionBlur' || kind === 'hashBlur' || kind === 'boxBlur' || kind === 'radialBlur') {
        const loop = find(result.nodes, value => value.type === 'LoopNode');
        assert(loop, kind + ' loop missing');
        output.body = stacked(() => loop.params[1].shaderNode.jsFunc({ i: kind === 'hashBlur' ? tsl.float(3) : tsl.int(3) }));
        assert(output.body.nodes.length > 0, kind + ' loop body missing');
        if (kind === 'radialBlur') {
            const noise = find(result.nodes, node => node.layout?.inputs?.[0]?.name === 'position');
            assert(noise, 'Radial blur screen noise missing');
            output.noise = stacked(() => noise.jsFunc([tsl.screenCoordinate]));
        }
        if (kind === 'boxBlur') {
            const inner = find(output.body.nodes, value => value.type === 'LoopNode');
            assert(inner, 'box blur inner loop missing');
            output.sample = stacked(() => inner.params[1].shaderNode.jsFunc({ j: tsl.int(-1) }));
            assert(output.sample.nodes.length >= 2, 'box blur sample or counter update missing');
        }
    }
    return graph(output, true);
}

function lut3DEffect(mode) {
    const {default: Lut3DNode, lut3D} = luts;
    const base = tsl.vec4(.18, .39, .74, .61);
    const intensity = tsl.float(.375);
    const calls = [];
    const sampled = name => {
        const texture = new Data3DTexture(null, 4, 4, 4);
        texture.name = name;
        const source = tsl.texture3D(texture);
        return new SampleNode(coord => {
            calls.push([name, coord]);
            return source.sample(coord);
        });
    };
    const lut = sampled('lut');
    const raw = mode === 'raw';
    const changed = mode === 'changed';
    const args = [base, lut, 4, raw || mode === 'numeric' ? 0 : intensity];
    const effect = raw ? new Lut3DNode(...args) : lut3D(...args);
    const out = {
        classInfo: [Lut3DNode.type, Lut3DNode.length, lut3D.length, effect.setup.length,
            effect instanceof Lut3DNode, effect instanceof Node, effect.nodeType],
        properties: [effect.inputNode, effect.lutNode, effect.size, effect.intensityNode],
        identity: [effect.inputNode === base, effect.lutNode === lut, effect.intensityNode === intensity]
    };
    const reads = [];
    const values = {};
    if (changed) {
        for (const key of ['inputNode', 'lutNode', 'size', 'intensityNode']) {
            values[key] = effect[key];
            Object.defineProperty(effect, key, { configurable: true, get() {
                reads.push(key);
                return values[key];
            } });
        }
    }
    const invocation = effect.setup();
    if (changed) {
        values.inputNode = tsl.vec4(.62, .23, .48, .19);
        values.lutNode = sampled('replacement');
        values.size = tsl.uniform(8);
        values.intensityNode = tsl.float(.875);
    }
    out.invocation = invocation;
    out.result = stacked(() => invocation.node.shaderNode.jsFunc());
    out.calls = calls;
    out.reads = reads;
    if (changed) out.argumentsAfterSetup = values;
    return graph(out, true);
}

function filmEffect(mode) {
    const {default: FilmNode, film} = films;
    const input = tsl.vec4(.18, .39, .74, .61);
    const intensity = tsl.float(.375);
    const uv = tsl.vec2(.25, .875);
    const defaults = mode === 'default';
    const raw = mode === 'raw';
    const numeric = mode === 'numeric';
    const changed = mode === 'changed';
    let args = [input, intensity, uv];
    if (defaults) args.length = 1;
    if (raw) args = [input, undefined, false];
    if (numeric) args[1] = 0;
    const effect = raw || mode === 'nodes' ? new FilmNode(...args) : film(...args);
    const out = {
        classInfo: [FilmNode.type, FilmNode.length, film.length, effect.setup.length,
            effect instanceof FilmNode, effect instanceof Node, effect.nodeType],
        properties: [effect.inputNode, effect.intensityNode, effect.uvNode],
        identity: [effect.inputNode === input, effect.intensityNode === intensity, effect.uvNode === uv]
    };
    const reads = [];
    const values = {};
    if (changed) {
        for (const key of ['inputNode', 'intensityNode', 'uvNode']) {
            values[key] = effect[key];
            Object.defineProperty(effect, key, { get() { reads.push(key); return values[key]; } });
        }
    }
    const invocation = effect.setup();
    if (changed) {
        values.inputNode = tsl.vec4(.62, .23, .48, .19);
        values.intensityNode = tsl.float(.875);
        values.uvNode = tsl.vec2(.5, .375);
    }
    const shader = invocation.node.shaderNode;
    out.invocation = invocation;
    out.result = stacked(() => shader.jsFunc());
    out.reads = reads;
    if (changed) out.argumentsAfterSetup = values;
    return graph(out, true);
}

function crtEffect(kind, mode) {
    const fn = crt[kind], body = fn.shaderNode.jsFunc;
    const coord = tsl.vec2(.125, .875), color = tsl.vec3(.2, .4, .6);
    const calls = [];
    const defaults = mode === 'default', zero = mode === 'zero';
    let args;
    if (kind === 'barrelUV') {
        args = defaults ? [undefined] : [zero ? 0 : tsl.float(.275), coord];
    } else if (kind === 'barrelMask') {
        args = [mode === 'edge' ? tsl.vec2(0, 1) : mode === 'outside' ? tsl.vec2(-.03125, 1.0625) : coord];
    } else if (kind === 'colorBleeding') {
        const input = texture('crt-source', coord);
        let source = input;
        if (mode === 'converted') source = color;
        if (mode === 'pass') source = { isPassNode: true, getTextureNode() { calls.push(this.isPassNode); return input; } };
        if (mode === 'sample') source = new tsl.SampleNode(uv => { calls.push(uv); return input.sample(uv); }, coord);
        args = [source];
        if (zero) args.push(0);
        if (mode === 'explicit') args.push(tsl.float(.125));
    } else if (kind === 'scanlines') {
        args = defaults ? [color] : [color, zero ? 0 : tsl.float(.625), 8, .375, coord];
    } else {
        args = defaults ? [color] : [color, zero ? 0 : tsl.float(.75), .625, coord];
    }

    const out = {
        metadata: [fn.length, fn.isFn, body.length, body.toString()],
        invocation: fn(...args),
        result: stacked(() => body(args.map(value => tsl.nodeObject(value)))),
        calls
    };
    if (mode === 'pass') assert.deepEqual(calls, [true]);
    if (mode === 'sample') assert.equal(calls.length, 4);
    if (kind === 'vignette') {
        const call = find(out.result, value => Array.isArray(value.rawInputs) && typeof value.shaderNode?.jsFunc === 'function');
        assert(call, 'CRT vignette must use Shape.circle');
        out.circle = stacked(() => call.shaderNode.jsFunc(call.rawInputs));
    }
    return graph(out, true, true);
}
function transitionEffect(mode) {
    const {default: TransitionNode, transition} = transitions;
    const coordA = tsl.vec2(.125, .875), coordMask = tsl.vec2(.3, .65);
    const newCoordA = tsl.vec2(.25, .5), newCoordMask = tsl.vec2(.75, .5);
    const ratio = tsl.float(.375), threshold = tsl.float(.25), useTexture = tsl.int(1);
    const calls = [];
    function sampled(name, coord) {
        const source = texture(name);
        return new tsl.SampleNode(uv => { calls.push([name, uv]); return source.sample(uv); }, coord);
    }
    const a = sampled('a', coordA), b = sampled('b'), mask = sampled('mask', coordMask);
    let args = [a, b, mask, ratio, threshold, useTexture];
    if (mode === 'converted') {
        function pass(name, input) {
            return { isPassNode: true, getTextureNode() { calls.push(name); return input; } };
        }
        args = [tsl.vec4(.18, .39, .74, .61), pass('b pass', b), pass('mask pass', mask), ratio, threshold, useTexture];
    } else if (mode === 'numeric') {
        args = [a, b, mask, 0, 0, 0];
    } else if (mode === 'omitted') {
        args = [a, b, mask];
    }
    const effect = mode === 'nodes' ? new TransitionNode(...args) : transition(...args);
    const selectedA = effect.textureNodeA, selectedMask = effect.mixTextureNode;
    const out = {
        classInfo: [TransitionNode.type, TransitionNode.length, transition.length, effect.setup.length,
            effect instanceof TransitionNode, effect instanceof Node, effect.nodeType],
        identity: [selectedA === a, effect.textureNodeB === b, selectedMask === mask,
            effect.mixRatioNode === ratio, effect.thresholdNode === threshold, effect.useTextureNode === useTexture],
        coordinates: [coordA, coordMask, newCoordA, newCoordMask],
        textures: [selectedA, effect.textureNodeB, selectedMask],
        parameters: [effect.mixRatioNode, effect.thresholdNode, effect.useTextureNode]
    };
    const invocation = effect.setup();
    out.invocation = invocation;
    const outer = invocation.node.shaderNode;
    if (mode === 'changed') {
        effect.textureNodeA = texture('replacement A');
        effect.textureNodeB = texture('replacement B');
        effect.mixTextureNode = texture('replacement mask');
        effect.mixRatioNode = tsl.float(.875);
        effect.thresholdNode = tsl.float(.125);
        effect.useTextureNode = tsl.int(0);
        selectedA.uvNode = newCoordA;
    }
    try {
        out.output = stacked(() => outer.jsFunc());
    } catch (error) {
        if (mode !== 'omitted' || !(error instanceof TypeError)) throw error;
        out.error = error.name;
        out.calls = calls;
        assert.equal(calls.length, 2);
        return graph(out, true);
    }
    assert.notEqual(mode, 'omitted');
    out.callsBeforeBranches = calls.length;
    const condition = find(out.output.nodes, value => value.type === 'ConditionalNode');
    assert(condition, 'Transition branches missing');
    if (mode === 'changed') selectedMask.uvNode = newCoordMask;
    out.masked = stacked(() => condition.ifNode.jsFunc());
    out.linear = stacked(() => condition.elseNode.jsFunc());
    if (mode === 'nodes') {
        const raw = new TransitionNode(a, b, mask, 0, 0, 0);
        out.rawParameters = [raw.mixRatioNode, raw.thresholdNode, raw.useTextureNode];
        out.sources = [transition, outer.jsFunc, condition.ifNode.jsFunc, condition.elseNode.jsFunc]
            .map(fn => fn.toString().replace(/\r?\n/g, '\r\n'));
    }
    out.calls = calls;
    assert.equal(calls.length, out.callsBeforeBranches + 1);
    assert.equal(calls.at(-1)[0], 'mask');
    assert.equal(calls.at(-1)[1], mode === 'changed' ? newCoordMask : coordMask);
    if (mode === 'converted') assert.deepEqual(calls.slice(0, 2), ['b pass', 'mask pass']);
    else assert.equal(calls[0][1], mode === 'changed' ? newCoordA : coordA);
    return graph(out, true);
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
    case 'dotScreen': return dotScreenEffect(mode);
    case 'rgbShift': return rgbShiftEffect(mode);
    case 'chromaticAberration': return chromaticAberrationEffect(mode);
    case 'sobel': return sobelEffect(mode);
    case 'sharpen': return sharpenEffect(mode);
    case 'film': return filmEffect(mode);
    case 'lut3D': return lut3DEffect(mode);
    case 'barrelMask': case 'barrelUV': case 'colorBleeding': case 'scanlines': case 'vignette': return crtEffect(kind, mode);
    case 'transition': return transitionEffect(mode);
    case 'circle': case 'motionBlur': case 'lensDirt': case 'hashBlur': case 'boxBlur': case 'radialBlur': return displayEffect(kind, mode);
    default: throw new Error('Unknown TSL addon scenario');
    }
}

const cases = [
    { kind: 'skybox', mode: 'regular' }, { kind: 'skybox', mode: 'small' },
    { kind: 'raymarch', mode: 'number' }, { kind: 'raymarch', mode: 'node' },
    { kind: 'soft', mode: 'default' }, { kind: 'soft', mode: 'explicit' }, { kind: 'soft', mode: 'getters' },
    ...['default', 'partial', 'explicit'].map(mode => ({ kind: 'circle', mode })),
    ...['default', 'explicit'].map(mode => ({ kind: 'motionBlur', mode })),
    ...['default', 'explicit', 'converted'].map(mode => ({ kind: 'lensDirt', mode })),
    ...['default', 'nodes', 'partial', 'changed'].map(mode => ({kind: 'dotScreen', mode})),
    ...['default', 'nodes', 'zero', 'pass', 'sample', 'converted', 'changed'].map(mode => ({kind: 'rgbShift', mode})),
    ...['default', 'nodes', 'values', 'pass', 'sample', 'converted', 'changed']
        .map(mode => ({kind: 'chromaticAberration', mode})),
    ...['default', 'explicit', 'pass', 'sample', 'converted', 'changed'].map(mode => ({kind: 'sobel', mode})),
    ...['default', 'nodes', 'zero', 'converted', 'changed'].map(mode => ({kind: 'sharpen', mode})),
    ...['hashBlur', 'boxBlur', 'radialBlur'].flatMap(kind =>
        ['default', 'explicit', 'premultiplied', 'zero', 'converted'].map(mode => ({ kind, mode }))),
    ...['default', 'nodes', 'raw', 'numeric', 'changed'].map(mode => ({kind: 'film', mode})),
    ...['nodes', 'raw', 'numeric', 'changed'].map(mode => ({kind: 'lut3D', mode})),
    ...['barrelUV', 'scanlines', 'vignette'].flatMap(kind => ['default', 'explicit', 'zero'].map(mode => ({kind, mode}))),
    ...['interior', 'edge', 'outside'].map(mode => ({kind: 'barrelMask', mode})),
    ...['default', 'explicit', 'zero', 'converted', 'pass', 'sample'].map(mode => ({kind: 'colorBleeding', mode})),
    ...['nodes', 'numeric', 'converted', 'changed', 'omitted'].map(mode => ({kind: 'transition', mode}))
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
