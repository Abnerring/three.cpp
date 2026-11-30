// Pinned examples/jsm/postprocessing/SSAOPass.js SHA-256: eefd809b47ee53ad33464584664b6b8926b7c8fd3597b09b78fc8f6af4db7f41
#include "postprocessing/SSAOPass.h"

#include "../math/SimplexNoise.h"
#include "constants.h"
#include "geometries/GeometryRuntime.h"
#include "materials/MeshNormalMaterial.h"
#include "materials/ShaderMaterial.h"
#include "math/Color.h"
#include "math/MathUtils.h"
#include "math/Vector3.h"
#include "postprocessing/Pass.h"
#include "renderers/WebGLRenderTarget.h"
#include "renderers/shaders/UniformsUtils.h"
#include "shaders/CopyShader.h"
#include "shaders/SSAOShader.h"
#include "textures/DataTexture.h"
#include "textures/DepthTexture.h"
#include "utils.h"

#include <string_view>

namespace {
using GeometryRuntime::Args;
using GeometryRuntime::arg;
using GeometryRuntime::binary;
using GeometryRuntime::own;

constexpr char classSource[] =
    "class SSAOPass extends Pass {\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Constructs a new SSAO pass.\r\n"
    "\t *\r\n"
    "\t * @param {Scene} scene - The scene to compute the AO for.\r\n"
    "\t * @param {Camera} camera - The camera.\r\n"
    "\t * @param {number} [width=512] - The width of the effect.\r\n"
    "\t * @param {number} [height=512] - The height of the effect.\r\n"
    "\t * @param {number} [kernelSize=32] - The kernel size.\r\n"
    "\t */\r\n"
    "\tconstructor( scene, camera, width = 512, height = 512, kernelSize = 32 ) {\r\n"
    "\r\n"
    "\t\tsuper();\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The width of the effect.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default 512\r\n"
    "\t\t */\r\n"
    "\t\tthis.width = width;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The height of the effect.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default 512\r\n"
    "\t\t */\r\n"
    "\t\tthis.height = height;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * Overwritten to perform a clear operation by default.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {boolean}\r\n"
    "\t\t * @default true\r\n"
    "\t\t */\r\n"
    "\t\tthis.clear = true;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * Overwritten to disable the swap.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {boolean}\r\n"
    "\t\t * @default false\r\n"
    "\t\t */\r\n"
    "\t\tthis.needsSwap = false;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The camera.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {Camera}\r\n"
    "\t\t */\r\n"
    "\t\tthis.camera = camera;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The scene to render the AO for.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {Scene}\r\n"
    "\t\t */\r\n"
    "\t\tthis.scene = scene;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The kernel radius controls how wide the\r\n"
    "\t\t * AO spreads.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default 8\r\n"
    "\t\t */\r\n"
    "\t\tthis.kernelRadius = 8;\r\n"
    "\t\tthis.kernel = [];\r\n"
    "\t\tthis.noiseTexture = null;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The output configuration.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default 0\r\n"
    "\t\t */\r\n"
    "\t\tthis.output = 0;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * Defines the minimum distance that should be\r\n"
    "\t\t * affected by the AO.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default 0.005\r\n"
    "\t\t */\r\n"
    "\t\tthis.minDistance = 0.005;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * Defines the maximum distance that should be\r\n"
    "\t\t * affected by the AO.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {number}\r\n"
    "\t\t * @default 0.1\r\n"
    "\t\t */\r\n"
    "\t\tthis.maxDistance = 0.1;\r\n"
    "\r\n"
    "\t\tthis._visibilityCache = [];\r\n"
    "\r\n"
    "\t\t//\r\n"
    "\r\n"
    "\t\tthis._generateSampleKernel( kernelSize );\r\n"
    "\t\tthis._generateRandomKernelRotations();\r\n"
    "\r\n"
    "\t\t// depth texture\r\n"
    "\r\n"
    "\t\tconst depthTexture = new DepthTexture();\r\n"
    "\t\tdepthTexture.format = DepthStencilFormat;\r\n"
    "\t\tdepthTexture.type = UnsignedInt248Type;\r\n"
    "\r\n"
    "\t\t// normal render target with depth buffer\r\n"
    "\r\n"
    "\t\tthis.normalRenderTarget = new WebGLRenderTarget( this.width, this.height, {\r\n"
    "\t\t\tminFilter: NearestFilter,\r\n"
    "\t\t\tmagFilter: NearestFilter,\r\n"
    "\t\t\ttype: HalfFloatType,\r\n"
    "\t\t\tdepthTexture: depthTexture\r\n"
    "\t\t} );\r\n"
    "\r\n"
    "\t\t// ssao render target\r\n"
    "\r\n"
    "\t\tthis.ssaoRenderTarget = new WebGLRenderTarget( this.width, this.height, { type: HalfFloatType, depthBuffer: false } );\r\n"
    "\r\n"
    "\t\tthis.blurRenderTarget = this.ssaoRenderTarget.clone();\r\n"
    "\r\n"
    "\t\t// ssao material\r\n"
    "\r\n"
    "\t\tthis.ssaoMaterial = new ShaderMaterial( {\r\n"
    "\t\t\tdefines: Object.assign( {}, SSAOShader.defines ),\r\n"
    "\t\t\tuniforms: UniformsUtils.clone( SSAOShader.uniforms ),\r\n"
    "\t\t\tvertexShader: SSAOShader.vertexShader,\r\n"
    "\t\t\tfragmentShader: SSAOShader.fragmentShader,\r\n"
    "\t\t\tblending: NoBlending\r\n"
    "\t\t} );\r\n"
    "\r\n"
    "\t\tthis.ssaoMaterial.defines[ 'KERNEL_SIZE' ] = kernelSize;\r\n"
    "\r\n"
    "\t\tthis.ssaoMaterial.uniforms[ 'tNormal' ].value = this.normalRenderTarget.texture;\r\n"
    "\t\tthis.ssaoMaterial.uniforms[ 'tDepth' ].value = this.normalRenderTarget.depthTexture;\r\n"
    "\t\tthis.ssaoMaterial.uniforms[ 'tNoise' ].value = this.noiseTexture;\r\n"
    "\t\tthis.ssaoMaterial.uniforms[ 'kernel' ].value = this.kernel;\r\n"
    "\t\tthis.ssaoMaterial.uniforms[ 'cameraNear' ].value = this.camera.near;\r\n"
    "\t\tthis.ssaoMaterial.uniforms[ 'cameraFar' ].value = this.camera.far;\r\n"
    "\t\tthis.ssaoMaterial.uniforms[ 'resolution' ].value.set( this.width, this.height );\r\n"
    "\t\tthis.ssaoMaterial.uniforms[ 'cameraProjectionMatrix' ].value.copy( this.camera.projectionMatrix );\r\n"
    "\t\tthis.ssaoMaterial.uniforms[ 'cameraInverseProjectionMatrix' ].value.copy( this.camera.projectionMatrixInverse );\r\n"
    "\r\n"
    "\t\t// normal material\r\n"
    "\r\n"
    "\t\tthis.normalMaterial = new MeshNormalMaterial();\r\n"
    "\t\tthis.normalMaterial.blending = NoBlending;\r\n"
    "\r\n"
    "\t\t// blur material\r\n"
    "\r\n"
    "\t\tthis.blurMaterial = new ShaderMaterial( {\r\n"
    "\t\t\tdefines: Object.assign( {}, SSAOBlurShader.defines ),\r\n"
    "\t\t\tuniforms: UniformsUtils.clone( SSAOBlurShader.uniforms ),\r\n"
    "\t\t\tvertexShader: SSAOBlurShader.vertexShader,\r\n"
    "\t\t\tfragmentShader: SSAOBlurShader.fragmentShader\r\n"
    "\t\t} );\r\n"
    "\t\tthis.blurMaterial.uniforms[ 'tDiffuse' ].value = this.ssaoRenderTarget.texture;\r\n"
    "\t\tthis.blurMaterial.uniforms[ 'resolution' ].value.set( this.width, this.height );\r\n"
    "\r\n"
    "\t\t// material for rendering the depth\r\n"
    "\r\n"
    "\t\tthis.depthRenderMaterial = new ShaderMaterial( {\r\n"
    "\t\t\tdefines: Object.assign( {}, SSAODepthShader.defines ),\r\n"
    "\t\t\tuniforms: UniformsUtils.clone( SSAODepthShader.uniforms ),\r\n"
    "\t\t\tvertexShader: SSAODepthShader.vertexShader,\r\n"
    "\t\t\tfragmentShader: SSAODepthShader.fragmentShader,\r\n"
    "\t\t\tblending: NoBlending\r\n"
    "\t\t} );\r\n"
    "\t\tthis.depthRenderMaterial.uniforms[ 'tDepth' ].value = this.normalRenderTarget.depthTexture;\r\n"
    "\t\tthis.depthRenderMaterial.uniforms[ 'cameraNear' ].value = this.camera.near;\r\n"
    "\t\tthis.depthRenderMaterial.uniforms[ 'cameraFar' ].value = this.camera.far;\r\n"
    "\r\n"
    "\t\t// material for rendering the content of a render target\r\n"
    "\r\n"
    "\t\tthis.copyMaterial = new ShaderMaterial( {\r\n"
    "\t\t\tuniforms: UniformsUtils.clone( CopyShader.uniforms ),\r\n"
    "\t\t\tvertexShader: CopyShader.vertexShader,\r\n"
    "\t\t\tfragmentShader: CopyShader.fragmentShader,\r\n"
    "\t\t\ttransparent: true,\r\n"
    "\t\t\tdepthTest: false,\r\n"
    "\t\t\tdepthWrite: false,\r\n"
    "\t\t\tblendSrc: DstColorFactor,\r\n"
    "\t\t\tblendDst: ZeroFactor,\r\n"
    "\t\t\tblendEquation: AddEquation,\r\n"
    "\t\t\tblendSrcAlpha: DstAlphaFactor,\r\n"
    "\t\t\tblendDstAlpha: ZeroFactor,\r\n"
    "\t\t\tblendEquationAlpha: AddEquation\r\n"
    "\t\t} );\r\n"
    "\r\n"
    "\t\t// internals\r\n"
    "\r\n"
    "\t\tthis._fsQuad = new FullScreenQuad( null );\r\n"
    "\r\n"
    "\t\tthis._originalClearColor = new Color();\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Frees the GPU-related resources allocated by this instance. Call this\r\n"
    "\t * method whenever the pass is no longer used in your app.\r\n"
    "\t */\r\n"
    "\tdispose() {\r\n"
    "\r\n"
    "\t\t// dispose render targets\r\n"
    "\r\n"
    "\t\tthis.normalRenderTarget.dispose();\r\n"
    "\t\tthis.ssaoRenderTarget.dispose();\r\n"
    "\t\tthis.blurRenderTarget.dispose();\r\n"
    "\r\n"
    "\t\t// dispose materials\r\n"
    "\r\n"
    "\t\tthis.normalMaterial.dispose();\r\n"
    "\t\tthis.blurMaterial.dispose();\r\n"
    "\t\tthis.copyMaterial.dispose();\r\n"
    "\t\tthis.depthRenderMaterial.dispose();\r\n"
    "\r\n"
    "\t\t// dispose full screen quad\r\n"
    "\r\n"
    "\t\tthis._fsQuad.dispose();\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Performs the SSAO pass.\r\n"
    "\t *\r\n"
    "\t * @param {WebGLRenderer} renderer - The renderer.\r\n"
    "\t * @param {WebGLRenderTarget} writeBuffer - The write buffer. This buffer is intended as the rendering\r\n"
    "\t * destination for the pass.\r\n"
    "\t * @param {WebGLRenderTarget} readBuffer - The read buffer. The pass can access the result from the\r\n"
    "\t * previous pass from this buffer.\r\n"
    "\t * @param {number} deltaTime - The delta time in seconds.\r\n"
    "\t * @param {boolean} maskActive - Whether masking is active or not.\r\n"
    "\t */\r\n"
    "\trender( renderer, writeBuffer, readBuffer /*, deltaTime, maskActive */ ) {\r\n"
    "\r\n"
    "\t\t// render normals and depth (honor only meshes, points and lines do not contribute to SSAO)\r\n"
    "\r\n"
    "\t\tthis._overrideVisibility();\r\n"
    "\t\tthis._renderOverride( renderer, this.normalMaterial, this.normalRenderTarget, 0x7777ff, 1.0 );\r\n"
    "\t\tthis._restoreVisibility();\r\n"
    "\r\n"
    "\t\t// render SSAO\r\n"
    "\r\n"
    "\t\tthis.ssaoMaterial.uniforms[ 'kernelRadius' ].value = this.kernelRadius;\r\n"
    "\t\tthis.ssaoMaterial.uniforms[ 'minDistance' ].value = this.minDistance;\r\n"
    "\t\tthis.ssaoMaterial.uniforms[ 'maxDistance' ].value = this.maxDistance;\r\n"
    "\t\tthis._renderPass( renderer, this.ssaoMaterial, this.ssaoRenderTarget );\r\n"
    "\r\n"
    "\t\t// render blur\r\n"
    "\r\n"
    "\t\tthis._renderPass( renderer, this.blurMaterial, this.blurRenderTarget );\r\n"
    "\r\n"
    "\t\t// output result to screen\r\n"
    "\r\n"
    "\t\tswitch ( this.output ) {\r\n"
    "\r\n"
    "\t\t\tcase SSAOPass.OUTPUT.SSAO:\r\n"
    "\r\n"
    "\t\t\t\tthis.copyMaterial.uniforms[ 'tDiffuse' ].value = this.ssaoRenderTarget.texture;\r\n"
    "\t\t\t\tthis.copyMaterial.blending = NoBlending;\r\n"
    "\t\t\t\tthis._renderPass( renderer, this.copyMaterial, this.renderToScreen ? null : readBuffer );\r\n"
    "\r\n"
    "\t\t\t\tbreak;\r\n"
    "\r\n"
    "\t\t\tcase SSAOPass.OUTPUT.Blur:\r\n"
    "\r\n"
    "\t\t\t\tthis.copyMaterial.uniforms[ 'tDiffuse' ].value = this.blurRenderTarget.texture;\r\n"
    "\t\t\t\tthis.copyMaterial.blending = NoBlending;\r\n"
    "\t\t\t\tthis._renderPass( renderer, this.copyMaterial, this.renderToScreen ? null : readBuffer );\r\n"
    "\r\n"
    "\t\t\t\tbreak;\r\n"
    "\r\n"
    "\t\t\tcase SSAOPass.OUTPUT.Depth:\r\n"
    "\r\n"
    "\t\t\t\tthis._renderPass( renderer, this.depthRenderMaterial, this.renderToScreen ? null : readBuffer );\r\n"
    "\r\n"
    "\t\t\t\tbreak;\r\n"
    "\r\n"
    "\t\t\tcase SSAOPass.OUTPUT.Normal:\r\n"
    "\r\n"
    "\t\t\t\tthis.copyMaterial.uniforms[ 'tDiffuse' ].value = this.normalRenderTarget.texture;\r\n"
    "\t\t\t\tthis.copyMaterial.blending = NoBlending;\r\n"
    "\t\t\t\tthis._renderPass( renderer, this.copyMaterial, this.renderToScreen ? null : readBuffer );\r\n"
    "\r\n"
    "\t\t\t\tbreak;\r\n"
    "\r\n"
    "\t\t\tcase SSAOPass.OUTPUT.Default:\r\n"
    "\r\n"
    "\t\t\t\tthis.copyMaterial.uniforms[ 'tDiffuse' ].value = this.blurRenderTarget.texture;\r\n"
    "\t\t\t\tthis.copyMaterial.blending = CustomBlending;\r\n"
    "\t\t\t\tthis._renderPass( renderer, this.copyMaterial, this.renderToScreen ? null : readBuffer );\r\n"
    "\r\n"
    "\t\t\t\tbreak;\r\n"
    "\r\n"
    "\t\t\tdefault:\r\n"
    "\t\t\t\tconsole.warn( 'THREE.SSAOPass: Unknown output type.' );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Sets the size of the pass.\r\n"
    "\t *\r\n"
    "\t * @param {number} width - The width to set.\r\n"
    "\t * @param {number} height - The height to set.\r\n"
    "\t */\r\n"
    "\tsetSize( width, height ) {\r\n"
    "\r\n"
    "\t\tthis.width = width;\r\n"
    "\t\tthis.height = height;\r\n"
    "\r\n"
    "\t\tthis.ssaoRenderTarget.setSize( width, height );\r\n"
    "\t\tthis.normalRenderTarget.setSize( width, height );\r\n"
    "\t\tthis.blurRenderTarget.setSize( width, height );\r\n"
    "\r\n"
    "\t\tthis.ssaoMaterial.uniforms[ 'resolution' ].value.set( width, height );\r\n"
    "\t\tthis.ssaoMaterial.uniforms[ 'cameraProjectionMatrix' ].value.copy( this.camera.projectionMatrix );\r\n"
    "\t\tthis.ssaoMaterial.uniforms[ 'cameraInverseProjectionMatrix' ].value.copy( this.camera.projectionMatrixInverse );\r\n"
    "\r\n"
    "\t\tthis.blurMaterial.uniforms[ 'resolution' ].value.set( width, height );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t// internals\r\n"
    "\r\n"
    "\t_renderPass( renderer, passMaterial, renderTarget, clearColor, clearAlpha ) {\r\n"
    "\r\n"
    "\t\t// save original state\r\n"
    "\t\trenderer.getClearColor( this._originalClearColor );\r\n"
    "\t\tconst originalClearAlpha = renderer.getClearAlpha();\r\n"
    "\t\tconst originalAutoClear = renderer.autoClear;\r\n"
    "\r\n"
    "\t\trenderer.setRenderTarget( renderTarget );\r\n"
    "\r\n"
    "\t\t// setup pass state\r\n"
    "\t\trenderer.autoClear = false;\r\n"
    "\t\tif ( ( clearColor !== undefined ) && ( clearColor !== null ) ) {\r\n"
    "\r\n"
    "\t\t\trenderer.setClearColor( clearColor );\r\n"
    "\t\t\trenderer.setClearAlpha( clearAlpha || 0.0 );\r\n"
    "\t\t\trenderer.clear();\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tthis._fsQuad.material = passMaterial;\r\n"
    "\t\tthis._fsQuad.render( renderer );\r\n"
    "\r\n"
    "\t\t// restore original state\r\n"
    "\t\trenderer.autoClear = originalAutoClear;\r\n"
    "\t\trenderer.setClearColor( this._originalClearColor );\r\n"
    "\t\trenderer.setClearAlpha( originalClearAlpha );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_renderOverride( renderer, overrideMaterial, renderTarget, clearColor, clearAlpha ) {\r\n"
    "\r\n"
    "\t\trenderer.getClearColor( this._originalClearColor );\r\n"
    "\t\tconst originalClearAlpha = renderer.getClearAlpha();\r\n"
    "\t\tconst originalAutoClear = renderer.autoClear;\r\n"
    "\r\n"
    "\t\trenderer.setRenderTarget( renderTarget );\r\n"
    "\t\trenderer.autoClear = false;\r\n"
    "\r\n"
    "\t\tclearColor = overrideMaterial.clearColor || clearColor;\r\n"
    "\t\tclearAlpha = overrideMaterial.clearAlpha || clearAlpha;\r\n"
    "\r\n"
    "\t\tif ( ( clearColor !== undefined ) && ( clearColor !== null ) ) {\r\n"
    "\r\n"
    "\t\t\trenderer.setClearColor( clearColor );\r\n"
    "\t\t\trenderer.setClearAlpha( clearAlpha || 0.0 );\r\n"
    "\t\t\trenderer.clear();\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tthis.scene.overrideMaterial = overrideMaterial;\r\n"
    "\t\trenderer.render( this.scene, this.camera );\r\n"
    "\t\tthis.scene.overrideMaterial = null;\r\n"
    "\r\n"
    "\t\t// restore original state\r\n"
    "\r\n"
    "\t\trenderer.autoClear = originalAutoClear;\r\n"
    "\t\trenderer.setClearColor( this._originalClearColor );\r\n"
    "\t\trenderer.setClearAlpha( originalClearAlpha );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_generateSampleKernel( kernelSize ) {\r\n"
    "\r\n"
    "\t\tconst kernel = this.kernel;\r\n"
    "\r\n"
    "\t\tfor ( let i = 0; i < kernelSize; i ++ ) {\r\n"
    "\r\n"
    "\t\t\tconst sample = new Vector3();\r\n"
    "\t\t\tsample.x = ( Math.random() * 2 ) - 1;\r\n"
    "\t\t\tsample.y = ( Math.random() * 2 ) - 1;\r\n"
    "\t\t\tsample.z = Math.random();\r\n"
    "\r\n"
    "\t\t\tsample.normalize();\r\n"
    "\r\n"
    "\t\t\tlet scale = i / kernelSize;\r\n"
    "\t\t\tscale = MathUtils.lerp( 0.1, 1, scale * scale );\r\n"
    "\t\t\tsample.multiplyScalar( scale );\r\n"
    "\r\n"
    "\t\t\tkernel.push( sample );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_generateRandomKernelRotations() {\r\n"
    "\r\n"
    "\t\tconst width = 4, height = 4;\r\n"
    "\r\n"
    "\t\tconst simplex = new SimplexNoise();\r\n"
    "\r\n"
    "\t\tconst size = width * height;\r\n"
    "\t\tconst data = new Float32Array( size );\r\n"
    "\r\n"
    "\t\tfor ( let i = 0; i < size; i ++ ) {\r\n"
    "\r\n"
    "\t\t\tconst x = ( Math.random() * 2 ) - 1;\r\n"
    "\t\t\tconst y = ( Math.random() * 2 ) - 1;\r\n"
    "\t\t\tconst z = 0;\r\n"
    "\r\n"
    "\t\t\tdata[ i ] = simplex.noise3d( x, y, z );\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tthis.noiseTexture = new DataTexture( data, width, height, RedFormat, FloatType );\r\n"
    "\t\tthis.noiseTexture.wrapS = RepeatWrapping;\r\n"
    "\t\tthis.noiseTexture.wrapT = RepeatWrapping;\r\n"
    "\t\tthis.noiseTexture.needsUpdate = true;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_overrideVisibility() {\r\n"
    "\r\n"
    "\t\tconst scene = this.scene;\r\n"
    "\t\tconst cache = this._visibilityCache;\r\n"
    "\r\n"
    "\t\tscene.traverse( function ( object ) {\r\n"
    "\r\n"
    "\t\t\tif ( ( object.isPoints || object.isLine || object.isLine2 ) && object.visible ) {\r\n"
    "\r\n"
    "\t\t\t\tobject.visible = false;\r\n"
    "\t\t\t\tcache.push( object );\r\n"
    "\r\n"
    "\t\t\t}\r\n"
    "\r\n"
    "\t\t} );\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\t_restoreVisibility() {\r\n"
    "\r\n"
    "\t\tconst cache = this._visibilityCache;\r\n"
    "\r\n"
    "\t\tfor ( let i = 0; i < cache.length; i ++ ) {\r\n"
    "\r\n"
    "\t\t\tcache[ i ].visible = true;\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t\tcache.length = 0;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "}";
constexpr std::string_view classText{classSource};

JSValue call(const JSValue& receiver, const char* method, const Args& args = {}) {
    return receiver.get(method).call(receiver, args);
}

JSValue defaultValue(const Args& args, std::size_t i, int fallback) {
    const auto value = arg(args, i);
    return value.isUndefined() ? JSValue(fallback) : value;
}

JSValue uniform(const JSValue& material, const char* name) {
    return material.get("uniforms").get(name);
}

void updateProjection(const JSValue& pass, const JSValue& width, const JSValue& height) {
    call(uniform(pass.get("ssaoMaterial"), "resolution").get("value"), "set", {width, height});
    call(uniform(pass.get("ssaoMaterial"), "cameraProjectionMatrix").get("value"), "copy",
         {pass.get("camera").get("projectionMatrix")});
    call(uniform(pass.get("ssaoMaterial"), "cameraInverseProjectionMatrix").get("value"), "copy",
         {pass.get("camera").get("projectionMatrixInverse")});
}

JSValue shaderOptions(const JSValue& shader, bool includeDefines = true) {
    auto options = JSValue::object();
    if (includeDefines) {
        const auto object = nativeGlobalBinding("Object");
        own(options, "defines", call(object, "assign", {JSValue::object(), shader.get("defines")}));
    }
    own(options, "uniforms", call(nativeUniformsUtils(), "clone", {shader.get("uniforms")}));
    own(options, "vertexShader", shader.get("vertexShader"));
    own(options, "fragmentShader", shader.get("fragmentShader"));
    return options;
}

JSValue construct(const JSValue& newTarget, const Args& args, const Args& captures) {
    const auto base = captures[0].getInternalSlot("constructor").getPrototype();
    auto pass = base.construct({}, newTarget);

    const auto kernelSize = defaultValue(args, 4, 32);
    pass.set("width", defaultValue(args, 2, 512));
    pass.set("height", defaultValue(args, 3, 512));
    pass.set("clear", true);
    pass.set("needsSwap", false);
    pass.set("camera", arg(args, 1));
    pass.set("scene", arg(args, 0));
    pass.set("kernelRadius", 8);
    pass.set("kernel", JSValue::array());
    pass.set("noiseTexture", nullptr);
    pass.set("output", 0);
    pass.set("minDistance", 0.005);
    pass.set("maxDistance", 0.1);
    pass.set("_visibilityCache", JSValue::array());

    call(pass, "_generateSampleKernel", {kernelSize});
    call(pass, "_generateRandomKernelRotations");

    auto depthTexture = nativeDepthTextureConstructor().construct();
    depthTexture.set("format", DepthStencilFormat);
    depthTexture.set("type", UnsignedInt248Type);
    auto normalOptions = JSValue::object();
    own(normalOptions, "minFilter", NearestFilter);
    own(normalOptions, "magFilter", NearestFilter);
    own(normalOptions, "type", HalfFloatType);
    own(normalOptions, "depthTexture", depthTexture);
    const auto targetConstructor = nativeWebGLRenderTargetConstructor();
    pass.set("normalRenderTarget", targetConstructor.construct(
        {pass.get("width"), pass.get("height"), normalOptions}));

    auto ssaoTargetOptions = JSValue::object();
    own(ssaoTargetOptions, "type", HalfFloatType);
    own(ssaoTargetOptions, "depthBuffer", false);
    pass.set("ssaoRenderTarget", targetConstructor.construct(
        {pass.get("width"), pass.get("height"), ssaoTargetOptions}));
    pass.set("blurRenderTarget", call(pass.get("ssaoRenderTarget"), "clone"));

    const auto shaderConstructor = nativeShaderMaterialConstructor();
    const auto shaders = SSAOShader::nativeSSAOShader();
    auto options = shaderOptions(shaders.get("SSAOShader"));
    own(options, "blending", NoBlending);
    pass.set("ssaoMaterial", shaderConstructor.construct({options}));
    const auto ssaoMaterial = pass.get("ssaoMaterial");
    ssaoMaterial.get("defines").set("KERNEL_SIZE", kernelSize);
    uniform(ssaoMaterial, "tNormal").set("value", pass.get("normalRenderTarget").get("texture"));
    uniform(ssaoMaterial, "tDepth").set("value", pass.get("normalRenderTarget").get("depthTexture"));
    uniform(ssaoMaterial, "tNoise").set("value", pass.get("noiseTexture"));
    uniform(ssaoMaterial, "kernel").set("value", pass.get("kernel"));
    uniform(ssaoMaterial, "cameraNear").set("value", pass.get("camera").get("near"));
    uniform(ssaoMaterial, "cameraFar").set("value", pass.get("camera").get("far"));
    updateProjection(pass, pass.get("width"), pass.get("height"));

    pass.set("normalMaterial", nativeMeshNormalMaterialConstructor().construct());
    pass.get("normalMaterial").set("blending", NoBlending);

    pass.set("blurMaterial", shaderConstructor.construct({shaderOptions(shaders.get("SSAOBlurShader"))}));
    uniform(pass.get("blurMaterial"), "tDiffuse").set("value", pass.get("ssaoRenderTarget").get("texture"));
    call(uniform(pass.get("blurMaterial"), "resolution").get("value"), "set",
         {pass.get("width"), pass.get("height")});

    auto depthOptions = shaderOptions(shaders.get("SSAODepthShader"));
    own(depthOptions, "blending", NoBlending);
    pass.set("depthRenderMaterial", shaderConstructor.construct({depthOptions}));
    const auto depthMaterial = pass.get("depthRenderMaterial");
    uniform(depthMaterial, "tDepth").set("value", pass.get("normalRenderTarget").get("depthTexture"));
    uniform(depthMaterial, "cameraNear").set("value", pass.get("camera").get("near"));
    uniform(depthMaterial, "cameraFar").set("value", pass.get("camera").get("far"));

    auto copyOptions = shaderOptions(CopyShader::nativeCopyShader().get("CopyShader"), false);
    own(copyOptions, "transparent", true);
    own(copyOptions, "depthTest", false);
    own(copyOptions, "depthWrite", false);
    own(copyOptions, "blendSrc", DstColorFactor);
    own(copyOptions, "blendDst", ZeroFactor);
    own(copyOptions, "blendEquation", AddEquation);
    own(copyOptions, "blendSrcAlpha", DstAlphaFactor);
    own(copyOptions, "blendDstAlpha", ZeroFactor);
    own(copyOptions, "blendEquationAlpha", AddEquation);
    pass.set("copyMaterial", shaderConstructor.construct({copyOptions}));

    pass.set("_fsQuad", nativeFullScreenQuadConstructor().construct({nullptr}));
    pass.set("_originalClearColor", nativeColorConstructor().construct());
    return pass;
}

JSValue dispose(const JSValue& pass, const Args&, const Args&) {
    for (const auto* resource : {"normalRenderTarget", "ssaoRenderTarget", "blurRenderTarget",
                                 "normalMaterial", "blurMaterial", "copyMaterial",
                                 "depthRenderMaterial", "_fsQuad"}) {
        call(pass.get(resource), "dispose");
    }
    return {};
}

JSValue render(const JSValue& pass, const Args& args, const Args& captures) {
    const auto renderer = arg(args, 0);
    const auto readBuffer = arg(args, 2);

    call(pass, "_overrideVisibility");
    call(pass, "_renderOverride", {renderer, pass.get("normalMaterial"), pass.get("normalRenderTarget"),
                                   0x7777ff, 1.0});
    call(pass, "_restoreVisibility");

    for (const auto* name : {"kernelRadius", "minDistance", "maxDistance"}) {
        uniform(pass.get("ssaoMaterial"), name).set("value", pass.get(name));
    }
    call(pass, "_renderPass", {renderer, pass.get("ssaoMaterial"), pass.get("ssaoRenderTarget")});
    call(pass, "_renderPass", {renderer, pass.get("blurMaterial"), pass.get("blurRenderTarget")});

    const auto constructor = captures[0].getInternalSlot("constructor");
    const auto output = pass.get("output");
    auto matchesOutput = [&](const char* name) {
        return output.strictEquals(constructor.get("OUTPUT").get(name));
    };
    auto outputTarget = [&] {
        return pass.get("renderToScreen").toBoolean() ? JSValue(nullptr) : readBuffer;
    };
    auto copy = [&](const char* target, int blending) {
        uniform(pass.get("copyMaterial"), "tDiffuse").set("value", pass.get(target).get("texture"));
        pass.get("copyMaterial").set("blending", blending);
        call(pass, "_renderPass", {renderer, pass.get("copyMaterial"), outputTarget()});
    };

    if (matchesOutput("SSAO")) {
        copy("ssaoRenderTarget", NoBlending);
    } else if (matchesOutput("Blur")) {
        copy("blurRenderTarget", NoBlending);
    } else if (matchesOutput("Depth")) {
        call(pass, "_renderPass", {renderer, pass.get("depthRenderMaterial"), outputTarget()});
    } else if (matchesOutput("Normal")) {
        copy("normalRenderTarget", NoBlending);
    } else if (matchesOutput("Default")) {
        copy("blurRenderTarget", CustomBlending);
    } else {
        const auto global = nativeGlobalObject();
        if (global.has("console")) {
            call(global.get("console"), "warn", {"THREE.SSAOPass: Unknown output type."});
        } else {
            ThreeUtils::warn({"SSAOPass: Unknown output type."});
        }
    }
    return {};
}

JSValue setSize(const JSValue& self, const Args& args, const Args&) {
    auto pass = self;
    const auto width = arg(args, 0);
    const auto height = arg(args, 1);
    pass.set("width", width);
    pass.set("height", height);

    for (const auto* name : {"ssaoRenderTarget", "normalRenderTarget", "blurRenderTarget"}) {
        call(pass.get(name), "setSize", {width, height});
    }

    updateProjection(pass, width, height);
    call(uniform(pass.get("blurMaterial"), "resolution").get("value"), "set", {width, height});
    return {};
}

struct ClearState {
    JSValue alpha;
    JSValue autoClear;
};

ClearState saveClearState(const JSValue& pass, const JSValue& renderer) {
    call(renderer, "getClearColor", {pass.get("_originalClearColor")});
    return {call(renderer, "getClearAlpha"), renderer.get("autoClear")};
}

void clearIfRequested(const JSValue& renderer, const JSValue& color, const JSValue& alpha) {
    if (!color.isUndefined() && !color.isNull()) {
        call(renderer, "setClearColor", {color});
        call(renderer, "setClearAlpha", {alpha.toBoolean() ? alpha : JSValue(0.0)});
        call(renderer, "clear");
    }
}

void restoreClearState(const JSValue& pass, JSValue renderer, const ClearState& state) {
    renderer.set("autoClear", state.autoClear);
    call(renderer, "setClearColor", {pass.get("_originalClearColor")});
    call(renderer, "setClearAlpha", {state.alpha});
}

JSValue renderPass(const JSValue& pass, const Args& args, const Args&) {
    auto renderer = arg(args, 0);
    const auto state = saveClearState(pass, renderer);
    call(renderer, "setRenderTarget", {arg(args, 2)});
    renderer.set("autoClear", false);
    clearIfRequested(renderer, arg(args, 3), arg(args, 4));

    pass.get("_fsQuad").set("material", arg(args, 1));
    call(pass.get("_fsQuad"), "render", {renderer});

    restoreClearState(pass, renderer, state);
    return {};
}

JSValue renderOverride(const JSValue& pass, const Args& args, const Args&) {
    auto renderer = arg(args, 0);
    const auto material = arg(args, 1);
    const auto state = saveClearState(pass, renderer);
    call(renderer, "setRenderTarget", {arg(args, 2)});
    renderer.set("autoClear", false);

    const auto color = material.get("clearColor");
    const auto alpha = material.get("clearAlpha");
    clearIfRequested(renderer, color.toBoolean() ? color : arg(args, 3),
                     alpha.toBoolean() ? alpha : arg(args, 4));

    pass.get("scene").set("overrideMaterial", material);
    call(renderer, "render", {pass.get("scene"), pass.get("camera")});
    pass.get("scene").set("overrideMaterial", nullptr);

    restoreClearState(pass, renderer, state);
    return {};
}

JSValue randomValue() {
    const auto math = nativeGlobalBinding("Math");
    return call(math, "random");
}

double randomSigned() {
    return (randomValue().toNumber() * 2.0) - 1.0;
}

JSValue generateSampleKernel(const JSValue& pass, const Args& args, const Args&) {
    const auto kernel = pass.get("kernel");
    const auto kernelSize = arg(args, 0);
    const auto mathUtils = nativeMathUtilsBinding("MathUtils");
    for (double i = 0; JSOperators::less(i, kernelSize); ++i) {
        auto sample = nativeVector3Constructor().construct();
        sample.set("x", randomSigned());
        sample.set("y", randomSigned());
        sample.set("z", randomValue());
        call(sample, "normalize");

        const auto scale = binary("/", i, kernelSize).toNumber();
        call(sample, "multiplyScalar", {call(mathUtils, "lerp", {0.1, 1.0, scale * scale})});
        call(kernel, "push", {sample});
    }
    return {};
}

JSValue generateRandomKernelRotations(const JSValue& self, const Args&, const Args&) {
    auto pass = self;
    constexpr int width = 4;
    constexpr int height = 4;
    const auto math = nativeGlobalBinding("Math");
    const SimplexNoise simplex([math] { return call(math, "random").toNumber(); });
    auto data = nativeGlobalBinding("Float32Array").construct({width * height});
    for (int i = 0; i < width * height; ++i) {
        const auto x = randomSigned();
        const auto y = randomSigned();
        data.set(JSValue(i), simplex.noise3d(x, y, 0.0));
    }

    pass.set("noiseTexture", nativeDataTextureConstructor().construct({data, width, height, RedFormat, FloatType}));
    pass.get("noiseTexture").set("wrapS", RepeatWrapping);
    pass.get("noiseTexture").set("wrapT", RepeatWrapping);
    pass.get("noiseTexture").set("needsUpdate", true);
    return {};
}

JSValue visitObject(const JSValue&, const Args& args, const Args& captures) {
    auto object = arg(args, 0);
    if ((object.get("isPoints").toBoolean() || object.get("isLine").toBoolean() ||
         object.get("isLine2").toBoolean()) && object.get("visible").toBoolean()) {
        object.set("visible", false);
        call(captures[0], "push", {object});
    }
    return {};
}

JSValue overrideVisibility(const JSValue& pass, const Args&, const Args&) {
    const auto scene = pass.get("scene");
    const auto cache = pass.get("_visibilityCache");
    auto visitor = JSValue::function(visitObject, {cache}, "", 1);
    visitor.setFunctionSourceText(std::string(classText.substr(12460, 182)));
    call(scene, "traverse", {visitor});
    return {};
}

JSValue restoreVisibility(const JSValue& pass, const Args&, const Args&) {
    auto cache = pass.get("_visibilityCache");
    for (double i = 0; JSOperators::less(i, cache.get("length")); ++i) {
        cache.get(JSValue(i)).set("visible", true);
    }
    cache.set("length", 0);
    return {};
}

void method(JSValue prototype, const char* name, unsigned arity, JSValue::NativeFunction callback,
            std::string_view source, const Args& captures = {}) {
    auto function = JSValue::function(callback, captures, name, arity);
    function.setFunctionSourceText(std::string(source));
    JSPropertyDescriptor descriptor;
    descriptor.value = function;
    descriptor.writable = descriptor.configurable = true;
    prototype.defineProperty(name, descriptor);
}
} // namespace

JSValue nativeSSAOPassModule() {
    static thread_local JSWeakValue cache;
    if (const auto module = cache.lock(); module && module->isObject()) return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "SSAOPass");

    const auto base = nativePassConstructor();
    auto home = JSValue::object(nullptr);
    auto constructor = JSValue::builtinConstructor(construct, {home}, "SSAOPass", 2);
    home.setInternalSlot("constructor", constructor);
    constructor.setPrototype(base);
    constructor.setFunctionSourceText(classSource);

    auto prototype = constructor.get("prototype");
    prototype.setPrototype(base.get("prototype"));
    method(prototype, "dispose", 0, dispose, classText.substr(5642, 387));
    method(prototype, "render", 3, render, classText.substr(6537, 2161), {home});
    method(prototype, "setSize", 2, setSize, classText.substr(8848, 609));
    method(prototype, "_renderPass", 5, renderPass, classText.substr(9479, 821));
    method(prototype, "_renderOverride", 5, renderOverride, classText.substr(10305, 962));
    method(prototype, "_generateSampleKernel", 1, generateSampleKernel, classText.substr(11272, 458));
    method(prototype, "_generateRandomKernelRotations", 0, generateRandomKernelRotations, classText.substr(11735, 604));
    method(prototype, "_overrideVisibility", 0, overrideVisibility, classText.substr(12344, 307));
    method(prototype, "_restoreVisibility", 0, restoreVisibility, classText.substr(12656, 182));

    auto output = JSValue::object();
    own(output, "Default", 0);
    own(output, "SSAO", 1);
    own(output, "Blur", 2);
    own(output, "Depth", 3);
    own(output, "Normal", 4);
    own(constructor, "OUTPUT", output);

    auto module = JSValue::object();
    own(module, "SSAOPass", constructor);
    module.retainForHeapLifetime();
    cache = JSWeakValue(module);
    return module;
}

JSValue nativeSSAOPassBinding(const std::string& name) {
    return nativeSSAOPassModule().get(name);
}

JSValue nativeSSAOPassConstructor() {
    return nativeSSAOPassBinding("SSAOPass");
}
