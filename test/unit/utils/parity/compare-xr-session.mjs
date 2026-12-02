import assert from 'node:assert/strict';
import {execFileSync} from 'node:child_process';
import {readFileSync} from 'node:fs';
import path from 'node:path';
import {pathToFileURL} from 'node:url';

const [upstream, probe] = process.argv.slice(2);
const lock = JSON.parse(readFileSync(new URL('../../../../upstream.json', import.meta.url)));
assert.equal(execFileSync('git', ['-C', upstream, 'rev-parse', 'HEAD'], {encoding:'utf8'}).trim(), lock.commit);
const {default: XRManager} = await import(pathToFileURL(path.join(upstream, 'src/renderers/common/XRManager.js')));
const steps = [
    {name:'uninitialized null', mode:'null', init:true},
    {name:'init rejected', mode:'gpu', init:true, reject:'init'},
    {name:'missing webgpu feature', mode:'gpu', features:[]},
    {name:'webgpu', mode:'gpu', init:true},
    {name:'webgpu reference rejected', mode:'gpu', reject:'reference'},
    {name:'base with stencil', mode:'base', stencil:true},
    {name:'compatibility rejected', mode:'base', reject:'compat'},
    {name:'base reference rejected', mode:'base', reject:'reference'},
    {name:'projection with multiview', mode:'projection', init:true, multiview:true, stencil:true},
    {name:'projection ignores depth', mode:'projection', ignoreDepth:true, samples:0},
    {name:'projection without depth', mode:'projection', noDepth:true},
    {name:'projection with composition layers', mode:'projection', features:['layers'], layers:true},
    {name:'layer creation throws', mode:'projection', features:['layers'], layers:true, fail:'createCylinderLayer'},
    {name:'null during active session', mode:'base', clear:true},
    {name:'provider throws on start', mode:'gpu', fail:'start'},
    {name:'provider throws during end', mode:'base', fail:'_resetXRState'}
];
const fields = (obj, keys) => keys.map(key => obj[key] === undefined ? '#undefined' : obj[key]);
const targetKeys = ['isXRRenderTarget','width','height','depth','samples','multiview','_hasExternalTextures',
    '_isOpaqueFramebuffer','depthBuffer','stencilBuffer','resolveDepthBuffer','resolveStencilBuffer',
    'storeMultisampledColorBuffer','storeMultisampledDepthBuffer','storeMultisampledStencilBuffer'];
const tick = () => new Promise(resolve => setImmediate(resolve));
async function run(s) {
    const trace = [], stages = [], listeners = {}, failure = {}, space = {}, device = {}, originalContext = {};
    const originalLoop = () => {}, gl = {RGBA8:32856, DEPTH_COMPONENT24:33190, DEPTH24_STENCIL8:35056};
    const gates = Object.fromEntries(['init','compat','reference'].map(name => [name, Promise.withResolvers()]));
    const gpu = s.mode === 'gpu', samples = s.samples ?? 4;
    const projection = {id:'projection', textureWidth:40, textureHeight:22, ignoreDepthValues:s.ignoreDepth ?? false};
    const base = {id:'base', framebufferWidth:53, framebufferHeight:19};
    let xr, settled = 'pending', context = originalContext, loop = originalLoop;
    const log = (name, ...values) => {
        trace.push([name, ...values]);
        if (s.fail === name) throw failure;
    };
    const session = {
        enabledFeatures:s.features ?? (gpu ? ['webgpu'] : []),
        addEventListener(name, fn) { log('add', name, typeof fn === 'function'); listeners[name] = fn; },
        removeEventListener(name, fn) { log('remove', name, fn === listeners[name]); delete listeners[name]; },
        updateRenderState(state) { log('renderState', state.layers?.map(layer => layer.id) ?? state.baseLayer.id); },
        requestReferenceSpace(type) { log('reference', type); return gates.reference.promise; }
    };
    const binding = {
        getPreferredColorFormat() { log('preferred'); return 'bgra8unorm'; },
        createProjectionLayer(opts) {
            log('projection', fields(opts, ['colorFormat','depthFormat','scaleFactor','clearOnAccess','textureType']));
            return projection;
        }
    };
    for (const key of ['createQuadLayer','createCylinderLayer']) binding[key] = function(opts) {
        log(key, fields(opts, ['width','height','radius','centralAngle','aspectRatio','viewPixelWidth','viewPixelHeight','clearOnAccess']),
            opts.space === space, opts.transform.id);
        return {id:key};
    };
    globalThis.XRGPUBinding = class { constructor(a, b) { log('gpuBinding', a === session, b === device); return binding; } };
    delete globalThis.XRWebGLBinding;
    if (s.mode === 'projection') {
        globalThis.XRWebGLBinding = class { constructor(a, b) { log('glBinding', a === session, b === gl); return binding; } };
        XRWebGLBinding.prototype.createProjectionLayer = binding.createProjectionLayer;
    }
    globalThis.XRWebGLLayer = class { constructor(a, b, opts) {
        log('base', a === session, b === gl, fields(opts, ['antialias','alpha','depth','stencil','framebufferScaleFactor']));
        return base;
    } };
    globalThis.XRRigidTransform = class { constructor(pos, rot) { log('transform', pos.id, rot.id); this.id = pos.id; } };
    const animation = {
        getAnimationLoop() { log('getLoop'); return loop; },
        getContext() { log('getCtx'); return context; },
        setAnimationLoop(value) { log('setLoop', value === originalLoop, value === xr._onAnimationFrame); loop = value; },
        setContext(value) { log('setCtx', value === originalContext, value === session); context = value; },
        start() { log('start', xr.isPresenting); },
        stop() { log('stop', xr.isPresenting); }
    };
    gl.getContextAttributes = () => { log('attributes'); return {antialias: samples > 0}; };
    const backend = {
        device, isWebGPUBackend:gpu,
        makeXRCompatible() { log('compat'); return gates.compat.promise; },
        has(t) { log('has', t === xr._xrRenderTarget.texture); return true; },
        destroyTexture(t) { log('destroy', t === xr._xrRenderTarget.texture); },
        delete(t) { log('delete', t === xr._xrRenderTarget); }
    };
    const renderer = {
        initialized:!s.init, _animation:animation, backend, outputColorSpace:'srgb', depth:!s.noDepth, stencil:!!s.stencil,
        samples, currentSamples:samples, _renderContexts:{dispose() {log('contexts.dispose');}},
        init() { log('init'); return gates.init.promise; },
        getContext() { log('getContext'); return gl; },
        getPixelRatio() { log('getRatio'); return 1.25; },
        getSize(target) { log('getSize'); return target.set(73,37); },
        hasFeature(feature) { log('hasFeature', feature); return true; }
    };
    for (const key of ['setPixelRatio','setSize','_setXRLayerSize','_resetXRState']) renderer[key] = (...args) => log(key, ...args);
    xr = new XRManager(renderer, !!s.multiview);
    xr.setFramebufferScaleFactor(0.75);
    xr.setReferenceSpaceType('bounded-floor');
    for (const key of ['sessionstart','sessionend']) xr.addEventListener(key, e =>
        log(e.type, xr.isPresenting, e.target === xr, context === session, loop === originalLoop));
    if (s.layers) for (const type of ['quad','cylinder']) {
        const material = {};
        xr._layers.push({type, translation:{id:type}, quaternion:{id:'rotation'}, width:12, height:4,
            radius:3, centralAngle:1.5, aspectRatio:2, pixelwidth:32, pixelheight:16, samples:2,
            stencilBuffer:type === 'cylinder', material, plane:{material}});
    }
    function state(stage) {
        const t = xr._xrRenderTarget;
        stages.push([stage, trace.length, settled, xr.isPresenting, xr.getSession() === session, xr._gl === gl,
            xr.getBaseLayer()?.id ?? null, xr.getReferenceSpace() === space, xr.useMultiview(), Object.keys(listeners).length,
            t ? [fields(t,targetKeys), fields(t.texture,['isArrayTexture','format','type','minFilter','magFilter']),
                t.depthTexture ? fields(t.depthTexture,['format','type']) : null] : null,
            xr._layers.map(l => [l.plane.material === l.material, fields(l.plane.material,['side','blending','blendEquation','blendSrc','blendDst']),
                l.xrlayer?.id ?? null, l.renderTarget ? fields(l.renderTarget,targetKeys) : null,
                l.material.map?.offset.y ?? null, l.material.map?.repeat.y ?? null])]);
    }
    const promise = xr.setSession(s.mode === 'null' ? null : session);
    assert.ok(promise instanceof Promise);
    promise.then(value => { settled = value === undefined ? 'fulfilled' : 'unexpected result'; },
        error => { settled = error === failure ? 'provider failure' : [error.name, error.message]; });
    state('returned');
    for (const name of ['init','compat','reference']) {
        if (s.reject === name) gates[name].reject(failure);
        else gates[name].resolve(name === 'reference' ? space : undefined);
        await tick();
        state(name);
    }
    if (xr.isPresenting) {
        if (s.clear) {
            await xr.setSession(null);
            state('set null');
        } else {
            const source = {};
            const ray = xr.getController(0);
            ray.addEventListener('disconnected', e => log('disconnect', e.data === source, xr._controllerInputSources[0] === null));
            listeners.inputsourceschange({added:[source], removed:[]});
            const camera = {updateProjectionMatrix() {log('restoreCamera', this.fov, this.zoom);}};
            xr._currentCameraSettings = {camera, fov:63, zoom:1.7};
            xr._xrRenderTarget.addEventListener('dispose', () => log('target.dispose'));
            try { listeners.end(); } catch (e) { if (e !== failure) throw e; log('end failed'); }
            state('ended');
        }
    }
    return {trace, stages};
}
const expected = [];
for (const step of steps) expected.push(await run(step));
const actual = JSON.parse(execFileSync(probe, [], {input:JSON.stringify(steps), encoding:'utf8'}));
assert.equal(actual.length, expected.length);
for (const [i, result] of expected.entries()) {
    assert.deepEqual(actual[i].trace, result.trace, steps[i].name + ' provider calls');
    assert.deepEqual(actual[i].stages, result.stages, steps[i].name + ' session state at async boundaries');
}
console.log('XR session lifecycle matched three.js for %d scenarios, %d provider/event calls and %d state snapshots.',
    steps.length, expected.reduce((n,r) => n + r.trace.length, 0), expected.reduce((n,r) => n + r.stages.length, 0));
