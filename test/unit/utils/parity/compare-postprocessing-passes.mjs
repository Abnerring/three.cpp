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

if (probe === '--oracle-only') {
    console.log(JSON.stringify(rows));
} else {
    const output = execFileSync(probe, [], { encoding: 'utf8', env });
    assert.deepEqual(JSON.parse(output.trim().split(/\r?\n/).at(-1)), rows);
    console.log(`Postprocessing passes matched ${rows.length} upstream trace entries`);
}
