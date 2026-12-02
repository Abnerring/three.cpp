import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import path from 'node:path';
import { pathToFileURL } from 'node:url';

const [upstream, probe] = process.argv.slice(2);
const lock = JSON.parse(readFileSync(new URL('../../../../upstream.json', import.meta.url)));
assert.equal(execFileSync('git', ['-C', upstream, 'rev-parse', 'HEAD'], { encoding: 'utf8' }).trim(), lock.commit);
const load = name => import(pathToFileURL(path.resolve(upstream, 'examples/jsm/loaders/materialx', name + '.js')));
const { createStrictInterfaceValidator } = await load('MaterialXInterfaceValidation');
const { MaterialXLog, MaterialXLogCodes } = await load('MaterialXLog');
const { MtlXLibrary } = await load('MaterialXNodeLibrary');
const { default: registry } = await load('MaterialXNodeInterfaceRegistry');

const documents = [];
const def = (inputs = {}, outputs = {}) => ({ name: 'ND_local', node: 'custom', inputs, outputs });
const pin = (name, type, options = {}) => ({
    label: 'pin', element: 'input', name, type, hasReference: false, attributes: { name, type }, ...options,
});
const wire = (options = {}) => pin('in', 'color3', {
    hasReference: true, referencePath: 'src', attributes: {
        name: 'in', type: 'color3', nodename: 'src', nodegraph: 'NG', interfacename: '', output: null, value: 0,
    }, ...options,
});
const destination = (children, options = {}) => ({
    label: 'parent', element: 'custom', name: 'dest', nodeDef: def({ in: { type: 'color3' } }), children,
    attributes: { name: 'dest', type: 'color3', nodedef: 'ND_local' }, ...options,
});
const source = { label: 'source', element: 'output', name: 'value', type: 'float' };
const sources = { src: source };
const add = (root, options = {}) => documents.push({ root, ...options });

add({ element: 'materialx' }, { factory: true });
for (const category of new Set([...Object.keys(MtlXLibrary), ...Object.values(registry.nodedefs).map(d => d.node),
    ...Object.getOwnPropertyNames(Object.prototype), 'surfacematerial', 'unknownExample', 'ADD'])) {
    add({ element: category, children: [wire()] }, { sources });
}
// Invalid declarations, missing types/empty names, literal conversion, inherited and special input keys.
for (const [expected, actual] of [['float', 'integer'], ['integer', 'float'], ['float', 'string'],
    ['color3', 'vector3'], ['color3', 'color3'], ['', 'color3'], [null, 'float'], [undefined, 'float'],
    ['float', ''], ['float', null]]) {
    for (const hasReference of [false, true, null, undefined, 0, 'yes']) {
        add(destination([pin('in', actual, { hasReference })], { nodeDef: def({ in: { type: expected } }) }));
    }
}
const named = name => destination([pin(name, 'color3')]);
for (const key of ['toString', 'constructor', '__proto__', '', null, undefined, 3]) add(named(key));
add(destination([pin('__proto__', 'color3'), pin('constructor', 'integer')], {
    nodeDef: def({ ['__proto__']: { type: 'color3' }, constructor: { type: 'integer' } }),
}));

// Every rule for selecting a source output. An explicit output or an output element
// can change the result even when a source has a declared default output.
for (const src of [source, { ...source, type: undefined }, { ...source, type: null },
    { element: 'custom', type: 'color3' }, { element: 'custom', type: 'vector2', nodeDef: def({}, {out:'color3'}) },
    { element: 'custom', nodeDef: def({}, {named:'color3'}) }, { element: 'custom', nodeDef: def({}, {named:'float'}) },
    { element: 'custom', type: 'multioutput', nodeDef: def({}, {out:'float', rgb:'color3'}) },
    { element: 'custom', type: 'multioutput', nodeDef: def({}, {r:'float', rgb:'color3'}) },
    { element: 'custom', nodeDef: def({}, {r:'float', rgb:'color3'}) }, { element: 'custom', nodeDef: def() },
    { element: 'custom', type: 'integer', nodeDef: def() }]) {
    for (const output of [undefined, '', 'rgb', 'named', 'out', 'absent', 'constructor']) {
        add(destination([wire({ output })]), { sources: { src } });
    }
}
for (const referencePath of [null, '', undefined, 'missing']) add(destination([wire({ referencePath })]), { sources });

const dual = destination([wire({ name: 'unregistered' }), wire({ name: 'other', output: 'bad' })]);
const nested = { label:'root', element:'materialx', children: [
    { label:'graph', element:'nodegraph', children: [
        destination([dual, pin('in', 'bad'), wire({ name:'bad' })]),
        { element:'output', children:[dual] }, { element:'input', children:[dual] },
    ] }, { element:'surfacematerial', children:[wire(), dual] },
] };
add(nested, { sources });
add(dual, { sources, trace: true });
add(dual, { sources, trace: true, throwOnAdd: true });
add(destination([wire({ attributes: {}, undefinedAttributes: true })], { name: null }), { sources });
add(destination([pin('bad', 'float')], { attributes: {name:'', type:null, nodedef:''}, name: undefined }));
add(destination([pin('bad', 'float')], { attributes: {name:'带"引号', type:false, nodedef:0}, name: 0 }));
for (const bad of [{ inputs: null }, { inputs: { x: null } }]) add(destination([wire()], { nodeDef: bad }));
add(destination([wire({output: 'foo'})]), { sources: {src: {element: 'custom', nodeDef: {inputs: {}}}} });
add({ element:'materialx', children:null });
for (const value of [null, false, 0, {}, 'yes']) {
    add({element:'custom', children:[wire()]}, {sources, libraryChanges: { custom:value }});
}

add(destination([pin('unknown', 'float')]), { replacementCode: { label: 'custom-unknown', severity: 'warning' } });

function expected({ root, sources = {}, trace: wantsTrace, throwOnAdd, libraryChanges, factory, replacementCode }) {
    const trace = wantsTrace ? [] : undefined;
    function traceReads(target, label) {
        if (!trace) return target;
        return new Proxy(target, { get(target, key, receiver) {
            trace.push(label + '.' + String(key));
            return Reflect.get(target, key, receiver);
        } });
    }
    const documentNodes = {};
    const material = {
        getMaterialXNode(path) {
            assert.equal(this, material);
            trace?.push('lookup ' + path);
            return documentNodes[path];
        },
    };
    function hydrate(node) {
        if (node.children === undefined) node.children = [];
        if (Array.isArray(node.children)) node.children = node.children.map(hydrate);
        node.materialX = material;
        node.getAttribute = function (name) {
            trace?.push('attribute ' + name);
            const attributes = this.attributes;
            if (attributes && Object.hasOwn(attributes, name)) return attributes[name];
            return this.undefinedAttributes ? undefined : null;
        };
        return traceReads(node, node.label);
    }
    for (const [key, node] of Object.entries(sources)) documentNodes[key] = hydrate(node);
    root = hydrate(root);
    const realLog = new MaterialXLog();
    const entries = realLog.entries;
    const result = { entries, ...(trace ? {trace} : {}) };
    realLog.add = function (code, message, nodeName) {
        assert.equal(this.entries, entries);
        trace?.push('add ' + code.label);
        if (throwOnAdd) throw new Error('log stopped');
        if (replacementCode) assert.equal(code, MaterialXLogCodes.UNKNOWN_INPUT);
        MaterialXLog.prototype.add.call(this, code, message, nodeName);
    };
    const log = traceReads(realLog, 'log');
    const validate = createStrictInterfaceValidator();
    const original = MaterialXLogCodes.UNKNOWN_INPUT;
    if (replacementCode) MaterialXLogCodes.UNKNOWN_INPUT = replacementCode;
    // Each fixture uses fresh, previously unknown keys when changing the upstream library.
    if (libraryChanges) Object.assign(MtlXLibrary, libraryChanges);
    try {
        result.returnedUndefined = validate(root, log) === undefined;
        if (factory) {
            result.fresh = validate !== createStrictInterfaceValidator();
            result.name = validate.name;
            result.length = validate.length;
            result.constructible = new validate(root, log) instanceof validate;
        }
    } catch (e) {
        result.threw = e instanceof TypeError ? 'TypeError' : e.message;
    } finally {
        for (const name of Object.keys(libraryChanges ?? {})) delete MtlXLibrary[name];
        if (replacementCode) {
            MaterialXLogCodes.UNKNOWN_INPUT = original;
            result.warnings = log.warnings;
        }
    }
    return result;
}

const lines = documents.map(doc => JSON.stringify(doc));
const actual = execFileSync(path.resolve(probe), [], {
    input: lines.join('\n') + '\n', encoding: 'utf8', maxBuffer: 8 << 20,
}).trim().split('\n');
assert.equal(actual.length, lines.length);
for (const [i, line] of lines.entries()) assert.deepEqual(JSON.parse(actual[i]), expected(JSON.parse(line)), line);
console.log(`MaterialX strict interface validation matches three.js across ${lines.length} documents, including all ${Object.keys(MtlXLibrary).length} builtin categories.`);
