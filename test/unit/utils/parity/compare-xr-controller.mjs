import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import path from 'node:path';
import { pathToFileURL } from 'node:url';

const [upstream, probe] = process.argv.slice(2);
const lock = JSON.parse(readFileSync(new URL('../../../../upstream.json', import.meta.url)));
assert.equal(execFileSync('git', ['-C', upstream, 'rev-parse', 'HEAD'], {encoding: 'utf8'}).trim(), lock.commit);
const {default: WebGPURenderer} = await import(pathToFileURL(path.join(upstream, 'src/renderers/webgpu/WebGPURenderer.js')));
const xr = new WebGPURenderer({canvas: {width: 8, height: 8}}).xr;

function pose(x, y, z, fields = {}, rotated = false) {
    return {transform: {matrix: [rotated ? -2 : 1,0,0,0, 0,rotated ? -3 : 1,0,0, 0,0,rotated ? 4 : 1,0, x,y,z,1]}, ...fields};
}
const gripPose = pose(2, 3, 4, {angularVelocity: {x: 3, y: 2, z: 1}}, true);
const rayPose = pose(-1, -2, -3, {linearVelocity: {x: -4, y: 5, z: 6}});
function handPoses(distance, wrist = true) {
    return {'wrist': wrist ? pose(1, 2, 3, {radius: 0.009}, true) : null,
        'index-finger-tip': pose(distance, 0, 0, {radius: 0.004}), 'thumb-tip': pose(0, 0, 0, {radius: 0.005})};
}
const steps = [
    {name: 'distinct grip and ray', grip: gripPose, ray: rayPose},
    {name: 'grip fallback and events', gripEvents: true, grip: pose(7, 8, 9, {linearVelocity: {x: 4, y: -2, z: 1}})},
    {name: 'ray without velocity', ray: pose(1, 0, 4)},
    {name: 'no grip space, angular ray velocity', noGripSpace: true, grip: gripPose,
        ray: pose(5, 0, 2, {angularVelocity: {x: 2, y: 0, z: -3}})},
    {name: 'untracked'},
    {name: 'hidden session still processes poses', visibility: 'hidden', grip: gripPose, ray: rayPose},
    {name: 'visible-blurred skips poses', visibility: 'visible-blurred', grip: gripPose, ray: rayPose},
    {name: 'null input and null frame', noInput: true},
    {name: 'joint tracking', hand: handPoses(0.016), grip: gripPose, ray: rayPose},
    {name: 'start threshold', hand: handPoses(0.015), grip: gripPose, ray: rayPose},
    {name: 'hysteresis with lost wrist', hand: handPoses(0.022, false)},
    {name: 'end threshold', hand: handPoses(0.025)},
    {name: 'above end threshold', hand: handPoses(0.025001)},
    {name: 'pinch again', hand: handPoses(0.01)},
    {name: 'missing thumb retains transform', hand: {...handPoses(0.01), 'thumb-tip': null}},
    {name: 'blurred hand', hand: handPoses(0.1), visibility: 'visible-blurred'},
    {name: 'restore before disconnect', hand: handPoses(0.1), ray: rayPose},
];

const rows = [], trace = [], eventIDs = [];
const add = (...row) => rows.push(row);
const ctl = xr._getController(5);
add('lazy controller', xr._controllers.length, 0 in xr._controllers, 4 in xr._controllers, 5 in xr._controllers,
    ctl._targetRay, ctl._grip, ctl._hand);
const ray = xr.getController(5), grip = xr.getControllerGrip(5), hand = xr.getHand(5);
ray.name = 'edited';
add('spaces', ctl === xr._getController(5), ray === xr.getController(5), grip === ctl.getGripSpace(),
    hand === ctl.getHandSpace(), ray !== grip, hand !== grip, hand !== ray, ctl._targetRay.name,
    grip.linearVelocity !== ray.linearVelocity, grip.angularVelocity !== ray.angularVelocity);
const source = {targetRaySpace: {key: 'ray'}, gripSpace: {key: 'grip'}, handedness: 'left'};
const reference = {};
const joints = ['wrist', 'index-finger-tip', 'thumb-tip'].map(jointName => ({jointName}));
const inputHand = {values() { trace.push(['joints', this === inputHand]); return joints.values(); }};
let current;
const frame = {session: {}, getPose(space, ref) {
    trace.push(['pose', this === frame, space === source[space.key === 'ray' ? 'targetRaySpace' : 'gripSpace'], space.key, ref === reference]);
    return current[space.key] ?? null;
}, getJointPose(joint, ref) {
    trace.push(['joint pose', this === frame, joints.includes(joint), joint.jointName, ref === reference]);
    return current.hand[joint.jointName];
}};

function listen(group, label) {
    for (const type of ['connected', 'disconnected', 'move', 'gripUpdated', 'pinchstart', 'pinchend', 'probe']) {
        group.addEventListener(type, function (event) {
            if (!eventIDs.includes(event)) eventIDs.push(event);
            trace.push([event.type, label, eventIDs.indexOf(event), this === group, event.target === group,
                event.data === source, event.handedness ?? null, ray.visible, grip.visible, hand.visible, hand.inputState.pinching]);
        });
    }
}
for (const [group, label] of [[ray, 'ray'], [grip, 'grip'], [hand, 'hand']]) listen(group, label);
function snapshot(group) {
    return [group.type, group.isGroup, group.visible, group.matrixAutoUpdate, group.matrixWorldNeedsUpdate,
        group.position.toArray(), group.quaternion.toArray(), group.scale.toArray(), group.matrix.toArray(),
        group.hasLinearVelocity ?? null, group.linearVelocity?.toArray() ?? null, group.hasAngularVelocity ?? null,
        group.angularVelocity?.toArray() ?? null, group.eventsEnabled ?? null, group.jointRadius ?? null];
}
const jointSnapshots = () => Object.entries(hand.joints).map(([key, joint]) => [key, joint.parent === hand,
    hand.children.includes(joint), ctl._getHandJoint(hand, {jointName: key}) === joint, snapshot(joint)]);
function save(name, returned) {
    add(name, returned === ctl, trace.splice(0), snapshot(ray), snapshot(grip), hand.visible,
        hand.inputState.pinching, hand.children.length, jointSnapshots());
}
save('defaults', ctl);
add('hand defaults', snapshot(hand), Object.keys(hand.joints), hand.children.length);
const event = {type: 'probe'};
save('dispatch', ctl.dispatchEvent(event));
add('after dispatch', event.target);
save('connect without hand', ctl.connect(source));
for (const step of steps) {
    current = step;
    if (step.hand && !source.hand) {
        source.hand = inputHand;
        save('precreate joints', ctl.connect(source));
        save('reconnect reuses joints', ctl.connect(source));
    }
    if (step.gripEvents) grip.eventsEnabled = true;
    frame.session.visibilityState = step.visibility ?? 'visible';
    const previousGrip = source.gripSpace;
    if (step.noGripSpace) source.gripSpace = null;
    save(step.name, ctl.update(step.noInput ? null : source, step.noInput ? null : frame, reference));
    source.gripSpace = previousGrip;
}
save('disconnect', ctl.disconnect(source));
const otherRay = xr.getController(1), other = xr._getController(1);
listen(otherRay, 'second ray');
delete source.hand;
current = {ray: rayPose};
const returned = other.update(source, frame, reference);
add('shared move on sparse second controller', returned === other, other !== ctl, otherRay !== ray,
    xr._controllers.length, 0 in xr._controllers, 1 in xr._controllers, other._grip, other._hand, trace.splice(0));
const moves = eventIDs.filter(event => event.type === 'move');
assert.equal(moves.length, 1);
assert.equal(moves[0].target, null);
assert.equal(eventIDs.filter(event => event.type === 'pinchstart').length, 2);
assert.equal(eventIDs.filter(event => event.type === 'pinchend').length, 2);
const actual = JSON.parse(execFileSync(probe, [], {input: JSON.stringify(steps), encoding: 'utf8'}));
assert.equal(actual.length, rows.length);
for (const [index, row] of rows.entries()) assert.deepEqual(actual[index], row, row[0]);
console.log('XR controller matched three.js in %d scenarios including %d distinct event objects.', rows.length, eventIDs.length);
