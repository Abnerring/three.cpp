import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { pathToFileURL } from 'node:url';

const [root, probe] = process.argv.slice(2);
const env = { ...process.env };
delete env.GIT_CONFIG_COUNT;
const version = JSON.parse(fs.readFileSync(new URL('../../../../upstream.json', import.meta.url)));
assert.equal(execFileSync('git', ['-C', root, 'rev-parse', 'HEAD'], { encoding: 'utf8', env }).trim(), version.commit);
assert.equal(execFileSync('git', ['-C', root, 'status', '--porcelain', '--untracked-files=no', '--', 'src', 'examples/jsm'], { encoding: 'utf8', env }).trim(), '');

const three = pathToFileURL(path.resolve(root, 'build/three.module.js')).href;
const urls = new Map();
function sourceUrl(file) {
    if (urls.has(file)) return urls.get(file);
    const source = fs.readFileSync(file, 'utf8').replace(/\bfrom (['"])([^'"]+)\1/g, (match, quote, target) => {
        if (target === 'three') return 'from ' + JSON.stringify(three);
        if (!target.startsWith('.')) return match;
        return 'from ' + JSON.stringify(sourceUrl(path.resolve(path.dirname(file), target)));
    });
    const url = 'data:text/javascript;base64,' + Buffer.from(source).toString('base64');
    urls.set(file, url);
    return url;
}
const load = name => import(sourceUrl(path.resolve(root, 'examples/jsm/postprocessing', name + '.js')));
const { EffectComposer } = await load('EffectComposer');
const { MaskPass, ClearMaskPass } = await load('MaskPass');
const { Pass } = await load('Pass');

const rows = [];
const renderer = {
    ratio: 1.5,
    getPixelRatio() { return this.ratio; },
    getSize(target) { return target.set(10, 8); },
    getRenderTarget() { return 'caller'; },
    setRenderTarget(target) { rows.push(['restore', target]); },
    getContext() { return { NOTEQUAL: 0x0205, EQUAL: 0x0202 }; },
    state: { buffers: { stencil: { setFunc(...args) { rows.push(['stencil', ...args]); } } } }
};
function tracePass(pass, name) {
    pass.setSize = (width, height) => rows.push(['size', name, width, height]);
    pass.render = function (_, write, read, delta, active) {
        rows.push(['render', name, this.renderToScreen, write.texture.name, read.texture.name, delta, active]);
    };
    return pass;
}
const composer = new EffectComposer(renderer);
const { renderTarget1: first, renderTarget2: second } = composer;
const trackDisposal = (target, label) => target.addEventListener('dispose', () => rows.push(['dispose', label]));
rows.push(['initial', first.width, first.height, first.texture.type, first.texture.name, second.texture.name, composer.copyPass.material.blending]);
trackDisposal(first, 'first');
trackDisposal(second, 'second');
tracePass(composer.copyPass, 'copy');
const mask = tracePass(new MaskPass(null, null), 'mask');
const effect = tracePass(new Pass(), 'effect');
const clear = tracePass(new ClearMaskPass(), 'clear');
const last = tracePass(new Pass(), 'last');
const disabled = tracePass(new Pass(), 'disabled');
disabled.enabled = false;
composer.addPass(mask);
composer.addPass(clear);
composer.insertPass(effect, -1);
composer.addPass(last);
composer.addPass(disabled);
composer.setSize(12, 5);
composer.setPixelRatio(2);
composer.render(0.25);
rows.push(['buffers', composer.readBuffer === second, composer.writeBuffer === first]);
composer.removePass(effect);
composer.renderToScreen = false;
composer.timer.getDelta = () => 0.125;
composer.render();
renderer.ratio = 2.5;
composer.reset();
const reset = composer.writeBuffer;
trackDisposal(reset, 'reset');
rows.push(['reset', reset.width, reset.height, composer.passes.length]);
composer.dispose();

if (probe === '--oracle-only') {
    process.stdout.write(JSON.stringify(rows) + '\n');
} else {
    const output = execFileSync(probe, [], { encoding: 'utf8', env });
    assert.deepEqual(JSON.parse(output.trim().split(/\r?\n/).at(-1)), JSON.parse(JSON.stringify(rows)));
    process.stdout.write('EffectComposer matched ' + rows.length + ' upstream trace entries\n');
}
