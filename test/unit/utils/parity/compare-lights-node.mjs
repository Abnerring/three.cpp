import assert from 'node:assert/strict';
import { execFileSync } from 'node:child_process';
import path from 'node:path';
import { pathToFileURL } from 'node:url';

const [ upstream, probe ] = process.argv.slice(2);
const lock = (await import('../../../../upstream.json', { with: { type: 'json' } })).default;
assert.equal(execFileSync('git', [ '-C', upstream, 'rev-parse', 'HEAD' ], { encoding: 'utf8' }).trim(), lock.commit);
const mod = await import(pathToFileURL(path.join(upstream, 'src/nodes/lighting/LightsNode.js')).href);
const LightsNode = mod.default;
const lights = mod.lights;
const fromSource = name => import(pathToFileURL(path.join(upstream, 'src', name)).href);
const {default: StandardNodeLibrary} = await fromSource('renderers/webgpu/nodes/StandardNodeLibrary.js');
const {AmbientLight} = await fromSource('lights/AmbientLight.js');
const tones = await fromSource('nodes/display/ToneMappingFunctions.js');
const library = new StandardNodeLibrary();

// The same stand-ins the probe builds: a builder that answers one persistent data object and an empty
// material lighting list, and lights that are already nodes so no light node class is constructed.
const makeBuilder = (data) => ({
  context: { materialLightings: [] },
  getDataFromNode: () => data
});
const nodeLight = (id, hash) => ({ isNode: true, id, getHash: () => hash });

const node = new LightsNode();
const other = new LightsNode();
const list = [{}];
const returned = node.setLights(list);

const keyNode = new LightsNode();
keyNode.setLights([
  { id: 7, castShadow: false },
  { id: 3, castShadow: true, isSpotLight: true, map: null, colorNode: null }
]);
const cacheKey = keyNode.customCacheKey();

const hashNode = new LightsNode();
hashNode.setLights([nodeLight(2, 'b'), nodeLight(1, 'a')]);
const data = {};
const builder = makeBuilder(data);
const hash = hashNode.getHash(builder);
const lightNodes = hashNode.getLightNodes(builder);

const built = lights(list);
const empty = lights();
const ambient = new AmbientLight(), lighting = lights([ambient]);
const freshBuilder = () => makeBuilder({});
const first = lighting.getLightNodes(freshBuilder())[0];
const previous = { isAnalyticLightNode:true, light:{ id:String(ambient.id) } };
const withPrevious = () => lighting.setupLightsNode(makeBuilder({ lightNodes:[previous] }))[0];
const mismatchedId = withPrevious() === first;
previous.light.id = ambient.id;

const expected = {
  standardMaterials: [...library.materialNodes].map(([key,value]) => [key,value.name]),
  standardTones: [...library.toneMappingNodes].map(([key,value]) => [key,Object.keys(tones).find(k => tones[k] === value)]),
  registration: [first.constructor.name,first.light === ambient,lights([ambient]).getLightNodes(freshBuilder())[0] === first,
    mismatchedId,withPrevious() === previous],
  name: LightsNode.name,
  length: LightsNode.length,
  staticType: LightsNode.type,
  instanceType: node.type,
  global: node.global,
  emptyLightsLength: node._lights.length,
  sharedTotalDiffuse: node.totalDiffuseNode === other.totalDiffuseNode,
  sharedTotalSpecular: node.totalSpecularNode === other.totalSpecularNode,
  sharedOutgoingLight: node.outgoingLightNode === other.outgoingLightNode,
  isCacheable: node.isCacheable(),
  setLightsReturnsThis: returned === node,
  getLightsIsSameArray: node.getLights() === list,
  builtinIsSameArray: node.getBuiltinLights() === list,
  hasLights: node.hasLights,
  cacheKey,
  hash,
  hashCached: data.lightNodesHash,
  lightNodeCount: lightNodes.length,
  firstLightNodeId: lightNodes[0].id,
  factoryName: lights.name,
  factoryLength: lights.length,
  factoryLightsIsSameArray: built.getLights() === list,
  factoryEmptyLength: empty.getLights().length,
  setupLength: node.setup.length,
  source: LightsNode.toString()
};
const actual = JSON.parse(execFileSync(path.resolve(probe), { encoding: 'utf8' }));
assert.deepEqual(actual, expected);
console.log('LightsNode native/module parity passed');
