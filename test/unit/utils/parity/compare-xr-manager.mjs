import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import path from 'node:path';
import { pathToFileURL } from 'node:url';

const [upstream, probe] = process.argv.slice(2);
const lock = JSON.parse(readFileSync(new URL('../../../../upstream.json', import.meta.url)));
assert.equal(execFileSync('git', ['-C', upstream, 'rev-parse', 'HEAD'], {encoding: 'utf8'}).trim(), lock.commit);
const {default: WebGPURenderer} = await import(pathToFileURL(path.join(upstream, 'src/renderers/webgpu/WebGPURenderer.js')));
const renderer = new WebGPURenderer({canvas: {width: 8, height: 8}});
const another = new WebGPURenderer({canvas: {width: 8, height: 8}, multiview: true});
const xr = renderer.xr;
const expected = {};
const record = (name, value) => { expected[name] = value === undefined ? '#undefined' : value; };

for (const key of ['enabled', 'isPresenting', 'cameraAutoUpdate', '_currentDepthNear', '_currentDepthFar',
    '_xrRenderTarget', '_sessionUsesLayers', '_supportsGlBinding', '_supportsWebGPUBinding', '_gl',
    '_currentAnimationContext', '_currentAnimationLoop', '_currentPixelRatio', '_currentCameraSettings',
    '_referenceSpace', '_customReferenceSpace', '_session', '_glBaseLayer', '_glBinding', '_webgpuBinding',
    '_glProjLayer', '_xrFrame', '_supportsLayers', '_useMultiviewIfPossible', '_useMultiview']) record(key, xr[key]);

for (const name of ['getFoveation', 'getFramebufferScaleFactor', 'getReferenceSpaceType', 'getReferenceSpace',
    'getSession', 'getFrame', 'getBaseLayer', 'getBinding', 'getWebGPUBinding', 'getEnvironmentBlendMode', 'useMultiview']) {
    record(name, xr[name]());
}
for (const key of ['_controllers', '_controllerInputSources', '_layers']) record(key, [Array.isArray(xr[key]), xr[key].length]);
record('size', [xr._currentSize.isVector2, xr._currentSize.x, xr._currentSize.y]);

record('requested multiview', [another.xr._useMultiviewIfPossible, another.xr.useMultiview()]);
const camera = xr.getCamera(), left = xr._cameraL, right = xr._cameraR;
record('identity', [renderer.xr === xr, xr._renderer === renderer, another.xr !== xr,
    camera === xr.getCamera(), camera === xr._cameraXR, camera !== another.xr.getCamera()]);
record('array camera', [camera.isArrayCamera, camera.isMultiViewCamera, camera.matrixWorldAutoUpdate,
    Array.isArray(camera.cameras), camera.cameras.length, camera.cameras !== xr._cameras]);
record('eye identities', [left !== right, xr._cameras.length, xr._cameras[0] === left, xr._cameras[1] === right,
    left.viewport !== right.viewport]);
for (const [name, eye] of [['left', left], ['right', right]]) {
    const v = eye.viewport;
    record(name, [eye.isPerspectiveCamera, eye.type, eye.matrixWorldAutoUpdate, eye.near, eye.far, eye.fov,
        eye.layers.mask, v.isVector4, v.x, v.y, v.z, v.w]);
}

xr.enabled = true;
xr.cameraAutoUpdate = false;
record('config setters', [xr.setFoveation(1.25), xr.setFramebufferScaleFactor(0.625),
    xr.setReferenceSpaceType('bounded-floor')].map(value => value === undefined));
record('config', [xr.enabled, xr.cameraAutoUpdate, xr.isPresenting, xr.getFoveation(), xr.getFramebufferScaleFactor(), xr.getReferenceSpaceType()]);
record('other config', [another.xr.enabled, another.xr.cameraAutoUpdate, another.xr.getFoveation(),
    another.xr.getFramebufferScaleFactor(), another.xr.getReferenceSpaceType()]);
const space = {}, replacement = {};
record('set space', xr.setReferenceSpace(space));
record('custom space', xr.getReferenceSpace() === space);
xr.setReferenceSpace(replacement);
record('replaced space', xr.getReferenceSpace() === replacement);
xr.setReferenceSpace(false);
record('falsy space', xr.getReferenceSpace());
xr.setReferenceSpace(null);
record('cleared space', xr.getReferenceSpace());

record('updateCamera(null)', xr.updateCamera(null));
record('after update', [xr.getCamera() === camera, camera.cameras.length, camera.near, camera.far, renderer._initialized]);

const event = {type: 'probe'}, calls = [];
function listener(received) { calls.push([this === xr, received === event, received.target === xr]); }
record('before listening', xr.hasEventListener('probe', listener));
xr.addEventListener('probe', listener);
xr.addEventListener('probe', listener);
record('listening', xr.hasEventListener('probe', listener));
record('dispatch', xr.dispatchEvent(event));
record('target after dispatch', event.target);
xr.removeEventListener('probe', listener);
xr.dispatchEvent(event);
record('after removal', xr.hasEventListener('probe', listener));
record('event calls', calls);
record('dispose without session', xr._disposeWebGPUSession());

const {getConsoleFunction, setConsoleFunction} = await import(pathToFileURL(path.join(upstream, 'src/utils.js')));
const trace = [];
const target = {label: 'target', isPostProcessingRenderTarget: true, texture: {label: 'texture'}};
const textureData = {}, backend = {}, state = {}, textures = {}, binding = {};
function observe(owner, method) {
    owner[method] = function (...args) {
        trace.push([method, this === owner, ...args.map(value => value?.label ?? value)]);
        if (this.fail) throw new TypeError('provider failure');
        return this.result;
    };
}
for (const [owner, method] of [[backend, 'get'], [textures, 'updateRenderTarget'], [state, 'bindTexture'],
    [state, 'unbindTexture'], [binding, 'foveateBoundTexture']]) observe(owner, method);
backend.result = textureData;
renderer._textures = textures;
function attempt(name, input = target) {
    const value = xr.foveateBoundTexture(input);
    trace.push([name, value === undefined, input?._xrFoveationTextureGPU?.label ?? null]);
}
attempt('null target', null);
attempt('ordinary target', {});
attempt('no presentation');
xr.isPresenting = true;
attempt('no projection');
xr._glProjLayer = {};
renderer.backend = backend;
attempt('non-WebGL backend');
backend.isWebGLBackend = true;
backend.state = null;
attempt('no state');
backend.state = state;
attempt('no output');
renderer.setOutputRenderTarget({});
attempt('ordinary output');
renderer.setOutputRenderTarget({isXRRenderTarget: true});
attempt('no binding');
xr._glBinding = {};
attempt('no binding method');
xr._glBinding = binding;
attempt('no texture');
textureData.textureGPU = {label: 'gpu-A'};
attempt('no texture type');
textureData.glTextureType = 3553;
attempt('first texture');
attempt('cached texture');
textureData.textureGPU = {label: 'gpu-B'};
attempt('replaced texture');
const oldConsole = getConsoleFunction();
try {
    setConsoleFunction((...args) => trace.push(args));
    binding.fail = true;
    textureData.textureGPU = {label: 'gpu-C'};
    attempt('failure');
    attempt('cached after failure');
    textureData.textureGPU = {label: 'gpu-D'};
    attempt('repeated failure');
} finally {
    setConsoleFunction(oldConsole);
}
record('foveation calls', trace);

function controllerEvents(xr) {
    const trace = [], sources = xr._controllerInputSources;
    const a = {label: 'A'}, b = {label: 'B'}, c = {label: 'C'};
    const space = {label: 'space'}, frame = {label: 'frame'};
    const changeCallback = xr._onInputSourcesChange, sessionEvent = xr._onSessionEvent;
    function change(added, removed) {
        changeCallback.call(null, {added, removed});
        trace.push(['slots', sources.map(source => source?.label ?? null)]);
    }
    change([a], []);
    for (let slot = 0; slot < 2; ++slot) {
        const ray = xr.getController(slot);
        function listener(event) {
            trace.push([slot, event.type, event.data.label, sources.indexOf(event.data), this === ray]);
        }
        for (const type of ['connected', 'disconnected', 'selectend']) ray.addEventListener(type, listener);
    }
    change([a, b, c, a], []);
    change([b], [c]);
    change([c], [a, a]);
    const event = {inputSource: a, frame, type: 'select'};
    sessionEvent.call(null, event);
    xr.setReferenceSpace(space);
    const controller = xr._getController(0);
    controller.update = function(source, currentFrame, referenceSpace) {
        trace.push(['update', this === controller, source === c, currentFrame === frame, referenceSpace === space]);
        event.type = 'selectend';
    };
    event.inputSource = c;
    sessionEvent.call(null, event);
    change([], [b, c]);
    return trace;
}
record('input source events', controllerEvents(another.xr));

const actual = JSON.parse(execFileSync(probe, [], {encoding: 'utf8'}));
assert.deepEqual(actual, expected);
console.log('XRManager before session matched three.js for %d observations.', Object.keys(expected).length);
