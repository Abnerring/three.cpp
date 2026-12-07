import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { parseArgs } from 'node:util';
import { fixtures } from './orbit-controls-fixtures.mjs';
import { inspectNumberTransport, strictDifferences } from './strict-parity.mjs';

const { values: { upstream, probe, output } } = parseArgs({ options: {
    upstream: { type: 'string' },
    probe: { type: 'string' },
    output: { type: 'string' }
} });
assert(upstream, 'Usage: node compare-orbit-controls.mjs --upstream <threejs-source-dir> [--probe <exe>] [--output <dir>]');
process.env.THREEJS_SOURCE_DIR = path.resolve(upstream);
if (output) fs.mkdirSync(output);
const writeEvidence = (name, value) => {
    if (output) fs.writeFileSync(path.join(output, `${name}.json`), `${JSON.stringify(value, null, 2)}\n`);
};
const { runOrbitControlsFixtures } = await import('./orbit-controls-oracle.mjs');

const input = fixtures();
assert(input.length > 0);
assert.equal(new Set(input.map(fixture => fixture.name)).size, input.length);
const expected = runOrbitControlsFixtures(input);
assert.deepEqual(runOrbitControlsFixtures(fixtures()), expected, 'Upstream replay differs');
assert.equal(inspectNumberTransport(expected).rawSpecialNumberCount, 0,
    'Encode special numbers explicitly before sending them through JSON');

writeEvidence('input', input);
writeEvidence('expected', expected);
const observations = input.reduce((count, fixture) => count + fixture.steps.length, 0);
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
                const index = Number(/^\$\["(\d+)"\]/.exec(difference.path)?.[1]);
                return { scenario: input[index]?.name, ...difference };
            });
            assert.fail(`OrbitControls with a ${camera} camera differs at ${differences.length} paths:\n${JSON.stringify(details, null, 2)}`);
        }
    }
}
console.log(`OrbitControls ${probe ? 'exact C++ parity with managed and typed cameras' : 'upstream oracle replay'}: `
    + `${input.length} scenarios, ${observations} actions (${process.version})`);
