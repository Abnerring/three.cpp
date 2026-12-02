import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import path from 'node:path';
import { pathToFileURL } from 'node:url';

const [checkout, probe] = process.argv.slice(2);
const lock = JSON.parse(readFileSync(new URL('../../../../upstream.json', import.meta.url)));
const git = (...args) => execFileSync('git', ['-C', checkout, ...args], {encoding:'utf8'}).trim();
const addon = 'examples/jsm/loaders/materialx/compile/MaterialXCompileRegistry.js';
assert.equal(git('rev-parse', 'HEAD'), lock.commit);
assert.equal(git('status', '--porcelain', '--', addon, 'build', 'package.json'), '');
const load = relative => import(pathToFileURL(path.resolve(checkout, relative)));
const {createMaterialXCompileRegistry,compileNodeFromRegistry} = await load(addon);
const {MtlXLibrary} = await load('examples/jsm/loaders/materialx/MaterialXNodeLibrary.js');
const {MaterialXLog} = await load('examples/jsm/loaders/materialx/MaterialXLog.js');
const {Texture} = await load('build/three.webgpu.js');
const t = await load('build/three.tsl.js');
const external = new Map(['positionLocal','positionWorld','normalLocal','normalWorld','tangentLocal','tangentWorld','bitangentLocal','bitangentWorld'].map(name => [t[name], '#' + name]));
const fields = ['nodeType','op','method','components','convertTo','readOnly','intent','node','indexNode','nodes',
    'aNode','bNode','cNode','condNode','ifNode','elseNode','targetNode','sourceNode','shaderNode','rawInputs',
    'parameters','functionNodes','params','value','scaleNode','normalMapType','unpackNormalMode','uvNode','gradNode','index','attributeName'];
function graph(value) {
    const seen = new Map(), nodes = [];
    function encode(v) {
        if (v === undefined) return '#undefined';
        if (typeof v === 'function') return '#callback';
        if (!v || typeof v !== 'object') return v;
        if (Array.isArray(v)) return v.map(encode);
        if (external.has(v)) return external.get(v);
        if (v.isTexture) return "#texture"; if (!v.isNode) {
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
const val = (v) => (v?.tsl ? t[v.tsl](...v.args) : v?.undefined ? undefined : v);
const inputs = spec => Object.assign(spec,{ getVector(){return this.vector;} });
function expected(row) {
    const registry = createMaterialXCompileRegistry();
    if (row === 'registry') {
        const other = createMaterialXCompileRegistry(), fns = new Map();
        return [...registry].map(([key,fn]) => {
            if (!fns.has(fn)) fns.set(fn,fns.size);
            return [key,fns.get(fn),fn.name,fn.length,fn === other.get(key),fn.toString()];
        });
    }
    const events=[], log=new MaterialXLog();
    const values = Object.fromEntries(Object.entries(row.values??{}).map(([k,v])=>[k,val(v)]));
    const children = Object.fromEntries(Object.entries(row.children??{}).map(([k,v])=>[k,inputs(v)]));
    const value = key => Object.hasOwn(values,key) ? values[key] :
        t.float(([...key].reduce((sum,ch)=>sum+ch.charCodeAt(0),0)%41+1)/16);
    if ('file' in row) {
        const tex = row.file ? new Texture() : null;
        children.file = {
            getTexture(){events.push('getTexture');return tex;},
            getColorSpaceNode(){events.push('getColorSpaceNode');return row.colorSpace ? s=>t.mul(s,.61) : null;}
        };
    }
    const node = {
        materialX:{log},element:row.element,type:row.type,name:row.name,
        getNodeByName(k){events.push('get '+k);return value(k);},
        getNodesByNames(...keys){return keys.map(k=>{events.push('input '+k);return value(k);});},
        getChildByName(k){events.push('child '+k);return children[k];},
        getNodeDefInputType(k){events.push('def '+k);return row.defs?.[k];},
        getClassFromType(k){events.push('class '+k);return t[row.class];},
        declaresInput(k){events.push('declares '+k);return row.factor;},
        getTextureAddressModes(){events.push('address');return row.address;}
    };
    const ctx = {compileRegistry:registry,nodeLibrary:row.realLibrary?MtlXLibrary:{},
        getTexcoordNode(i){events.push('getTexcoordNode');return i;},
        mxTransformUv(tiling,offset,uv){events.push('mxTransformUv');return t.add(t.mul(uv,tiling),offset);},
        mxFromBottomLeftUvSpace(uv){events.push('mxFromBottomLeftUvSpace');return t.mul(uv,.8);},
        mxHextileComputeBlendWeights(a,b,c){events.push('mxHextileComputeBlendWeights');return t.mul(t.add(a,b),c);},
        mxHextileCoord(...a){events.push('mxHextileCoord');return {coords:[a[0],a[1],a[2]],ddx:[a[2],a[3],a[4]],
            ddy:[a[4],a[5],a[6]],weights:t.vec3(.1,.3,.6)};},
        invertConstantMatrixValues(v,size){events.push('invertConstantMatrixValues','size '+size);return row.singular?null:v;},
    };
    for(const size of [3,4])ctx['IDENTITY_MAT'+size+'_VALUES']=Array.from({length:size*size},(_,i)=>i%(size+1)===0?1:0);
    if (row.custom) {
        const e=ctx.nodeLibrary[node.element]=row.custom;
        e.nodeFunc=function(...args){assert.equal(this,e);if(args.at(-1)===node)args[args.length-1]='#nodeX';return args;};
    }
    if(row.normalDefaults) {
        const e=ctx.nodeLibrary.normalmap={
            params:['in','scale','normal','tangent','bitangent'],
            defaults:{normal(){events.push('default normal');return t.vec3(0,0,1);},tangent:.73},
            nodeFunc(...args){assert.equal(this,e);return args;}
        };
    }
    if(row.override)registry.set(node.element,function(n,out,c){return [this===undefined,n===node,out,c===ctx];});
    let output;
    try { output=compileNodeFromRegistry(node,row.out,ctx); }
    catch(error) { if (!(error instanceof TypeError)) throw error; output='#TypeError'; }
    return {graph:graph(output),log:log.entries,events};
}

const rows=['registry'];
const push=(element,...cases)=>rows.push(...cases.map(opts=>({element,type:'float',...opts})));
for(const key of createMaterialXCompileRegistry().keys()) push(key,{});
for(const ty of ['float','integer','boolean','vector2','vector3','vector4','color3','color4']){
    const cls = {float:'float',integer:'int',boolean:'bool',vector2:'vec2',vector3:'vec3',vector4:'vec4',color3:'vec3',color4:'vec4'}[ty];
    for(const inputType of ['integer','boolean','float','vector2','color3','vector4','string']) {
        push('convert',{type:ty,class:cls,defs:{in:inputType},values:{in:inputType==='boolean'?false:.25}});
    }
    push('normalize',{type:ty});
}
push('convert',{type:'vector2',class:'vec2',children:{in:{type:'boolean'}},defs:{in:'vector3'},values:{in:1}});
push('artistic_ior',{out:'extinction'});
for(const key of ['position','normal','tangent','bitangent'])
    for(const space of ['world',' MODEL ','unknown',null])push(key,{values:{space}});
for(const key of ['geomcolor','texcoord'])for(const value of [' 2px','-14',0])push(key,{children:{index:{value}}});
const identity=n=>Array.from({length:n*n},(_,i)=>i+1);
for(const type of ['matrix33','matrix44']){
    const n=type==='matrix33'?3:4;
    push('invertmatrix',{children:{in:{type}}});
    for(const singular of [false,true])push('invertmatrix',{children:{in:{type,isConst:true,vector:identity(n)}},singular,name:'matrix'});
    for(const input of ['vector2','vector3','vector4'])push('transformmatrix',{defs:{in:input,mat:type}});
    for(const input of ['vector3','vector4'])push('creatematrix',{type,defs:{in1:input}});
}
for(const key of ['image','tiledimage','gltf_image','gltf_colorimage','gltf_normalmap','gltf_anisotropy_image','gltf_iridescence_thickness']){
    for(const [type,address] of [['vector2',{u:'constant',v:'constant'}],['color3',{u:'constant',v:'periodic'}],
        ['color4',{u:'periodic',v:'constant'}],['float',null]]) {
        push(key,{type,address,file:true,colorSpace:true,factor:true,realLibrary:true,out:'outa'});
    }
    push(key,{file:false,type:'color4',values:{default:null}});
}
push('gltf_anisotropy_image',{out:'anisotropy_rotation_out',file:true});
push('hextilednormalmap',{file:true,normalDefaults:true,values:{normal:null,tangent:null,bitangent:null}});
for(const key of ['hextiledimage','hextilednormalmap']){
    push(key,{file:false},{file:true,realLibrary:true,colorSpace:true,children:{lumacoeffs:{isConst:true,vector:[.2,.5,.3]}}},
        {file:true,children:{lumacoeffs:{isConst:true,vector:[.5,.5]}},values:{flip_g:null}});
}
for(const key of ['ifgreater','ifgreatereq','ifequal'])push(key,{type:'boolean'},{realLibrary:true,type:'float'});
push('missing',{},{type:'boolean'},{custom:{params:['good','absent','empty'],usesNode:true},
    values:{empty:null,absent:{undefined:true}}},{custom:{params:[],usesNode:false}});
push('convert',{override:true,out:'selected'});
push('add',{realLibrary:true});
let native;
try {
    native=execFileSync(path.resolve(probe),[],{encoding:'utf8',input:rows.map(x=>JSON.stringify(x)).join('\n')+'\n',maxBuffer:64<<20}).trim().split('\n');
} catch (error) {
    const done=(error.stdout?.trim()||'').split('\n').filter(Boolean).length;
    throw new Error('Native probe failed on '+JSON.stringify(rows[done])+': '+error.stderr);
}
assert.equal(native.length,rows.length);
let count=0,throws=0;
for(const [i,row] of rows.entries()) {
    const wanted=expected(row),actual=JSON.parse(native[i]);
    if(row==='registry'){assert.deepEqual(actual,wanted);continue;}
    assert.deepEqual(actual.events,wanted.events,JSON.stringify(row)+' events');
    assert.deepEqual(actual.log,wanted.log,JSON.stringify(row)+' log');
    assert.deepEqual(actual.graph.root,wanted.graph.root,JSON.stringify(row)+' root');
    if(wanted.graph.root==='#TypeError')++throws;
    assert.equal(actual.graph.nodes.length,wanted.graph.nodes.length,JSON.stringify(row)+' graph size');
    for(let j=0;j<wanted.graph.nodes.length;++j)assert.deepEqual(actual.graph.nodes[j],wanted.graph.nodes[j],JSON.stringify(row)+' graph node '+j);
    count+=wanted.graph.nodes.length;
}
console.log('MaterialX compile registry matches '+createMaterialXCompileRegistry().size+' categories, '+(rows.length-1)+' calls ('+throws+' expected TypeErrors) and '+count+' graph nodes.');
