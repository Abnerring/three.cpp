import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import path from 'node:path';
import { pathToFileURL } from 'node:url';

const [upstream, probe] = process.argv.slice(2);
const lock = JSON.parse(readFileSync(new URL('../../../../upstream.json', import.meta.url)));
assert.equal(execFileSync('git', ['-C', upstream, 'rev-parse', 'HEAD'], { encoding: 'utf8' }).trim(), lock.commit);
const from = name => import(pathToFileURL(path.join(upstream, 'src', name)));
const { default: XRManager } = await from('renderers/common/XRManager.js');
const { default: Renderer } = await from('renderers/common/Renderer.js');
const { default: QuadMesh } = await from('renderers/common/QuadMesh.js');
const { WebGPUCoordinateSystem } = await from('constants.js');
const { Object3D } = await from('core/Object3D.js');
const { PerspectiveCamera } = await from('cameras/PerspectiveCamera.js');
const { OrthographicCamera } = await from('cameras/OrthographicCamera.js');

function run(stereo, orthographic) {
    const xr = new XRManager({});
    const trace = [];
    const session = {
        updateRenderState(depth) {
            trace.push(['depth', this === session, depth.depthNear, depth.depthFar]);
            if (this.fail) throw new TypeError('depth rejected');
            if (this.override) xr._cameraXR.near = 5;
        }
    };
    xr._session = session;
    xr._useMultiview = stereo;
    const user = orthographic ? new OrthographicCamera(-2, 2, 3, -3, 0.2, 150) : new PerspectiveCamera(66, 1.2, 0.2, 150);
    user.zoom = 1.75;
    user.layers.mask = 2147483657;
    const rig = xr.getCamera(), left = xr._cameraL, right = xr._cameraR;
    rig.cameras = stereo ? [left, right] : [left];
    rig.matrix.makeTranslation(0.25, 1.6, -3);
    left.matrix.makeTranslation(-0.032, 1.6, -3);
    right.matrix.makeTranslation(0.04, 1.58, -2.9);
    left.projectionMatrix.makePerspective(-0.9, 1.1, 1.6, -0.8, 1, 90);
    right.projectionMatrix.makePerspective(-1.2, 0.8, 1.1, -1.3, 1, 120);
    for (const eye of [left, right]) eye.projectionMatrixInverse.copy(eye.projectionMatrix).invert();

    const child = new Object3D();
    child.position.set(0, 1, 2);
    user.add(child);
    if (stereo) {
        const parent = new Object3D();
        parent.position.set(3, 4, -2);
        parent.quaternion.set(0, 0, 1, 0);
        parent.scale.set(2, 2, 2);
        parent.add(user);
        parent.updateMatrixWorld(true);
    }

    function observe(owner, method, label) {
        const original = owner[method];
        owner[method] = function (...args) {
            trace.push([label, this === owner]);
            return original.apply(this, args);
        };
    }
    observe(rig.matrixWorld, stereo ? 'multiplyMatrices' : 'copy', 'rig world');
    observe(left.matrixWorld, stereo ? 'multiplyMatrices' : 'copy', 'left world');
    observe(right.matrixWorld, stereo ? 'multiplyMatrices' : 'copy', 'right world');
    observe(user, 'updateMatrixWorld', 'user world');
    observe(child, 'updateMatrixWorld', 'child world');
    observe(rig.projectionMatrix, 'copy', 'rig projection');
    observe(user.projectionMatrixInverse, 'copy', 'user inverse projection');

    const matrices = (camera, ...names) => Object.fromEntries(names.map(name =>
        [name, camera[name].toArray().map(value => Object.is(value, -0) ? '-0' : value)]));
    const result = {};
    result.returned = xr.updateCamera(user) === undefined;
    const settings = xr._currentCameraSettings;
    result.settings = settings && [settings.camera === user, settings.fov, settings.zoom];
    result.first = [rig.layers.mask, left.layers.mask, right.layers.mask, rig.isMultiViewCamera, user.fov ?? null, user.zoom];
    result.rig = matrices(rig, 'matrixWorld', 'matrixWorldInverse', 'projectionMatrix', 'projectionMatrixInverse');
    result.left = matrices(left, 'matrixWorld', 'matrixWorldInverse');
    result.right = matrices(right, 'matrixWorld', 'matrixWorldInverse');
    result.user = matrices(user, 'matrix', 'matrixWorld', 'matrixWorldInverse', 'projectionMatrix', 'projectionMatrixInverse');
    result.child = matrices(child, 'matrixWorld');
    xr.updateCamera(user);
    user.near = 3;
    user.far = 400;
    session.override = true;
    xr._useMultiview = false;
    xr.updateCamera(user);
    result.depth = [xr._currentDepthNear, xr._currentDepthFar, left.near, right.near, rig.near,
        left.far, right.far, rig.far, rig.isMultiViewCamera, xr._currentCameraSettings === settings];
    user.near = 9;
    session.fail = true;
    let rejected = false;
    try { xr.updateCamera(user); } catch (error) { if (!(error instanceof TypeError)) throw error; rejected = true; }
    result.rejected = [rejected, xr._currentDepthNear, rig.near, left.near];
    result.trace = trace;
    return result;
}

function outputCameraFrames() {
    const camera = new QuadMesh().camera;
    const renderer = { coordinateSystem: WebGPUCoordinateSystem, xr: { enabled: false } };
    return [true, false, true].map(presenting => {
        renderer.xr.isPresenting = presenting;
        const selected = Renderer.prototype._updateCamera.call(renderer, camera, presenting);
        return [selected === camera, camera.coordinateSystem, camera.projectionMatrix.elements[14] || 0];
    });
}

const expected = [run(false, false), run(true, false), run(false, true), outputCameraFrames()];
const actual = JSON.parse(execFileSync(probe, [], { encoding: 'utf8' }));
assert.deepEqual(actual, expected);
console.log('XR camera matrices, update order and cold/warm fullscreen camera projections match three.js.');
