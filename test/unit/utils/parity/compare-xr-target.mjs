import assert from 'node:assert/strict';
import {execFileSync} from 'node:child_process';
import {readFileSync} from 'node:fs';
import path from 'node:path';
import {pathToFileURL} from 'node:url';

const [upstream, probe] = process.argv.slice(2);
const lock = JSON.parse(readFileSync(new URL('../../../../upstream.json', import.meta.url)));
assert.equal(execFileSync('git', ['-C', upstream, 'rev-parse', 'HEAD'], {encoding:'utf8'}).trim(), lock.commit);
const moduleAt = name => import(pathToFileURL(path.join(upstream, 'src', name)));
const {XRRenderTarget} = await moduleAt('renderers/common/XRRenderTarget.js');
const {RenderTarget} = await moduleAt('core/RenderTarget.js');
const {DepthTexture} = await moduleAt('textures/DepthTexture.js');
const {Vector2} = await moduleAt('math/Vector2.js');
const {default: WebGPURenderer} = await moduleAt('renderers/webgpu/WebGPURenderer.js');

const expected = {};
const fields = (object, ...keys) => keys.map(key => object[key] === undefined ? '#undefined' : object[key]);
const flags = target => fields(target, 'isRenderTarget', 'isXRRenderTarget', '_hasExternalTextures',
    '_autoAllocateDepthBuffer', '_isOpaqueFramebuffer');
const destination = new XRRenderTarget();
expected.default = flags(destination);
expected['default size'] = fields(destination, 'width', 'height', 'depth', 'samples');
expected.inheritance = [Object.getPrototypeOf(XRRenderTarget) === RenderTarget, destination instanceof RenderTarget,
    XRRenderTarget.prototype.clone === RenderTarget.prototype.clone, XRRenderTarget.prototype.copy !== RenderTarget.prototype.copy];
const source = new XRRenderTarget(8, 6, {depth:2, count:2, samples:4, multiview:true, depthTexture:new DepthTexture(8,6)});
source._hasExternalTextures = true;
source._autoAllocateDepthBuffer = false;
source._isOpaqueFramebuffer = true;
source.isXRRenderTarget = false;
source.viewport.set(1, 2, 3, 4);
expected['copy return'] = destination.copy(source) === destination;
for (const [key, target] of [['copy', destination], ['clone', source.clone()]]) {
    const attachments = target.textures, original = source.textures;
    expected[key] = {
        flags: flags(target), base: fields(target, 'width', 'height', 'depth', 'samples', 'multiview'),
        viewport: fields(target.viewport, 'x', 'y', 'z', 'w'),
        attachments: [target instanceof XRRenderTarget, attachments.length, attachments !== original,
            attachments[0] !== original[0], attachments[1].image !== original[1].image,
            attachments[1].renderTarget === target, source.depthTexture !== target.depthTexture, target.depthTexture.renderTarget === target]
    };
}
destination.copy(new RenderTarget());
expected['base source'] = flags(destination);

const renderer = new WebGPURenderer({canvas: {width: 8, height: 4, style: {}}});
const canvas = renderer.getCanvasTarget();
renderer.setPixelRatio(2);
renderer.setScissor(3, 1, 5, 4);
renderer.setViewport(1, 1, 2, 2, .25, .75);
const resizes = [];
canvas.addEventListener('resize', () => resizes.push('resize'));
renderer.xr.isPresenting = true;
expected['layer size return'] = renderer._setXRLayerSize(17, 11) === undefined;
expected.canvas = fields(canvas, '_width', '_height', '_pixelRatio');
expected.element = fields(canvas.domElement, 'width', 'height');
expected.viewport = fields(canvas._viewport, 'x', 'y', 'z', 'w', 'minDepth', 'maxDepth');
expected.scissor = fields(canvas._scissor, 'x', 'y', 'z', 'w');
expected.physical = fields(renderer.getDrawingBufferSize(new Vector2()), 'x', 'y');
expected['resize events'] = resizes;
renderer.xr.isPresenting = false;

const cache = renderer._frameBufferTargets, quads = renderer._quadCache;
const canvasBuffer = renderer._getFrameBufferTarget();
const output = new XRRenderTarget(4,3);
output.texture.colorSpace = 'srgb';
renderer.setOutputRenderTarget(output);
const outputBuffer = renderer._getFrameBufferTarget();
renderer.setRenderTarget(output, 2, 4);
const trace = [];
const skipped = {dispose() { trace.push('skipped'); cache.delete(this); }};
const late = {dispose() { trace.push('late'); cache.delete(this); }};
cache.set(skipped, true);
canvasBuffer.addEventListener('dispose', () => {
    trace.push(['canvas attachment', cache.has(canvas)]);
    cache.delete(skipped);
    cache.set(late, true);
});
outputBuffer.addEventListener('dispose', () => trace.push(['output attachment', cache.has(output)]));
quads.set(outputBuffer, {quad: {material: {dispose() {
    trace.push(['quad material', cache.has(output), quads.has(outputBuffer)]);
}}}});
for (const [owner, name] of [[renderer.backend,'setXRTarget'],[renderer,'setOutputRenderTarget'],[renderer,'setRenderTarget']]) {
    const original = owner[name];
    owner[name] = function(...args) {
        trace.push([name, this === owner, args.length === 1 && args[0] === null]);
        return original.apply(this, args);
    };
}
expected['reset return'] = renderer._resetXRState() === undefined;
expected['after reset'] = [renderer.getOutputRenderTarget(), renderer.getRenderTarget(), renderer.getActiveCubeFace(),
    renderer.getActiveMipmapLevel(), cache.size, quads.size];
renderer._resetXRState();
expected['reset order'] = trace;

if (probe === '--oracle') {
    console.log(JSON.stringify(expected));
} else {
    const actual = JSON.parse(execFileSync(probe, [], {encoding: 'utf8'}));
    assert.deepEqual(actual, expected);
    console.log('XR target and renderer reset matched three.js for %d observations.', Object.keys(expected).length);
}
