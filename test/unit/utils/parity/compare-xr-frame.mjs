import assert from 'node:assert/strict';
import {execFileSync} from 'node:child_process';
import {readFileSync} from 'node:fs';
import path from 'node:path';
import {pathToFileURL} from 'node:url';

const [upstream, probe] = process.argv.slice(2);
const lock = JSON.parse(readFileSync(new URL('../../../../upstream.json', import.meta.url)));
assert.equal(execFileSync('git', ['-C', upstream, 'rev-parse', 'HEAD'], {encoding: 'utf8'}).trim(), lock.commit);
const {default: Renderer} = await import(pathToFileURL(path.join(upstream, 'src/renderers/webgpu/WebGPURenderer.js')));
const renderer = new Renderer({canvas: {width: 8, height: 8}});
const xr = renderer.xr, camera = xr.getCamera(), output = {samples: 7, depthBuffer: false};
const identity = [1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1];
const ids = ['L', 'R', 'T'];
const views = ids.map((id, i) => {
    const matrix = [...identity];
    matrix[0] = -2; matrix[5] = -4; matrix[10] = 8;
    matrix.splice(12, 3, i + 1, -i - 2, i + 3);
    const projectionMatrix = [...identity];
    projectionMatrix[0] = 2 ** (i + 1); projectionMatrix[5] = 4; projectionMatrix[10] = -2;
    return {id, transform: {matrix}, projectionMatrix, viewport: {x: 8*i, y: i, width: 16+i, height: 8-i},
        descriptor: i === 1 ? null : {eye: id}};
});
const steps = [
    {name:'undefined frame', absent:true},
    {name:'null pose', planes:true},
    {name:'base stereo', mode:'base', eyes:[0,1], planes:true},
    {name:'same count reversed views', mode:'base', eyes:[1,0], reverseCameras:true},
    {name:'three views', mode:'base', eyes:[0,1,2]},
    {name:'mono', mode:'base', eyes:[2]},
    {name:'layers skip depth', mode:'layers', eyes:[1,0], ignoreDepth:true},
    {name:'layers with multiview depth', mode:'layers', eyes:[0,1], ignoreDepth:true, multiview:true},
    {name:'layers use depth', mode:'layers', eyes:[1], ignoreDepth:false},
    {name:'direct empty GPU data', mode:'gpu', eyes:[], direct:true},
    {name:'direct GPU mixed descriptors and colors', mode:'gpu', eyes:[1,2,0], direct:true, nullFirst:true},
    {name:'GPU first color used across output views', mode:'gpu', eyes:[0,1,2], planes:true},
    {name:'GPU views return identical color', mode:'gpu', eyes:[1,0], sharedColor:true},
    {name:'GPU intermediate target', mode:'gpu', eyes:[2,0], intermediate:true},
    {name:'GPU empty pose views', mode:'gpu', eyes:[]},
    {name:'GPU no color', mode:'gpu', eyes:[0,1], noColor:true},
    {name:'second GL subimage throws', mode:'layers', eyes:[2,1], fail:'sub:R'},
    {name:'missing frame retains previous frame', absent:true},
    {name:'viewer throws before assignment', fail:'viewer'},
    {name:'controller throws before callback', fail:'control2', planes:true},
    {name:'callback throws before planes', fail:'loop', planes:true},
    {name:'planes listener throws', fail:'planes', planes:true},
    {name:'planes without an animation callback', planes:true, noLoop:true},
    {name:'next successful frame', mode:'base', eyes:[0], planes:true},
];
const expected = [], trace = [], reference = {}, framebufferTarget = {}, failure = {};
let current, frame, frameNumber;
const resources = Object.fromEntries(['fb', 'shared', ...ids.flatMap(id=>['color'+id,'depth'+id])].map(id=>[id,{id}]));
const activeFrame = () => xr.getFrame()?.number ?? null;
const selected = () => current.eyes?.map(i => views[i]) ?? [];
const cameraList = () => camera.cameras.map(eye => xr._cameras.indexOf(eye));
function log(name, ...args) {
    trace.push([name, ...args]);
    if (current.fail === name) throw failure;
}
const projection = {}, base = {framebuffer: resources.fb, getViewport(view) {
    log('viewport', this === base, view.id); return view.viewport;
}};
function binding(api) {
    const host = {getViewSubImage(layer, view) {
        log('sub:'+view.id, api, this === host, layer === projection);
        const sub = {viewport:view.viewport, depthStencilTexture:resources['depth'+view.id],
            colorTexture: current.noColor || (current.nullFirst && view === selected()[0]) ? null :
                resources[current.sharedColor ? 'shared' : 'color'+view.id]};
        if (view.descriptor) sub.getViewDescriptor = function () {
            log('descriptor', this === sub, view.id); return view.descriptor;
        };
        return sub;
    }};
    return host;
}
const backend = {
    setXRTarget(fb) { log('framebuffer', this === backend, fb === resources.fb); },
    setXRRenderTargetTextures(target, color, extra) {
        const details = Array.isArray(extra) ? extra.map(d=>views.find(v=>v.descriptor === d)?.id) : extra?.id ?? '#undefined';
        log('textures', this === backend, target === output, color?.id ?? null, details, cameraList());
    }
};
renderer.backend = backend;
renderer._samples = 4;
renderer._getFrameBufferTarget = function() {
    log('frameBufferTarget', this === renderer, this.getOutputRenderTarget() === output);
    return current.intermediate ? framebufferTarget : null;
};
xr.foveateBoundTexture = function(target) {
    log('foveate', this === xr, target === framebufferTarget, target === null, output.samples, output.depthBuffer);
};
xr.setReferenceSpace(reference);
xr._xrRenderTarget = output;
xr._glBinding = binding('gl');
xr._webgpuBinding = binding('gpu');
xr._session = {enabledFeatures:['webgpu']};
const source = {};
for (const i of [0,1,2]) {
    const controller = xr._getController(i);
    controller.update = function(input, providerFrame, ref) {
        log('control'+i, this === controller, input === source, input === undefined, providerFrame === frame, ref === reference, activeFrame());
    };
}
xr._controllerInputSources[0] = source;
xr._controllerInputSources[1] = null;
const loop = function(time, providerFrame) {
    log('loop', this === xr, time, providerFrame === frame, activeFrame(), cameraList());
};
xr.addEventListener('planesdetected', function(event) {
    log('planes', this === xr, event.target === xr, event.data === frame, activeFrame());
});
function eyeState(eye) {
    return [eye.isPerspectiveCamera, eye.matrixWorldAutoUpdate, eye.layers.mask, eye.viewport.toArray(),
        eye.matrix.toArray(), eye.position.toArray(), eye.quaternion.toArray(), eye.scale.toArray(),
        eye.projectionMatrix.toArray(), eye.projectionMatrixInverse.toArray()];
}
for (const [i, step] of steps.entries()) {
    current = step; frameNumber = i + 1;
    xr._currentAnimationLoop = step.noLoop ? null : loop;
    backend.isWebGPUBackend = step.mode === 'gpu';
    xr._glBaseLayer = step.mode === 'base' ? base : null;
    xr._glProjLayer = projection;
    xr._supportsLayers = step.mode === 'layers';
    xr._useMultiview = step.multiview ?? false;
    projection.ignoreDepthValues = step.ignoreDepth ?? false;
    if (step.reverseCameras) camera.cameras.reverse();
    frame = {number:frameNumber, detectedPlanes:step.planes, getViewerPose(ref) {
        log('viewer', this === frame, ref === reference, activeFrame());
        return step.eyes ? {views:selected()} : null;
    }};
    let outcome;
    try {
        if (step.direct) {
            const data = xr._getWebGPUViewData(selected());
            outcome = [data.colorTexture?.id ?? null, data.viewports.map(v=>views.find(eye=>eye.viewport===v)?.id),
                data.viewDescriptors.map(d=>views.find(eye=>eye.descriptor===d)?.id)];
        } else {
            const result = xr._onAnimationFrame.call(null, frameNumber+0.25, step.absent ? undefined : frame);
            outcome = [result === undefined];
        }
    } catch (err) { if (err !== failure) throw err; outcome = ['threw']; }
    expected.push([step.name, outcome, trace.splice(0), activeFrame(), xr._cameras[0]===xr._cameraL,
        xr._cameras[1]===xr._cameraR, cameraList(), camera.matrix.toArray(), camera.position.toArray(),
        camera.quaternion.toArray(), camera.scale.toArray(), xr._cameras.map(eyeState), output.samples, output.depthBuffer]);
}
const actual = JSON.parse(execFileSync(probe, [], {input:JSON.stringify({views, steps}), encoding:'utf8'}));
assert.equal(actual.length, expected.length);
for (const [i, row] of expected.entries()) assert.deepEqual(actual[i], JSON.parse(JSON.stringify(row)), row[0]);
console.log('XR frame and WebGPU view data matched three.js for %d scenarios.', expected.length);
