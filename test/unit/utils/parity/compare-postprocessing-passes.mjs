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

if (probe === '--oracle-only') {
    console.log(JSON.stringify(rows));
} else {
    const output = execFileSync(probe, [], { encoding: 'utf8', env });
    assert.deepEqual(JSON.parse(output.trim().split(/\r?\n/).at(-1)), rows);
    console.log(`Postprocessing passes matched ${rows.length} upstream trace entries`);
}
