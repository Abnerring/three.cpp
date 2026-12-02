import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import path from 'node:path';
import { pathToFileURL } from 'node:url';

const [checkout, probe] = process.argv.slice(2);
const lock = JSON.parse(readFileSync(new URL('../../../../upstream.json', import.meta.url)));
assert.equal(execFileSync('git', ['-C', checkout, 'rev-parse', 'HEAD'], {encoding:'utf8'}).trim(), lock.commit);
const load = name => import(pathToFileURL(path.resolve(checkout, name)));
const surface = await load('examples/jsm/loaders/materialx/MaterialXSurfaceMappings.js');
const {MaterialXLog, MaterialXLogCodes} = await load('examples/jsm/loaders/materialx/MaterialXLog.js');
const {default: definitions} = await load('examples/jsm/loaders/materialx/MaterialXNodeInterfaceRegistry.js');
const t = await load('build/three.tsl.js');
const {MeshPhysicalNodeMaterial} = await load('build/three.webgpu.js');

const fields = ['nodeType','op','method','components','convertTo','readOnly','intent','node','indexNode','nodes',
    'aNode','bNode','cNode','condNode','ifNode','elseNode','targetNode','sourceNode','shaderNode','rawInputs',
    'parameters','functionNodes','params','value'];
function graph(value, external) {
    const seen = new Map(), nodes = [];
    function encode(v) {
        if (v === undefined) return '#undefined';
        if (typeof v === 'function') return '#callback';
        if (!v || typeof v !== 'object') return v;
        if (Array.isArray(v)) return v.map(encode);
        if (external.has(v)) return external.get(v);
        if (!v.isNode) {
            if ('elements' in v) return encode(v.elements);
            const vector = ['x','y','z','w','r','g','b'].filter(k => k in v).map(k => encode(v[k]));
            return vector.length ? vector : Object.fromEntries(Object.entries(v).map(([k,x]) => [k,encode(x)]));
        }
        if (seen.has(v)) return {ref:seen.get(v)};
        const ref = nodes.length, node = {type:v.type}; seen.set(v,ref); nodes.push(node);
        for (const k of fields) if (Object.hasOwn(v,k)) node[k] = encode(v[k]);
        if (Object.hasOwn(v,'jsFunc') && v.layout) node.layout = {inputs:encode(v.layout.inputs),type:encode(v.layout.type)};
        return {ref};
    }
    return {root:encode(value), nodes};
}

function decode(spec) {
    if (!spec || typeof spec !== 'object') return spec;
    if ('tsl' in spec) return t[spec.tsl](...spec.args);
    if ('cycle' in spec) { const node = {}; node.node = node; return node; }
    if ('undefined' in spec) return undefined;
    return spec;
}

function registry() {
    const {getSurfaceMapper: get, getSupportedSurfaceCategories: categories,
           MaterialXSurfaceMappings: mappings, surfaceMapperRegistry: map} = surface;
    const result = {};
    for (const set of ['mappedStandardSurfaceInputs', 'mappedGltfPbrInputs', 'mappedOpenPbrInputs']) result[set] = [...surface[set]];
    const initial = categories();
    result.functions = initial.map(k => {
        const record = get(k), fn = record.apply;
        return [k, record.category, fn.name, fn.length, mappings[k] === fn, surface[fn.name] === fn,
            !!Reflect.construct(Object, [], fn), get(k) === record];
    });
    const original = get('standard_surface'), added = {};
    try {
        mappings.standard_surface = 3;
        map.set('new', added);
        result.mutations = [get('standard_surface') === original, get('new') === added, get('missing') === undefined,
            categories(), initial !== categories()];
    } finally { map.delete('new'); mappings.standard_surface = original.apply; }
    return result;
}

function expected(row) {
    if (row === 'registry') return registry();
    const external = new Map(['positionLocal', 'normalLocal', 'tangentLocal', 'bitangentLocal']
        .map(name => [t[name], '#' + name]));
    external.set(t.transformNormalToView.shaderNode, '#transformNormalToView.shaderNode');
    const inputs = {};
    for (const [key, spec] of Object.entries(row.inputs)) {
        const value = inputs[key] = decode(spec);
        if (value && typeof value === 'object' && !external.has(value)) external.set(value, '#input.' + key);
    }
    const authored = Object.fromEntries(row.authored.map(k => [k, true]));
    const material = row.physical ? new MeshPhysicalNodeMaterial() : {}, log = new MaterialXLog(), result = {};
    const oldCode = MaterialXLogCodes.IGNORED_SURFACE_INPUT;
    if (row.extendSet) {
        surface[row.extendSet].add('extra');
        MaterialXLogCodes.IGNORED_SURFACE_INPUT = {label:'custom-code', severity:'error'};
    }
    try {
        result.returnedUndefined = surface.getSurfaceMapper(row.category).apply(material, inputs, log, 'surface', authored, row.types) === undefined;
        if ('tangent' in row) {
            const geometry = { hasAttribute(k) { assert.equal(this, geometry); assert.equal(k, 'tangent'); return row.tangent; } };
            material.evaluatedOffset = material.positionNode.node.bNode.node.shaderNode.jsFunc({geometry});
        }
    } catch (error) { if (!(error instanceof TypeError)) throw error; result.error = 'TypeError'; }
    finally {
        if (row.extendSet) {
            surface[row.extendSet].delete('extra');
            MaterialXLogCodes.IGNORED_SURFACE_INPUT = oldCode;
        }
    }
    const snapshot = row.physical ? Object.fromEntries(row.physical.map(key => [key, material[key]])) : material;
    return {...result, keys:Object.keys(snapshot), material:graph(snapshot, external), log:log.entries};
}

const node = (tsl, ...args) => ({tsl, args});
const f = x => node('float', x), c = (...args) => node('color', ...args);
const rows = ['registry'];
const categories = ['standard_surface', 'gltf_pbr', 'open_pbr_surface'];
const sets = ['mappedStandardSurfaceInputs', 'mappedGltfPbrInputs', 'mappedOpenPbrInputs'];
const defaults = {};
for (const [i, category] of categories.entries()) {
    const definition = definitions.nodedefs['ND_' + category + '_surfaceshader'];
    const inputs = {};
    for (const [key, field] of Object.entries(definition.inputs)) {
        if (!surface[sets[i]].has(key) || !('value' in field)) continue;
        const type = {float:'float', integer:'int', boolean:'bool', vector3:'vec3', color3:'color'}[field.type];
        if (!type) continue;
        const args = field.type === 'boolean' ? [field.value === 'true'] : field.value.split(',').map(Number);
        inputs[key] = node(type, ...args);
    }
    defaults[category] = inputs;
    rows.push({category, inputs, authored:[]});
    const all = {};
    for (const key of surface[sets[i]]) {
        all[key] = /color|normal|^emissive$/.test(key) || (category === 'standard_surface' && key === 'opacity')
            ? c(0.1, 0.3, 0.5) : key === 'geometry_thin_walled' ? node('bool', true) : f(0.6);
    }
    rows.push({category, inputs:all, authored:[...surface[sets[i]],'ignored-A','ignored-B']});
    rows.push({category, inputs:all, authored:[], physical:['colorNode','roughnessNode','clearcoatNode','opacityNode',
        'transmissionNode','iridescenceThicknessNode','emissiveNode','normalNode','transparent','side','thickness','alphaTest']});
    rows.push({category, inputs, authored:['extra','other'], extendSet:sets[i]});
}
function surfaceCase(category, overrides, extra = {}) {
    rows.push({category, inputs:{...defaults[category], ...overrides}, authored:[], ...extra});
}
for (const alpha_mode of [0, 0.4999999, 0.5, 1, 1.5, 2, 3, null, {node:{value:1}}, {cycle:true}])
    surfaceCase('gltf_pbr', {alpha_mode, alpha:0.3, alpha_cutoff:{node:{value:0.42}}});
for (const value of [0, 0.000001, 0.0000011, -0.0000011, {cycle:true},
    {node:{value:{isColor:true,r:0,g:0,b:0}}}, {node:{value:{isColor:true,r:0,g:0,b:1}}}])
    surfaceCase('gltf_pbr', {transmission:value, thickness:null});
surfaceCase('gltf_pbr', {attenuation_distance:null}, {authored:['attenuation_color']});
surfaceCase('gltf_pbr', {anisotropy_strength:{undefined:true}, anisotropy_rotation:f(0.3)});
surfaceCase('standard_surface', {transmission:f(0.8), transmission_depth:f(0)});
surfaceCase('open_pbr_surface', {transmission_weight:f(1), transmission_depth:f(0)});
surfaceCase('open_pbr_surface', {transmission_weight:f(1), transmission_depth:f(0.2), geometry_thin_walled:null});
surfaceCase('open_pbr_surface', {coat_weight:f(1), coat_ior:2}); // custom inputs fail where the node method is read
for (const displacement of [undefined, null, 0, f(0), 0.000001, f(0.25)])
    rows.push({category:'displacement', inputs: displacement === undefined ? {} : {displacement}, authored:[]});
for (const tangent of [true, false])
    rows.push({category:'displacement', inputs:{displacement:node('vec3',0.1,0.5,0.7),scale:f(2)},
        types:{displacement:'vector3'}, authored:['other'], tangent});
const output = execFileSync(path.resolve(probe), [], {encoding:'utf8', maxBuffer:32<<20,
    input:rows.map(row => JSON.stringify(row)).join('\n')+'\n'}).trim().split('\n');
assert.equal(output.length, rows.length);
let nodes = 0;
for (const [i, raw] of output.entries()) {
    const row = rows[i], actual = JSON.parse(raw), oracle = expected(row);
    assert.deepEqual(actual, oracle, 'row '+i+' / '+(row.category ?? row));
    if (row !== 'registry' && row.inputs.coat_ior !== 2) assert.equal(oracle.error, undefined, 'unexpected oracle exception in row '+i);
    nodes += oracle.material?.nodes.length ?? 0;
}
console.log('MaterialX surface registry and '+(rows.length-1)+' material cases match three.js ('+nodes+' computed graph nodes).');
