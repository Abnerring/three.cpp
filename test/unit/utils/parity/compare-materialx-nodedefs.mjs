import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import path from 'node:path';
import { pathToFileURL } from 'node:url';

const [upstream, probe] = process.argv.slice(2);
const lock = JSON.parse(readFileSync(new URL('../../../../upstream.json', import.meta.url)));
assert.equal(execFileSync('git', ['-C', upstream, 'rev-parse', 'HEAD'], { encoding: 'utf8' }).trim(), lock.commit);
const load = name => import(pathToFileURL(path.resolve(upstream, 'examples/jsm/loaders/materialx', name)));
const { default: registry } = await load('MaterialXNodeInterfaceRegistry.js');
const { getNodeDefNames, resolveNodeDef } = await load('MaterialXNodeDefs.js');
const inputs = ['registry'];
const categories = new Set(Object.values(registry.nodedefs).map(def => def.node));
for (const category of [...categories, 'unknown', 'constructor']) inputs.push({ category });
inputs.push({ identity: 'multiply' }, { identity: 'unknown' });
for (const [name, def] of Object.entries(registry.nodedefs)) {
    inputs.push({ nodedef: name, element: 'unknown' });
    inputs.push({
        element: def.node, version: def.version, type: Object.values(def.outputs)[0],
        children: Object.entries(def.inputs).map(([name, input]) => ({ element: 'input', name, type: input.type })),
    });
}
const document = {
    local: { node: 'custom', version: '2', isdefaultversion: true, inputs: { first: { type: 'float' } }, outputs: { result: 'float' } },
    other: { name: 'overriddenName', node: 'custom', inputs: { second: { type: 'float' } }, outputs: { out: 'float' } },
    multi: { node: 'custom', inputs: { third: { type: 'float' } }, outputs: { r: 'float', rgb: 'color3' } },
    missingType: { node: 'custom', version: '3', inputs: {}, outputs: {} },
    ND_absval_float: { node: 'absval', inputs: {}, outputs: { out: 'documentOverride' } },
};
const child = (name, type) => [{element:'input',name,type}];
for (const args of [
    { nodedef:'other', element:'unused', version:'9', inspectResult:true },
    { nodedef:'ND_absval_float', element:'unused' }, { nodedef:'noSuchDefinition', children:child('second','float') },
    { version:'2', type:'float' }, { version:'no-such-version' }, { version:'3' }, { version:'3', type:'float' },
    { children:child('first') }, { children:child('first','color3') }, { children:child('second','float') },
    { children:child('third','float'), type:'color3' }, { children:child('missing','string') },
    { children:[{element:'output',name:'unknown',type:'color4'}] }, { element:'completelyUnknown' },
]) inputs.push({ element:'custom', children:[], document, ...args });

function expected(input) {
    if (input === 'registry') return registry;
    if ('category' in input) return getNodeDefNames(input.category);
    if ('identity' in input) {
        const names = getNodeDefNames(input.identity);
        if (names !== getNodeDefNames(input.identity)) return [false];
        const saved = names[0];
        names[0] = 'mutated';
        const observed = getNodeDefNames(input.identity)[0];
        names[0] = saved;
        return [true, observed];
    }
    const node = { ...input, getAttribute(name) { return this[name]; },
        materialX: { getDocumentNodeDefs: () => input.document ?? {} } };
    const result = resolveNodeDef(node);
    if (!input.inspectResult || !result) return result;
    const original = input.document[input.nodedef];
    return { copy: original !== result, sharedInputs: original.inputs === result.inputs, result };
}
const output = execFileSync(path.resolve(probe), [], {
    input: inputs.map(input => JSON.stringify(input)).join('\n') + '\n', encoding: 'utf8', maxBuffer: 8 << 20,
}).trim().split('\n');
assert.equal(output.length, inputs.length);
for (let i = 0; i < inputs.length; ++i) {
    const wanted = expected(inputs[i]);
    const actual = JSON.parse(output[i]);
    if (inputs[i] === 'registry') assert.equal(JSON.stringify(actual), JSON.stringify(wanted), 'registry values and insertion order');
    else assert.deepEqual(actual, wanted, JSON.stringify(inputs[i]));
}
console.log(`MaterialX registry, ${categories.size} categories and nodedef selection match three.js in ${inputs.length} checks.`);
