import assert from 'node:assert/strict';
import {execFileSync} from 'node:child_process';
import path from 'node:path';
import {pathToFileURL} from 'node:url';

const [, , sourceDir, probe] = process.argv;
const fromSource = relative => import(pathToFileURL(path.resolve(sourceDir, relative)).href);
const {Box3, BufferGeometry, Float32BufferAttribute, Group, Mesh, Ray, Sphere, Triangle, Vector3} =
    await fromSource('build/three.module.js');
const {Octree} = await fromSource('examples/jsm/math/Octree.js');
const {Capsule} = await fromSource('examples/jsm/math/Capsule.js');

const v = (...xyz) => new Vector3(...xyz);
const vector = value => value.toArray().map(n => Number.isFinite(n) ? n : String(n));
const box = b => [vector(b.min), vector(b.max)];
const triangle = t => [vector(t.a), vector(t.b), vector(t.c)];
const collision = hit => hit && (hit.point ? [vector(hit.normal), vector(hit.point), hit.depth] : [vector(hit.normal), hit.depth]);
const rayHit = hit => hit && [hit.distance, vector(hit.position), triangle(hit.triangle)];

function geometryCases() {
    const tree = new Octree();
    tree.trianglesPerLeaf = 1;
    tree.maxLevel = 1;
    const make = z => new Triangle(v(-2, -2, z), v(2, -2, z), v(0, 2, z));
    const originals = [make(0), make(1), make(0)];
    for (const item of originals) tree.addTriangle(item);
    tree.addTriangle(originals[0]);
    tree.build();
    const down = new Ray(v(0, 0, 3), v(0, 0, -1));
    const up = new Ray(v(0, 0, -3), v(0, 0, 1));
    const volume = new Box3(v(-.25, -.25, -.125), v(.25, .25, .5));
    const outside = new Box3(v(4, 4, 4), v(5, 5, 5));
    const face = new Sphere(v(0, 0, .25), .5);
    const edge = new Sphere(v(0, -2.2, .25), .5);
    const vertical = new Capsule(v(0, 0, .25), v(0, 0, .75), .5);
    const parallel = new Capsule(v(-.25, -2.25, .25), v(.25, -2.25, .25), .5);
    const behind = new Capsule(v(0, 0, -.25), v(0, 0, -.5), .5);
    const rays = [originals[1]], spheres = [], boxes = [], capsules = [];
    tree.getRayTriangles(down, rays);
    tree.getSphereTriangles(face, spheres);
    tree.getBoxTriangles(volume, boxes);
    tree.getCapsuleTriangles(vertical, capsules);
    const ids = list => list.map(item => originals.indexOf(item));
    const child = node => [box(node.box), ids(node.triangles), node.subTrees.map(child), node.trianglesPerLeaf, node.maxLevel];
    const nearest = tree.rayIntersect(down);
    const result = {
        structure: child(tree),
        bounds: box(tree.bounds),
        candidates: [ids(rays), ids(spheres), ids(boxes), ids(capsules)],
        rays: [rayHit(nearest), ids([nearest.triangle]), rayHit(tree.rayIntersect(up))],
        triangleHits: [
            collision(tree.triangleBoxIntersect(volume, originals[0])), collision(tree.triangleBoxIntersect(outside, originals[0])),
            collision(tree.triangleSphereIntersect(face, originals[0])), collision(tree.triangleSphereIntersect(edge, originals[0])),
            collision(tree.triangleCapsuleIntersect(vertical, originals[0])),
            collision(tree.triangleCapsuleIntersect(parallel, originals[0])),
            collision(tree.triangleCapsuleIntersect(behind, originals[0]))
        ],
        collisions: [collision(tree.boxIntersect(volume)), collision(tree.boxIntersect(outside)),
            collision(tree.sphereIntersect(face)), collision(tree.capsuleIntersect(vertical))]
    };
    tree.clear();
    result.clear = [tree.box === null, tree.bounds.isEmpty(), tree.subTrees.length === 0, tree.triangles.length === 0,
        tree.split(0) === undefined, rayHit(tree.rayIntersect(down))];
    return result;
}

function graphCases() {
    const root = new Group(), sub = new Group();
    root.position.set(0, 0, 3);
    sub.position.set(0, 0, 2);
    root.add(sub);
    function make(x, indexed, layer) {
        const geometry = new BufferGeometry();
        geometry.setAttribute('position', new Float32BufferAttribute([-1, -1, 0, 1, -1, 0, 0, 1, 0], 3));
        if (indexed) geometry.setIndex([0, 2, 1]);
        const mesh = new Mesh(geometry);
        mesh.position.set(x, 0, 0);
        mesh.layers.set(layer);
        sub.add(mesh);
    }
    make(0, true, 0);
    make(4, false, 0);
    make(8, false, 1);
    const tree = new Octree().fromGraphNode(sub);
    const up = new Ray(v(0, 0, 0), v(0, 0, 1));
    const down = new Ray(v(4, 0, 10), v(0, 0, -1));
    const excluded = new Ray(v(8, 0, 10), v(0, 0, -1));
    const result = [box(tree.bounds), rayHit(tree.rayIntersect(up)), rayHit(tree.rayIntersect(down)), rayHit(tree.rayIntersect(excluded))];
    tree.clear().layers.set(1);
    tree.fromGraphNode(sub);
    result.push(box(tree.bounds), rayHit(tree.rayIntersect(down)), rayHit(tree.rayIntersect(excluded)));
    return result;
}

const actual = JSON.parse(execFileSync(path.resolve(probe), {encoding: 'utf8'}));
const expected = {geometry: geometryCases(), graph: graphCases()};
function compare(a, e, field) {
    if (typeof e === 'number') assert.ok(typeof a === 'number' && Math.abs(a - e) <= 1e-12, field + ': ' + a + ' != ' + e);
    else if (e !== null && typeof e === 'object') {
        assert.deepEqual(Object.keys(a).sort(), Object.keys(e).sort(), field);
        for (const key of Object.keys(e)) compare(a[key], e[key], field + '.' + key);
    } else assert.equal(a, e, field);
}
compare(actual, expected, 'Octree');
