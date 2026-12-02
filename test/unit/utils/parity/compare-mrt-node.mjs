import assert from 'node:assert/strict';
import {execFileSync} from 'node:child_process';
import path from 'node:path';
import {pathToFileURL} from 'node:url';

const upstream = path.resolve(process.argv[2]);
const binary = path.resolve(process.argv[3]);
const lock = (await import('../../../../upstream.json', {with: {type: 'json'}})).default;
assert.equal(execFileSync('git', ['-C', upstream, 'rev-parse', 'HEAD'], {encoding: 'utf8'}).trim(), lock.commit);
const load = file => import(pathToFileURL(path.join(upstream, 'src', file)));
const {default: WGSLNodeBuilder} = await load('renderers/webgpu/nodes/WGSLNodeBuilder.js');
const {BlendMode, CustomBlending, DstAlphaFactor, MaxEquation, OneFactor, ReverseSubtractEquation,
    SrcAlphaFactor, Texture, WebGPUCoordinateSystem, ZeroFactor} = await load('Three.WebGPU.js');
const {mrt, screenCoordinate, vec4} = await load('Three.TSL.js');

const target = {textures: ['output', 'normal', 'gradient'].map(name => Object.assign(new Texture(), {name}))};
const gradient = vec4(screenCoordinate.x.dFdx(), screenCoordinate.y.dFdy(), 0, 1);
const merged = mrt({normal: vec4(0, 1, 0, 1), unused: vec4(1, 1, 1, 1), output: vec4(1, 0, 0, 1), gradient})
    .merge(mrt({normal: vec4(0, 0, 1, 1)}));
const material = {
    build(builder) {
        builder.addFlow('vertex', vec4(0, 0, 0, 1));
        builder.addStack();
        builder.stack.outputNode = merged;
        builder.addFlow('fragment', builder.removeStack());
    }
};
const renderer = {
    coordinateSystem: WebGPUCoordinateSystem,
    contextNode: {isContextNode: true, getFlowContextData: () => ({})},
    library: {fromMaterial: material => material},
    debug: {diagnostics: {keywords: false}},
    getRenderTarget: () => target
};
const builder = new WGSLNodeBuilder({geometry: {}, material}, renderer);
builder.build();

function describeShader(source) {
    const compact = source.replace(/\s+/g, '');
    const fields = [...compact.matchAll(/@location\((\d+)\)(m\d+):([a-z0-9<>]+)/g)]
        .map(([, location, name, type]) => [Number(location), name, type]);
    const colors = [...compact.matchAll(/output\.(m\d+)=vec4<f32>\(([\d.,-]+)\);/g)]
        .map(([, name, color]) => [name, ...color.split(',').map(Number)]);
    const derivatives = [...compact.matchAll(/(-?dpd[xy])\(/g)].map(match => match[1]);
    const returnType = compact.match(/@fragmentfnmain\([^{]*\)->(\w+)/)?.[1];
    const result = compact.match(/return(output);/)?.[1];
    return {fields, colors, derivatives, returnType, result};
}

const expected = describeShader(builder.fragmentShader);
assert.deepEqual(expected, {
    fields: [[0, 'm0', 'vec4<f32>'], [1, 'm1', 'vec4<f32>'], [2, 'm2', 'vec4<f32>']],
    colors: [['m0', 1, 0, 0, 1], ['m1', 0, 0, 1, 1]],
    derivatives: ['dpdx', '-dpdy'],
    returnType: 'OutputType',
    result: 'output'
});
assert.deepEqual(describeShader(execFileSync(binary, {encoding: 'utf8'})), expected);

const defaults = new BlendMode();
const custom = Object.assign(new BlendMode(CustomBlending), {
    blendSrc: OneFactor,
    blendDst: ZeroFactor,
    blendEquation: ReverseSubtractEquation,
    blendSrcAlpha: SrcAlphaFactor,
    blendDstAlpha: DstAlphaFactor,
    blendEquationAlpha: MaxEquation,
    premultiplyAlpha: true
});
const copyTarget = new BlendMode();
const copied = copyTarget.copy(custom);
const cloned = custom.clone();
custom.blendDst = OneFactor;
const left = mrt({});
const right = mrt({});
const output = left.getBlendMode('output');
const fallback = left.getBlendMode('normal');
left.setBlendMode('normal', copied);
right.setBlendMode('normal', custom);
const modes = {
    defaults, copied, cloned,
    copyReturnsReceiver: copied === copyTarget,
    cloneIsIndependent: cloned !== custom && cloned instanceof BlendMode,
    output, fallback,
    sharedDefaults: output === right.getBlendMode('output') && fallback === right.getBlendMode('unused'),
    defaultsAreBlendModes: output instanceof BlendMode && fallback instanceof BlendMode,
    mergedUsesRight: left.merge(right).getBlendMode('normal') === custom
};
assert.deepEqual(JSON.parse(execFileSync(binary, ['--blend-mode'], {encoding: 'utf8'})),
    JSON.parse(JSON.stringify(modes)));
console.log('MRTNode parity passed for location order, merged outputs, signed derivatives, and blend modes');
