import assert from 'node:assert/strict';
import {execFileSync} from 'node:child_process';
import path from 'node:path';
import {pathToFileURL} from 'node:url';

const upstream = path.resolve(process.argv[2]);
const binary = path.resolve(process.argv[3]);
const {storageTexture3D} = await import(pathToFileURL(path.join(upstream, 'src/nodes/accessors/StorageTexture3DNode.js')));
const {Texture} = await import(pathToFileURL(path.join(upstream, 'src/textures/Texture.js')));
const {vec3, vec4} = await import(pathToFileURL(path.join(upstream, 'src/nodes/tsl/TSLBase.js')));
const {RepeatWrapping} = await import(pathToFileURL(path.join(upstream, 'src/constants.js')));
const {default: Storage3DTexture} = await import(pathToFileURL(path.join(upstream, 'src/renderers/common/Storage3DTexture.js')));
const {default: StorageArrayTexture} = await import(pathToFileURL(path.join(upstream, 'src/renderers/common/StorageArrayTexture.js')));

function describeTexture(constructor) {
  const texture = new constructor();
  const image = texture.image;
  const defaults = {...image};
  for (const key of ['isStorageTexture', 'isArrayTexture', 'is3DTexture', 'wrapR', 'magFilter', 'minFilter',
                     'mipmapsAutoUpdate', 'generateMipmaps', 'flipY']) defaults[key] = texture[key];

  const resizes = [];
  texture.addEventListener('dispose', function (event) {
    resizes.push({...this.image, targetMatches: event.target === this});
  });
  for (const dimensions of [[1, 1, 1], [4, 5, 6], [4, 5, 6], [4, 5, 7]]) texture.setSize(...dimensions);

  if (texture.is3DTexture) texture.wrapR = RepeatWrapping;
  const clone = texture.clone();
  return {
    defaults,
    directTextureSubclass: Object.getPrototypeOf(constructor) === Texture,
    constructorLength: constructor.length,
    setSizeLength: texture.setSize.length,
    resizes,
    imageUnchanged: texture.image === image,
    version: texture.version,
    cloneSameClass: clone instanceof constructor,
    cloneSharesImage: clone.image === image,
    cloneWrapR: clone.wrapR
  };
}

const node = storageTexture3D(new Storage3DTexture(2, 3, 4), vec3(1, 2, 3), vec4(1, 0, 0, 1));
const nodeExpected = {
  type: node.type,
  isStorageTextureNode: node.isStorageTextureNode,
  isStorageTexture3DNode: node.isStorageTexture3DNode,
  inputType: node.getInputType(),
  access: node.access,
  mipLevel: node.mipLevel,
  updateMatrix: node.updateMatrix,
  sampler: node.getSampler(),
  uvNodeType: node.uvNode.type,
  storeNodeType: node.storeNode.type,
  defaultUVType: node.getDefaultUV().type
};
const expected = JSON.parse(JSON.stringify({
  node: nodeExpected,
  storage3DTexture: describeTexture(Storage3DTexture),
  storageArrayTexture: describeTexture(StorageArrayTexture)
}));
const actual = JSON.parse(execFileSync(binary, {encoding: 'utf8'}));
assert.deepEqual(actual, expected);
console.log('StorageTexture3DNode and storage texture class parity passed');
