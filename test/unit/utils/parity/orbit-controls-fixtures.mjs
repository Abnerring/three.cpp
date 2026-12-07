// Each row has a name, an optional camera (perspective by default, or orthographic),
// optional position/up/zoom, an optional connected flag (true by default), and steps.
// Perspective camera: (50, 4/3, 0.1, 1000); orthographic: (-4, 4, 3, -3, 0.1, 1000).
// Default position is [4, 3, 9], up [0, 1, 0], zoom 1. Set camera values before
// constructing the controls, then update its projection matrix.
//
// The two surfaces are named surface and alternate, use a shared ownerDocument named
// document and have a shared root named root. Both have clientWidth 800 and
// clientHeight 600 and a rect of {left: 20, top: 10, width: 800, height: 600}.
// Both begin with touchAction and cursor empty. The other targets are keyboard and
// alternateKeyboard. Dispatch works on the named target only. Each input event has all
// fields it needs in event; preventDefault records a flag. Capture calls are recorded
// without emulating event routing or implicit release.
//
// Steps are {op:'set', values:{property:value,...}}, {op:'call', method, args?:[]},
// or {op:'event', target, type, event:{...}}. Direct vector fields (target, cursor)
// are lists and are assigned through set(x,y,z). Call connect and listenToKeyEvents
// take a named target string resolved by the probe. Other arguments pass through.
//
// Results: [{name, initial:snapshot, steps:[{result,snapshot},...]}]. Each snapshot:
// {position:[x,y,z], quaternion:[x,y,z,w], target:[x,y,z], zoom, polar, azimuth,
// distance, state, domElement:<name or null>, styles:{surface:[touchAction,cursor],
// alternate:[touchAction,cursor]}, effects:[...]}. Effects are lists in call order:
// ['add'|'remove', target, eventType, captureBool, passiveBool|null],
// ['capture'|'release', surfaceName, pointerId], ['control', type, correctTargetBool].
// Effects drain after each snapshot, including constructor effects in initial.
// result is preventDefault for events, Boolean for update(), null for void steps.

const set = values => ({ op: 'set', values });
const call = (method, ...args) => ({ op: 'call', method, args });
const event = (target, type, values = {}) => ({ op: 'event', target, type, event: values });
const pointer = (type, pointerId, clientX, clientY, options = {}, target = 'surface') =>
    event(target, type, { pointerId, pointerType: 'mouse', clientX, clientY, pageX: clientX + 45,
        pageY: clientY + 120, button: 0, ctrlKey: false, metaKey: false, shiftKey: false, ...options });
const down = (id, x, y, options, target) => pointer('pointerdown', id, x, y, options, target);
const move = (id, x, y, options, target = 'document') => pointer('pointermove', id, x, y, options, target);
const up = (id, x, y, options, target = 'document') => pointer('pointerup', id, x, y, options, target);
const cancel = (id, x, y, options, target) => pointer('pointercancel', id, x, y, options, target);
const wheel = (deltaY, options = {}, target = 'surface') => event(target, 'wheel', {
    deltaY, deltaMode: 0, clientX: 675, clientY: 140, ctrlKey: false, ...options
});
const key = (code, options = {}, target = 'keyboard', type = 'keydown') => event(target, type, {
    code, key: code, ctrlKey: false, metaKey: false, shiftKey: false, ...options
});
const touch = { pointerType: 'touch' };

export const fixtures = () => [
    {
        name: 'perspective defaults and programmatic controls',
        steps: [call('update'), call('rotateLeft', 0.25), call('rotateUp', -0.3), call('pan', 19, 43),
            call('dollyIn', 0.8), call('dollyOut', 0.7), call('update', 0), call('update', null),
            call('reset'), call('update'), call('reset')]
    },
    {
        name: 'mouse rotation capture and cursor style',
        steps: [set({ cursorStyle: 'grab', rotateSpeed: 0.76 }), event('surface', 'contextmenu'),
            down(4, 402, 271), down(4, 416, 201), move(4, 466, 299, {}, 'surface'),
            move(4, 466, 299), wheel(-120), move(4, 441, 289), up(4, 441, 289),
            move(4, 480, 300), event('surface', 'contextmenu'), set({ cursorStyle: 'auto' })]
    },
    {
        name: 'mouse modifiers swap pan and rotation',
        steps: [set({ panSpeed: 1.2, screenSpacePanning: false }),
            down(5, 112, 90, { ctrlKey: true }), move(5, 190, 122), up(5, 190, 122),
            down(6, 330, 90, { button: 2 }), move(6, 290, 130), up(6, 290, 130),
            down(7, 405, 70, { button: 2, metaKey: true }), move(7, 376, 98), up(7, 376, 98),
            down(8, 297, 206, { shiftKey: true }), move(8, 292, 281), up(8, 292, 281)]
    },
    {
        name: 'mouse dolly limits and remapping',
        steps: [set({ minDistance: 7.5, maxDistance: 11, zoomSpeed: 2 }),
            down(3, 321, 247, { button: 1 }), move(3, 321, 504), move(3, 321, 13), up(3, 321, 13),
            set({ mouseButtons: { LEFT: 1, MIDDLE: null, RIGHT: 0 } }),
            down(7, 160, 300), move(7, 185, 274), up(7, 185, 274),
            down(9, 370, 298, { button: 1 }), move(9, 380, 287), up(9, 380, 287),
            down(12, 450, 299, { button: 2 }), move(12, 480, 270), up(12, 480, 270),
            down(13, 450, 299, { button: 9 }), up(13, 450, 299)]
    },
    {
        name: 'wheel line page and control interception',
        steps: [wheel(-36), wheel(2, { deltaMode: 1 }), wheel(-1, { deltaMode: 2 }), wheel(0),
            wheel(3, { ctrlKey: true }), key('ControlLeft', { key: 'Control' }, 'root'),
            key('ControlLeft', { key: 'Control' }, 'root'), wheel(3, { ctrlKey: true }),
            key('ShiftLeft', { key: 'Shift' }, 'root', 'keyup'), wheel(-3, { ctrlKey: true }),
            key('ControlLeft', { key: 'Control' }, 'root', 'keyup'), wheel(-3, { ctrlKey: true }),
            wheel(12, { deltaMode: 4 }), set({ enableZoom: false }), wheel(24)]
    },
    {
        name: 'key listening, remapping and disabled branches',
        steps: [key('ArrowUp'), call('listenToKeyEvents', 'keyboard'), key('Escape'),
            key('ArrowUp'), key('ArrowDown', { shiftKey: true }), key('ArrowLeft', { ctrlKey: true }),
            key('ArrowRight', { metaKey: true }), key('ArrowDown'), key('ArrowLeft'), key('ArrowRight'),
            set({ keys: { LEFT: 'KeyA', UP: 'KeyW', RIGHT: 'KeyD', BOTTOM: 'KeyS' },
                keyPanSpeed: 21, keyRotateSpeed: 3 }),
            key('ArrowUp'), key('KeyA'), key('KeyD', { shiftKey: true }),
            set({ enablePan: false, enableRotate: false }), key('KeyW'), key('KeyS', { ctrlKey: true }),
            set({ enabled: false }), key('KeyW'), event('surface', 'contextmenu'), set({ enabled: true }),
            call('stopListenToKeyEvents'), key('KeyW'), call('stopListenToKeyEvents'),
            call('listenToKeyEvents', 'alternateKeyboard'), key('KeyW', {}, 'alternateKeyboard'),
            call('dispose'), key('KeyW', {}, 'alternateKeyboard')]
    },
    {
        name: 'disabled pointer, wheel and context menu',
        steps: [set({ enabled: false }), down(15, 241, 283), move(15, 261, 283), up(15, 261, 283),
            wheel(-100), event('surface', 'contextmenu'), set({ enabled: true, enableRotate: false }),
            down(16, 241, 283), move(16, 261, 283), up(16, 261, 283),
            set({ enableRotate: true, enablePan: false }), down(17, 241, 283, { button: 2 }),
            move(17, 261, 283), up(17, 261, 283), set({ enableZoom: false }), down(18, 241, 283, { button: 1 }),
            move(18, 261, 283), up(18, 261, 283),
            down(19, 241, 283), set({ enabled: false }), move(19, 261, 283), up(19, 261, 283),
            set({ enabled: true }), event('surface', 'contextmenu')]
    },
    {
        name: 'orthographic pan and zoom limits', camera: 'orthographic', zoom: 1.4,
        steps: [set({ minZoom: 0.9, maxZoom: 2.2, minDistance: 8, maxDistance: 10 }), call('update'),
            down(2, 303, 215, { button: 2 }), move(2, 380, 180), up(2, 380, 180),
            wheel(-1200), wheel(-1200), wheel(1200), wheel(1200),
            call('dollyIn', 0.8), call('dollyOut', 0.9), call('pan', 65, -44), call('reset')]
    },
    {
        name: 'perspective cursor wheel and mouse drag zoom',
        steps: [set({ zoomToCursor: true }), wheel(-124), wheel(51, { clientX: 150, clientY: 524 }),
            down(10, 641, 125, { button: 1 }), move(10, 623, 105), move(10, 432, 81), up(10, 432, 81),
            set({ screenSpacePanning: false }), wheel(-110), call('update'),
            set({ minPolarAngle: 0.35, maxPolarAngle: 0.65 }), call('update'), wheel(-95), call('update')]
    },
    {
        name: 'orthographic cursor wheel, drag and pinch', camera: 'orthographic', zoom: 1.3,
        steps: [set({ zoomToCursor: true, minZoom: 0.65, maxZoom: 2.5 }), wheel(-130),
            wheel(115, { clientX: 32, clientY: 572 }), down(10, 346, 134, { button: 1 }),
            move(10, 430, 73), move(10, 600, 108), up(10, 600, 108),
            down(32, 322, 120, touch), down(43, 471, 175, touch), move(43, 506, 191, touch),
            move(32, 269, 125, touch), up(32, 269, 125, touch), up(43, 506, 191, touch),
            set({ screenSpacePanning: false }), wheel(51), call('update')]
    },
    {
        name: 'touch rotate, dolly-pan, remaining touch and cancel',
        steps: [down(41, 121, 112, touch), move(41, 135, 171, touch), down(7, 422, 149, touch),
            move(7, 473, 173, touch), move(41, 167, 167, touch), cancel(41, 167, 167, touch),
            move(7, 455, 142, touch), up(7, 455, 142, touch),
            down(16, 363, 128, touch), down(12, 492, 223, touch), down(47, 391, 171, touch),
            move(47, 320, 93, touch), up(47, 320, 93, touch), move(12, 383, 203, touch),
            up(12, 383, 203, touch), move(16, 356, 107, touch), up(16, 356, 107, touch)]
    },
    {
        name: 'touch remapping and separate zoom and rotate switches',
        steps: [set({ touches: { ONE: 1, TWO: 3 }, rotateSpeed: 0.8, zoomSpeed: 1.5 }),
            down(31, 328, 223, touch), move(31, 351, 209, touch), down(34, 501, 290, touch),
            move(34, 529, 314, touch), set({ enableZoom: false }), move(31, 386, 249, touch),
            set({ enableRotate: false }), move(34, 520, 320, touch),
            set({ enableZoom: true }), move(34, 540, 326, touch), up(34, 540, 326, touch),
            set({ enablePan: false }), move(31, 420, 234, touch), up(31, 420, 234, touch),
            set({ touches: { ONE: null, TWO: null } }), down(31, 328, 223, touch),
            down(34, 501, 290, touch), move(34, 529, 314, touch), up(31, 328, 223, touch),
            up(34, 529, 314, touch)]
    },
    {
        name: 'damping and automatic rotation with and without frame time',
        steps: [set({ enableDamping: true, dampingFactor: 0.25, autoRotate: true, autoRotateSpeed: 3.2 }),
            call('update', 0.017), call('update'), down(12, 345, 432), move(12, 375, 403),
            call('update', 1), call('update', 0.5), up(12, 375, 403), call('update', 0.5),
            call('update', 0), call('pan', 55, -29), call('update', 0.015), call('update', null),
            set({ autoRotate: false }), call('update'), call('update'),
            set({ enableDamping: false }), call('update'), call('update')]
    },
    {
        name: 'polar, wrapped azimuth, distance and target radius limits',
        steps: [set({ minPolarAngle: 0.65, maxPolarAngle: 2.1, minAzimuthAngle: 1.8, maxAzimuthAngle: -1.3,
            minDistance: 4, maxDistance: 8, cursor: [-2, 0.5, 1.7], minTargetRadius: 1.2, maxTargetRadius: 2 }),
            call('update'), call('rotateLeft', 1.2), call('rotateLeft', -3.7), call('rotateUp', 4),
            call('rotateUp', -5), call('dollyIn', 0.1), call('dollyOut', 0.1), call('pan', 330, -350),
            set({ target: [-1.9, 0.6, 1.8], minAzimuthAngle: -3.9, maxAzimuthAngle: 3.8 }), call('update'),
            set({ minAzimuthAngle: -1.1 }), call('update')]
    },
    {
        name: 'scene with Z up and world-space panning', up: [0, 0, 1], position: [6, -3, 8],
        steps: [set({ screenSpacePanning: false, target: [2, 0, -1] }), call('update'),
            call('rotateLeft', -0.55), call('rotateUp', 0.26), call('pan', 49, -23),
            set({ zoomToCursor: true }), wheel(-145), call('update'), call('reset')]
    },
    {
        name: 'save and reset during a drag', camera: 'orthographic',
        steps: [set({ target: [2, -1, 1] }), call('update'), call('dollyIn', 0.8), call('saveState'),
            call('rotateLeft', 0.35), call('pan', 22, 36), wheel(80),
            down(2, 150, 140), move(2, 166, 180), call('reset'),
            move(2, 173, 188), up(2, 173, 188), call('update'), call('reset')]
    },
    {
        name: 'connect, reconnect, disconnect and dispose cleanup', connected: false,
        steps: [wheel(-30), call('update'), call('connect', 'surface'), set({ cursorStyle: 'grab' }),
            call('listenToKeyEvents', 'keyboard'), key('ControlLeft', { key: 'Control' }, 'root'),
            down(6, 341, 113), move(6, 355, 188), call('connect', 'alternate'),
            key('ArrowUp'), move(6, 358, 207), up(6, 358, 207), wheel(-30),
            wheel(-30, { ctrlKey: true }, 'alternate'), event('alternate', 'contextmenu'),
            call('listenToKeyEvents', 'alternateKeyboard'), key('ArrowUp', {}, 'alternateKeyboard'),
            down(9, 533, 205, {}, 'alternate'), cancel(9, 535, 212, {}, 'alternate'), call('disconnect'),
            wheel(-30, {}, 'alternate'), event('alternate', 'contextmenu'),
            key('ArrowUp', {}, 'alternateKeyboard'), call('connect', 'alternate'),
            wheel(-30, {}, 'alternate'), call('dispose'), down(7, 150, 150, {}, 'alternate'),
            call('dispose')]
    }
];
