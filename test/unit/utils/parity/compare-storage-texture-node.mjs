import assert from 'node:assert/strict';
import {execFileSync} from 'node:child_process';
import path from 'node:path';
import {pathToFileURL} from 'node:url';

const upstream = path.resolve(process.argv[2]);
const binary = path.resolve(process.argv[3]);
const lock = (await import('../../../../upstream.json', {with: {type: 'json'}})).default;
assert.equal(execFileSync('git', ['-C', upstream, 'rev-parse', 'HEAD'], {encoding: 'utf8'}).trim(), lock.commit);
const load = file => import(pathToFileURL(path.join(upstream, 'src', file)));
const {StorageTexture, Texture} = await load('Three.WebGPU.js');
const {Fn, storageTexture, textureStore, ivec2, ivec4, uvec2, uvec4, vec2, vec4} = await load('Three.TSL.js');
const {default: WGSLNodeBuilder} = await load('renderers/webgpu/nodes/WGSLNodeBuilder.js');
const {
    RedFormat, RGFormat, RGBAFormat, RedIntegerFormat, RGIntegerFormat, RGBAIntegerFormat,
    IntType, UnsignedIntType, WebGPUCoordinateSystem
} = await load('constants.js');
const texture = new Texture();
const uv = vec2(2, 3);
const value = vec4(1, 0, 0, 1);
const node = storageTexture(texture, uv, value);
const describe = node => ({type: node.type, isStorageTextureNode: node.isStorageTextureNode, access: node.access, mipLevel: node.mipLevel, uvNodeType: node.uvNode.type, storeNodeType: node.storeNode.type, inputType: node.getInputType()});
const renderer = {
    coordinateSystem: WebGPUCoordinateSystem,
    contextNode: {isContextNode: true, getFlowContextData: () => ({})},
    debug: {diagnostics: {keywords: false}},
    hasCompatibility: () => false,
    hasFeature: () => false,
    backend: {device: {features: new Set()}, utils: {getTextureSampleData: () => ({primarySamples: 1})}}
};

function shaderTypes(source) {
    const compact = source.replace(/\s+/g, '');
    const declarations = [...compact.matchAll(/var(\w+):texture_storage_2d<(\w+),(\w+)>;/g)];
    assert.equal(declarations.length, 2, source);
    const formats = declarations.map(([, , format, access]) => [format, access]).sort();
    const read = declarations.find(([, , , access]) => access === 'read');
    const write = declarations.find(([, , , access]) => access === 'write');
    assert.ok(read && write, source);
    const load = compact.match(new RegExp(`(\\w+)=textureLoad\\(${read[1]},([^;]+)\\)(?:\\.(\\w+))?;`));
    assert.ok(load, source);
    const loadType = compact.match(new RegExp(`${load[1]}:([\\w<>]+);`));
    assert.ok(loadType, source);
    const store = compact.match(new RegExp(`textureStore\\(${write[1]},([^;]+)\\);`));
    assert.ok(store, source);
    const storeTypes = [...new Set(store[1].match(/vec4<[iuf]32>/g))];
    assert.ok(storeTypes.length > 0, source);
    return {formats, loadType: loadType[1], loadSwizzle: load[3] ?? '', storeTypes};
}

function describeIntegerTexture(format, type, buildShader) {
    const input = new StorageTexture(2, 2);
    input.format = format;
    input.type = type;
    const result = {format, type, nodeType: storageTexture(input).generateNodeType()};
    if (!buildShader) return result;

    const output = input.clone();
    const kernel = Fn(() => {
        const xy = uvec2(0, 0);
        const value = storageTexture(input, xy).setSampler(false).toReadOnly();
        const bias = type === IntType ? ivec4(-3, 4, 5, 1) : uvec4(3, 4, 5, 1);
        textureStore(output, xy, value.add(bias)).toWriteOnly();
    })().compute(4, [4]);
    const builder = new WGSLNodeBuilder(kernel, renderer);
    builder.compute = kernel;
    builder.build();
    result.shader = shaderTypes(builder.computeShader);
    return result;
}

function graphicsStorageLoad(source) {
    const compact = source.replace(/\s+/g, '');
    const load = compact.match(/textureLoad\((\w+),/);
    assert.ok(load, source);
    const declaration = compact.match(new RegExp(`var${load[1]}:texture_storage_2d<(\\w+),(\\w+)>;`));
    assert.ok(declaration, source);
    const [, format, access] = declaration;
    assert.equal(access, 'read', source);
    return {format, access};
}

function describeGraphicsTexture() {
    const texture = new StorageTexture(2, 2);
    const createLoad = () => storageTexture(texture, ivec2(0, 0)).setSampler(false).toReadWrite();
    const material = {
        build(builder) {
            builder.addFlow('vertex', createLoad());
            builder.addFlow('fragment', createLoad());
        }
    };
    const builder = new WGSLNodeBuilder({geometry: {}, material}, {
        ...renderer,
        library: {fromMaterial: material => material},
        getRenderTarget: () => null
    });
    builder.build();
    return {vertex: graphicsStorageLoad(builder.vertexShader), fragment: graphicsStorageLoad(builder.fragmentShader)};
}

const actual = JSON.parse(execFileSync(binary, {encoding: 'utf8'}));
const buildShader = Object.hasOwn(actual.integers[0], 'shader');
const integers = [];
for (const format of [RedFormat, RGFormat, RGBAFormat, RedIntegerFormat, RGIntegerFormat, RGBAIntegerFormat]) {
    for (const type of [IntType, UnsignedIntType]) {
        const actualCase = actual.integers[integers.length];
        if (buildShader) actualCase.shader = shaderTypes(actualCase.shader);
        integers.push(describeIntegerTexture(format, type, buildShader));
    }
}
const expected = {node: describe(node), readOnly: describe(node.toReadOnly()), integers};
if (buildShader) {
    const {vertex, fragment} = actual.graphics;
    actual.graphics = {vertex: graphicsStorageLoad(vertex), fragment: graphicsStorageLoad(fragment)};
    expected.graphics = describeGraphicsTexture();
}
assert.deepEqual(actual, expected);
console.log(`StorageTextureNode parity passed for ${integers.length} integer format combinations${buildShader ? ', their WGSL, and vertex and fragment storage loads' : ''}`);
