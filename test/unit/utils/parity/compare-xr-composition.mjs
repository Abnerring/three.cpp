import assert from 'node:assert/strict';
import {execFileSync} from 'node:child_process';
import {readFileSync} from 'node:fs';
import path from 'node:path';
import {pathToFileURL} from 'node:url';

const [upstream, probe] = process.argv.slice(2);
const lock = JSON.parse(readFileSync(new URL('../../../../upstream.json', import.meta.url)));
assert.equal(execFileSync('git', ['-C', upstream, 'rev-parse', 'HEAD'], {encoding: 'utf8'}).trim(), lock.commit);
const {default: XRManager} = await import(pathToFileURL(path.join(upstream, 'src/renderers/common/XRManager.js')));
const expected = {};
const renderer = {backend: {}, _resetXRState() {}, setPixelRatio() {}, setSize() {},
    _animation: {stop() {}, setAnimationLoop() {}, setContext() {}, start() {}}};
const xr = new XRManager(renderer);
globalThis.XRRigidTransform = class {
    constructor(position, rotation) { this.position = position; this.rotation = rotation; }
};
xr._referenceSpace = {space: 'local'};
xr._glBinding = {
    createQuadLayer(options) { return ['quad', this === xr._glBinding, options]; },
    createCylinderLayer(options) { return ['cylinder', this === xr._glBinding, options]; }
};
for (const type of ['quad', 'cylinder', 'other']) {
    const layer = {type, width: '3', height: 7, radius: 1.5, centralAngle: 2,
        translation: [2, 3, 4], quaternion: [0, 0, 1, 0], pixelwidth: 9, pixelheight: 13};
    if (type === 'cylinder') layer.aspectRatio = 1.75;
    const [method, bound, options] = xr._createXRLayer.call({}, layer);
    expected[type] = [method, bound, Object.keys(options),
        Object.entries(options).map(([key, value]) => key === 'transform'
            ? {position: value.position, rotation: value.rotation} : value === undefined ? '#undefined' : value),
        options.transform.position === layer.translation, options.transform.rotation === layer.quaternion,
        options.space === xr._referenceSpace];
}
xr._session = { removeEventListener() {} };
xr._sessionUsesLayers = true;
for (const stencilBuffer of [false, true]) {
    xr._layers.push({pixelwidth: 5, pixelheight: 3, samples: 4, stencilBuffer,
        xrlayer: {}, renderTarget: {}, material: {}, plane: {material: {}}});
}
xr.addEventListener('sessionend', () => {
    expected.restored = xr._layers.map(layer => {
        const t = layer.renderTarget, d = t.depthTexture, map = layer.material.map;
        return [Object.hasOwn(layer, 'xrlayer'), t.width, t.height, t.samples, t.isXRRenderTarget,
            d.type, d.format, t.stencilBuffer, t.resolveDepthBuffer, t.resolveStencilBuffer,
            t.storeMultisampledColorBuffer, t.storeMultisampledDepthBuffer, t.storeMultisampledStencilBuffer,
            layer.plane.material === layer.material, map === t.texture, map.offset.y, map.repeat.y];
    });
});
xr._onSessionEnd.call({});
const {Quaternion} = await import(pathToFileURL(path.join(upstream, 'src/math/Quaternion.js')));
const {Vector3} = await import(pathToFileURL(path.join(upstream, 'src/math/Vector3.js')));
const trace = [], outputs = [];
const originalContext = {getFlowContextData() { trace.push('flow'); return {tag: 19}; }};
const publicRenderer = {
    samples: 3, toneMapping: 4, outputColorSpace: 'srgb',
    backend: {setXRRenderTargetTextures(t, color, depth) { trace.push(['attach', t.width, color, depth === undefined]); }},
    contextNode: originalContext, target: null,
    getSize(v) { return v.set(40, 20); }, getRenderTarget() { return this.target; },
    setRenderTarget(t) { this.target = t; trace.push(['set', t?.width ?? null]); },
    _setXRLayerSize(w,h) { trace.push(['resize', w,h]); }
};
const layersXR = new XRManager(publicRenderer), position = new Vector3(1, 2, 3), rotation = new Quaternion();
let lastContext;
function rendercall() {
    const c = publicRenderer.contextNode;
    trace.push(['draw', this.type, this.renderTarget === publicRenderer.target, layersXR.isPresenting,
        this.renderTarget.isXRRenderTarget, this.renderTarget._hasExternalTextures,
        c === originalContext, c === lastContext, c.value?.tag ?? null, typeof c.value?.getOutput]);
    lastContext = c;
    if (c !== originalContext) {
        const generated = c.value.getOutput(null, {material: {premultipliedAlpha: this.type === 'quad'}});
        outputs.push([generated.isRenderOutputNode, generated.colorNode, generated._toneMapping,
            generated.outputColorSpace, generated.premultipliedAlpha]);
    }
}
const quad = layersXR.createQuadLayer(8, 4, position, rotation, 12, 8, rendercall);
function describe(plane, layer) {
    return [plane === layer.plane, plane.geometry.type, plane.geometry.parameters, plane.position.toArray(),
        plane.quaternion.toArray(), plane.material.side, plane.material === layer.material,
        layer.renderTarget.isXRRenderTarget, layer.renderTarget.width, layer.samples,
        layer.renderTarget.stencilBuffer ?? '#undefined', layer.material.map === layer.renderTarget.texture,
        layer.material.map.offset.y, layer.material.map.repeat.y, Object.keys(layer)];
}
expected.publicQuad = describe(quad, layersXR._layers[0]);
layersXR.isPresenting = true;
layersXR.renderLayers();
const session = {renderState: {layers: []}, updateRenderState(update) { trace.push(['layers', update.layers === this.renderState.layers]); }};
layersXR._session = session;
layersXR._sessionUsesLayers = true;
layersXR._glBinding = {
    createCylinderLayer(options) { trace.push(['cylinder', Object.hasOwn(options, 'aspectRatio'), options.aspectRatio === undefined]); return {}; },
    getSubImage(xrlayer, frame) { trace.push(['sub', xrlayer.transform.position.toArray(), frame === layersXR._xrFrame]); return {colorTexture: 'color'}; }
};
layersXR._layers[0].xrlayer = {};
const cylinder = layersXR.createCylinderLayer(2, 1.25, 2.5, position, rotation, 20, 10, rendercall, {samples: 0, stencil: true});
expected.publicCylinder = describe(cylinder, layersXR._layers[1]);
layersXR.renderLayers();
expected.trace = trace;
expected.after = [publicRenderer.target, publicRenderer.contextNode === originalContext, layersXR.isPresenting];
expected.outputs = outputs;
layersXR._layers[0].rendercall = () => { throw Error('draw failed'); };
try { layersXR.renderLayers(); } catch (error) {
    expected.failed = [error.message, layersXR.isPresenting, publicRenderer.target === layersXR._layers[0].renderTarget,
        publicRenderer.contextNode === lastContext];
}
if (probe === '--oracle') console.log(JSON.stringify(expected));
else {
    assert.deepEqual(JSON.parse(execFileSync(probe, {encoding: 'utf8'})), expected);
    console.log('XR quad/cylinder creation, two restored targets, layer draws, output nodes and callback failure matched three.js.');
}
