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
assert(upstream, 'Usage: node compare-first-person-controls.mjs --upstream <threejs-source-dir> [--probe <exe>] [--output <dir>]');
process.env.THREEJS_SOURCE_DIR = path.resolve(upstream);
const { upstreamModule, upstreamModuleURL } = await import('./threejs-source.mjs');
const source = 'examples/jsm/controls/FirstPersonControls.js';
assert.equal(execFileSync('git', ['-C', path.resolve(upstream), 'status', '--porcelain', '--untracked-files=no', '--', source],
    { encoding: 'utf8' }).trim(), '', 'Pinned FirstPersonControls.js must be clean');
const hook = registerHooks({
    resolve(specifier, context, next) {
        if (specifier === 'three') return { url: upstreamModuleURL('src/Three.js'), shortCircuit: true };
        return next(specifier, context);
    }
});
const { Controls, OrthographicCamera, PerspectiveCamera, Vector3 } = await upstreamModule('src/Three.js');
const module = await upstreamModule(source);
const { FirstPersonControls } = module;
hook.deregister();

const methods = ['connect', 'disconnect', 'dispose', 'lookAt', 'update', '_setOrientation', 'handleResize'];
const properties = [
    'enabled', 'state', 'movementSpeed', 'lookSpeed', 'dampingFactor', 'lookVertical', 'autoForward',
    'heightSpeed', 'heightCoef', 'heightMin', 'heightMax', 'constrainVertical', 'verticalMin', 'verticalMax',
    'mouseDragOn', '_pointerX', '_pointerY', '_pointerDownX', '_pointerDownY', '_pointerCount', '_keyForward',
    '_keyBackward', '_pointerForward', '_pointerBackward', '_moveLeft', '_moveRight', '_moveUp', '_moveDown',
    '_lat', '_lon', '_lonVelocity', '_latVelocity'
];

const encode = number => Object.is(number, -0) ? '#-0' : Number.isNaN(number) ? '#NaN'
    : number === Infinity ? '#Infinity' : number === -Infinity ? '#-Infinity' : number;
const event = (target, type, event = {}) => ({ op: 'event', target, type, event });
const down = code => event('window', 'keydown', { code });
const up = code => event('window', 'keyup', { code });
const pointer = (type, x, y, button = 0, pointerId = 1, pointerType = 'mouse', target = type === 'pointerdown' ? 'surface' : 'document') =>
    event(target, type, { pageX: x, pageY: y, clientX: x - 11, clientY: y + 19, button, pointerId, pointerType });
const touch = (type, id, x, y) => pointer(type, x, y, 0, id, 'touch');
const call = (method, ...args) => ({ op: 'call', method, args });
const update = delta => call('update', delta);
const set = values => ({ op: 'set', values });
const vectorLook = (...args) => ({ op: 'vector', method: 'lookAt', args });

const fixtures = [
    {
        name: 'defaults without element, lookAt overloads and disposal on null',
        connected: false, position: [5, -2, 11], lookTarget: [-6, 1, 3],
        steps: [call('handleResize'), call('dispose'), call('lookAt', null), vectorLook(3, 9, 1), call('lookAt', -2, -3, -8),
            update(0), call('connect', 'surface'), call('dispose')]
    },
    {
        name: 'heading aligned keys normalize diagonals and use world height',
        camera: 'orthographic', position: [3, 4, 10], lookTarget: [-4, 11, -5], up: [0.2, 1, 0.3],
        steps: [set({ movementSpeed: 3, dampingFactor: 1 }), down('KeyW'), down('ArrowRight'), down('KeyR'), update(0.5),
            up('ArrowUp'), up('KeyD'), up('KeyR'), down('ArrowDown'), down('KeyF'), update(0.25),
            up('KeyS'), up('KeyF'), down('KeyA'), update(0.25), up('ArrowLeft'), update(0.25),
            set({ autoForward: true, heightSpeed: true, heightMin: 1, heightMax: 2, heightCoef: 5 }), update(0.125),
            down('KeyW'), down('KeyS'), update(0.125), up('KeyW'), update(0.125), up('KeyS')]
    },
    {
        name: 'mouse drive uses view direction, key gating and damped look',
        position: [2, 1, 6], lookTarget: [1, 6, -2],
        steps: [set({ lookSpeed: 0.35, dampingFactor: 0.5, movementSpeed: 2 }),
            down('KeyW'), pointer('pointerdown', 49, 83), pointer('pointermove', 121, 100), update(0.25),
            up('KeyW'), update(0.25), pointer('pointerup', 121, 100), update(0.25),
            pointer('pointerdown', 30, 80, 2), pointer('pointermove', 10, 140, 2), update(0.5),
            pointer('pointercancel', 10, 140, 2), update(0.25),
            pointer('pointerdown', 11, 12, 1), pointer('pointermove', 25, 30, 1), update(0.25),
            pointer('pointerup', 25, 30, 1), update(0.25)]
    },
    {
        name: 'multiple touch points, stale moves and cancel restore input state',
        position: [0, 1, 10], lookTarget: [0, 5, 0],
        steps: [set({ dampingFactor: 1, lookSpeed: 0.15 }), pointer('pointermove', 10, 20), touch('pointerdown', 7, 10, 20),
            update(0.5), touch('pointerdown', 8, 20, 30), touch('pointermove', 8, 30, 40), update(0.25),
            touch('pointerdown', 9, 40, 50), update(0.25), touch('pointercancel', 7, 10, 20), update(0.25),
            touch('pointerup', 8, 30, 40), update(0.25), touch('pointercancel', 9, 40, 50),
            touch('pointermove', 9, 100, 100), touch('pointerup', 9, 100, 100), update(0.25)]
    },
    {
        name: 'strict enabled check, vertical clamp and singular limits',
        position: [0, 2, 0], lookTarget: [0, 0, -5],
        steps: [event('surface', 'contextmenu'), set({ enabled: false, dampingFactor: 1, lookSpeed: 1 }),
            event('surface', 'contextmenu'), down('KeyR'), pointer('pointerdown', 5, 5, 1), pointer('pointermove', 5, -500, 1), update(0.5),
            set({ enabled: 0 }), event('surface', 'contextmenu'), update(0.5), up('KeyR'), pointer('pointermove', 5, 500, 1), update(0.5),
            set({ lookVertical: false }), pointer('pointermove', 39, -900, 1), update(0.5),
            set({ lookVertical: true, constrainVertical: true, verticalMin: 0.3, verticalMax: 1.7 }),
            vectorLook(2, 1, -3), pointer('pointermove', 12, 30, 1), update(0.01),
            set({ verticalMin: 1, verticalMax: 1 }), pointer('pointermove', 5, 5, 1), update(0.25),
            pointer('pointercancel', 5, 5, 1)]
    },
    {
        name: 'disposal and reconnect move listeners to the new owner document',
        steps: [call('disconnect'), pointer('pointerdown', 0, 0), down('KeyW'), update(0.5),
            call('connect', 'alternate'), pointer('pointerdown', 0, 0),
            pointer('pointerdown', 20, 40, 0, 11, 'mouse', 'alternate'), pointer('pointermove', 90, 80), update(0.25),
            pointer('pointermove', 22, 47, 0, 11, 'mouse', 'alternateDocument'), update(0.25),
            pointer('pointerup', 22, 47, 0, 11, 'mouse', 'alternateDocument'), down('ArrowUp'), update(0.25),
            call('dispose'), up('ArrowUp'), pointer('pointerdown', 30, 30, 2, 11, 'mouse', 'alternate'),
            event('alternate', 'contextmenu'), update(0.25)]
    }
];

function eventTarget(name, logs) {
    const map = new Map();
    return {
        name, style: { touchAction: '' },
        addEventListener(type, listener) {
            logs.push([name, 'addEventListener', type, listener.name]);
            if (!map.has(type)) map.set(type, new Set());
            map.get(type).add(listener);
        },
        removeEventListener(type, listener) {
            logs.push([name, 'removeEventListener', type, listener.name]);
            map.get(type)?.delete(listener);
        },
        dispatch(type, fields) {
            const event = { ...fields, type, target: this, defaultPrevented: false, preventDefault() { this.defaultPrevented = true; } };
            for (const listener of map.get(type) ?? []) listener.call(this, event);
            return event.defaultPrevented;
        },
        focus() { logs.push([name, 'focus']); },
        setPointerCapture(id) { logs.push([name, 'setPointerCapture', id]); },
        releasePointerCapture(id) { logs.push([name, 'releasePointerCapture', id]); }
    };
}

function runFixture(fixture) {
    const effects = [];
    const targets = Object.fromEntries(['window', 'document', 'surface', 'alternateDocument', 'alternate'].map(name => [name, eventTarget(name, effects)]));
    targets.surface.ownerDocument = targets.document;
    targets.alternate.ownerDocument = targets.alternateDocument;
    const savedWarn = console.warn;
    Object.assign(globalThis, { window: targets.window, document: targets.document });
    console.warn = message => effects.push(['warn', message]);

    try {
        const camera = fixture.camera === 'orthographic' ? new OrthographicCamera(-4, 4, 3, -3, 0.1, 1000)
            : new PerspectiveCamera(50, 4 / 3, 0.1, 1000);
        camera.position.set(...(fixture.position ?? [4, 3, 9]));
        camera.up.set(...(fixture.up ?? [0, 1, 0]));
        if (fixture.lookTarget) camera.lookAt(...fixture.lookTarget);
        const controls = fixture.connected === false ? new FirstPersonControls(camera) : new FirstPersonControls(camera, targets.surface);
        for (const type of ['start', 'change', 'end']) {
            controls.addEventListener(type, event => effects.push(['control', event.type, event.target === controls]));
        }
        const snapshot = () => ({
            position: camera.position.toArray().map(encode), quaternion: camera.quaternion.toArray().map(encode),
            velocity: controls._velocity.toArray().map(encode), objectIdentity: controls.object === camera,
            element: controls.domElement === null ? null : controls.domElement.name,
            touchAction: [targets.surface.style.touchAction, targets.alternate.style.touchAction],
            state: Object.fromEntries(properties.map(key => [key, encode(controls[key])])), effects: effects.splice(0)
        });
        const initial = snapshot();
        const steps = fixture.steps.map(step => {
            const observation = {};
            try {
                let result;
                if (step.op === 'set') Object.assign(controls, step.values);
                else if (step.op === 'event') result = targets[step.target].dispatch(step.type, step.event);
                else {
                    const args = step.op === 'vector' ? [new Vector3(...step.args)] : step.method === 'connect' ? [targets[step.args[0]]] : step.args;
                    result = controls[step.method](...args);
                }
                observation.result = result === controls ? 'self' : result ?? null;
            } catch (error) {
                observation.error = error.name;
            }
            observation.snapshot = snapshot();
            return observation;
        });
        return { name: fixture.name, initial, steps };
    } finally {
        console.warn = savedWarn;
        delete globalThis.window;
        delete globalThis.document;
    }
}

const describeModule = () => ({
    exports: Object.keys(module), stableBinding: module.FirstPersonControls === FirstPersonControls,
    name: FirstPersonControls.name, length: FirstPersonControls.length,
    constructorExtendsControls: Object.getPrototypeOf(FirstPersonControls) === Controls,
    prototypeExtendsControls: Object.getPrototypeOf(FirstPersonControls.prototype) === Controls.prototype,
    prototypeConstructor: FirstPersonControls.prototype.constructor === FirstPersonControls,
    source: FirstPersonControls.toString(),
    overrides: methods.map(name => {
        const { value, enumerable, writable, configurable } = Object.getOwnPropertyDescriptor(FirstPersonControls.prototype, name);
        return [value.name, value.length, enumerable, writable, configurable, value.toString()];
    })
});
const run = () => ({ module: describeModule(), fixtures: fixtures.map(runFixture) });
const expected = run();
assert.deepEqual(run(), expected, 'The upstream replay must be deterministic');
assert.equal(inspectNumberTransport(expected).rawSpecialNumberCount, 0, 'Encode special numbers before JSON transport');
const [defaults, drive, mouse, touches, vertical, lifecycle] = expected.fixtures;
assert.deepEqual(defaults.steps[0].snapshot.effects, [['warn', 'THREE.FirstPersonControls: handleResize() has been removed.']]);
assert.equal(defaults.steps[1].error, 'TypeError');
assert.equal(defaults.steps[3].result, 'self');
assert(drive.steps[4].snapshot.velocity[1] > 0 && drive.steps[10].snapshot.velocity[1] < 0);
assert.notDeepEqual(drive.steps[4].snapshot.position, drive.initial.position);
assert.equal(mouse.steps[2].snapshot.state._pointerForward, false);
assert.deepEqual(mouse.steps[2].snapshot.effects, [['surface', 'focus'], ['surface', 'setPointerCapture', 1]]);
assert.equal(mouse.steps[9].snapshot.state._pointerBackward, true);
assert.equal(touches.steps[9].snapshot.state._pointerBackward, false);
assert.equal(touches.steps[11].snapshot.state._pointerForward, true);
assert.equal(vertical.steps[0].result, true);
assert.equal(vertical.steps[2].result, false);
assert.deepEqual(vertical.steps[6].snapshot.position, vertical.initial.position);
assert.equal(vertical.steps[9].snapshot.state._lat, 85);
assert.equal(vertical.steps[12].snapshot.state._lat, -85);
assert.equal(vertical.steps[22].snapshot.state._lat, '#NaN');
assert.equal(lifecycle.steps[10].snapshot.state._pointerX, 2);
assert.deepEqual(lifecycle.steps[14].snapshot.touchAction, ['', '']);
assert(lifecycle.steps.every(step => !step.snapshot.effects.some(([target]) => target === 'control')));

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
        if (differences.length) assert.fail(`FirstPersonControls (${camera}) differs at ${differences.length} paths:\n${JSON.stringify(differences.slice(0, 15), null, 2)}`);
    }
}
const actions = fixtures.reduce((count, fixture) => count + fixture.steps.length, 0);
console.log(`FirstPersonControls ${probe ? 'exact C++ parity with managed and typed cameras' : 'upstream replay'} (${fixtures.length} scenarios, ${actions} actions)`);
