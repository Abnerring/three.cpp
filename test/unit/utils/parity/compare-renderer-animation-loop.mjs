import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import path from 'node:path';
import { pathToFileURL } from 'node:url';

const [upstream, probe] = process.argv.slice(2);
const lock = JSON.parse(readFileSync(new URL('../../../../upstream.json', import.meta.url)));
assert.equal(execFileSync('git', ['-C', upstream, 'rev-parse', 'HEAD'], {encoding: 'utf8'}).trim(), lock.commit);
const {default: Renderer} = await import(pathToFileURL(path.join(upstream, 'src/renderers/common/Renderer.js')));
const renderer = Object.create(Renderer.prototype);
renderer._initialized = false;
renderer._animation = null;
const trace = [];
trace.push(['arity', renderer.getAnimationLoop.length, renderer.setAnimationLoop.length]);
try { renderer.getAnimationLoop(); } catch (error) { trace.push(['cold getter', error.name]); }
let ready;
const gate = new Promise(resolve => { ready = resolve; });
renderer.init = function () { trace.push(['init', this === renderer]); return gate; };
const first = () => {}, second = () => {};
const a = renderer.setAnimationLoop(first);
const b = renderer.setAnimationLoop(second);
trace.push(['pending', a instanceof Promise, a !== b]);
await Promise.resolve();
const name = value => value === first ? 'first' : value === second ? 'second' : String(value);
const manager = renderer._animation = {
    current: null,
    getAnimationLoop() { trace.push(['get', this === manager]); return this.current; },
    setAnimationLoop(callback) { trace.push(['set', this === manager, name(callback)]); this.current = callback; return 42; }
};
renderer._initialized = true;
ready(renderer);
await a; await b;
trace.push(['ready', await a === undefined, await b === undefined, renderer.getAnimationLoop() === second]);
const set = renderer.setAnimationLoop(null);
trace.push(['cleared immediately', renderer.getAnimationLoop() === null, await set === undefined]);
const omitted = renderer.setAnimationLoop();
trace.push(['omitted', renderer.getAnimationLoop() === undefined, await omitted === undefined]);
const reason = {};
manager.setAnimationLoop = function () { trace.push(['manager throw', this === manager]); throw reason; };
trace.push(['manager rejection', await renderer.setAnimationLoop(first).catch(error => error === reason)]);
renderer._initialized = false;
renderer.init = function () { trace.push(['init rejects', this === renderer]); return Promise.reject(reason); };
trace.push(['init rejection', await renderer.setAnimationLoop(first).catch(error => error === reason)]);
const actual = JSON.parse(execFileSync(probe, ['--probe'], {encoding: 'utf8'}));
assert.deepEqual(actual, trace);
console.log('Renderer animation loop API matched three.js for %d events.', trace.length);
