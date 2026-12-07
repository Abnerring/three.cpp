const set = values => ({ op: 'set', values });
const call = (method, ...args) => ({ op: 'call', method, args });
const event = (target, type, fields = {}) => ({ op: 'event', target, type, event: fields });
const pointer = (target, type, pointerId, clientX, clientY, options) => event(target, type, {
    pointerType: 'mouse', pointerId, clientX, clientY, pageX: clientX + 65, pageY: clientY + 83,
    button: 0, ctrlKey: false, metaKey: false, shiftKey: false, ...options
});
const down = (id, x, y, options, target = 'surface') => pointer(target, 'pointerdown', id, x, y, options);
const move = (id, x, y, options) => pointer('document', 'pointermove', id, x, y, options);
const up = (id, x, y, options) => pointer('document', 'pointerup', id, x, y, options);
const touch = { pointerType: 'touch' };
const shiftedSurface = () => ({
    clientWidth: 1024, clientHeight: 720, rect: { left: 135, top: 87, width: 440, height: 320 }
});
const obliquePosition = [9, 11, 18];
const obliqueUp = [0.36, 0.8, 0.48];

export const missedRayScenario = 'a missed ray keeps the previous world anchor and skips updates';

export function mapFixtures() {
    return [
        {
            name: 'perspective pans in the camera up plane using the bounding rectangle',
            position: obliquePosition, up: obliqueUp, surface: shiftedSurface(),
            steps: [set({ target: [2, -1, 3], cursorStyle: 'grab', panSpeed: 0 }), call('update'),
                down(1, 355, 247), move(1, 406, 270), move(1, 442, 305), move(1, 355, 247), up(1, 355, 247)]
        },
        {
            name: 'orthographic pans in the camera up plane at nondefault zoom',
            camera: 'orthographic', position: obliquePosition, up: obliqueUp, zoom: 1.7, surface: shiftedSurface(),
            steps: [set({ target: [-2, 3, 1], panSpeed: 3 }), call('update'),
                down(2, 370, 239), move(2, 425, 190), move(2, 328, 266), up(2, 328, 266),
                set({ enablePan: false }), down(3, 337, 220), move(3, 367, 260), up(3, 367, 260)]
        },
        {
            name: 'screen space fallback during a drag and modifier remapping',
            position: obliquePosition, up: obliqueUp, surface: shiftedSurface(),
            steps: [set({ target: [2, 1, -1], panSpeed: 0.3 }), call('update'),
                down(1, 355, 247), move(1, 398, 265), set({ screenSpacePanning: true }),
                move(1, 415, 282), set({ screenSpacePanning: 1 }), move(1, 421, 285), up(1, 421, 285),
                down(2, 330, 220, { ctrlKey: true }), move(2, 405, 235), up(2, 405, 235),
                down(3, 350, 240, { button: 2 }), move(3, 310, 270), up(3, 310, 270),
                down(4, 380, 248, { button: 2, metaKey: true }), move(4, 395, 275), up(4, 395, 275),
                set({ screenSpacePanning: true }),
                down(5, 372, 244, { button: 2, shiftKey: true }), move(5, 408, 272), up(5, 408, 272),
                down(6, 367, 244, { button: 1 }), move(6, 367, 220), up(6, 367, 220)]
        },
        {
            name: missedRayScenario,
            position: [0.75, 4, 10],
            steps: [set({ enableDamping: true, dampingFactor: 0.25 }),
                down(1, 448, 317), move(1, 420, -100), move(1, 476, 352), move(1, 439, -100), up(1, 439, -100),
                down(2, 418, -125), move(2, 416, -100), move(2, 429, 358), up(2, 429, 358)]
        },
        {
            name: 'one touch pans and two touches zoom and rotate',
            position: [3, 9, 11], surface: shiftedSurface(),
            steps: [down(4, 250, 230, touch), move(4, 271, 247, touch),
                down(5, 368, 218, touch), move(4, 237, 267, touch), move(5, 407, 280, touch),
                up(5, 407, 280, touch), move(4, 273, 250, touch), up(4, 273, 250, touch)]
        },
        {
            name: 'disconnect drops active map input and reconnect uses a new surface',
            position: obliquePosition, up: obliqueUp, connected: false, alternate: shiftedSurface(),
            steps: [call('connect', 'surface'), call('listenToKeyEvents', 'keyboard'),
                down(1, 420, 310), move(1, 446, 352), up(1, 446, 352),
                call('connect', 'alternate'), down(2, 355, 247, {}, 'alternate'), move(2, 421, 275),
                call('disconnect'), move(2, 450, 309), up(2, 450, 309),
                event('alternate', 'contextmenu'), down(3, 377, 240, {}, 'alternate'),
                event('keyboard', 'keydown', { key: 'ArrowUp', code: 'ArrowUp' })]
        }
    ].map(fixture => ({ ...fixture, syncCamera: true }));
}
