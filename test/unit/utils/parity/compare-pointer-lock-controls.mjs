import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import { registerHooks } from 'node:module';
import path from 'node:path';
import { parseArgs } from 'node:util';
import { inspectNumberTransport, strictDifferences } from './strict-parity.mjs';

const { values: { upstream, probe, output } } = parseArgs({ options: {
    upstream: { type: 'string' }, probe: { type: 'string' }, output: { type: 'string' }
} });
assert(upstream, 'Usage: node compare-pointer-lock-controls.mjs --upstream <threejs-source-dir> [--probe <exe>] [--output <dir>]');
process.env.THREEJS_SOURCE_DIR = path.resolve(upstream);
const { upstreamModule, upstreamModuleURL } = await import('./threejs-source.mjs');
const source = 'examples/jsm/controls/PointerLockControls.js';
assert.equal(execFileSync('git', ['-C', path.resolve(upstream), 'status', '--porcelain', '--untracked-files=no', '--', source],
    { encoding: 'utf8' }).trim(), '', 'Pinned PointerLockControls.js must be clean');
const hook = registerHooks({
    resolve(specifier, context, next) {
        if (specifier === 'three') return { url: upstreamModuleURL('src/Three.js'), shortCircuit: true };
        return next(specifier, context);
    }
});
const { Controls, OrthographicCamera, PerspectiveCamera, Vector3 } = await upstreamModule('src/Three.js');
const module = await upstreamModule(source);
const { PointerLockControls } = module;
hook.deregister();

const methods = ['connect', 'disconnect', 'dispose', 'getDirection', 'moveForward', 'moveRight', 'lock', 'unlock'];
const properties = ['enabled', 'state', 'isLocked', 'minPolarAngle', 'maxPolarAngle', 'pointerSpeed'];
const encode = number => Object.is(number, -0) ? '#-0' : Number.isNaN(number) ? '#NaN'
    : number === Infinity ? '#Infinity' : number === -Infinity ? '#-Infinity' : number;
const event = (target, type, event = {}) => ({ op: 'event', target, type, event });
const mouse = (movementX, movementY, target = 'document') => event(target, 'mousemove', {
    movementX, movementY, clientX: 506, clientY: -840
});
const call = (method, ...args) => ({ op: 'call', method, args });
const service = (accept = true, target = 'document') => ({ op: 'service', accept, target });
const lost = (target = 'document') => ({ op: 'lost', target });
const set = values => ({ op: 'set', values });
const throwsOn = type => ({ op: 'throwOn', type });
const direction = { op: 'direction' };
const updateMatrix = { op: 'updateMatrix' };

const fixtures = [
    {
        name: 'detached defaults and methods on a missing element', connected: false,
        steps: [call('lock'), call('unlock'), call('disconnect'), call('dispose'), direction, call('moveRight', 1.5),
            call('connect', 'surface'), call('lock'), service(), call('unlock'), service()]
    },
    {
        name: 'relative rotation, strict disabling and pitch limits', camera: 'orthographic',
        lookTarget: [0, 3, 9],
        steps: [mouse(550, -230), call('lock'), service(), mouse(900, 600, 'surface'), mouse(140, -90), direction,
            set({ enabled: false }), mouse(-120, 36), call('moveForward', 9),
            set({ enabled: 0, pointerSpeed: -0.75, minPolarAngle: 0.2, maxPolarAngle: 1.4 }),
            mouse(21, -2600), direction, mouse(-35, 1200), direction,
            set({ minPolarAngle: 1.4, maxPolarAngle: 0.2 }), mouse(0, -32),
            set({ isLocked: false }), mouse(32, 16), set({ isLocked: 0 }), mouse(32, 16),
            set({ minPolarAngle: 0, maxPolarAngle: Math.PI }), event('document', 'mousemove', { movementX: 3 }), direction, lost()]
    },
    {
        name: 'forward and strafe use the existing matrix and camera up', position: [7, -4, 12], up: [0.25, 1, -0.375],
        steps: [call('moveRight', -1.25), call('moveForward', 3.5), call('lock', true), service(), mouse(240, -150), direction,
            call('moveRight', 2.25), call('moveForward', -2), updateMatrix, call('moveRight', -0.25), call('moveForward', 1.75),
            call('unlock'), service(), set({ enabled: false }), call('moveRight', 10), call('moveForward', -10), direction]
    },
    {
        name: 'lock requests, rejection, event identity and callback exceptions',
        steps: [call('lock', true), service(false), mouse(12, -12), call('lock', null), call('unlock'), service(), service(),
            call('lock', 8), throwsOn('lock'), service(), throwsOn(null), mouse(30, -8),
            event('document', 'pointerlockchange'), mouse(30, -8), mouse(12, -20),
            throwsOn('unlock'), lost(), throwsOn(null), event('document', 'pointerlockchange'), call('unlock'), service(), service()]
    },
    {
        name: 'listeners follow ownerDocument and disposal leaves host capture alone',
        steps: [call('lock'), service(), mouse(125, 20), call('connect', 'alternate'),
            mouse(300, 60), event('document', 'pointerlockerror'), mouse(18, -45, 'alternateDocument'),
            lost(), call('lock'), service(true, 'alternateDocument'), call('disconnect'),
            mouse(31, 15, 'alternateDocument'), event('alternateDocument', 'pointerlockerror'),
            call('connect', 'alternate'), event('alternateDocument', 'pointerlockchange'), call('dispose'),
            mouse(65, 64, 'alternateDocument'), lost('alternateDocument'),
            event('alternateDocument', 'pointerlockerror'), call('unlock'), service(true, 'alternateDocument')]
    }
];

function createHost(documentName, surfaceName, effects) {
    const eventTarget = name => {
        const listeners = new Map();
        return {
            name,
            addEventListener(type, listener) {
                effects.push([name, 'addEventListener', type, listener.name]);
                if (!listeners.has(type)) listeners.set(type, new Set());
                listeners.get(type).add(listener);
            },
            removeEventListener(type, listener) {
                effects.push([name, 'removeEventListener', type, listener.name]);
                listeners.get(type)?.delete(listener);
            },
            dispatch(type, fields) {
                const event = { ...fields, type, target: this };
                for (const listener of listeners.get(type) ?? []) listener.call(this, event);
                return false;
            }
        };
    };
    const requests = [];
    const document = eventTarget(documentName);
    const surface = eventTarget(surfaceName);
    surface.ownerDocument = document;
    document.pointerLockElement = null;
    surface.requestPointerLock = options => {
        effects.push([surfaceName, 'requestPointerLock', Object.keys(options), options.unadjustedMovement]);
        requests.push([true, Boolean(options.unadjustedMovement)]);
    };
    document.exitPointerLock = (...args) => {
        effects.push([documentName, 'exitPointerLock', args.length]);
        requests.push([false, false]);
    };
    const setLock = locked => {
        const element = locked ? surface : null;
        if (document.pointerLockElement === element) return;
        document.pointerLockElement = element;
        document.dispatch('pointerlockchange');
    };
    return {
        document, surface, setLock,
        isLocked: () => document.pointerLockElement !== null,
        service(accept) {
            const request = requests.shift();
            if (!request) return null;
            const [lock] = request;
            if (lock && !accept) document.dispatch('pointerlockerror');
            else setLock(lock);
            return request;
        }
    };
}

function runFixture(fixture) {
    const effects = [];
    const host = createHost('document', 'surface', effects);
    const alternate = createHost('alternateDocument', 'alternate', effects);
    const targets = { document: host.document, surface: host.surface,
        alternateDocument: alternate.document, alternate: alternate.surface };
    const saved = console.error;
    console.error = message => effects.push(['error', message]);
    try {
        const camera = fixture.camera === 'orthographic' ? new OrthographicCamera(-4, 4, 3, -3, 0.1, 1000)
            : new PerspectiveCamera(50, 4 / 3, 0.1, 1000);
        camera.position.set(...(fixture.position ?? [4, 3, 9]));
        camera.up.set(...(fixture.up ?? [0, 1, 0]));
        if (fixture.lookTarget) camera.lookAt(...fixture.lookTarget);
        const controls = fixture.connected === false ? new PointerLockControls(camera) : new PointerLockControls(camera, host.surface);
        const seen = {};
        let throwOn;
        for (const type of ['lock', 'unlock', 'change']) {
            controls.addEventListener(type, ev => {
                effects.push(['control', ev.type, controls.isLocked, ev.target === controls, seen[type] === ev]);
                seen[type] = ev;
                if (throwOn === ev.type) throw new TypeError('Listener failed');
            });
        }
        const snapshot = () => ({
            position: camera.position.toArray().map(encode), quaternion: camera.quaternion.toArray().map(encode),
            matrixRight: camera.matrix.elements.slice(0, 3).map(encode), objectIdentity: controls.object === camera,
            element: controls.domElement?.name ?? null, hostLock: [host.isLocked(), alternate.isLocked()],
            state: Object.fromEntries(properties.map(key => [key, encode(controls[key])])),
            eventTargets: Object.fromEntries(Object.entries(seen).map(([type, ev]) => [type, ev.target === null ? null : ev.target === controls])),
            effects: effects.splice(0)
        });
        const initial = snapshot();
        const steps = fixture.steps.map(step => {
            const observation = {};
            const targetHost = step.target === 'alternate' || step.target === 'alternateDocument' ? alternate : host;
            try {
                let result;
                if (step.op === 'set') Object.assign(controls, step.values);
                else if (step.op === 'throwOn') throwOn = step.type;
                else if (step.op === 'event') result = targets[step.target].dispatch(step.type, step.event);
                else if (step.op === 'service') result = targetHost.service(step.accept);
                else if (step.op === 'lost') targetHost.setLock(false);
                else if (step.op === 'updateMatrix') camera.updateMatrix();
                else if (step.op === 'direction') {
                    const vector = new Vector3(9, 8, 7);
                    result = [controls.getDirection(vector) === vector, vector.toArray().map(encode)];
                } else {
                    const args = step.method === 'connect' ? [targets[step.args[0]]] : step.args;
                    result = controls[step.method](...args);
                }
                observation.result = result ?? null;
            } catch (error) {
                observation.error = error.name;
            }
            observation.snapshot = snapshot();
            return observation;
        });
        return { name: fixture.name, initial, steps };
    } finally {
        console.error = saved;
    }
}

const describeModule = () => ({
    exports: Object.keys(module), stableBinding: module.PointerLockControls === PointerLockControls,
    name: PointerLockControls.name, length: PointerLockControls.length,
    constructorExtendsControls: Object.getPrototypeOf(PointerLockControls) === Controls,
    prototypeExtendsControls: Object.getPrototypeOf(PointerLockControls.prototype) === Controls.prototype,
    prototypeConstructor: PointerLockControls.prototype.constructor === PointerLockControls,
    source: PointerLockControls.toString(),
    overrides: methods.map(name => {
        const { value, enumerable, writable, configurable } = Object.getOwnPropertyDescriptor(PointerLockControls.prototype, name);
        return [value.name, value.length, enumerable, writable, configurable, value.toString()];
    })
});
const run = () => ({ module: describeModule(), fixtures: fixtures.map(runFixture) });
const expected = run();
assert.deepEqual(run(), expected, 'The upstream replay must be deterministic');
assert.equal(inspectNumberTransport(expected).rawSpecialNumberCount, 0, 'Encode special numbers before JSON transport');
const [defaults, rotation, translation, events, lifecycle] = expected.fixtures;
assert.equal(defaults.steps[0].error, 'TypeError');
assert.deepEqual(defaults.steps[4].result, [true, [0, 0, -1]]);
assert.deepEqual(defaults.steps[7].snapshot.effects, [['surface', 'requestPointerLock', ['unadjustedMovement'], false]]);
assert.deepEqual(rotation.steps[2].snapshot.effects, [['control', 'lock', false, true, false]]);
assert.deepEqual(rotation.steps[3].snapshot.quaternion, rotation.initial.quaternion);
assert.notDeepEqual(rotation.steps[4].snapshot.quaternion, rotation.initial.quaternion);
assert.deepEqual(rotation.steps[7].snapshot.quaternion, rotation.steps[4].snapshot.quaternion);
assert.notDeepEqual(rotation.steps[19].snapshot.quaternion, rotation.steps[17].snapshot.quaternion);
assert.deepEqual(rotation.steps[21].snapshot.quaternion, ['#NaN', '#NaN', '#NaN', '#NaN']);
assert.deepEqual(translation.steps[6].snapshot.matrixRight, [1, 0, 0]);
assert.notDeepEqual(translation.steps[8].snapshot.matrixRight, [1, 0, 0]);
assert.deepEqual(events.steps[1].snapshot.effects, [['error', 'THREE.PointerLockControls: Unable to use Pointer Lock API']]);
assert.equal(events.steps[9].error, 'TypeError');
assert.deepEqual(events.steps[9].snapshot.hostLock, [true, false]);
assert.equal(events.steps[9].snapshot.state.isLocked, false);
assert.deepEqual(events.steps[12].snapshot.effects, [['control', 'lock', false, true, true]]);
assert.equal(events.steps[14].snapshot.effects[0][4], true);
assert.equal(events.steps[16].error, 'TypeError');
assert.equal(events.steps[16].snapshot.state.isLocked, true);
assert.deepEqual(lifecycle.steps[14].snapshot.hostLock, [false, true]);
assert.deepEqual(lifecycle.steps[15].snapshot.quaternion, lifecycle.steps[14].snapshot.quaternion);
assert.equal(lifecycle.steps[16].snapshot.state.isLocked, true);

if (output) fs.mkdirSync(output);
const save = (name, value) => {
    if (output) fs.writeFileSync(path.join(output, `${name}.json`), `${JSON.stringify(value, null, 2)}\n`);
};
save('input', fixtures);
save('expected', expected);
if (probe) {
    for (const [camera, args] of [['managed', []], ['typed', ['--typed-camera']]]) {
        const actual = JSON.parse(execFileSync(path.resolve(probe), args,
            { input: JSON.stringify(fixtures), encoding: 'utf8', maxBuffer: 16 * 1024 * 1024 }));
        const differences = strictDifferences(expected, actual);
        save(`actual-${camera}`, actual);
        save(`differences-${camera}`, differences);
        if (differences.length) assert.fail(`PointerLockControls (${camera}) differs at ${differences.length} paths:\n${JSON.stringify(differences.slice(0, 15), null, 2)}`);
    }
}
const actions = fixtures.reduce((count, fixture) => count + fixture.steps.length, 0);
console.log(`PointerLockControls ${probe ? 'exact C++ parity with managed and typed cameras' : 'upstream replay'} (${fixtures.length} scenarios, ${actions} actions)`);
