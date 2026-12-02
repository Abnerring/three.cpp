import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import path from 'node:path';
import { pathToFileURL } from 'node:url';

const [checkout, probe] = process.argv.slice(2);
const lock = JSON.parse(readFileSync(new URL('../../../../upstream.json', import.meta.url)));
const git = (...args) => execFileSync('git', ['-C', checkout, ...args], {encoding:'utf8'}).trim();
const addon = 'examples/jsm/loaders/materialx/MaterialXNodeLibrary.js';
assert.equal(git('rev-parse', 'HEAD'), lock.commit);
assert.equal(git('status', '--porcelain', '--', addon, 'build', 'package.json'), '');
const load = relative => import(pathToFileURL(path.resolve(checkout, relative)));
const {MtlXLibrary: lib} = await load(addon);
const t = await load('build/three.tsl.js');
const external = new Map(['positionWorld', 'cameraPosition', 'modelNormalMatrix', 'modelWorldMatrix',
    'modelWorldMatrixInverse'].map(name => [t[name], '#' + name]));
const fields = ['nodeType','op','method','components','convertTo','readOnly','intent','node','indexNode','nodes',
    'aNode','bNode','cNode','condNode','ifNode','elseNode','targetNode','sourceNode','shaderNode','rawInputs',
    'parameters','functionNodes','params','value'];
function graph(value) {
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
function decode(v) {
    if (v === null || typeof v !== 'object') return v;
    if ('undef' in v) return undefined;
    if ('type' in v) {
        const host = {type:v.type, getChildByName(key) {assert.equal(this,host); assert.equal(key,'in'); return v.input;}};
        return host;
    }
    const out = t[v.tsl](...v.args); if ('nodeType' in v) out.nodeType = v.nodeType;
    return out;
}
function expected(row) {
    if (row === 'registry') {
        const seen = new Map();
        return Object.entries(lib).map(([key,{name,params,nodeFunc,usesNode}]) => {
            if (!seen.has(nodeFunc)) seen.set(nodeFunc,seen.size);
            return {key,name,params,usesNode,identity:seen.get(nodeFunc)};
        });
    }
    try {
        let out = lib[row.key].nodeFunc(...row.args.map(decode));
        if (row.body) {
            const prev = t.getCurrentStack(), stack=t.stack(); t.setCurrentStack(stack);
            try {
                const call=out.node, result=call.shaderNode.jsFunc(call.rawInputs);
                const loop=stack.nodes.find(n => n.type==='LoopNode');
                assert(loop);loop.params.at(-1)();
                out=[result, stack.nodes];
            } finally { t.setCurrentStack(prev); }
        }
        return graph(out);
    } catch (e) { if(e instanceof TypeError)return '#TypeError'; throw e; }
}
const rows=['registry'];
const node=(tsl,...args)=>({tsl,args});
const def=(name,i)=>name==='space'?'world':name.endsWith('space')? 'object':
    name==='position'||name==='normal'||name==='tangent'||name==='bitangent'?node('vec3',0.123+i,0.36+i,0.2+i):
    name==='texcoord'?node('vec2',0.157,0.414):
    name.includes('color')?node('vec4',0.22+i,0.35+i,0.49+i,0.57+i):node('float',0.17+i);
for (const [key,e] of Object.entries(lib)) {
    const args=e.params.map(def);
    // The caller selects the output channel for these aliases of TSL.element.
    if (['separate2','separate3','separate4'].includes(key)) args.push(node('int',1));
    if (e.usesNode) {
        for(const type of ['float','vector2','vector3','color3','vector4','color4']) {
            rows.push({key,args:[...args,{type,input:{type:'float'}}]});
        }
        if(key==='randomfloat')rows.push({key,args:[...args,{type:'float',input:{type:'integer'}}]});
    } else rows.push({key,args});
}
for(const key of ['range','open_pbr_anisotropy','normalmap','blackbody','viewdirection','ramp','ramp_gradient',
    'transformnormal','transformvector','transformpoint'])rows.push({key,args:[]});
for(const key of ['burn','dodge','colorcorrect'])for(const type of ['float','vec3','color','color3','vec4','color4']){
    const input={...node(type==='float'?'float':'vec4',0.21,0.52,0.83,0.77),nodeType:type};
    if(type==='float')input.args=[0.21];
    rows.push({key,args:key==='colorcorrect'?[input]:[input,node('float',0.65)]});
}
for(const key of ['transformnormal','transformvector','transformpoint'])for(const [a,b] of [
    ['object','world'],['world','model'],['bad','object'],['world','world']])rows.push({key,args:[node('vec3',1,2,3),a,b]});
rows.push({key:'viewdirection',args:['model']});
for(const type of ['float','vector3']) rows.push({key:'fractal2d',body:true,
    args:[node('vec2',.1,.2),node('int',3),node('float',2.2),node('float',.35),node('float',.51),{type}]});
const actual = execFileSync(path.resolve(probe), [], {
    encoding:'utf8', input:rows.map(x=>JSON.stringify(x)).join('\n')+'\n', maxBuffer:128<<20
}).trim().split('\n');
assert.equal(actual.length, rows.length);
let graphNodes=0;
for (const [i,row] of rows.entries()) {
    const reference = expected(row), output=JSON.parse(actual[i]);
    assert.notEqual(reference, '#TypeError', JSON.stringify(row));
    assert.deepEqual(output.root, reference.root, JSON.stringify(row)+' root');
    if (reference.nodes) {
        assert.equal(output.nodes.length,reference.nodes.length, JSON.stringify(row)+' number of nodes');
        for (let j=0;j<reference.nodes.length;j++)
            assert.deepEqual(output.nodes[j],reference.nodes[j],JSON.stringify(row)+' node '+j);
        graphNodes+=reference.nodes.length;
    } else assert.deepEqual(output,reference);
}
console.log('MaterialX library matches all '+Object.keys(lib).length+' registry entries and '+(rows.length-1)+
    ' calls, including two executed fractal bodies ('+graphNodes+' graph nodes).');
