import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { pathToFileURL } from 'node:url';

const [root, probe] = process.argv.slice(2);
const upstream = JSON.parse(fs.readFileSync(new URL('../../../../upstream.json', import.meta.url)));
const env = { ...process.env };
delete env.GIT_CONFIG_COUNT;
const git = args => execFileSync('git', ['-C', root, ...args], { encoding: 'utf8', env }).trim();
assert.equal(git(['rev-parse', 'HEAD']), upstream.commit);
assert.equal(git(['status', '--porcelain', '--untracked-files=no', '--', 'src', 'examples/jsm']), '');

const threeUrl = pathToFileURL(path.resolve(root, 'build/three.module.js')).href;
const THREE = await import(threeUrl);
const urls = new Map();
function moduleUrl(file) {
    if (urls.has(file)) return urls.get(file);
    const source = fs.readFileSync(file, 'utf8').replace(/\bfrom (['"])([^'"]+)\1/g, (match, _, specifier) => {
        if (specifier === 'three') return 'from ' + JSON.stringify(threeUrl);
        if (!specifier.startsWith('.')) return match;
        return 'from ' + JSON.stringify(moduleUrl(path.resolve(path.dirname(file), specifier)));
    });
    const url = 'data:text/javascript;base64,' + Buffer.from(source).toString('base64');
    urls.set(file, url);
    return url;
}
const load = async name => (await import(moduleUrl(path.resolve(root, 'examples/jsm/postprocessing', name + '.js'))))[name];
const [OutputPass, ClearPass, TexturePass, SavePass, FXAAPass, FilmPass, DotScreenPass] = await Promise.all(
    ['OutputPass', 'ClearPass', 'TexturePass', 'SavePass', 'FXAAPass', 'FilmPass', 'DotScreenPass'].map(load)
);
const [BloomPass, AfterimagePass, HalftonePass, RenderTransitionPass] = await Promise.all(
    ['BloomPass', 'AfterimagePass', 'HalftonePass', 'RenderTransitionPass'].map(load)
);

const LUTPass = await load('LUTPass');

const rows = [];
const write = new THREE.WebGLRenderTarget(2, 3);
const read = new THREE.WebGLRenderTarget(16, 8);
write.texture.name = 'write';
read.texture.name = 'read';
const rgba = color => [color.r, color.g, color.b];
const renderer = {
    label: '', autoClear: true, autoClearColor: true, autoClearDepth: false, autoClearStencil: true,
    outputColorSpace: THREE.SRGBColorSpace, toneMapping: THREE.NoToneMapping, toneMappingExposure: 1,
    clearColor: new THREE.Color(0.25, 0.5, 0.75), clearAlpha: 0.75,
    getClearColor(target) { rows.push([this.label, 'get color']); return target.copy(this.clearColor); },
    getClearAlpha() { rows.push([this.label, 'get alpha']); return this.clearAlpha; },
    setClearColor(color, alpha = 1) {
        this.clearColor.set(color);
        this.clearAlpha = alpha;
        rows.push([this.label, 'set color', rgba(this.clearColor), alpha]);
    },
    setRenderTarget(target) { rows.push([this.label, 'target', target?.texture.name ?? null]); },
    clear(...args) { rows.push([this.label, 'clear', this.autoClear, ...args]); },
    render(mesh) {
        const material = mesh.material;
        rows.push([this.label, 'draw', this.autoClear, !!material.isRawShaderMaterial,
            material.transparent, material.uniforms.tDiffuse.value.name]);
    }
};

function trackDispose(pass, name, target) {
    target?.addEventListener('dispose', () => rows.push([name, 'dispose target']));
    pass.material.addEventListener('dispose', () => rows.push([name, 'dispose material']));
    const quad = pass._fsQuad;
    const original = quad.dispose;
    quad.dispose = function () { rows.push([name, 'dispose quad']); return original.call(this); };
    pass.dispose();
}

renderer.label = 'output';
const output = new OutputPass();
const secondOutput = new OutputPass();
rows.push(['output', 'initial', output.isPass, output.isOutputPass, output.needsSwap,
    output.uniforms === output.material.uniforms, output.uniforms !== secondOutput.uniforms]);
output.clear = true;
function outputState() {
    output.render(renderer, write, read);
    rows.push(['output', 'state', Object.keys(output.material.defines), output.material.version,
        output.uniforms.toneMappingExposure.value]);
}
outputState();
renderer.toneMappingExposure = 0.25;
outputState();
output.renderToScreen = true;
renderer.outputColorSpace = THREE.LinearSRGBColorSpace;
for (const mode of [THREE.LinearToneMapping, THREE.ReinhardToneMapping, THREE.CineonToneMapping,
    THREE.ACESFilmicToneMapping, THREE.AgXToneMapping, THREE.NeutralToneMapping, THREE.CustomToneMapping,
    THREE.NoToneMapping]) {
    renderer.toneMapping = mode;
    outputState();
}
trackDispose(output, 'output');

renderer.label = 'clear';
const clear = new ClearPass();
rows.push(['clear', 'initial', clear.needsSwap, clear.clearColor, clear.clearAlpha]);
clear.render(renderer, write, read);
clear.clearColor = new THREE.Color(0.5, 0.25, 0.125);
clear.clearAlpha = 0.5;
clear.renderToScreen = true;
clear.render(renderer, write, read);

renderer.label = 'texture';
const texture = new TexturePass(read.texture, 0.5);
rows.push(['texture', 'initial', texture.needsSwap, texture.material.depthTest, texture.material.depthWrite,
    texture.material.premultipliedAlpha]);
texture.clear = true;
texture.render(renderer, write, read);
texture.opacity = 1;
texture.renderToScreen = true;
texture.render(renderer, write, read);
rows.push(['texture', 'state', texture.uniforms.opacity.value, renderer.autoClear]);
trackDispose(texture, 'texture');

renderer.label = 'save';
const save = new SavePass();
const supplied = new SavePass(write);
rows.push(['save', 'initial', save.needsSwap, save.renderTarget.texture.type, save.renderTarget.depthBuffer,
    save.material.blending, supplied.renderTarget === write]);
save.setSize(12, 6);
rows.push(['save', 'size', save.renderTarget.width, save.renderTarget.height]);
save.clear = true;
save.render(renderer, write, read);
trackDispose(save, 'save', save.renderTarget);

renderer.label = 'fxaa';
const fxaa = new FXAAPass();
fxaa.setSize(32, 8);
rows.push(['fxaa', 'state', fxaa.uniforms.resolution.value.x, fxaa.uniforms.resolution.value.y]);
fxaa.render(renderer, write, read);
trackDispose(fxaa, 'fxaa');

renderer.label = 'film';
const film = new FilmPass(0.25, true);
film.clear = true;
film.render(renderer, write, read, 0.25);
film.renderToScreen = true;
film.render(renderer, write, read, 0.5);
rows.push(['film', 'state', film.uniforms.intensity.value, film.uniforms.grayscale.value, film.uniforms.time.value]);
trackDispose(film, 'film');

renderer.label = 'dot';
const dot = new DotScreenPass(new THREE.Vector2(0.25, 0.5), 1, 2);
dot.clear = true;
dot.render(renderer, write, read);
rows.push(['dot', 'state', dot.uniforms.center.value.x, dot.uniforms.center.value.y, dot.uniforms.angle.value,
    dot.uniforms.scale.value, dot.uniforms.tSize.value.x, dot.uniforms.tSize.value.y]);
trackDispose(dot, 'dot');

const track = (resource, label) => resource.addEventListener('dispose', () => rows.push([renderer.label, 'dispose', label]));
const vector = value => [value.x, value.y];
const name = target => target.texture.name;
renderer.state = { buffers: { stencil: { setTest(on) { rows.push([renderer.label, 'stencil', on]); } } } };
renderer.label = 'bloom';
const bloom = new BloomPass(0.5, 7, 1);
bloom.setSize(12, 6);
rows.push(['bloom', 'state', bloom.needsSwap, bloom.combineUniforms.strength.value,
    bloom.convolutionUniforms.cKernel.value.map(x => Math.round(x * 1e9)),
    bloom.materialConvolution.defines.KERNEL_SIZE_FLOAT, bloom.materialConvolution.defines.KERNEL_SIZE_INT,
    bloom._renderTargetX.width, bloom._renderTargetY.height, bloom._renderTargetX.texture.type]);
renderer.render = mesh => {
    const m = mesh.material;
    rows.push(['bloom', 'draw', m.name, m.uniforms.tDiffuse.value.name,
        m.uniforms.uImageIncrement ? vector(m.uniforms.uImageIncrement.value) : null]);
};
bloom.render(renderer, write, read, 0.25, true);
for (const [resource, label] of [[bloom._renderTargetX, 'x'], [bloom._renderTargetY, 'y'],
    [bloom.materialCombine, 'combine'], [bloom.materialConvolution, 'convolution']]) track(resource, label);
bloom.dispose();

renderer.label = 'afterimage';
globalThis.window = { innerWidth: 60, innerHeight: 40 };
const afterimage = new AfterimagePass(0.5);
const originalOld = afterimage._textureOld, originalComp = afterimage._textureComp;
originalOld.texture.name = 'old';
originalComp.texture.name = 'comp';
rows.push(['afterimage', 'initial', afterimage.damp, originalOld.width, originalOld.height,
    originalOld.texture.magFilter, originalComp.texture.type, originalComp.depthBuffer]);
afterimage.damp = 0.75;
afterimage.setSize(12, 6);
renderer.render = mesh => {
    const { tOld, tNew, tDiffuse } = mesh.material.uniforms;
    rows.push(tOld ? ['afterimage', 'compose', tOld.value.name, tNew.value.name] : ['afterimage', 'copy', tDiffuse.value.name]);
};
afterimage.clear = true;
afterimage.render(renderer, write, read);
rows.push(['afterimage', 'swapped', afterimage._textureOld === originalComp, afterimage._textureComp === originalOld]);
afterimage.renderToScreen = true;
afterimage.render(renderer, write, read);
rows.push(['afterimage', 'state', afterimage.damp, afterimage._textureOld === originalOld,
    afterimage._textureComp === originalComp, originalOld.width, originalComp.height]);
for (const [resource, label] of [[originalOld, 'old'], [originalComp, 'comp'],
    [afterimage.compFsMaterial, 'compose'], [afterimage.copyFsMaterial, 'copy']]) track(resource, label);
afterimage.dispose();

renderer.label = 'halftone';
const params = Object.assign(Object.create({ shape: 4 }), { radius: 3, greyscale: true, unknown: 21 });
const halftone = new HalftonePass(params);
halftone.setSize(12, 6);
const h = halftone.uniforms;
rows.push(['halftone', 'state', h.shape.value, h.radius.value, h.greyscale.value, h.width.value, h.height.value,
    Object.hasOwn(h, 'unknown')]);
renderer.render = mesh => rows.push(['halftone', 'draw', mesh.material.uniforms.tDiffuse.value.name]);
halftone.clear = true;
halftone.render(renderer, write, read);
halftone.renderToScreen = true;
halftone.render(renderer, write, read);
trackDispose(halftone, 'halftone');

renderer.label = 'transition';
const sceneA = { id: 'scene A' }, sceneB = { id: 'scene B' };
const cameraA = { id: 'camera A' }, cameraB = { id: 'camera B' };
const transition = new RenderTransitionPass(sceneA, cameraA, sceneB, cameraB);
const a = transition._renderTargetA, b = transition._renderTargetB;
a.texture.name = 'a';
b.texture.name = 'b';
transition.setSize(12, 6);
transition.setTransition(0.25);
transition.useTexture(false);
transition.setTexture(read.texture);
transition.setTextureThreshold(0.5);
rows.push(['transition', 'state', a.width, b.height, a.texture.type, b.texture.type,
    transition.material.uniforms.mixRatio.value, transition.material.uniforms.useTexture.value,
    transition.material.uniforms.threshold.value, transition.material.uniforms.tMixTexture.value.name]);
renderer.render = (object, camera) => {
    if (object === sceneA || object === sceneB) rows.push(['transition', 'scene', object.id, camera.id]);
    else {
        const { tDiffuse1, tDiffuse2, useTexture } = object.material.uniforms;
        rows.push(['transition', 'draw', tDiffuse1.value.name, tDiffuse2.value.name, useTexture.value]);
    }
};
transition.render(renderer, write);
transition.useTexture(true);
transition.renderToScreen = true;
transition.render(renderer, write);
for (const [resource, label] of [[transition.material, 'material'], [a, 'a'], [b, 'b']]) track(resource, label);
transition.dispose();

renderer.label = 'lut';
const lut = new LUTPass();
const getLutSize = () => lut.material.uniforms.lutSize.value;
const pushLut = (label, expected) => rows.push(['lut', label, lut.lut === expected, getLutSize(), lut.intensity]);
pushLut('default', null);
const lutTexture = new THREE.Data3DTexture(null, 8, 8, 8);
const lutOptions = Object.create({ intensity: 0 });
lutOptions.lut = lutTexture;
const suppliedLut = new LUTPass(lutOptions);
rows.push(['lut', 'options', suppliedLut.lut === lutTexture, suppliedLut.uniforms.lutSize.value, suppliedLut.intensity,
    suppliedLut instanceof LUTPass, suppliedLut.material.name]);
lut.lut = lutTexture;
lutTexture.image.width = 16;
lut.lut = lutTexture;
pushLut('same texture', lutTexture);
lut.lut = null;
lut.intensity = 0.25;
pushLut('cleared', null);
lut.lut = lutTexture;
pushLut('rebound', lutTexture);
renderer.render = mesh => rows.push(['lut', 'draw', mesh.material.uniforms.tDiffuse.value.name,
    mesh.material.uniforms.lutSize.value]);
lut.clear = true;
lut.render(renderer, write, read);
lut.renderToScreen = true;
lut.render(renderer, write, read);
trackDispose(lut, 'lut');
suppliedLut.dispose();

{
    const BokehPass = await load('BokehPass');
    renderer.label = 'bokeh';
    const bokehScene = { overrideMaterial: {} };
    const bokehCamera = { aspect: 3, near: 0.125, far: 32 };
    let missingParams;
    try { new BokehPass(bokehScene, bokehCamera); }
    catch (error) { missingParams = error.name; }
    rows.push(['bokeh', 'missing params', missingParams]);
    const bokeh = new BokehPass(bokehScene, bokehCamera, { focus: 0, aperture: 0.5 });
    const bokehTarget = bokeh._renderTargetDepth;
    const bokehUniforms = bokeh.uniforms;
    rows.push(['bokeh', 'initial', bokeh.needsSwap,
        bokehTarget.width, bokehTarget.height, bokehTarget.texture.type,
        bokehTarget.texture.minFilter, bokehTarget.texture.magFilter, bokehTarget.depthBuffer,
        bokeh._materialDepth.depthPacking, bokeh._materialDepth.blending,
        bokehUniforms === bokeh.materialBokeh.uniforms,
        bokehUniforms.tDepth.value === bokehTarget.texture,
        bokehUniforms.focus.value, bokehUniforms.aperture.value, bokehUniforms.maxblur.value,
        bokehUniforms.aspect.value, bokehUniforms.nearClip.value, bokehUniforms.farClip.value]);
    bokeh.setSize(16, 8);
    rows.push(['bokeh', 'size', bokehTarget.width, bokehTarget.height, bokehUniforms.aspect.value]);
    renderer.autoClear = true;
    renderer.setClearAlpha = function (alpha) {
        this.clearAlpha = alpha;
        rows.push([this.label, 'set alpha', alpha]);
    };
    renderer.render = (object, camera) => {
        if (object === bokehScene) rows.push(['bokeh', 'depth', camera === bokehCamera,
            object.overrideMaterial === bokeh._materialDepth, renderer.autoClear]);
        else rows.push(['bokeh', 'draw', object.material === bokeh.materialBokeh,
            bokehUniforms.tColor.value.name, bokehUniforms.nearClip.value, bokehUniforms.farClip.value]);
    };
    bokehCamera.near = 0.25;
    bokehCamera.far = 64;
    bokeh.render(renderer, write, read);
    rows.push(['bokeh', 'restored', bokehScene.overrideMaterial === null, renderer.autoClear,
        rgba(renderer.clearColor), renderer.clearAlpha]);
    bokeh.renderToScreen = true;
    bokeh.render(renderer, write, read);
    for (const [resource, label] of [[bokehTarget, 'target'], [bokeh._materialDepth, 'depth material'],
        [bokeh.materialBokeh, 'bokeh material']]) track(resource, label);
    const originalBokehDispose = bokeh._fsQuad.dispose;
    bokeh._fsQuad.dispose = function () {
        rows.push(['bokeh', 'dispose', 'quad']);
        return originalBokehDispose.call(this);
    };
    bokeh.dispose();
}

{
    const RenderPixelatedPass = await load('RenderPixelatedPass');
    renderer.label = 'pixelated';
    const previousOverride = { id: 'previous' };
    const scene = { overrideMaterial: previousOverride };
    const camera = {};
    const pass = new RenderPixelatedPass(3, scene, camera, { normalEdgeStrength: 0, depthEdgeStrength: 0.625 });
    const beauty = pass._beautyRenderTarget, normal = pass._normalRenderTarget;
    beauty.texture.name = 'beauty';
    normal.texture.name = 'normal';
    rows.push(['pixelated', 'initial', pass.isPass, pass.needsSwap, pass.pixelSize, pass.scene === scene,
        pass.camera === camera, pass.normalEdgeStrength, pass.depthEdgeStrength,
        beauty.texture.minFilter, beauty.texture.magFilter, beauty.texture.type, beauty.depthTexture.isDepthTexture,
        normal.texture.minFilter, normal.texture.magFilter, normal.texture.type, normal.depthTexture,
        pass._normalMaterial.isMeshNormalMaterial, pass._fsQuad.material === pass.pixelatedMaterial]);
    const resolution = () => {
        const { x, y, z, w } = pass.pixelatedMaterial.uniforms.resolution.value;
        rows.push(['pixelated', 'size', pass.pixelSize, pass._resolution.x, pass._resolution.y,
            beauty.width, beauty.height, normal.width, normal.height, x, y, z, w]);
    };
    pass.setSize(13, 7);
    resolution();
    pass.setPixelSize(4);
    resolution();
    pass.setPixelSize(0);
    const empty = pass.pixelatedMaterial.uniforms.resolution.value;
    rows.push(['pixelated', 'zero pixel size', empty.x, empty.y, empty.z === Infinity, empty.w === Infinity]);
    pass.setPixelSize(4);
    renderer.render = (object, usedCamera) => {
        if (object === scene) {
            rows.push(['pixelated', 'scene', object.overrideMaterial === previousOverride,
                object.overrideMaterial === pass._normalMaterial, usedCamera === camera]);
        } else {
            const u = object.material.uniforms;
            rows.push(['pixelated', 'draw', u.tDiffuse.value.name, u.tDepth.value === beauty.depthTexture,
                u.tNormal.value.name, u.normalEdgeStrength.value, u.depthEdgeStrength.value]);
        }
    };
    pass.clear = true;
    pass.render(renderer, write, read);
    rows.push(['pixelated', 'restored', scene.overrideMaterial === previousOverride]);
    pass.renderToScreen = true;
    pass.normalEdgeStrength = 0.125;
    pass.depthEdgeStrength = 0;
    pass.render(renderer, write, read);
    rows.push(['pixelated', 'restored', scene.overrideMaterial === previousOverride]);

    for (const [resource, name] of [[beauty, 'beauty'], [normal, 'normal'],
        [pass.pixelatedMaterial, 'pixelated material'], [pass._normalMaterial, 'normal material']]) track(resource, name);
    const quad = pass._fsQuad;
    const original = quad.dispose;
    quad.dispose = function () {
        rows.push(['pixelated', 'dispose', 'quad']);
        return original.call(this);
    };
    pass.dispose();
}

{
    const [GlitchPass, CubeTexturePass] = await Promise.all(['GlitchPass', 'CubeTexturePass'].map(load));
    renderer.label = 'glitch';
    const restoreRandom = Math.random;
    let cursor = 0;
    Math.random = () => (++cursor % 64) / 64;
    const quantize = value => Math.round(value * 1e8);
    try {
        const glitch = new GlitchPass(2);
        const texture = glitch._heightMap, image = texture.image;
        rows.push(['glitch', 'initial', glitch.needsSwap, glitch.goWild, glitch._curF, glitch._randX,
            texture.format, texture.type, texture.version, image.width, image.height,
            texture === glitch.uniforms.tDisp.value, Array.from(image.data, quantize), cursor]);
        renderer.render = mesh => {
            const uniforms = mesh.material.uniforms;
            rows.push(['glitch', 'draw', uniforms.tDiffuse.value.name, uniforms.byp.value,
                ...['seed','amount','angle','seed_x','seed_y','distortion_x','distortion_y']
                    .map(name => quantize(uniforms[name].value)), glitch._curF, glitch._randX, cursor]);
        };
        glitch.clear = true;
        glitch.render(renderer, write, read);
        glitch.render(renderer, write, read);
        glitch._curF = glitch._randX - 1;
        glitch.renderToScreen = true;
        glitch.render(renderer, write, read);
        glitch.render(renderer, write, read);
        glitch.goWild = 1;
        glitch.render(renderer, write, read);
        const quad = glitch._fsQuad;
        const oldDispose = quad.dispose;
        for (const [resource, label] of [[glitch.material, 'material'], [texture, 'texture']]) {
            resource.addEventListener('dispose', () => rows.push(['glitch', 'dispose', label]));
        }
        quad.dispose = function() { rows.push(['glitch', 'dispose', 'quad']); return oldDispose.call(this); };
        glitch.dispose();
    } finally {
        Math.random = restoreRandom;
    }

    renderer.label = 'cubetexture';
    const camera = new THREE.PerspectiveCamera(64, 2, 0.5, 20);
    camera.matrixWorld.makeRotationY(Math.PI);
    const texture = new THREE.CubeTexture();
    const cube = new CubeTexturePass(camera, texture, 0.5);
    const mesh = cube._cubeMesh, material = mesh.material;
    const descriptor = Object.getOwnPropertyDescriptor(material, 'envMap');
    rows.push(['cubetexture', 'initial', cube.needsSwap, cube.opacity, material.depthTest, material.depthWrite,
        material.side, cube._cubeScene.children[0] === mesh, descriptor.enumerable, descriptor.configurable,
        material.envMap === material.uniforms.tCube.value]);
    renderer.render = (scene, camera) => {
        rows.push(['cubetexture', 'draw', scene === cube._cubeScene, camera === cube._cubeCamera,
            renderer.autoClear, material.uniforms.tFlip.value, material.uniforms.opacity.value, material.transparent,
            material.envMap === texture, camera.projectionMatrix.equals(cube.camera.projectionMatrix),
            quantize(camera.quaternion.y), quantize(camera.quaternion.w)]);
    };
    cube.clear = true;
    cube.render(renderer, write, read);
    rows.push(['cubetexture', 'after', renderer.autoClear]);
    texture.isRenderTargetTexture = true;
    cube.opacity = 1;
    cube.renderToScreen = true;
    cube.render(renderer, write, read);
    for (const [resource, label] of [[mesh.geometry, 'geometry'], [material, 'material']]) {
        resource.addEventListener('dispose', () => rows.push(['cubetexture', 'dispose', label]));
    }
    cube.dispose();
}

{
    const SMAAPass = await load('SMAAPass');
    const oldImage = globalThis.Image;
    globalThis.Image = class Image {};
    const pass = new SMAAPass();
    if (oldImage === undefined) delete globalThis.Image;
    else globalThis.Image = oldImage;
    renderer.label = 'smaa';
    const area = pass._areaTexture, search = pass._searchTexture;
    const lookup = texture => [texture.name, texture.image.src.length, texture.magFilter, texture.minFilter,
        texture.generateMipmaps, texture.flipY, texture.version];
    rows.push(['smaa', 'lookup', lookup(area), lookup(search)]);
    area.image.onload();
    search.image.onload();
    rows.push(['smaa', 'loaded', area.version, search.version]);
    pass.setSize(12, 8);
    const targets = [pass._edgesRT, pass._weightsRT];
    const materials = [pass._materialEdges, pass._materialWeights, pass._materialBlend];
    rows.push(['smaa', 'size', ...targets.map(target => [target.width, target.height,
        target.depthBuffer, target.texture.type]), ...materials.map(material => material.uniforms.resolution.value.toArray())]);
    renderer.render = quad => {
        const { tDiffuse, tColor, tArea, tSearch } = quad.material.uniforms;
        rows.push(['smaa', 'draw', tDiffuse.value.name, tColor?.value.name ?? null,
            tArea?.value.name ?? null, tSearch?.value.name ?? null]);
    };
    pass.clear = true;
    renderer.autoClear = true;
    pass.render(renderer, write, read);
    pass.renderToScreen = true;
    pass.render(renderer, write, read);
    [...targets, area, search, ...materials].forEach((resource, i) => track(resource, i));
    pass.dispose();
}

{
    const SSAARenderPass = await load('SSAARenderPass');
    renderer.label = 'ssaa';
    renderer.autoClear = true;
    renderer.clearColor.setRGB(0.25, 0.5, 0.75);
    renderer.clearAlpha = 0.75;
    const scene = {};
    const camera = new THREE.PerspectiveCamera();
    const pass = new SSAARenderPass(scene, camera);
    const material = pass._copyMaterial;
    const uniforms = pass._copyUniforms;
    pass.setSize(3, 4);
    rows.push(['ssaa', 'defaults', pass.sampleLevel, pass.unbiased, pass.stencilBuffer,
        pass.clearColor, pass.clearAlpha, pass.needsSwap, pass._sampleRenderTarget,
        material.transparent, material.premultipliedAlpha, material.depthTest, material.depthWrite,
        material.blending, material.uniforms === uniforms]);
    pass.sampleLevel = 1;
    pass.stencilBuffer = true;
    pass.clearColor = new THREE.Color(0.5, 0.25, 0.125);
    pass.clearAlpha = 0.5;
    camera.setViewOffset(32, 16, 6, 3, 16, 8);
    const view = () => {
        const { enabled, fullWidth, fullHeight, offsetX, offsetY, width, height } = camera.view;
        return [enabled, fullWidth, fullHeight, offsetX, offsetY, width, height];
    };
    renderer.render = (object, activeCamera) => {
        if (object === scene) {
            rows.push(['ssaa', 'scene', renderer.autoClear, activeCamera === camera, ...view()]);
        } else {
            rows.push(['ssaa', 'copy', renderer.autoClear, object.material === material,
                uniforms.tDiffuse.value.name, uniforms.opacity.value]);
        }
    };
    pass.render(renderer, write, read);
    const target = pass._sampleRenderTarget;
    rows.push(['ssaa', 'restored', ...view(), renderer.autoClear, rgba(renderer.clearColor), renderer.clearAlpha]);
    rows.push(['ssaa', 'sample target', target.width, target.height, target.stencilBuffer, target.texture.type]);

    pass.stencilBuffer = false;
    pass.sampleLevel = -2;
    pass.unbiased = false;
    pass.renderToScreen = true;
    camera.clearViewOffset();
    pass.setSize(12, 6);
    pass.render(renderer, write, read);
    rows.push(['ssaa', 'reused', target === pass._sampleRenderTarget,
        target.width, target.height, target.stencilBuffer, camera.view.enabled]);
    target.addEventListener('dispose', () => rows.push(['ssaa', 'dispose', 'target']));
    material.addEventListener('dispose', () => rows.push(['ssaa', 'dispose', 'material']));
    const quad = pass._fsQuad, original = quad.dispose;
    quad.dispose = function () { rows.push(['ssaa', 'dispose', 'quad']); return original.call(this); };
    pass.dispose();
    rows.push(['ssaa', 'disposed target', pass._sampleRenderTarget]);
}

{
    const TAARenderPass = await load('TAARenderPass');
    const scene = {};
    const camera = { view: null };
    const pass = new TAARenderPass(scene, camera);
    const events = [];
    let target;
    camera.setViewOffset = (width, height, x, y) => events.push(['view', width, height, x, y]);
    camera.clearViewOffset = () => events.push(['clear view']);
    const taaRenderer = {
        autoClear: true,
        clearColor: new THREE.Color(0.25, 0.5, 0.75),
        clearAlpha: 0.75,
        setRenderTarget(value) { target = value.texture.name; },
        clear() { events.push(['clear', target]); },
        getClearColor(color) { return color.copy(this.clearColor); },
        getClearAlpha() { return this.clearAlpha; },
        setClearColor(color, alpha) { this.clearColor.set(color); this.clearAlpha = alpha; },
        render(object) {
            if (object === scene) events.push(['scene', target]);
            else {
                const { opacity, tDiffuse } = object.material.uniforms;
                events.push(['copy', target, opacity.value, tDiffuse.value.name]);
            }
        },
    };
    rows.push(['taa', 'defaults', pass.sampleLevel, pass.accumulate, pass.accumulateIndex, pass._holdRenderTarget]);
    const record = stage => {
        pass.render(taaRenderer, write, read, 0.25);
        rows.push(['taa', stage, pass.accumulateIndex, taaRenderer.autoClear,
            rgba(taaRenderer.clearColor), taaRenderer.clearAlpha, events.splice(0)]);
    };
    pass.accumulate = true;
    pass.sampleLevel = 1;
    record('first');
    record('second');
    const sample = pass._sampleRenderTarget, hold = pass._holdRenderTarget;
    rows.push(['taa', 'targets', sample.depthBuffer, hold.depthBuffer, sample.texture.type, hold.texture.type]);
    pass.sampleLevel = 5;
    record('finish');
    record('complete');
    pass.setSize(8, 4);
    rows.push(['taa', 'resize', sample.width, sample.height, hold.width, hold.height]);
    pass.accumulate = false;
    pass.sampleLevel = 0;
    record('fallback');
    for (const [resource, label] of [[sample, 'sample'], [hold, 'hold'], [pass._copyMaterial, 'material']]) {
        resource.addEventListener('dispose', () => rows.push(['taa', 'dispose', label]));
    }
    pass.dispose();
    rows.push(['taa', 'disposed', pass._sampleRenderTarget === null, pass._holdRenderTarget === hold]);
}

{
    const UnrealBloomPass = await load('UnrealBloomPass');
    const resolution = new THREE.Vector2(31, 19);
    const pass = new UnrealBloomPass(resolution, undefined, 0.25, 0.75);
    const v2 = v => [v.x, v.y];
    const shape = t => [t.width, t.height, t.texture.type, t.depthBuffer, t.texture.generateMipmaps];
    const materialList = () => pass.separableBlurMaterials.map(m => [
        m.defines.KERNEL_PAIRS, v2(m.uniforms.invSize.value),
        Math.round(m.uniforms.centerWeight.value * 1e10),
        ...m.uniforms.gaussianOffsets.value.map(v => Math.round(v * 1e10)),
        ...m.uniforms.gaussianWeights.value.map(v => Math.round(v * 1e10))
    ]);
    renderer.label = 'unreal bloom';
    rows.push([renderer.label, 'initial', pass.needsSwap, pass.strength, pass.radius, pass.threshold,
        pass.resolution !== resolution, v2(pass.resolution), rgba(pass.clearColor), pass.nMips,
        shape(pass.renderTargetBright), pass.renderTargetsHorizontal.map(shape), pass.renderTargetsVertical.map(shape),
        pass.compositeMaterial.uniforms.bloomTintColors.value === pass.bloomTintColors,
        pass.blendMaterial.premultipliedAlpha, pass.blendMaterial.transparent]);
    rows.push([renderer.label, 'kernel', materialList()]);
    pass.setSize(27, 13);
    rows.push([renderer.label, 'size', shape(pass.renderTargetBright), pass.renderTargetsHorizontal.map(shape), materialList()]);
    pass.strength = 0.5;
    pass.radius = 0.125;
    pass.threshold = 0.625;
    renderer.state = { buffers: { stencil: { setTest(value) { rows.push([renderer.label, 'stencil', value]); } } } };
    renderer.render = mesh => {
        const m = mesh.material;
        if (m === pass._basic) rows.push([renderer.label, 'background', m.map.name]);
        else if (m === pass.materialHighPassFilter) rows.push([renderer.label, 'highpass',
            m.uniforms.tDiffuse.value.name, m.uniforms.luminosityThreshold.value]);
        else if (m === pass.compositeMaterial) rows.push([renderer.label, 'combine',
            m.uniforms.bloomStrength.value, m.uniforms.bloomRadius.value,
            ...[1, 2, 3, 4, 5].map(i => m.uniforms['blurTexture' + i].value.name)]);
        else if (m === pass.blendMaterial) rows.push([renderer.label, 'blend', m.uniforms.tDiffuse.value.name]);
        else rows.push([renderer.label, 'blur', m.uniforms.colorTexture.value.name,
            m.uniforms.direction.value === UnrealBloomPass.BlurDirectionX ? 'X' : 'Y']);
    };
    pass.render(renderer, write, read, 0, true);
    rows.push([renderer.label, 'restored', renderer.autoClear, rgba(renderer.clearColor), renderer.clearAlpha]);
    pass.renderToScreen = true;
    pass.render(renderer, write, read, 0, false);
    for (const resource of [...pass.renderTargetsHorizontal, ...pass.renderTargetsVertical, pass.renderTargetBright])
        track(resource, resource.texture.name);
    pass.separableBlurMaterials.forEach((m, i) => track(m, 'blur' + i));
    track(pass.materialHighPassFilter, 'highpass material');
    track(pass.compositeMaterial, 'composite material');
    track(pass.blendMaterial, 'blend material');
    track(pass._basic, 'basic material');
    const originalDispose = pass._fsQuad.dispose;
    pass._fsQuad.dispose = function () {
        rows.push([renderer.label, 'dispose', 'quad']);
        return originalDispose.call(this);
    };
    pass.dispose();
}

{
    const GTAOPass = await load('GTAOPass');
    const scene = new THREE.Object3D(), point = new THREE.Object3D();
    point.isPoints = true;
    scene.add(point);
    const camera = new THREE.PerspectiveCamera(60, 2, 0.5, 50);
    const original = Math.random;
    let count = 0, pass;
    Math.random = () => (++count * 31 % 251) / 251;
    try { pass = new GTAOPass(scene, camera, 12, 8); }
    finally { Math.random = original; }
    const { normalRenderTarget: normal, gtaoMaterial: ao, pdMaterial: pd } = pass;
    const data = pass.pdNoiseTexture.image.data;
    rows.push(['gtao', 'initial', pass.clear, pass.needsSwap, count, data[0], data[403], data[16253],
        normal.depthTexture.format, pass.gtaoMap === pass.pdRenderTarget.texture]);
    const box = new THREE.Box3(new THREE.Vector3(-1, -2, -3), new THREE.Vector3(1, 2, 3));
    for (const value of [box, box, null, null]) {
        pass.setSceneClipBox(value);
        rows.push(['gtao', 'clip', ao.defines.SCENE_CLIP_BOX, ao.version, ao.uniforms.sceneBoxMin.value.z]);
    }
    const parameters = { radius: 0.25, samples: 8, screenSpaceRadius: true };
    pass.updateGtaoMaterial(parameters);
    pass.updatePdMaterial({ ...parameters, rings: 4, radiusExponent: 3 });
    rows.push(['gtao', 'parameters', ao.uniforms.radius.value, ao.defines.SAMPLES, ao.defines.SCREEN_SPACE_RADIUS,
        ao.version, pd.uniforms.radius.value, pd.defines.SAMPLES, pass.pdRings, pass.pdRadiusExponent, pd.version]);
    pass.setSize(16, 6);
    rows.push(['gtao', 'resize', normal.width, pass.gtaoRenderTarget.height, ao.uniforms.resolution.value.x,
        pd.uniforms.resolution.value.y]);

    const local = { ...renderer, label: 'gtao', autoClear: true, clearColor: new THREE.Color(0.25, 0.5, 0.75),
        clearAlpha: 0.75,
        setClearAlpha(alpha) {
            this.clearAlpha = alpha;
            rows.push(['gtao', 'set alpha', alpha]);
        },
        render(object) {
            if (object === scene) {
                rows.push(['gtao', 'normals', point.visible, scene.overrideMaterial === pass.normalMaterial, this.autoClear]);
            } else {
                for (const label of ['gtaoMaterial', 'pdMaterial', 'depthRenderMaterial', 'copyMaterial', 'blendMaterial']) {
                    const material = object.material;
                    if (material === pass[label]) {
                        rows.push(['gtao', 'draw', label, material.uniforms.tDiffuse?.value?.name ?? null, this.autoClear]);
                        break;
                    }
                }
            }
        }
    };
    for (const key of ['normalRenderTarget', 'gtaoRenderTarget', 'pdRenderTarget']) pass[key].texture.name = key;
    for (const name of ['Off', 'Default', 'AO', 'Depth', 'Diffuse', 'Denoise', 'Normal']) {
        pass.output = GTAOPass.OUTPUT[name];
        pass.renderToScreen = name === 'AO';
        rows.push(['gtao', 'mode', name]);
        pass.render(local, write, read);
        rows.push(['gtao', 'restored', point.visible, scene.overrideMaterial === null, local.autoClear,
            local.clearAlpha, pass._visibilityCache.length]);
    }
    const depth = new THREE.DepthTexture();
    pass.setGBuffer(depth);
    rows.push(['gtao', 'external', pass._renderGBuffer, ao.uniforms.tDepth.value === depth,
        ao.uniforms.tNormal.value === undefined, ao.defines.NORMAL_VECTOR_TYPE]);
    pass.render(local, write, read);
    pass.setGBuffer();
    rows.push(['gtao', 'internal', pass._renderGBuffer, pass.normalRenderTarget === normal, pd.defines.NORMAL_VECTOR_TYPE]);
    for (const label of ['gtaoNoiseTexture', 'pdNoiseTexture', 'normalRenderTarget', 'gtaoRenderTarget',
        'pdRenderTarget', 'normalMaterial', 'gtaoMaterial', 'pdMaterial', 'copyMaterial',
        'depthRenderMaterial', 'blendMaterial']) {
        pass[label].addEventListener('dispose', () => rows.push(['gtao', 'dispose', label]));
    }
    pass.dispose();
}

{
    const SAOPass = await load('SAOPass');
    const saoRenderer = {
        ...renderer,
        label: 'sao',
        autoClear: true,
        clearColor: new THREE.Color(0.25, 0.5, 0.75),
        clearAlpha: 0.75,
        setClearAlpha(alpha) {
            this.clearAlpha = alpha;
            rows.push(['sao', 'set alpha', alpha]);
        }
    };
    const scene = { overrideMaterial: {} };
    const camera = new THREE.PerspectiveCamera(45, 2, 0.25, 64);
    const resolution = new THREE.Vector2(12, 6);
    const pass = new SAOPass(scene, camera, resolution);
    const {params, normalRenderTarget: normal, saoRenderTarget: ao, blurIntermediateRenderTarget: blur,
        saoMaterial, vBlurMaterial: vBlur, hBlurMaterial: hBlur, materialCopy: copy} = pass;
    const depth = normal.depthTexture;
    normal.texture.name = 'normal';
    ao.texture.name = 'ao';
    blur.texture.name = 'blur';
    const value = (material, uniform) => material.uniforms[uniform]?.value;
    rows.push(['sao', 'initial', pass.clear, pass.needsSwap, pass.resolution !== resolution,
        normal.width, normal.height, ao.depthBuffer, blur.depthBuffer,
        normal.texture.type, normal.texture.minFilter, normal.texture.magFilter, depth.format,
        depth.type, value(saoMaterial, 'tNormal') === normal.texture, value(saoMaterial, 'tDepth') === depth,
        value(vBlur, 'tDepth') === depth, value(hBlur, 'tDepth') === depth,
        value(vBlur, 'tDiffuse') === ao.texture, value(hBlur, 'tDiffuse') === blur.texture,
        saoMaterial.defines.PERSPECTIVE_CAMERA]);

    camera.fov = 60;
    camera.updateProjectionMatrix();
    pass.setSize(16, 8);
    const matrix = value(saoMaterial, 'cameraInverseProjectionMatrix');
    rows.push(['sao', 'resize', normal.width, normal.height, ao.width, blur.height,
        value(saoMaterial, 'size').x, value(vBlur, 'size').y, value(hBlur, 'size').x,
        matrix !== camera.projectionMatrixInverse, matrix.equals(camera.projectionMatrixInverse),
        value(saoMaterial, 'cameraProjectionMatrix') === camera.projectionMatrix]);

    const quadMaterials = ['saoMaterial', 'vBlurMaterial', 'hBlurMaterial', 'materialCopy'];
    saoRenderer.render = function (object, currentCamera) {
        if (object === scene) {
            rows.push(['sao', 'normal draw', this.autoClear, currentCamera === camera, object.overrideMaterial === pass.normalMaterial]);
            return;
        }
        const label = quadMaterials.find(name => object.material === pass[name]);
        if (label !== undefined) {
            rows.push(['sao', 'quad draw', label, this.autoClear, object.material.blending,
                value(object.material, 'tDiffuse')?.name ?? null]);
        }
    };

    params.saoBias = 0.75;
    params.saoBlurDepthCutoff = 0.125;
    params.saoBlurRadius = 3.75;
    function afterRender(label, previousOffsets) {
        const vOffsets = value(vBlur, 'sampleUvOffsets');
        const hOffsets = value(hBlur, 'sampleUvOffsets');
        rows.push(['sao', label, params.saoBlurRadius, vBlur.defines.KERNEL_RADIUS,
            vOffsets.length, vOffsets[3].x, vOffsets[3].y, hOffsets[3].x, hOffsets[3].y,
            vOffsets === previousOffsets, vBlur.version, hBlur.version,
            value(saoMaterial, 'bias'), value(saoMaterial, 'cameraNear'), value(saoMaterial, 'cameraFar'),
            value(vBlur, 'depthCutoff'), value(hBlur, 'depthCutoff'), copy.version,
            scene.overrideMaterial === null, saoRenderer.autoClear, rgba(saoRenderer.clearColor), saoRenderer.clearAlpha]);
    }

    pass.render(saoRenderer, write, read);
    afterRender('default');
    const offsets = value(vBlur, 'sampleUvOffsets');
    params.saoBlurRadius = 3.25;
    params.output = SAOPass.OUTPUT.SAO;
    pass.renderToScreen = true;
    pass.render(saoRenderer, write, read);
    afterRender('ao screen', offsets);

    params.saoBlur = false;
    params.saoBlurStdDev = 2;
    params.output = SAOPass.OUTPUT.Normal;
    pass.renderToScreen = false;
    saoRenderer.autoClear = false;
    pass.render(saoRenderer, write, read);
    afterRender('normal without blur', offsets);

    for (const name of ['saoRenderTarget', 'blurIntermediateRenderTarget', 'normalRenderTarget',
        'normalMaterial', 'saoMaterial', 'vBlurMaterial', 'hBlurMaterial', 'materialCopy']) {
        pass[name].addEventListener('dispose', () => rows.push(['sao', 'dispose', name]));
    }
    const disposeQuad = pass.fsQuad.dispose;
    pass.fsQuad.dispose = function () {
        rows.push(['sao', 'dispose', 'quad']);
        return disposeQuad.call(this);
    };
    pass.dispose();
}

{
    const SSAOPass = await load('SSAOPass');
    const scene = new THREE.Object3D(), points = new THREE.Object3D(), hiddenLine = new THREE.Object3D();
    points.isPoints = true;
    hiddenLine.isLine2 = true;
    hiddenLine.visible = false;
    scene.add(points, hiddenLine);
    const camera = new THREE.PerspectiveCamera(60, 2, 0.5, 50);

    const oldRandom = Math.random;
    let count = 0, pass;
    Math.random = () => (++count * 31 % 251) / 251;
    try {
        pass = new SSAOPass(scene, camera, 12, 8, 4);
    } finally {
        Math.random = oldRandom;
    }
    const quantize = value => Math.floor(value * 1e8 + 0.5);
    const noise = pass.noiseTexture, image = noise.image;
    rows.push(['ssao', 'initial', pass.clear, pass.needsSwap, pass.width, pass.height,
        pass.kernelRadius, pass.minDistance, pass.maxDistance, SSAOPass.length, Object.keys(SSAOPass.OUTPUT),
        pass.ssaoMaterial.defines.KERNEL_SIZE, pass.kernel.map(v => v.toArray().map(quantize)),
        Array.from(image.data, quantize), noise.format, noise.type, noise.wrapS, noise.wrapT, noise.version,
        image.width, image.height, pass.kernel === pass.ssaoMaterial.uniforms.kernel.value,
        noise === pass.ssaoMaterial.uniforms.tNoise.value]);

    const normal = pass.normalRenderTarget, ssao = pass.ssaoRenderTarget, blur = pass.blurRenderTarget;
    const depth = normal.depthTexture;
    normal.texture.name = 'ssao normal';
    ssao.texture.name = 'ssao raw';
    blur.texture.name = 'ssao blur';
    depth.name = 'ssao depth';
    pass.setSize(7, 5);
    const resolution = pass.ssaoMaterial.uniforms.resolution.value;
    rows.push(['ssao', 'size', normal.width, ssao.height, blur.width, depth.format, depth.type,
        normal.depthBuffer, ssao.depthBuffer, resolution.x, resolution.y]);

    const ssaoRenderer = { ...renderer, label: 'ssao', autoClear: true,
        clearColor: new THREE.Color(0.25, 0.5, 0.75), clearAlpha: 0.75,
        setClearAlpha(alpha) { this.clearAlpha = alpha; rows.push(['ssao', 'set alpha', alpha]); },
        render(object) {
            if (object === scene) {
                rows.push(['ssao', 'scene', scene.overrideMaterial === pass.normalMaterial,
                    !points.visible, !hiddenLine.visible, this.autoClear]);
            } else {
                const material = object.material;
                for (const name of ['ssaoMaterial', 'blurMaterial', 'depthRenderMaterial', 'copyMaterial']) {
                    if (material === pass[name]) {
                        rows.push(['ssao', 'draw', name, material.blending, material.uniforms.tDiffuse?.value?.name ?? null]);
                    }
                }
            }
        }
    };
    for (let mode = 0; mode < 5; ++mode) {
        pass.output = mode;
        pass.renderToScreen = mode === 4;
        pass.render(ssaoRenderer, write, read);
        rows.push(['ssao', 'restored', mode, points.visible, hiddenLine.visible, scene.overrideMaterial === null,
            ssaoRenderer.autoClear, ssaoRenderer.clearAlpha, pass._visibilityCache.length]);
    }
    for (const name of ['normalRenderTarget', 'ssaoRenderTarget', 'blurRenderTarget', 'normalMaterial',
        'ssaoMaterial', 'blurMaterial', 'copyMaterial', 'depthRenderMaterial', 'noiseTexture']) {
        pass[name].addEventListener('dispose', () => rows.push(['ssao', 'dispose', name]));
    }
    pass.dispose();
}

{
    const OutlinePass = await load('OutlinePass');
    const scene = new THREE.Object3D();
    const background = new THREE.Color(0.125, 0.25, 0.5);
    const originalMaterial = {};
    scene.background = background;
    scene.overrideMaterial = originalMaterial;
    const selectedGroup = new THREE.Object3D();
    const makeObject = (flag, visible) => {
        const object = new THREE.Object3D();
        object[flag] = true;
        object.visible = visible;
        return object;
    };
    const selected = makeObject('isMesh', true), selectedHidden = makeObject('isMesh', false);
    const mesh = makeObject('isMesh', true), hidden = makeObject('isMesh', false);
    const sprite = makeObject('isSprite', true), points = makeObject('isPoints', true);
    const line = makeObject('isLine', false), line2 = makeObject('isLine2', true);
    selectedGroup.add(selected, selectedHidden, points);
    scene.add(selectedGroup, mesh, hidden, sprite, line, line2);
    const nodes = [selected, selectedHidden, mesh, hidden, sprite, points, line, line2];
    const selection = [selectedGroup, selected];
    const camera = new THREE.PerspectiveCamera(60, 1, 0.25, 8);
    const ortho = new THREE.OrthographicCamera();
    const resolution = new THREE.Vector2(31, 19);
    const pass = new OutlinePass(resolution, scene, camera, selection);
    const defaultPass = new OutlinePass(undefined, scene, ortho);
    const v2 = v => [v.x, v.y];
    const uniform = (m, key) => m.uniforms[key].value;
    const targets = [
        'renderTargetMaskBuffer', 'renderTargetDepthBuffer', 'renderTargetMaskDownSampleBuffer',
        'renderTargetBlurBuffer1', 'renderTargetBlurBuffer2', 'renderTargetEdgeBuffer1', 'renderTargetEdgeBuffer2'
    ];
    const describeTargets = () => targets.map(key => {
        const t = pass[key], texture = t.texture;
        return [texture.name, t.width, t.height, texture.type, t.depthBuffer, texture.generateMipmaps];
    });
    const state = () => nodes.map(o => o.visible);
    renderer.label = 'outline';
    rows.push(['outline', 'initial', pass.needsSwap, pass.enabled,
        pass.selectedObjects === selection, pass.resolution !== resolution,
        v2(defaultPass.resolution), defaultPass.selectedObjects.length,
        rgba(pass.visibleEdgeColor), rgba(pass.hiddenEdgeColor), pass.edgeGlow,
        pass.edgeThickness, pass.edgeStrength, pass.usePatternTexture,
        pass.patternTexture, pass.downSampleRatio, pass.pulsePeriod, describeTargets()]);
    rows.push(['outline', 'depth shaders',
        pass.depthMaterial.depthPacking, pass.depthMaterial.side,
        pass.depthMaterial.blending, pass.prepareMaskMaterial.side,
        pass.prepareMaskMaterial.fragmentShader.includes('perspectiveDepthToViewZ'),
        defaultPass.prepareMaskMaterial.fragmentShader.includes('orthographicDepthToViewZ')]);
    pass.downSampleRatio = 3;
    pass.setSize(35, 22);
    rows.push(['outline', 'size', v2(pass.resolution), describeTargets(),
        v2(uniform(pass.separableBlurMaterial1, 'texSize')), v2(uniform(pass.separableBlurMaterial2, 'texSize'))]);
    pass.edgeThickness = 2.5;
    pass.edgeStrength = 4;
    pass.edgeGlow = 0.5;
    pass.usePatternTexture = true;
    pass.patternTexture = write.texture;
    pass.pulsePeriod = 1;
    pass.renderToScreen = true;
    renderer.state = { buffers: { stencil: { setTest(value) { rows.push(['outline', 'stencil', value]); } } } };
    renderer.render = object => {
        if (object === scene) {
            const m = scene.overrideMaterial;
            const depth = m === pass.depthMaterial;
            rows.push(['outline', depth ? 'depth objects' : 'mask objects', scene.background === null,
                pass._selectionCache.size, state()]);
            if (!depth) {
                const nearFar = uniform(m, 'cameraNearFar');
                rows.push(['outline', 'compare depth', nearFar.x, nearFar.y, uniform(m, 'depthTexture').name,
                    uniform(m, 'textureMatrix') === pass.textureMatrix]);
            }
        } else {
            const m = object.material;
            if (m === pass.materialCopy) {
                rows.push(['outline', 'copy texture', uniform(m, 'tDiffuse').name]);
            } else if (m === pass.edgeDetectionMaterial) {
                rows.push(['outline', 'edges', uniform(m, 'maskTexture').name,
                    rgba(uniform(m, 'visibleEdgeColor')), rgba(uniform(m, 'hiddenEdgeColor'))]);
            } else if (m === pass.overlayMaterial) {
                rows.push(['outline', 'overlay', uniform(m, 'maskTexture').name,
                    uniform(m, 'edgeTexture1').name, uniform(m, 'edgeTexture2').name,
                    uniform(m, 'patternTexture').name, uniform(m, 'edgeStrength'),
                    uniform(m, 'edgeGlow'), uniform(m, 'usePatternTexture')]);
            } else {
                rows.push(['outline', 'blur', uniform(m, 'colorTexture').name,
                    uniform(m, 'direction') === OutlinePass.BlurDirectionX ? 'X' : 'Y',
                    uniform(m, 'kernelRadius')]);
            }
        }
    };
    const originalNow = Object.getOwnPropertyDescriptor(performance, 'now');
    Object.defineProperty(performance, 'now', {value: () => 314.1592653589793, configurable: true});
    pass.render(renderer, write, read, 0, true);
    if (originalNow) Object.defineProperty(performance, 'now', originalNow);
    else delete performance.now;
    rows.push(['outline', 'restored', renderer.autoClear, rgba(renderer.clearColor),
        renderer.clearAlpha, scene.background === background, scene.overrideMaterial === originalMaterial,
        pass._selectionCache.size, pass._visibilityCache.size, state()]);
    pass.selectedObjects = [];
    pass.render(renderer, write, read, 0, true);
    for (const key of targets) track(pass[key], key);
    for (const key of ['depthMaterial', 'prepareMaskMaterial', 'edgeDetectionMaterial',
        'separableBlurMaterial1', 'separableBlurMaterial2', 'overlayMaterial', 'materialCopy'])
        track(pass[key], key);
    const originalDispose = pass._fsQuad.dispose;
    pass._fsQuad.dispose = function () {
        rows.push(['outline', 'dispose', 'quad']);
        return originalDispose.call(this);
    };
    pass.dispose();
}

{
    const SSRPass = await load('SSRPass');
    const scene = new THREE.Scene();
    const camera = new THREE.PerspectiveCamera();
    const selected = new THREE.Mesh();
    const unselected = new THREE.Mesh();
    const hidden = new THREE.Mesh();
    const background = new THREE.Color(0.125, 0.25, 0.5);
    hidden.visible = false;
    scene.background = background;
    const savedMaterials = [selected.material, unselected.material, hidden.material];
    scene.add(selected, unselected, hidden);
    const selects = [selected];
    const ownRenderer = {};
    const groundReflector = {
        visible: false,
        doRender(r, s, c) {
            rows.push(['ssr', 'ground reflector', r === ownRenderer, s === scene, c === camera, this.visible]);
        }
    };
    const pass = new SSRPass({renderer: ownRenderer, scene, camera, width: 11, height: 9, selects, bouncing: true, groundReflector});
    const targets = ['beautyRenderTarget', 'prevRenderTarget', 'normalRenderTarget', 'metalnessRenderTarget',
        'ssrRenderTarget', 'blurRenderTarget', 'blurRenderTarget2'];
    const materials = ['ssrMaterial', 'blurMaterial', 'blurMaterial2', 'copyMaterial', 'depthRenderMaterial',
        'normalMaterial', 'metalnessOnMaterial', 'metalnessOffMaterial'];
    for (const key of targets) pass[key].texture.name = key;
    for (const key of materials) pass[key].name = key;
    pass.beautyRenderTarget.depthTexture.name = 'beautyDepth';
    const ssr = pass.ssrMaterial;
    const textureName = () => ssr.uniforms.tDiffuse.value.name;
    rows.push(['ssr', 'initial', pass.clear, pass.needsSwap, pass.selective, pass.blur,
        pass.bouncing, pass.resolutionScale, pass.distanceAttenuation, pass.fresnel, pass.infiniteThick,
        pass.opacity, pass.maxDistance, pass.thickness, ssr.version, ssr.defines.MAX_STEP, textureName(),
        pass.beautyRenderTarget.depthTexture.type,
        ['selects', 'bouncing', 'distanceAttenuation', 'fresnel', 'infiniteThick'].map(key => {
            const d = Object.getOwnPropertyDescriptor(pass, key);
            return [d.enumerable, d.configurable, d.get.name, d.set.name];
        }), Object.entries(SSRPass.OUTPUT)]);
    pass.bouncing = true;
    rows.push(['ssr', 'same bounce', textureName()]);
    pass.bouncing = false;
    rows.push(['ssr', 'no bounce', textureName()]);
    pass.bouncing = true;
    rows.push(['ssr', 'bounce enabled', textureName()]);
    pass.selects = selects;
    rows.push(['ssr', 'same selects', pass.selective, ssr.defines.SELECTIVE, ssr.version]);
    pass.selects = null;
    rows.push(['ssr', 'no selects', pass.selective, ssr.defines.SELECTIVE, ssr.version]);
    pass.selects = selects;
    pass.distanceAttenuation = false;
    pass.fresnel = false;
    pass.infiniteThick = true;
    pass.infiniteThick = true;
    rows.push(['ssr', 'defines', pass.selective, ssr.defines.SELECTIVE,
        ssr.defines.DISTANCE_ATTENUATION, ssr.defines.FRESNEL, ssr.defines.INFINITE_THICK, ssr.version]);
    pass.resolutionScale = 0.5;
    rows.push(['ssr', 'scaled', pass.width, pass.height, pass.resolutionScale, ssr.defines.MAX_STEP, ssr.version,
        targets.map(key => [pass[key].width, pass[key].height]),
        ['ssrMaterial', 'blurMaterial', 'blurMaterial2'].map(key => pass[key].uniforms.resolution.value.toArray())]);

    const fake = {
        autoClear: true,
        color: background.clone(),
        alpha: 0.75,
        target: null,
        setRenderTarget(target) {
            this.target = target;
            rows.push(['ssr', 'target', target?.texture.name ?? null]);
        },
        getClearColor(target) { return target.copy(this.color); },
        getClearAlpha() { return this.alpha; },
        setClearColor(value) { this.color.set(value); this.alpha = 1; },
        setClearAlpha(value) { this.alpha = value; },
        clear() { rows.push(['ssr', 'clear', this.autoClear, rgba(this.color), this.alpha]); },
        render(object, drawCamera) {
            if (object === scene) {
                rows.push(['ssr', 'scene', this.target.texture.name, this.autoClear, drawCamera === camera,
                    groundReflector.visible, scene.overrideMaterial?.name ?? null,
                    scene.background === background, selected.material === pass.metalnessOnMaterial,
                    unselected.material === pass.metalnessOffMaterial, hidden.material === savedMaterials[2]]);
            } else {
                const material = object.material;
                rows.push(['ssr', 'quad', this.autoClear, material.name, material.blending,
                    (material.uniforms.tDiffuse ?? material.uniforms.tDepth).value.name]);
            }
        }
    };
    const draw = (output, blur, renderToScreen) => {
        pass.output = output;
        pass.blur = blur;
        pass.renderToScreen = renderToScreen;
        rows.push(['ssr', 'output', output, blur, renderToScreen, pass.bouncing]);
        pass.render(fake, write, read);
        rows.push(['ssr', 'restored', fake.autoClear, rgba(fake.color), fake.alpha, scene.background === background,
            scene.overrideMaterial === null, selected.material === savedMaterials[0], unselected.material === savedMaterials[1],
            hidden.material === savedMaterials[2], groundReflector.visible, ssr.uniforms.opacity.value,
            ssr.uniforms.maxDistance.value, ssr.uniforms.thickness.value]);
    };
    pass.opacity = 0.75;
    pass.maxDistance = 23;
    pass.thickness = 0.25;
    draw(SSRPass.OUTPUT.Default, true, false);
    draw(SSRPass.OUTPUT.SSR, false, true);
    pass.bouncing = false;
    draw(SSRPass.OUTPUT.Metalness, false, false);
    pass.selects = null;
    draw(SSRPass.OUTPUT.Depth, false, false);
    draw(SSRPass.OUTPUT.Normal, false, false);
    draw(SSRPass.OUTPUT.Beauty, false, false);
    for (const key of [...targets, ...materials]) pass[key].addEventListener('dispose', () => rows.push(['ssr', 'dispose', key]));
    const originalDispose = pass.fsQuad.dispose;
    pass.fsQuad.dispose = function () {
        rows.push(['ssr', 'dispose', 'quad']);
        return originalDispose.call(this);
    };
    pass.dispose();
}

if (probe === '--oracle-only') {
    console.log(JSON.stringify(rows));
} else {
    const output = execFileSync(probe, [], { encoding: 'utf8', env });
    assert.deepEqual(JSON.parse(output.trim().split(/\r?\n/).at(-1)), rows);
    console.log(`Postprocessing passes matched ${rows.length} upstream trace entries`);
}
