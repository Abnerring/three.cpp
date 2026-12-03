// Differential check for OBJ documents containing meshes, lines and points.
//
// The pinned module imports the bare "three" specifier, so its source is loaded with that import rewritten to the
// pinned build. The whole obj document is compared byte for byte, which also pins the number formatting and the
// face index packing.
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
const sourcePath = path.join(upstream, 'examples/jsm/exporters/OBJExporter.js');
const rewritten = fs.readFileSync(sourcePath, 'utf8').replace(/from 'three'/g, `from '${threeUrl}'`);
const moduleUrl = `data:text/javascript;base64,${Buffer.from(rewritten, 'utf8').toString('base64')}`;
const { OBJExporter } = await import(moduleUrl);

const geometry = new THREE.BoxGeometry();
const material = new THREE.MeshBasicMaterial();
material.name = 'mat';
const mesh = new THREE.Mesh(geometry, material);
mesh.name = 'box';
mesh.matrixWorld.makeTranslation(1, 2, 3);
const scene = new THREE.Scene();
scene.add(mesh);

const obj = new OBJExporter().parse(scene);
const expected = { obj, lineCount: (obj.match(/\n/g) ?? []).length };
const primitives = new THREE.BufferGeometry();
primitives.setAttribute('position', new THREE.Float32BufferAttribute([0,0,0, 1,0,0, 0,1,0],3));
primitives.setIndex([2,0,1]);
primitives.setAttribute('color', new THREE.Uint8BufferAttribute([0,1,2, 5,64,128, 255,17,32],3,true));
const line = new THREE.Line(primitives);
line.name = 'line';
line.matrixWorld.makeTranslation(2,4,8);
const segments = new THREE.LineSegments(primitives);
segments.name = 'odd segments';
const loop = new THREE.LineLoop(primitives);
loop.name = 'loop';
const points = new THREE.Points(primitives);
points.name = 'colors';
points.matrixWorld.makeScale(2,3,1);
const mixed = new THREE.Scene();
mixed.add(line,segments,loop,points,mesh);
const exporter = new OBJExporter();
expected.mixed = exporter.parse(mixed);
THREE.ColorManagement.enabled = false;
expected.disabledColors = exporter.parse(points);
THREE.ColorManagement.enabled = true;
const sparse = new THREE.Scene(), empty = new THREE.BufferGeometry(), missing = new THREE.BufferGeometry();
empty.setAttribute('position',new THREE.Float32BufferAttribute([],3));
sparse.add(new THREE.Points(empty),new THREE.Points(missing),new THREE.Line(empty),new THREE.LineLoop(missing));
expected.sparse = exporter.parse(sparse);
const one = new THREE.BufferGeometry();
one.setAttribute('position',new THREE.Float32BufferAttribute([2,3,4],3));
expected.plainPoint = exporter.parse(new THREE.Points(one));
for (const [key, subject] of [['missingLine',new THREE.Line(missing)],
    ['missingSegments',new THREE.LineSegments(missing)], ['missingMesh',new THREE.Mesh(missing)]]) {
    try { expected[key] = exporter.parse(subject); } catch (e) { expected[key] = e.name; }
}
const actual = JSON.parse(execFileSync(path.resolve(probe), { encoding: 'utf8' }));
assert.deepEqual(actual, expected);
console.log('OBJExporter parity passed');
