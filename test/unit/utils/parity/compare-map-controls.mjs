import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import { registerHooks } from 'node:module';
import path from 'node:path';
import { parseArgs } from 'node:util';
import { mapFixtures, missedRayScenario } from './map-controls-fixtures.mjs';
import { inspectNumberTransport, strictDifferences } from './strict-parity.mjs';

const { values: { upstream, probe, output } } = parseArgs({ options: {
    upstream: { type: 'string' },
    probe: { type: 'string' },
    output: { type: 'string' }
} });
assert(upstream, 'Usage: node compare-map-controls.mjs --upstream <threejs-source-dir> [--probe <exe>] [--output <dir>]');
process.env.THREEJS_SOURCE_DIR = path.resolve(upstream);
const { upstreamModule, upstreamModuleURL } = await import('./threejs-source.mjs');
const { runControlsFixtures } = await import('./orbit-controls-oracle.mjs');
const orbitModule = 'examples/jsm/controls/OrbitControls.js';
const mapModule = 'examples/jsm/controls/MapControls.js';
assert.equal(execFileSync('git', ['-C', path.resolve(upstream), 'status', '--porcelain', '--untracked-files=no', '--', mapModule],
    { encoding: 'utf8' }).trim(), '', 'Pinned MapControls.js must be clean');
const hook = registerHooks({
    resolve(specifier, context, next) {
        if (specifier === 'three') return { url: upstreamModuleURL('src/Three.js'), shortCircuit: true };
        return next(specifier, context);
    }
});
const map = await upstreamModule(mapModule);
const { MapControls } = map;
const { OrbitControls } = await upstreamModule(orbitModule);
hook.deregister();

const describeMap = control => ({
    instanceOfOrbit: control instanceof OrbitControls,
    screenSpacePanning: control.screenSpacePanning,
    mouseButtons: [control.mouseButtons.LEFT, control.mouseButtons.MIDDLE, control.mouseButtons.RIGHT],
    touches: [control.touches.ONE, control.touches.TWO],
    panStart: control._panStart.toArray(),
    panOffset: control._panOffset.toArray().map(value => Object.is(value, -0) ? '#-0' : value),
    panWorldStart: control._panWorldStart.toArray()
});
const describeModule = () => ({
    exports: Object.keys(map),
    identicalBinding: map.MapControls === MapControls,
    name: MapControls.name,
    length: MapControls.length,
    constructorExtendsOrbit: Object.getPrototypeOf(MapControls) === OrbitControls,
    prototypeExtendsOrbit: Object.getPrototypeOf(MapControls.prototype) === OrbitControls.prototype,
    prototypeConstructor: MapControls.prototype.constructor === MapControls,
    overrides: ['_handleMouseDownPan', '_handleMouseMovePan'].map(name => {
        const { value, enumerable, writable, configurable } = Object.getOwnPropertyDescriptor(MapControls.prototype, name);
        return [value.name, value.length, enumerable, writable, configurable];
    })
});
const run = input => ({ module: describeModule(), fixtures: runControlsFixtures(input, MapControls, describeMap) });
const input = mapFixtures();
const expected = run(input);
assert.deepEqual(run(mapFixtures()), expected, 'Upstream replay differs');
assert.deepEqual(inspectNumberTransport(expected).rawSpecialNumbers, [],
    'Encode special numbers explicitly before sending them through JSON');

// Ensure the missed move would have applied damping if it had called update().
const missedRay = expected.fixtures.find(fixture => fixture.name === missedRayScenario);
const [, anchor, , hit, skippedUpdate, , missedStart, , resumedPan] = missedRay.steps.map(step => step.snapshot);
assert.notDeepEqual(anchor.control.panWorldStart, [0, 0, 0]);
assert.notDeepEqual(hit.control.panOffset, [0, 0, 0]);
assert.deepEqual(skippedUpdate, { ...hit, effects: [] });
assert.deepEqual(missedStart.control.panWorldStart, anchor.control.panWorldStart);
assert.deepEqual(missedStart.control.panOffset, [0, 0, 0]);
assert.notDeepEqual(resumedPan.target, missedStart.target);

if (output) fs.mkdirSync(output);
const writeEvidence = (name, value) => {
    if (output) fs.writeFileSync(path.join(output, `${name}.json`), `${JSON.stringify(value, null, 2)}\n`);
};
writeEvidence('input', input);
writeEvidence('expected', expected);
if (probe) {
    const cases = [
        { camera: 'managed', args: [], suffix: '' },
        { camera: 'typed', args: ['--typed-camera'], suffix: '-typed-camera' }
    ];
    for (const { camera, args, suffix } of cases) {
        const actual = JSON.parse(execFileSync(path.resolve(probe), args, {
            input: JSON.stringify(input), encoding: 'utf8', maxBuffer: 16 * 1024 * 1024
        }));
        const differences = strictDifferences(expected, actual);
        writeEvidence(`actual${suffix}`, actual);
        writeEvidence(`differences${suffix}`, differences);
        if (differences.length > 0) {
            const details = differences.slice(0, 20).map(difference => {
                const index = Number(/^\$\["fixtures"\]\["(\d+)"\]/.exec(difference.path)?.[1]);
                return { scenario: input[index]?.name, ...difference };
            });
            assert.fail(`MapControls with a ${camera} camera differs at ${differences.length} paths:\n${JSON.stringify(details, null, 2)}`);
        }
    }
}
const observations = input.reduce((count, fixture) => count + fixture.steps.length, 0);
console.log(`MapControls ${probe ? 'exact C++ parity with managed and typed cameras' : 'upstream oracle replay'}: `
    + `${input.length} scenarios, ${observations} actions (${process.version})`);
