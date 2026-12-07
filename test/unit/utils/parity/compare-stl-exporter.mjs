// Differential check for the native STLExporter port.
// The pinned module's bare "three" import is resolved to the pinned build.
import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import fs from 'node:fs';
import path from 'node:path';
import { pathToFileURL } from 'node:url';

const [ upstream, probe ] = process.argv.slice(2);
const lock = (await import('../../../../upstream.json', { with: { type: 'json' } })).default;
assert.equal(execFileSync('git', [ '-C', upstream, 'rev-parse', 'HEAD' ], { encoding: 'utf8' }).trim(), lock.commit);

const threeUrl = pathToFileURL(path.join(upstream, 'build/three.module.js')).href;
const THREE = await import(threeUrl);
const sourcePath = path.join(upstream, 'examples/jsm/exporters/STLExporter.js');
const rewritten = fs.readFileSync(sourcePath, 'utf8').replace(/from 'three'/g, `from '${threeUrl}'`);
const moduleUrl = `data:text/javascript;base64,${Buffer.from(rewritten, 'utf8').toString('base64')}`;
const { STLExporter } = await import(moduleUrl);

const geometry = new THREE.BoxGeometry();
const mesh = new THREE.Mesh(geometry);
mesh.matrixWorld.makeTranslation(1, 2, 3);
const scene = new THREE.Scene();
scene.add(mesh);

const exporter = new STLExporter();
const ascii = exporter.parse(scene);
const binaryView = exporter.parse(scene, { binary: true });
const binaryBytes = Array.from(new Uint8Array(binaryView.buffer));

const expected = {
  ascii,
  lineCount: (ascii.match(/\n/g) ?? []).length,
  startsWithSolid: ascii.startsWith('solid exported\n'),
  endsWithEndsolid: ascii.endsWith('endsolid exported\n'),
  binaryBytes,
  binarySize: binaryBytes.length
};
function snapshot(subject, key) {
  for (const binary of [ false, true ]) {
    const field = key + (binary ? 'Binary' : 'Ascii');
    try {
      const result = exporter.parse(subject, { binary });
      expected[field] = binary ? Array.from(new Uint8Array(result.buffer)) : result;
    } catch (error) {
      expected[field] = error.name;
    }
  }
}

const triangle = new THREE.BufferGeometry();
triangle.setAttribute('position', new THREE.Float32BufferAttribute([ 0, 0, 0, 1, 0, 0, 0, 1, 0 ], 3));
triangle.setAttribute('skinIndex', new THREE.Uint16BufferAttribute([ 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0 ], 4));
triangle.setAttribute('skinWeight', new THREE.Float32BufferAttribute([ 1, 0, 0, 0, 1, 0, 0, 0, .5, .5, 0, 0 ], 4));
const skin = new THREE.SkinnedMesh(triangle);
const first = new THREE.Bone();
const second = new THREE.Bone();
skin.add(first, second);
skin.bind(new THREE.Skeleton([ first, second ]));
skin.position.set(3, 1, -2);
first.position.set(0, 0, 1);
second.position.set(0, 2, 0);
skin.updateMatrixWorld(true);
snapshot(skin, 'weighted');
triangle.setIndex([ 2, 1, 0 ]);
snapshot(skin, 'indexedWeighted');

const missing = new THREE.BufferGeometry();
// Construct a valid Mesh first and then remove its geometry so the exporter encounters it.
const missingGeometry = new THREE.Mesh();
missingGeometry.geometry = null;
snapshot(missingGeometry, 'missingGeometry');
snapshot(new THREE.Mesh(missing), 'missingPosition');
missing.setIndex([]);
snapshot(new THREE.Mesh(missing), 'emptyIndex');
missing.setIndex([ 0, 1, 2 ]);
snapshot(new THREE.Mesh(missing), 'indexedMissingPosition');

const incomplete = new THREE.BufferGeometry();
incomplete.setAttribute('position', new THREE.Float32BufferAttribute([ 0, 0, 0, 1, 0, 0 ], 3));
snapshot(new THREE.Mesh(incomplete), 'incomplete');
triangle.setIndex([ 0, 1 ]);
snapshot(new THREE.Mesh(triangle), 'indexedIncomplete');

const large = new THREE.BufferGeometry();
const largestFloat = Math.fround(3.4028234663852886e38);
large.setAttribute('position', new THREE.BufferAttribute(
  new Float64Array([ 0, 0, 0, largestFloat + 2 ** 102, 0, 0, -largestFloat * 2, 1, 0 ]), 3));
snapshot(new THREE.Mesh(large), 'float32Overflow');

const actual = JSON.parse(execFileSync(path.resolve(probe), { encoding: 'utf8' }));
assert.deepEqual(Object.keys(actual).sort(), Object.keys(expected).sort());
for (const [ key, value ] of Object.entries(expected)) assert.deepEqual(actual[key], value, key);
console.log(`STLExporter parity passed (${Object.keys(expected).length} comparisons)`);
