import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { registerHooks } from 'node:module';
import { upstream, upstreamModule, upstreamModuleURL } from './threejs-source.mjs';

const orbitModule = 'examples/jsm/controls/OrbitControls.js';
assert.equal(execFileSync('git', ['-C', upstream, 'status', '--porcelain', '--untracked-files=no', '--', orbitModule],
    { encoding: 'utf8' }).trim(), '', 'Pinned OrbitControls.js must be clean');
const hook = registerHooks({
    resolve(specifier, context, next) {
        if (specifier === 'three') return { url: upstreamModuleURL('src/Three.js'), shortCircuit: true };
        return next(specifier, context);
    }
});
const { OrbitControls } = await upstreamModule(orbitModule);
hook.deregister();
const { PerspectiveCamera } = await upstreamModule('src/cameras/PerspectiveCamera.js');
const { OrthographicCamera } = await upstreamModule('src/cameras/OrthographicCamera.js');

function createHost(fixture) {
    let effects = [];
    const targetNames = new Map();
    const dispatchers = new Map();
    function makeTarget(name) {
        const listeners = new Map();
        function observeListener(action, type, callback, options) {
            const capture = typeof options === 'boolean' ? options : Boolean(options?.capture);
            effects.push([action, name, type, capture, options?.passive ?? null]);
            let entries = listeners.get(type);
            if (!entries) listeners.set(type, entries = []);
            const matching = entries.find(entry => entry.callback === callback && entry.capture === capture);
            if (action === 'add' && !matching) entries.push({ callback, capture });
            if (action === 'remove' && matching) matching.callback = null;
        }
        const target = {
            addEventListener(type, callback, options) {
                observeListener('add', type, callback, options);
            },
            removeEventListener(type, callback, options) {
                observeListener('remove', type, callback, options);
            }
        };
        targetNames.set(target, name);
        dispatchers.set(name, (type, fields) => {
            const event = { ...fields, type, target, currentTarget: target, defaultPrevented: false,
                preventDefault() { this.defaultPrevented = true; } };
            for (const { callback } of [...(listeners.get(type) ?? [])]) callback?.call(target, event);
            return event.defaultPrevented;
        });
        return target;
    }
    const document = makeTarget('document');
    const root = makeTarget('root');
    function makeSurface(name) {
        const { clientWidth = 800, clientHeight = 600, rect = { left: 20, top: 10, width: 800, height: 600 } }
            = fixture[name] ?? {};
        return Object.assign(makeTarget(name), {
            style: { touchAction: '', cursor: '' },
            clientWidth,
            clientHeight,
            ownerDocument: document,
            getRootNode: () => root,
            getBoundingClientRect: () => ({ ...rect }),
            setPointerCapture: pointerId => effects.push(['capture', name, pointerId]),
            releasePointerCapture: pointerId => effects.push(['release', name, pointerId])
        });
    }
    const targets = {
        document, root, surface: makeSurface('surface'), alternate: makeSurface('alternate'),
        keyboard: makeTarget('keyboard'), alternateKeyboard: makeTarget('alternateKeyboard')
    };
    return {
        targets,
        targetName: target => target === null ? null : targetNames.get(target),
        dispatch: (target, type, fields) => dispatchers.get(target)(type, fields),
        observeControl: (type, correctTarget) => effects.push(['control', type, correctTarget]),
        takeEffects() {
            const recorded = effects;
            effects = [];
            return recorded;
        }
    };
}

function runFixture(fixture, Control, describe) {
    const { name, camera: cameraType = 'perspective', position = [4, 3, 9], up = [0, 1, 0], zoom = 1,
        connected = true, syncCamera = false, steps } = fixture;
    const host = createHost(fixture);
    const camera = cameraType === 'orthographic' ? new OrthographicCamera(-4, 4, 3, -3, 0.1, 1000)
        : new PerspectiveCamera(50, 4 / 3, 0.1, 1000);
    camera.position.set(...position);
    camera.up.set(...up);
    camera.zoom = zoom;
    camera.updateProjectionMatrix();
    const control = new Control(camera, connected ? host.targets.surface : null);
    if (syncCamera) camera.updateMatrixWorld();
    for (const type of ['start', 'change', 'end']) {
        control.addEventListener(type, function (event) {
            host.observeControl(event.type, event.target === this);
        });
    }
    const styleOf = ({ style }) => [style.touchAction, style.cursor];
    function snapshot() {
        return {
            position: camera.position.toArray(), quaternion: camera.quaternion.toArray(),
            target: control.target.toArray(), zoom: camera.zoom, polar: control.getPolarAngle(),
            azimuth: control.getAzimuthalAngle(), distance: control.getDistance(), state: control.state,
            domElement: host.targetName(control.domElement),
            styles: { surface: styleOf(host.targets.surface), alternate: styleOf(host.targets.alternate) },
            effects: host.takeEffects(),
            ...(describe ? { control: describe(control) } : {})
        };
    }
    function runStep(step) {
        if (step.op === 'event') return host.dispatch(step.target, step.type, step.event);
        if (step.op === 'set') {
            for (const [property, value] of Object.entries(step.values)) {
                if (property === 'target' || property === 'cursor') control[property].set(...value);
                else control[property] = value;
            }
            return null;
        }
        if (step.op === 'call') {
            const args = step.args ?? [];
            if (step.method === 'connect' || step.method === 'listenToKeyEvents') {
                return control[step.method](host.targets[args[0]]) ?? null;
            }
            return control[step.method](...args) ?? null;
        }
        throw new Error(`Unknown operation ${step.op}`);
    }
    const initial = snapshot();
    return { name, initial, steps: steps.map((step, index) => {
        try {
            const result = runStep(step);
            if (syncCamera) camera.updateMatrixWorld();
            return { result, snapshot: snapshot() };
        } catch (cause) {
            throw new Error(`${Control.name} ${name}, step ${index + 1}: ${JSON.stringify(step)}`, { cause });
        }
    }) };
}

export function runOrbitControlsFixtures(fixtures) {
    return runControlsFixtures(fixtures, OrbitControls);
}

export function runControlsFixtures(fixtures, Control, describe) {
    return fixtures.map(fixture => runFixture(fixture, Control, describe));
}
