import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import path from 'node:path';
import { pathToFileURL } from 'node:url';

const [checkout, executable, python = process.env.PYTHON || (process.platform === 'win32' ? 'python' : 'python3')] = process.argv.slice(2);
const lock = JSON.parse(readFileSync(new URL('../../../../upstream.json', import.meta.url)));
assert.equal(execFileSync('git', ['-C', checkout, 'rev-parse', 'HEAD'], { encoding: 'utf8' }).trim(), lock.commit);
const load = name => import(pathToFileURL(path.resolve(checkout, name)));
const { MaterialXLoader } = await load('examples/jsm/loaders/MaterialXLoader.js');
const { MaterialXDocument } = await load('examples/jsm/loaders/materialx/MaterialXDocument.js');
const { MaterialXLog, MaterialXLogCodes } = await load('examples/jsm/loaders/materialx/MaterialXLog.js');
const { createStrictInterfaceValidator } = await load('examples/jsm/loaders/materialx/MaterialXInterfaceValidation.js');
const tsl = await load('build/three.tsl.js');

const fields = ['type', 'name', 'colorNode', 'positionNode', 'roughnessNode', 'metalnessNode', 'normalNode',
    'clearcoatNode', 'clearcoatRoughnessNode', 'opacityNode', 'emissiveNode', 'transmissionNode', 'iorNode',
    'thicknessNode', 'attenuationColorNode', 'attenuationDistanceNode', 'specularColorNode', 'specularIntensityNode',
    'iridescenceNode', 'transparent', 'side', 'alphaTest', 'thickness'];
const nodeFields = ['nodeType', 'op', 'method', 'components', 'convertTo', 'readOnly', 'intent', 'node', 'indexNode',
    'nodes', 'aNode', 'bNode', 'cNode', 'condNode', 'ifNode', 'elseNode', 'targetNode', 'sourceNode', 'shaderNode',
    'rawInputs', 'parameters', 'functionNodes', 'params', 'value', 'attributeName', 'uvNode', 'levelNode', 'biasNode',
    'compareNode', 'depthNode', 'referenceNode', 'name'];

function snapshotTexture(texture) {
    return Object.fromEntries(['isTexture', 'flipY', 'wrapS', 'wrapT', 'version', 'colorSpace']
        .map(key => [key, texture[key] === undefined ? '#undefined' : texture[key]]));
}
function graph() {
    const nodes = [], seen = new Map();
    const known = new Map([[tsl.positionLocal, '#positionLocal'], [tsl.normalLocal, '#normalLocal'],
        [tsl.transformNormalToView.shaderNode, '#transformNormalToView.shaderNode']]);
    function encode(value) {
        if (value === undefined) return '#undefined';
        if (typeof value === 'function') return '#callback';
        if (value === null || typeof value !== 'object') return value;
        if (known.has(value)) return known.get(value);
        if (value.isTexture) return snapshotTexture(value);
        if (Array.isArray(value)) return value.map(encode);
        if (!value.isNode) {
            if ('elements' in value) return encode(value.elements);
            const vector = ['x', 'y', 'z', 'w', 'r', 'g', 'b'].filter(k => k in value);
            if (vector.length) return vector.map(k => encode(value[k]));
            return Object.fromEntries(Object.entries(value).map(([key, v]) => [key, encode(v)]));
        }
        if (seen.has(value)) return { ref:seen.get(value) };
        const ref = nodes.length, data = { type:value.type };
        seen.set(value, ref);
        nodes.push(data);
        for (const k of nodeFields) if (Object.hasOwn(value, k)) data[k] = encode(value[k]);
        if (Object.hasOwn(value, 'jsFunc') && value.layout)
            data.layout = { inputs:encode(value.layout.inputs), type:encode(value.layout.type) };
        return { ref };
    }
    return { nodes, encode };
}
const input = (name, type, attrs) => '<input name="'+name+'" type="'+type+'" '+attrs+'/>';
const output = (name, type, source) => '<output name="'+name+'" type="'+type+'" nodename="'+source+'"/>';
const element = (category, name, type, content, attrs = '') =>
    '<'+category+' name="'+name+'" type="'+type+'" '+attrs+'>'+content+'</'+category+'>';
const mx = body => '<materialx version="1.39" colorspace="lin_rec709">'+body+'</materialx>';
const nodeGraph = (body, name = 'Graph') => '<nodegraph name="'+name+'">'+body+'</nodegraph>';
const sample = name => readFileSync(path.join(checkout, 'examples/materialx', name+'.mtlx'), 'utf8');
const material = (name, target) => element('surfacematerial', name, 'material',
    input('surfaceshader', 'surfaceshader', 'nodename="'+target+'"'));
const standardSurface = element('standard_surface', 'Paint', 'surfaceshader',
    input('base_color', 'color3', 'value="0.1, 0.4, 0.9"')+input('metalness', 'float', 'value="0.64"'));
const basic = nodeGraph(element('add', 'sum', 'float', input('in1', 'float', 'value="0.125"')+
    input('in2', 'float', 'value="0.5"'))+output('out', 'float', 'sum'));
const localDef = '<nodedef name="ND_custom" node="custom_probe" type="float" version="2.0" isdefaultversion="true">'+
    input('amount', 'float', 'value="0.75"')+input('coords', 'vector2', 'defaultgeomprop="UV1"')+
    '<output name="secondary" type="vector2"/></nodedef>';
const custom = mx(localDef+nodeGraph(element('custom_probe', 'value', 'float', '', 'nodedef="ND_custom"')+
    output('out', 'float', 'value')));
const invalid = mx(nodeGraph(element('add', 'bad', 'float', input('in1', 'float', 'nodename="not_found"')+
    input('in2', 'float', 'nodename="custom"')+input('unexpected', 'float', 'value="2"'))+
    element('not_supported', 'custom', 'float', '')+output('out', 'float', 'bad')));
const duplicateTextures = mx(nodeGraph(element('image', 'imageA', 'color3', input('file', 'filename', 'value="tile.jpg"'))+
    element('image', 'imageB', 'color3', input('file', 'filename', 'value="tile.jpg"'))+
    element('image', 'imageC', 'color3', input('file', 'filename', 'value="tile.jpg"')+
        input('uaddressmode', 'string', 'value="mirror"'))+
    element('add', 'first', 'color3', input('in1','color3','nodename="imageA"')+input('in2','color3','nodename="imageB"'))+
    element('add', 'all', 'color3', input('in1','color3','nodename="first"')+input('in2','color3','nodename="imageC"'))+
    output('out','color3','all')));
const multi = mx(standardSurface+basic+material('Second', 'Paint')+material('First', 'Paint'));
const samples = [];
function add(label, xml, extras = {}) {
    samples.push({ label, xml, fields, entry:'inspect', options:{}, ...extras });
}
add('upstream displacement', sample('displacement'), { archive:true, options:{path:'asset-root/'} });
add('upstream honey', sample('open_pbr_surface_honey'));
add('public standard surface', mx(standardSurface+material('Metal', 'Paint')), { entry:'parse' });
add('direct document graph', mx(basic), { entry:'document' });
add('observable parse option and DOM getter order', mx(basic), { entry:'parse', observeAccess:true });
add('material insertion order', multi);
add('select exactly one material', multi, { options:{materialName:'First'} });
add('missing material falls back to graph', multi, { options:{materialName:'Absent'} });
add('public missing material throws', multi, { entry:'parse', options:{materialName:'Absent'} });
add('document nodedef and callbacks', custom, { entry:'document', validate:'observe', resolver:true });
add('nodedef without resolver', custom);
add('strict validation and fallback', invalid, { validate:'strict' });
add('errors returned in order', invalid, { entry:'parse', validate:'strict', options:{throwOnErrors:false} });
add('aggregate error', invalid, { entry:'parse', validate:'strict' });
add('missing shaders', mx(material('Broken', 'unknown')+material('AlsoBroken', 'unconnected')));
add('texture cache and addressing', duplicateTextures);
add('texture load failures', duplicateTextures, { failTexture:true });
for (const uvSpace of ['bottom-left', 'top-left', null])
    add('UV '+uvSpace, mx(nodeGraph(element('texcoord','coords','vector2',input('index','integer','value="2"'))+
        output('out','vector2','coords'))), {options:{uvSpace}});
add('invalid UV convention', mx(basic), {options:{uvSpace:'left-handed'}});

// Node has no XML DOM. Decode only the DOM surface the pinned parser consumes. Both
// implementations still run their own node-tree builder, resolver and material compiler.
const xmlInputs = [...new Set(samples.map(row => row.xml))];
const domScript = `
import json, sys, xml.dom.minidom as dom
def serialize(e):
    return [e.tagName, dict(e.attributes.items()), [serialize(c) for c in e.childNodes if c.nodeType == c.ELEMENT_NODE]]
json.dump([serialize(dom.parseString(s).documentElement) for s in json.load(sys.stdin)], sys.stdout)
`;
const trees = JSON.parse(execFileSync(python, ['-B', '-c', domScript], {encoding:'utf8', input:JSON.stringify(xmlInputs)}));
const documents = new Map(xmlInputs.map((text, i) => [text, trees[i]]));
function asElement([nodeName, attrs, children]) {
    return { nodeName, children:children.map(asElement), getAttribute(name) { return attrs[name] ?? null; } };
}
globalThis.DOMParser = class {
    parseFromString(text, type) {
        assert.equal(type, 'application/xml');
        return {documentElement:asElement(documents.get(text))};
    }
};
globalThis.createImageBitmap ??= () => { throw new Error('Unexpected image decode outside the test handler'); };

function oracle(row) {
    const events = [], options = {...row.options};
    const handler = {
        load(url, success, progress, failure) {
            events.push(['load', url, this === handler, progress === undefined]);
            if (row.failTexture) failure(); else success({});
        }
    };
    const manager = {getHandler(uri) { events.push(['handler', uri]); return handler; }};
    if (row.archive) options.archiveResolver = function(uri) {
        events.push(['archive', uri, Object.hasOwn(this, 'nodesXLib')]);
        return uri.includes('roughness') ? 'packed/rough.jpg' : null;
    };
    if (row.validate === 'strict') options.interfaceValidator = createStrictInterfaceValidator();
    if (row.validate === 'observe') options.interfaceValidator = function(root, log) {
        events.push(['validate', root.element, root.children.length, this.nodeResolver === root.materialX.nodeResolver,
            log === root.materialX.log]);
        log.add(MaterialXLogCodes.IGNORED_SURFACE_INPUT, 'validator marker', 'root');
    };
    if (row.resolver) options.nodeResolver = function(node, out) {
        events.push(['resolve', node.nodePath, out, this === node.materialX]);
        if (node.element !== 'custom_probe') return null;
        return node.getDefaultInputNode('amount') ?? tsl.float(0.375);
    };
    if (row.observeAccess) {
        options.interfaceValidator = function(root) {
            const doc = root.materialX, sum = doc.getMaterialXNode('Graph', 'sum'), output = doc.getMaterialXNode('Graph', 'out');
            for (const node of [output, sum.getChildByName('in1')]) {
                const xml = node.nodeXML, getAttribute = xml.getAttribute;
                xml.getAttribute = function(key) {
                    events.push(['attribute', key]);
                    return getAttribute.call(this, key);
                };
                if (node === output) void node.referencePath;
                else sum.getInputTypes();
                xml.getAttribute = getAttribute;
            }
        };
        for (const key of ['path', 'archiveResolver', 'uvSpace', 'materialName', 'interfaceValidator', 'nodeResolver', 'throwOnErrors']) {
            const original = options[key];
            Object.defineProperty(options, key, {configurable:true, enumerable:true, get() {
                events.push(['option', key]);
                return original;
            }});
        }
    }
    const loader = new MaterialXLoader(manager).setPath('loader-root/');
    const out = { events };
    let doc, result;
    try {
        if (row.entry === 'document') {
            doc = new MaterialXDocument(manager, 'document-root/', new MaterialXLog(), options.archiveResolver, options.uvSpace);
            result = doc.parse(row.xml, options.materialName, options);
        } else if (row.entry === 'inspect') {
            ({document:doc, result} = loader._parse(row.xml, options));
        } else {
            result = loader.parse(row.xml, options);
        }
    } catch (e) {
        out.error = [e.name, e.message];
        return out;
    }
    const snapshot = graph();
    out.names = Object.keys(result.materials);
    out.materials = Object.fromEntries(Object.entries(result.materials).map(([name, mat]) =>
        [name, Object.fromEntries(fields.map(key => [key, snapshot.encode(mat[key])]))]));
    out.nodes = snapshot.nodes;
    for (const key of ['log', 'errors', 'warnings']) out[key] = result[key];
    if (doc) {
        const defs = doc.getDocumentNodeDefs();
        out.document = {defs, defsCached:doc.getDocumentNodeDefs() === defs, uvSpace:doc.uvSpace, path:doc.path,
            pendingResources:doc.pendingResources.length,
            paths:[...doc.nodesXLib].map(([path,node]) => [path,node.element,node.name,node.referencePath,
                doc.getMaterialXNode(...path.split('/')) === node]),
            textures:[...doc.textureCache].map(([key,node]) => [key,snapshotTexture(node.value)])};
        out.logIdentity = result.log === doc.log.entries;
    }
    return out;
}

const expected = samples.map(oracle);
const byLabel = Object.fromEntries(samples.map(({label}, i) => [label, expected[i]]));
for (const row of samples) {
    const snapshot = byLabel[row.label];
    if (['public missing material throws','aggregate error','invalid UV convention'].includes(row.label))
        assert.equal(snapshot.error?.[0], 'Error', row.label);
    else assert.equal(snapshot.error, undefined, row.label+': '+snapshot.error);
}
assert.equal(byLabel['upstream displacement'].document.textures.length, 3);
assert.deepEqual(byLabel['upstream honey'].names, ['Honey']);
assert.deepEqual(byLabel['material insertion order'].names, ['Second', 'First']);
assert.deepEqual(byLabel['select exactly one material'].names, ['First']);
assert.deepEqual(byLabel['missing material falls back to graph'].names, ['Graph']);
assert.equal(byLabel['document nodedef and callbacks'].events.at(-1)[1], 'Graph/value');
assert.equal(byLabel['strict validation and fallback'].errors.length > 1, true);
assert.equal(byLabel['texture cache and addressing'].document.textures.length, 2);
assert.equal(byLabel['texture load failures'].warnings.length, 2);
assert.notDeepEqual(byLabel['UV bottom-left'].nodes, byLabel['UV top-left'].nodes);
const nodeCount = expected.reduce((sum,row) => sum+(row.nodes?.length ?? 0), 0);
if (executable !== '--oracle-only') {
    const lines = execFileSync(path.resolve(executable), [], {encoding:'utf8', maxBuffer:32<<20,
        input:samples.map(row => JSON.stringify(row)).join('\n')+'\n'}).trimEnd().split('\n');
    assert.equal(lines.length, samples.length);
    for (const [i, line] of lines.entries())
        assert.deepEqual(JSON.parse(line), expected[i], samples[i].label);
}
console.log('MaterialX loader/document: '+samples.length+' cases, '+nodeCount+' material graph nodes ('+
    (executable === '--oracle-only' ? 'three.js oracle only' : 'C++ matches three.js')+').');
