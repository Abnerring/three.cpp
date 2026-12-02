import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import path from 'node:path';
import { pathToFileURL } from 'node:url';

const [upstream, probe] = process.argv.slice(2);
const lock = JSON.parse(readFileSync(new URL('../../../../upstream.json', import.meta.url)));
assert.equal(execFileSync('git', ['-C', upstream, 'rev-parse', 'HEAD'], { encoding: 'utf8' }).trim(), lock.commit);
const { default: Animation } = await import(pathToFileURL(path.join(upstream, 'src/renderers/common/Animation.js')));
const trace = [];
const inspector = {
    isRunning: false,
    begin() { this.isRunning = true; trace.push(['begin', this === inspector]); },
    finish() { this.isRunning = false; trace.push(['finish', this === inspector]); }
};
const info = { autoReset: true, reset() { trace.push(['reset', this === info]); } };
const nodeFrame = { frameId: 10, update() { trace.push(['update', ++this.frameId]); } };
function context(name) {
    return {
        callbacks: [], name,
        requestAnimationFrame(fn) {
            trace.push(['request', this.name, this.callbacks.length, fn === this.callbacks[0]]);
            return this.callbacks.push(fn);
        },
        cancelAnimationFrame(id) { trace.push(['cancel', this.name, id]); }
    };
}
delete globalThis.self;
const animation = new Animation({ _inspector: inspector }, { nodeFrame }, info);
const expected = { keys: Object.keys(animation), defaultContext: animation.getContext(),
    defaultLoop: animation.getAnimationLoop(), defaultId: animation._requestId, trace };
const first = context('A'), second = context('B');
globalThis.self = second;
expected.hostContext = new Animation()._context === second;
try { animation.start(); } catch (error) { trace.push(['missing context', error.name]); }
function loop(time, xr) {
    trace.push(['loop', this === animation, time, xr, this.info.frame]);
    if (time === 12) this.stop();
}
animation.setAnimationLoop(loop);
animation.setContext(first);
trace.push(['getters', animation.getAnimationLoop() === loop, animation.getContext() === first]);
animation.start();
const initial = first.callbacks[0];
expected.updateSource = initial.toString().replace(/\r?\n/g, '\r\n');
info.autoReset = 1;
initial.call(second, 12, 'xr');
trace.push(['stopped', animation._requestId]);
animation.setContext(second);
animation.setAnimationLoop(null);
animation.start();
initial(17, 'old callback');
animation.dispose();
animation.stop();
animation.stop = function () { trace.push(['override', this === animation]); };
animation.setAnimationLoop(loop);
animation.dispose();
trace.push(['disposed', animation.getAnimationLoop(), animation._requestId]);
const actual = JSON.parse(execFileSync(probe, [], { encoding: 'utf8' }));
assert.deepEqual(actual, JSON.parse(JSON.stringify(expected)));
console.log('Animation matched three.js for %d frame, loop and cancellation events.', trace.length);
