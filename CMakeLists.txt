cmake_minimum_required(VERSION 3.20)
project(THREECPP VERSION 0.1.0 LANGUAGES CXX)
include(cmake/MSVCIncludeDependencies.cmake)
include(src/renderers/shaders/ShaderSources.cmake)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
include(CheckCXXSourceCompiles)
check_cxx_source_compiles("#include <charconv>
int main() {
    char text[64] = {'1'};
    double value = 0;
    const auto parsed = std::from_chars(text, text + 1, value, std::chars_format::general);
    const auto formatted = std::to_chars(text, text + sizeof(text), value, std::chars_format::general);
    return parsed.ec == formatted.ec ? 0 : 1;
}" THREECPP_HAS_FLOATING_CHARCONV)
if(NOT THREECPP_HAS_FLOATING_CHARCONV)
    message(FATAL_ERROR "three.cpp requires a C++20 standard library with floating-point std::from_chars and std::to_chars. Select a toolchain with floating-point charconv support.")
endif()
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin")
option(THREECPP_BUILD_TESTS "Build CPU tests and three.js differential checks" ON)
option(THREECPP_BUILD_VULKAN "Build the Vulkan renderer and rendering checks" ON)
option(THREECPP_BUILD_ADDONS "Build ported examples/jsm addons" ON)
set(THREEJS_SOURCE_DIR "" CACHE PATH "Pinned upstream three.js checkout for differential tests")
find_package(Threads REQUIRED)

add_library(threecpp
    src/constants.cpp
    src/math/MathUtils.cpp src/math/Vector2.cpp src/math/Vector3.cpp src/math/Vector4.cpp
    src/math/Matrix3.cpp src/math/Matrix4.cpp src/math/Quaternion.cpp src/math/Euler.cpp
    src/math/Color.cpp src/math/ColorManagement.cpp src/math/Box3.cpp src/math/Sphere.cpp
    src/math/Box2.cpp src/math/Cylindrical.cpp src/math/Spherical.cpp src/math/Matrix2.cpp
    src/math/Plane.cpp src/math/Line3.cpp src/math/Triangle.cpp src/math/Ray.cpp src/math/Frustum.cpp
    src/math/Interpolant.cpp src/math/JSNumberMath.cpp
    src/math/interpolants/DiscreteInterpolant.cpp src/math/interpolants/LinearInterpolant.cpp
    src/math/interpolants/CubicInterpolant.cpp src/math/interpolants/QuaternionLinearInterpolant.cpp
    src/math/interpolants/BezierInterpolant.cpp
    src/core/EventDispatcher.cpp src/core/Object3D.cpp src/core/JSValue.cpp src/core/NativeObject.cpp
    src/audio/AudioContext.cpp
    src/audio/PositionalAudio.cpp
    src/audio/AudioAnalyser.cpp
    src/audio/AudioListener.cpp
    src/audio/Audio.cpp
    src/core/NativeRenderingObject.cpp src/core/Layers.cpp src/core/JSObject.cpp src/core/JSNumber.cpp
    src/core/JSWeakRef.cpp src/core/JSFinalizationRegistry.cpp src/core/JSGlobal.cpp src/core/JSBoolean.cpp src/core/JSSymbol.cpp
    src/core/BufferAttribute.cpp src/core/BufferGeometry.cpp src/core/JSDataSnapshot.cpp
    src/core/Raycaster.cpp
    src/cameras/Camera.cpp src/cameras/PerspectiveCamera.cpp src/cameras/OrthographicCamera.cpp
    src/cameras/CubeCamera.cpp
    src/scenes/Scene.cpp src/geometries/PlaneGeometry.cpp src/geometries/BoxGeometry.cpp
    src/geometries/CircleGeometry.cpp
    src/geometries/RingGeometry.cpp
    src/geometries/SphereGeometry.cpp
    src/geometries/CylinderGeometry.cpp
    src/geometries/ConeGeometry.cpp
    src/geometries/TorusGeometry.cpp
    src/geometries/TorusKnotGeometry.cpp
    src/geometries/LatheGeometry.cpp
    src/geometries/CapsuleGeometry.cpp
    src/geometries/PolyhedronGeometry.cpp
    src/geometries/TetrahedronGeometry.cpp
    src/geometries/OctahedronGeometry.cpp
    src/geometries/IcosahedronGeometry.cpp
    src/geometries/DodecahedronGeometry.cpp
    src/geometries/ShapeGeometry.cpp
    src/geometries/ExtrudeGeometry.cpp
    src/geometries/TubeGeometry.cpp
    src/geometries/EdgesGeometry.cpp
    src/geometries/WireframeGeometry.cpp
    src/materials/Material.cpp src/materials/MaterialRuntime.cpp src/materials/nodes/manager/NodeMaterialObserver.cpp src/materials/MeshBasicMaterial.cpp src/objects/Mesh.cpp
    src/textures/TextureSource.cpp src/textures/Texture.cpp src/textures/DataTexture.cpp
    src/textures/CanvasTexture.cpp
    src/textures/VideoTexture.cpp
    src/textures/VideoFrameTexture.cpp
    src/textures/HTMLTexture.cpp
    src/textures/DataArrayTexture.cpp src/textures/Data3DTexture.cpp src/textures/CubeTexture.cpp
    src/textures/DepthTexture.cpp src/textures/CubeDepthTexture.cpp src/textures/FramebufferTexture.cpp
    src/textures/CompressedTexture.cpp src/textures/CompressedArrayTexture.cpp
    src/textures/CompressedCubeTexture.cpp src/textures/ExternalTexture.cpp
    src/animation/AnimationUtils.cpp src/animation/AnimationJSON.cpp src/animation/KeyframeTrack.cpp
    src/animation/AnimationClip.cpp src/animation/PropertyMixer.cpp src/animation/PropertyBinding.cpp
    src/animation/AnimationAction.cpp src/animation/AnimationMixer.cpp
    src/animation/AnimationObjectGroup.cpp src/animation/AnimationRuntime.cpp
    src/animation/tracks/BooleanKeyframeTrack.cpp src/animation/tracks/ColorKeyframeTrack.cpp
    src/animation/tracks/NumberKeyframeTrack.cpp src/animation/tracks/QuaternionKeyframeTrack.cpp
    src/animation/tracks/StringKeyframeTrack.cpp src/animation/tracks/VectorKeyframeTrack.cpp
    src/extras/core/Curve.cpp
    src/extras/core/CurveRuntime.cpp
    src/extras/core/CurveConstructors.cpp
    src/extras/core/CurvePathRuntime.cpp
    src/extras/core/PathRuntime.cpp
    src/extras/core/ShapeRuntime.cpp
    src/extras/curves/CurvesRuntime.cpp
    src/extras/core/Interpolations.cpp src/extras/core/CurvePath.cpp
    src/extras/core/Path.cpp src/extras/core/Shape.cpp src/extras/core/ShapePath.cpp
    src/extras/ShapeUtils.cpp src/extras/DataUtils.cpp src/extras/TextureUtils.cpp src/extras/lib/earcut.cpp
    src/extras/Earcut.cpp
    src/extras/Controls.cpp
    src/extras/curves/LineCurve.cpp src/extras/curves/LineCurve3.cpp
    src/extras/curves/QuadraticBezierCurve.cpp src/extras/curves/QuadraticBezierCurve3.cpp
    src/extras/curves/CubicBezierCurve.cpp src/extras/curves/CubicBezierCurve3.cpp
    src/extras/curves/EllipseCurve.cpp src/extras/curves/ArcCurve.cpp
    src/extras/curves/SplineCurve.cpp src/extras/curves/CatmullRomCurve3.cpp
)
include(cmake/NativeImages.cmake)
threecpp_add_native_images(threecpp)
target_sources(threecpp PRIVATE
    # Full native object-model source authorities and real prerequisite increments.
    src/core/JSFunction.cpp
    src/core/JSGenerator.cpp
    src/core/JSJSON.cpp
    src/math/EulerRuntime.cpp
    src/math/BufferGeometryMathDependencies.cpp
    src/materials/MeshBasicMaterialRuntime.cpp
    src/math/MeshMathDependencies.cpp
    src/core/JSProxy.cpp
    src/core/JSError.cpp
    src/math/MatrixRuntime.cpp
    src/math/ColorRuntime.cpp
    src/core/JSJobs.cpp src/core/JSAnimationFrame.cpp src/core/JSPromise.cpp src/core/AbortController.cpp
    src/core/NativeEventLoop.cpp
    src/core/JSWeakMap.cpp
    src/core/JSMap.cpp src/core/JSSet.cpp src/core/JSIterator.cpp src/core/JSString.cpp
    src/core/JSRegExp.cpp src/core/JSStringEncoding.cpp src/core/UnicodeCase.cpp
    src/utils.cpp
    src/core/GLBufferAttribute.cpp
    src/core/UnicodeNormalization.cpp
    src/core/Clock.cpp src/core/Timer.cpp src/core/InstancedBufferGeometry.cpp
    src/cameras/ArrayCamera.cpp src/cameras/StereoCamera.cpp
    src/math/FrustumArray.cpp src/objects/Group.cpp src/objects/ClippingGroup.cpp
    src/helpers/ArrowHelper.cpp src/helpers/AxesHelper.cpp
    src/helpers/Box3Helper.cpp src/helpers/BoxHelper.cpp src/helpers/CameraHelper.cpp
    src/helpers/DirectionalLightHelper.cpp src/helpers/GridHelper.cpp
    src/helpers/HemisphereLightHelper.cpp src/helpers/PlaneHelper.cpp
    src/helpers/PointLightHelper.cpp src/helpers/PolarGridHelper.cpp
    src/helpers/SkeletonHelper.cpp src/helpers/SpotLightHelper.cpp
    src/loaders/Cache.cpp src/loaders/Loader.cpp src/loaders/LoaderUtils.cpp
    src/loaders/LoadingManager.cpp src/loaders/AnimationLoader.cpp
    src/loaders/BufferGeometryLoader.cpp
    src/loaders/ImageLoader.cpp
    src/loaders/AudioLoader.cpp
    src/loaders/ImageBitmapLoader.cpp
    src/loaders/TextureLoader.cpp
    src/loaders/XmlDocument.cpp
    src/loaders/Zlib.cpp
    src/loaders/Zip.cpp
    src/loaders/CubeTextureLoader.cpp
    src/extras/ImageUtils.cpp
    src/extras/PMREMGenerator.cpp
    src/nodes/core/StackTrace.cpp
    src/nodes/core/NodeBuilder.cpp
    src/nodes/core/NodeBuilderAsync.cpp
    src/nodes/core/constants.cpp
    src/core/RenderTargetRuntime.cpp
    src/textures/TextureRuntime.cpp
    src/math/VectorRuntime.cpp
    src/renderers/common/CanvasTarget.cpp
    src/renderers/common/ClippingContext.cpp
    src/renderers/common/Animation.cpp
    src/renderers/common/XRManager.cpp
    src/renderers/common/XRManagerLayers.cpp
    src/renderers/common/XRManagerSession.cpp
    src/renderers/common/XRRenderTarget.cpp
    src/renderers/webxr/WebXRController.cpp
    src/renderers/common/Info.cpp
    src/renderers/common/RenderContext.cpp
    src/renderers/common/RenderContexts.cpp
    src/renderers/common/CubeRenderTarget.cpp
    src/nodes/parsers/GLSLNodeParser.cpp
    src/nodes/parsers/GLSLNodeFunction.cpp
    src/renderers/webgpu/nodes/WGSLNodeParser.cpp
    src/renderers/webgpu/nodes/WGSLNodeFunction.cpp
    src/nodes/core/NodeAttribute.cpp
    src/nodes/core/NodeUniform.cpp
    src/nodes/core/NodeVarying.cpp
    src/nodes/core/StructType.cpp
    src/nodes/core/NodeCode.cpp
    src/nodes/core/NodeFunctionInput.cpp
    src/nodes/core/NodeFunction.cpp
    src/nodes/code/CodeNode.cpp
    src/nodes/code/FunctionNode.cpp
    src/nodes/tsl/TSLCore.cpp
    src/nodes/tsl/TSLBase.cpp
    src/nodes/tsl/TSLCoreRuntime.cpp
    src/nodes/tsl/TSLShaderNodes.cpp
    src/nodes/code/FunctionCallNode.cpp
    src/renderers/common/BindGroup.cpp
    src/renderers/common/Constants.cpp
    src/renderers/common/Binding.cpp
    src/renderers/common/InspectorBase.cpp
    src/renderers/common/BufferUtils.cpp
    src/renderers/common/Buffer.cpp
    src/renderers/common/UniformBuffer.cpp
    src/renderers/common/Uniform.cpp
    src/renderers/common/UniformsGroup.cpp
    src/renderers/common/nodes/NodeUniform.cpp
    src/renderers/common/nodes/NodeUniformsGroup.cpp
    src/nodes/core/NodeCache.cpp
    src/nodes/core/NodeVar.cpp
    src/nodes/core/NodeUtils.cpp
    src/nodes/core/NodeFrame.cpp
    src/nodes/core/ConstNode.cpp
    src/nodes/core/TempNode.cpp
    src/nodes/core/AccessorNames.cpp
    src/nodes/core/PointUVNode.cpp
    src/nodes/accessors/TangentUtils.cpp
    src/nodes/accessors/Bitangent.cpp
    src/nodes/accessors/AccessorsUtils.cpp
    src/nodes/accessors/ReferenceNode.cpp
    src/nodes/accessors/MaterialReferenceNode.cpp
    src/nodes/accessors/UserDataNode.cpp
    src/nodes/accessors/MaterialNode.cpp
    src/nodes/accessors/ModelViewProjectionNode.cpp
    src/nodes/accessors/VertexColorNode.cpp
    src/nodes/accessors/ClippingNode.cpp
    src/nodes/lighting/LightingNode.cpp
    src/nodes/lighting/AnalyticLightNode.cpp
    src/nodes/lighting/AmbientLightNode.cpp
    src/nodes/lighting/DirectionalLightNode.cpp
    src/nodes/lighting/HemisphereLightNode.cpp
    src/nodes/lighting/SpotLightNode.cpp
    src/nodes/lighting/IESSpotLightNode.cpp
    src/nodes/lighting/ProjectorLightNode.cpp
    src/nodes/lighting/PointLightNode.cpp
    src/nodes/lighting/ShadowBaseNode.cpp
    src/nodes/lighting/ShadowNode.cpp
    src/nodes/lighting/PointShadowNode.cpp
    src/nodes/display/PassNode.cpp
    src/nodes/display/ToonOutlinePassNode.cpp
    src/nodes/utils/ReflectorNode.cpp
    src/nodes/functions/PhysicalLightingModel.cpp
    src/nodes/lighting/ShadowFilterNode.cpp
    src/nodes/lighting/EnvironmentNode.cpp
    src/nodes/functions/BSDF/LTC.cpp
    src/nodes/lighting/RectAreaLightNode.cpp
    src/nodes/lighting/LightsNode.cpp
    src/renderers/common/RendererUtils.cpp
    src/materials/nodes/LineBasicNodeMaterial.cpp
    src/materials/nodes/MeshNormalNodeMaterial.cpp
    src/materials/nodes/ShadowNodeMaterial.cpp
    src/materials/nodes/MeshMatcapNodeMaterial.cpp
    src/materials/nodes/MeshLambertNodeMaterial.cpp
    src/materials/nodes/MeshPhongNodeMaterial.cpp
    src/materials/nodes/MeshBasicNodeMaterial.cpp
    src/materials/nodes/MeshStandardNodeMaterial.cpp
    src/materials/nodes/MeshPhysicalNodeMaterial.cpp
    src/materials/nodes/MeshSSSNodeMaterial.cpp
    src/materials/nodes/Line2NodeMaterial.cpp
    src/materials/nodes/LineDashedNodeMaterial.cpp
    src/materials/nodes/VolumeNodeMaterial.cpp
    src/materials/nodes/ProxyNodeMaterial.cpp
    src/materials/nodes/SpriteNodeMaterial.cpp
    src/materials/nodes/PointsNodeMaterial.cpp
    src/nodes/gpgpu/ComputeBuiltinNode.cpp
    src/nodes/gpgpu/WorkgroupInfoNode.cpp
    src/nodes/gpgpu/AtomicFunctionNode.cpp
    src/nodes/gpgpu/SubgroupFunctionNode.cpp
    src/nodes/utils/RTTNode.cpp
    src/loaders/nodes/NodeLoader.cpp
    src/loaders/nodes/NodeMaterialLoader.cpp
    src/Three.Legacy.cpp
    src/nodes/utils/SpriteUtils.cpp
    src/nodes/functions/VolumetricLightingModel.cpp
    src/nodes/display/ViewportSharedTextureNode.cpp
    src/nodes/utils/SampleNode.cpp
    src/materials/nodes/MeshToonNodeMaterial.cpp
    src/nodes/functions/ShadowMaskModel.cpp
    src/nodes/functions/PhongLightingModel.cpp
    src/nodes/functions/ToonLightingModel.cpp
    src/nodes/lighting/BasicEnvironmentNode.cpp
    src/nodes/lighting/LightProbeNode.cpp
    src/nodes/lighting/LightingContextNode.cpp
    src/nodes/lighting/AONode.cpp
    src/nodes/lighting/IrradianceNode.cpp
    src/nodes/lighting/LightUtils.cpp
    src/nodes/lighting/BasicLightMapNode.cpp
    src/nodes/accessors/BuiltinNode.cpp
    src/nodes/core/SceneProperties.cpp
    src/nodes/accessors/Tangent.cpp
    src/nodes/accessors/Normal.cpp
    src/nodes/accessors/Position.cpp
    src/nodes/accessors/UV.cpp
    src/nodes/accessors/PointUVNode.cpp
    src/nodes/accessors/TextureSizeNode.cpp
    src/nodes/accessors/TextureNode.cpp
    src/nodes/accessors/TextureBicubic.cpp
    src/nodes/accessors/StorageTextureNode.cpp
    src/nodes/accessors/Texture3DNode.cpp
    src/nodes/accessors/StorageTexture3DNode.cpp
    src/nodes/accessors/Arrays.cpp
    src/nodes/accessors/VelocityNode.cpp
    src/nodes/accessors/SceneProperties.cpp
    src/nodes/accessors/Lights.cpp
    src/nodes/utils/Oscillators.cpp
    src/nodes/accessors/CubeTextureNode.cpp
    src/nodes/accessors/ReflectVector.cpp
    src/nodes/accessors/MaterialProperties.cpp
    src/nodes/accessors/ReferenceElementNode.cpp
    src/nodes/accessors/ReferenceBaseNode.cpp
    src/nodes/accessors/RendererReferenceNode.cpp
    src/nodes/accessors/BufferAttributeNode.cpp
    src/nodes/accessors/BufferNode.cpp
    src/nodes/accessors/UniformArrayNode.cpp
    src/nodes/accessors/Camera.cpp
    src/nodes/gpgpu/ComputeNode.cpp
    src/nodes/gpgpu/BarrierNode.cpp
    src/nodes/core/MaterialProperties.cpp
    src/nodes/accessors/ModelNode.cpp
    src/nodes/accessors/Object3DNode.cpp
    src/nodes/display/FrontFacingNode.cpp
    src/nodes/display/ColorSpaceFunctions.cpp
    src/nodes/display/ToneMappingNode.cpp
    src/nodes/display/ToneMappingNodeRuntime.cpp
    src/nodes/display/NormalMapNode.cpp
    src/nodes/display/BumpMapNode.cpp
    src/nodes/display/PremultiplyAlphaFunctions.cpp
    src/nodes/utils/Packing.cpp
    src/nodes/core/MatcapUV.cpp
    src/nodes/utils/EquirectUV.cpp
    src/nodes/core/SpriteSheetUV.cpp
    src/nodes/core/Oscillators.cpp
    src/nodes/core/ViewportUtils.cpp
    src/nodes/utils/DebugNode.cpp
    src/nodes/utils/Discard.cpp
    src/nodes/display/ScreenNode.cpp
    src/nodes/display/ScreenNodeRuntime.cpp
    src/nodes/core/DepthConversion.cpp
    src/nodes/display/ViewportDepthTextureNode.cpp
    src/nodes/display/ColorSpaceNode.cpp
    src/nodes/display/ColorSpaceNodeRuntime.cpp
    src/nodes/code/ExpressionNode.cpp
    src/nodes/display/BlendModes.cpp
    src/nodes/display/ToneMappingFunctions.cpp
    src/nodes/display/ToneMappingFunctionsRuntime.cpp
    src/nodes/display/ColorAdjustment.cpp
    src/nodes/display/ViewportTextureNode.cpp
    src/nodes/display/RenderOutputNode.cpp
    src/nodes/display/RenderOutputNodeRuntime.cpp
    src/nodes/core/ToonOutlinePass.cpp
    src/nodes/core/PassTexture.cpp
    src/nodes/core/UVUtils.cpp
    src/nodes/utils/ConvertNode.cpp
    src/nodes/utils/MatcapUV.cpp
    src/nodes/utils/MaxMipLevelNode.cpp
    src/nodes/utils/Remap.cpp
    src/nodes/utils/SpriteSheetUV.cpp
    src/nodes/utils/Timer.cpp
    src/nodes/core/SampleNode.cpp
    src/nodes/utils/RotateNode.cpp
    src/nodes/utils/ViewportUtils.cpp
    src/nodes/utils/PostProcessingUtils.cpp
    src/nodes/utils/UVUtils.cpp
    src/nodes/utils/FlipNode.cpp
    src/nodes/utils/SplitNode.cpp
    src/nodes/utils/JoinNode.cpp
    src/nodes/utils/MemberNode.cpp
    src/nodes/utils/ArrayElementNode.cpp
    src/nodes/utils/StorageArrayElementNode.cpp
    src/nodes/accessors/StorageBufferNode.cpp
    src/nodes/accessors/Skinning.cpp
    src/nodes/accessors/Morph.cpp
    src/nodes/accessors/Batch.cpp
    src/nodes/accessors/Instance.cpp
    src/renderers/common/StorageBufferAttribute.cpp
    src/renderers/common/BlendMode.cpp
    src/renderers/common/StorageTexture.cpp
    src/renderers/common/Storage3DTexture.cpp
    src/renderers/common/StorageArrayTexture.cpp
    src/renderers/common/IndirectStorageBufferAttribute.cpp
    src/renderers/common/StorageInstancedBufferAttribute.cpp
    src/renderers/common/ReadbackBuffer.cpp
    src/nodes/core/SpriteUtils.cpp
    src/nodes/utils/SetNode.cpp
    src/nodes/core/TriplanarTextures.cpp
    src/nodes/utils/TriplanarTextures.cpp
    src/nodes/utils/FunctionOverloadingNode.cpp
    src/nodes/utils/CubeMapNode.cpp
    src/nodes/utils/EventNode.cpp
    src/nodes/core/PostProcessingUtils.cpp
    src/nodes/core/NodeParser.cpp
    src/nodes/core/BypassNode.cpp
    src/nodes/core/BypassNodeRuntime.cpp
    src/nodes/core/SubBuildNode.cpp
    src/nodes/core/NodeConstantsTables.cpp
    src/nodes/core/NodeBaseFields.cpp
    src/nodes/core/NodeBeforeChain.cpp
    src/nodes/core/NodeAccessors.cpp
    src/nodes/core/NodeTypeCache.cpp
    src/nodes/core/NodeShared.cpp
    src/nodes/core/NodeSetup.cpp
    src/nodes/core/NodeBuilderContext.cpp
    src/nodes/core/NodeBuilderData.cpp
    src/nodes/core/NodeBuilderHash.cpp
    src/nodes/core/NodeBuilderTypes.cpp
    src/nodes/core/NodeBuilderKinds.cpp
    src/nodes/core/NodeBuilderFormat.cpp
    src/nodes/core/NodeBuilderAssembly.cpp
    src/nodes/core/OutputStructNode.cpp
    src/nodes/core/LightingModel.cpp
    src/nodes/core/IsolateNode.cpp
    src/nodes/core/IsolateNodeRuntime.cpp
    src/nodes/core/InspectorNode.cpp
    src/nodes/core/InspectorNodeRuntime.cpp
    src/nodes/core/StructNode.cpp
    src/nodes/core/StructNodeRuntime.cpp
    src/nodes/core/InputNode.cpp
    src/nodes/core/AttributeNode.cpp
    src/nodes/core/AttributeNodeRuntime.cpp
    src/nodes/core/StructTypeNode.cpp
    src/nodes/core/UniformGroupNode.cpp
    src/nodes/core/ArrayNode.cpp
    src/nodes/core/ArrayNodeRuntime.cpp
    src/nodes/core/OverrideContextNode.cpp
    src/nodes/core/AssignNode.cpp
    src/nodes/core/AssignNodeRuntime.cpp
    src/nodes/core/ContextNodeRuntime.cpp
    src/nodes/core/NodeError.cpp
    src/nodes/math/OperatorNode.cpp
    src/nodes/math/MathNode.cpp
    src/nodes/math/TriNoise3D.cpp
    src/nodes/procedural/Checker.cpp
    src/nodes/shapes/Shapes.cpp
    src/nodes/math/ConditionalNode.cpp
    src/nodes/math/Hash.cpp
    src/nodes/math/MathUtils.cpp
    src/nodes/math/BitcastNode.cpp
    src/nodes/math/BitcountNode.cpp
    src/nodes/math/Packed4x8IntegerNode.cpp
    src/nodes/math/PackFloatNode.cpp
    src/nodes/math/UnpackFloatNode.cpp
    src/nodes/geometry/RangeNode.cpp
    src/nodes/functions/material/getAlphaHashThreshold.cpp
    src/nodes/functions/material/getGeometryRoughness.cpp
    src/nodes/functions/material/getParallaxCorrectNormal.cpp
    src/nodes/functions/material/getRoughness.cpp
    src/nodes/functions/material/getShIrradianceAt.cpp
    src/nodes/functions/BasicLightingModel.cpp
    src/nodes/functions/BSDF/BRDF_Lambert.cpp
    src/nodes/functions/BSDF/BRDF_EON.cpp
    src/nodes/functions/BSDF/BRDF_GGX.cpp
    src/nodes/functions/BSDF/BRDF_Sheen.cpp
    src/nodes/functions/BSDF/DFGLUT.cpp
    src/nodes/functions/BSDF/EnvironmentBRDF.cpp
    src/nodes/functions/BSDF/D_GGX.cpp
    src/nodes/functions/BSDF/D_GGX_Anisotropic.cpp
    src/nodes/functions/BSDF/F_Schlick.cpp
    src/nodes/functions/BSDF/V_GGX_SmithCorrelated.cpp
    src/nodes/functions/BSDF/V_GGX_SmithCorrelated_Anisotropic.cpp
    src/nodes/functions/BSDF/Schlick_to_F0.cpp
    src/nodes/core/VaryingNode.cpp
    src/nodes/core/MRTNode.cpp
    src/nodes/core/UniformNode.cpp
    src/nodes/core/IndexNode.cpp
    src/nodes/core/VarNode.cpp
    src/nodes/core/VarNodeRuntime.cpp
    src/nodes/core/ContextNode.cpp
    src/nodes/core/StackNode.cpp
    src/nodes/core/PropertyNode.cpp
    src/nodes/utils/LoopNode.cpp
    src/nodes/core/RTTNode.cpp
    src/nodes/core/ReflectorNode.cpp
    src/nodes/core/ViewportSharedTextureNode.cpp
    src/nodes/display/ViewportDepthNode.cpp
    src/nodes/core/ParameterNode.cpp
    src/nodes/core/NodeConstants.cpp
    src/nodes/core/Node.cpp
    src/loaders/DataTextureLoader.cpp
    src/loaders/CompressedTextureLoader.cpp src/loaders/MaterialLoader.cpp src/loaders/FileLoader.cpp src/loaders/NativeBlobURL.cpp
    src/loaders/ObjectLoader.cpp
    src/loaders/ObjectLoaderRuntime.cpp
    src/loaders/ObjectLoaderShapes.cpp
    src/loaders/nodes/NodeObjectLoader.cpp
    src/geometries/Geometries.cpp
    src/core/InterleavedBufferAttribute.cpp
    src/objects/Line.cpp
    src/objects/LineLoop.cpp
    src/objects/LineSegments.cpp
    src/objects/Points.cpp
    src/objects/Sprite.cpp
    src/objects/LOD.cpp
    src/renderers/shaders/UniformsUtils.cpp
    src/renderers/shaders/UniformsLib.cpp
    ${THREECPP_SHADER_STRING_SOURCES}
    src/renderers/webgl/WebGLShader.cpp
    src/renderers/webgl/WebGLShaderCache.cpp src/renderers/webgl/WebGLUtils.cpp
    src/renderers/webgl/WebGLProgram.cpp src/renderers/webgl/WebGLPrograms.cpp
    src/renderers/webgl/WebGLInfo.cpp
    src/renderers/webgl/WebGLAnimation.cpp
    src/renderers/webgl/WebGLExtensions.cpp
    src/renderers/webgl/WebGLCapabilities.cpp
    src/renderers/webgl/WebGLProperties.cpp
    src/renderers/webgl/WebGLAttributes.cpp
    src/renderers/webgl/WebGLBindingStates.cpp
    src/renderers/webgl/WebGLClipping.cpp
    src/renderers/webgl/WebGLMaterials.cpp
    src/renderers/webgl/WebGLGeometries.cpp
    src/renderers/webgl/WebGLObjects.cpp
    src/renderers/webgl/WebGLLights.cpp
    src/renderers/webgl/WebGLRenderStates.cpp
    src/renderers/webgl/WebGLRenderLists.cpp
    src/renderers/WebGLRendererScene.cpp
    src/renderers/WebGLRenderTarget.cpp
    src/renderers/WebGL3DRenderTarget.cpp
    src/renderers/WebGLCubeRenderTarget.cpp
    src/renderers/webgl/WebGLShadowMap.cpp
    src/renderers/webgl/WebGLBackground.cpp
    src/renderers/webgl/WebGLTextures.cpp
    src/renderers/webgl/WebGLUniforms.cpp
    src/renderers/webgl/WebGLUniformsGroups.cpp
    src/renderers/webgl/WebGLState.cpp
    src/renderers/webgl/WebGLBufferRenderer.cpp
    src/renderers/webgl/WebGLIndexedBufferRenderer.cpp
    src/core/Uniform.cpp
    src/core/UniformsGroup.cpp
    src/core/NativeArray.cpp
    src/core/InterleavedBuffer.cpp
    src/core/InstancedInterleavedBuffer.cpp
    src/core/RenderTarget.cpp
    src/core/RenderTarget3D.cpp
    src/core/WebGLCubeRenderTarget.cpp
    src/core/InstancedBufferAttribute.cpp
    src/objects/Bone.cpp
    src/objects/Skeleton.cpp
    src/objects/BatchedMesh.cpp
    src/objects/SkinnedMesh.cpp
    src/objects/InstancedMesh.cpp
    src/math/SphericalHarmonics3.cpp
    src/lights/AmbientLight.cpp
    src/lights/DirectionalLight.cpp
    src/lights/DirectionalLightShadow.cpp
    src/lights/HemisphereLight.cpp
    src/lights/Light.cpp
    src/lights/LightProbe.cpp
    src/lights/LightShadow.cpp
    src/lights/PointLight.cpp
    src/lights/PointLightShadow.cpp
    src/lights/RectAreaLight.cpp
    src/lights/SpotLight.cpp
    src/lights/SpotLightShadow.cpp
    src/lights/webgpu/IESSpotLight.cpp
    src/lights/webgpu/ProjectorLight.cpp
    src/materials/LineBasicMaterial.cpp
    src/materials/LineDashedMaterial.cpp
    src/materials/MeshDepthMaterial.cpp
    src/materials/MeshDistanceMaterial.cpp
    src/materials/MeshLambertMaterial.cpp
    src/materials/MeshMatcapMaterial.cpp
    src/materials/MeshNormalMaterial.cpp
    src/materials/MeshPhongMaterial.cpp
    src/materials/MeshPhysicalMaterial.cpp
    src/materials/MeshStandardMaterial.cpp
    src/materials/MeshToonMaterial.cpp
    src/materials/PointsMaterial.cpp
    src/materials/RawShaderMaterial.cpp
    src/materials/ShaderMaterial.cpp
    src/materials/ShadowMaterial.cpp
    src/materials/SpriteMaterial.cpp
)
target_sources(threecpp PRIVATE
    src/materials/Materials.cpp
    src/materials/nodes/NodeMaterial.cpp
    src/materials/nodes/NodeMaterials.cpp
    src/renderers/common/DataMap.cpp
    src/renderers/common/ChainMap.cpp
    src/renderers/common/nodes/NodeBuilderState.cpp
    src/renderers/common/nodes/NodeLibrary.cpp
    src/renderers/webgpu/nodes/StandardNodeLibrary.cpp
    src/renderers/common/RenderObject.cpp
    src/renderers/common/RenderObjects.cpp
    src/nodes/fog/Fog.cpp
)

target_sources(threecpp PRIVATE
    src/core/JSHostPerformance.cpp
    src/core/JSAsyncFunction.cpp
    src/nodes/pmrem/PMREMUtils.cpp
    src/nodes/pmrem/PMREMNode.cpp
    src/renderers/common/extras/PMREMGenerator.cpp
)

target_sources(threecpp PRIVATE src/core/JSSourceTrace.cpp src/core/JSParseInt.cpp)

add_library(threecpp::threecpp ALIAS threecpp)
target_include_directories(threecpp PUBLIC "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>")
target_compile_features(threecpp PUBLIC cxx_std_20)
target_link_libraries(threecpp PUBLIC Threads::Threads)
if(MSVC)
    target_compile_options(threecpp PUBLIC /utf-8 /permissive-)
    target_compile_options(threecpp PRIVATE /W4 /fp:strict)
else()
    target_compile_options(threecpp PRIVATE -Wall -Wextra -Wpedantic -ffp-contract=off)
endif()
if(THREECPP_BUILD_ADDONS)
    include(cmake/MaterialXXml.cmake)
    threecpp_add_materialx_xml()
    include(cmake/Meshoptimizer.cmake)
    threecpp_add_meshoptimizer()
    add_library(threecpp_addons
        examples/jsm/loaders/3DMLoader.cpp
        examples/jsm/loaders/3MFLoader.cpp
        examples/jsm/loaders/AMFLoader.cpp
        examples/jsm/loaders/BVHLoader.cpp
        examples/jsm/loaders/ColladaLoader.cpp
        examples/jsm/loaders/DDSLoader.cpp
        examples/jsm/loaders/DRACOLoader.cpp
        examples/jsm/loaders/EXRLoader.cpp
        examples/jsm/loaders/FBXLoader.cpp
        examples/jsm/loaders/FontLoader.cpp
        examples/jsm/loaders/GCodeLoader.cpp
        examples/jsm/loaders/GLTFGaussianSplatLoaderExtension.cpp
        examples/jsm/loaders/GLTFLoader.cpp
        examples/jsm/loaders/GaussianSplatPLYLoader.cpp
        examples/jsm/loaders/HDRCubeTextureLoader.cpp
        examples/jsm/loaders/HDRLoader.cpp
        examples/jsm/loaders/IESLoader.cpp
        examples/jsm/loaders/KMZLoader.cpp
        examples/jsm/loaders/KSPLATLoader.cpp
        examples/jsm/loaders/KTX2Loader.cpp
        examples/jsm/loaders/KTXLoader.cpp
        examples/jsm/loaders/LDrawLoader.cpp
        examples/jsm/loaders/LUT3dlLoader.cpp
        examples/jsm/loaders/LUTCubeLoader.cpp
        examples/jsm/loaders/LUTImageLoader.cpp
        examples/jsm/loaders/LWOLoader.cpp
        examples/jsm/loaders/MD2Loader.cpp
        examples/jsm/loaders/MDDLoader.cpp
        examples/jsm/loaders/MTLLoader.cpp
        examples/jsm/loaders/MaterialXLoader.cpp
        examples/jsm/loaders/NRRDLoader.cpp
        examples/jsm/loaders/OBJLoader.cpp
        examples/jsm/loaders/OBJMaterialGroups.cpp
        examples/jsm/loaders/PCDLoader.cpp
        examples/jsm/loaders/PDBLoader.cpp
        examples/jsm/loaders/PLYLoader.cpp
        examples/jsm/loaders/PVRLoader.cpp
        examples/jsm/loaders/RGBELoader.cpp
        examples/jsm/loaders/SPLATLoader.cpp
        examples/jsm/loaders/SPZLoader.cpp
        examples/jsm/loaders/SVGLoader.cpp
        examples/jsm/loaders/TDSLoader.cpp
        examples/jsm/loaders/TGALoader.cpp
        examples/jsm/loaders/TIFFLoader.cpp
        examples/jsm/loaders/TTFLoader.cpp
        examples/jsm/loaders/USDLoader.cpp
        examples/jsm/loaders/USDZLoader.cpp
        examples/jsm/loaders/UltraHDRLoader.cpp
        examples/jsm/loaders/VOXLoader.cpp
        examples/jsm/loaders/VRMLLoader.cpp
        examples/jsm/loaders/VTKLoader.cpp
        examples/jsm/utils/GaussianSplatUtils.cpp
        examples/jsm/helpers/VertexNormalsHelper.cpp
        examples/jsm/helpers/VertexTangentsHelper.cpp
        examples/jsm/helpers/OctreeHelper.cpp
        examples/jsm/utils/SortUtils.cpp
        examples/jsm/utils/SkeletonUtils.cpp
        examples/jsm/utils/BufferGeometryUtils.cpp
        examples/jsm/math/ImprovedNoise.cpp
        examples/jsm/math/ColorConverter.cpp
        examples/jsm/math/ColorSpaces.cpp
        examples/jsm/math/Capsule.cpp
        examples/jsm/math/OBB.cpp
        examples/jsm/math/Octree.cpp
        examples/jsm/tsl/display/BleachBypass.cpp
        examples/jsm/tsl/display/ChromaticAberrationNode.cpp
        examples/jsm/tsl/display/CRT.cpp
        examples/jsm/tsl/display/DotScreenNode.cpp
        examples/jsm/tsl/display/FilmNode.cpp
        examples/jsm/tsl/display/Lut3DNode.cpp
        examples/jsm/tsl/display/RGBShiftNode.cpp
        examples/jsm/tsl/display/SharpenNode.cpp
        examples/jsm/tsl/display/SobelOperatorNode.cpp
        examples/jsm/tsl/display/MotionBlur.cpp
        examples/jsm/tsl/display/Sepia.cpp
        examples/jsm/tsl/display/Shape.cpp
        examples/jsm/tsl/display/TransitionNode.cpp
        examples/jsm/tsl/display/boxBlur.cpp
        examples/jsm/tsl/display/hashBlur.cpp
        examples/jsm/tsl/display/radialBlur.cpp
        examples/jsm/tsl/display/depthAwareBlend.cpp
        examples/jsm/tsl/display/depthAwareBlur.cpp
        examples/jsm/tsl/display/lensDirt.cpp
        examples/jsm/tsl/math/Bayer.cpp
        examples/jsm/tsl/math/curlNoise.cpp
        examples/jsm/tsl/math/voronoiNoise.cpp
        examples/jsm/tsl/utils/GroundedSkybox.cpp
        examples/jsm/tsl/utils/Raymarching.cpp
        examples/jsm/tsl/utils/RNoise.cpp
        examples/jsm/tsl/utils/SoftParticles.cpp
        examples/jsm/tsl/utils/SpecularHelpers.cpp
        examples/jsm/tsl/lighting/data/AmbientLightDataNode.cpp
        examples/jsm/tsl/lighting/data/DirectionalLightDataNode.cpp
        examples/jsm/tsl/lighting/data/HemisphereLightDataNode.cpp
        examples/jsm/tsl/lighting/data/SpotLightDataNode.cpp
        examples/jsm/tsl/lighting/data/PointLightDataNode.cpp
        examples/jsm/tsl/lighting/DynamicLightsNode.cpp
        examples/jsm/tsl/lighting/LightProbeGridNode.cpp
        examples/jsm/tsl/lighting/ClusteredLightsNode.cpp
        examples/jsm/lighting/DynamicLighting.cpp
        examples/jsm/lighting/ClusteredLighting.cpp
        examples/jsm/math/SimplexNoise.cpp
        examples/jsm/math/MeshSurfaceSampler.cpp
        examples/jsm/utils/CameraUtils.cpp
        examples/jsm/animation/AnimationClipCreator.cpp
    examples/jsm/misc/Gyroscope.cpp
    examples/jsm/environments/ColorEnvironment.cpp
    examples/jsm/utils/ColorUtils.cpp
    examples/jsm/misc/MorphAnimMesh.cpp
    examples/jsm/loaders/materialx/MaterialXDocument.cpp
    examples/jsm/loaders/materialx/MaterialXArchive.cpp
    examples/jsm/loaders/materialx/MaterialXSurfaceMappings.cpp
    examples/jsm/loaders/materialx/compile/MaterialXCompileRegistry.cpp
    examples/jsm/loaders/materialx/MaterialXLog.cpp
    examples/jsm/loaders/materialx/MaterialXNodeInterfaceRegistry.cpp
    examples/jsm/loaders/materialx/MaterialXNodeDefs.cpp
    examples/jsm/loaders/materialx/MaterialXNodeLibrary.cpp
    examples/jsm/loaders/materialx/MaterialXUtils.cpp
    examples/jsm/loaders/materialx/MaterialXHextile.cpp
    examples/jsm/loaders/materialx/MaterialXInterfaceValidation.cpp
    examples/jsm/environments/DebugEnvironment.cpp
    examples/jsm/objects/GroundedSkybox.cpp
    examples/jsm/transpiler/TranspilerUtils.cpp
    examples/jsm/transpiler/AST.cpp
    examples/jsm/transpiler/Linker.cpp
    examples/jsm/generators/city/InstancedMeshGenerator.cpp
    examples/jsm/utils/GeometryUtils.cpp
    examples/jsm/misc/MorphBlendMesh.cpp
    examples/jsm/objects/ShadowMesh.cpp
    examples/jsm/helpers/RectAreaLightHelper.cpp
    examples/jsm/exporters/STLExporter.cpp
    examples/jsm/exporters/OBJExporter.cpp
    examples/jsm/utils/GeometryCompressionUtils.cpp
    examples/jsm/modifiers/SimplifyModifier.cpp
    examples/jsm/modifiers/TessellateModifier.cpp
    examples/jsm/utils/SceneUtils.cpp
        examples/jsm/capabilities/WebGL.cpp
        examples/jsm/capabilities/WebGPU.cpp
        examples/jsm/textures/FlakesTexture.cpp
        examples/jsm/lights/RectAreaLightTexturesLib.cpp
        examples/jsm/lights/RectAreaLightUniformsLib.cpp
        examples/jsm/curves/NURBSUtils.cpp
        examples/jsm/curves/NURBSCurve.cpp
        examples/jsm/curves/NURBSSurface.cpp
        examples/jsm/curves/NURBSVolume.cpp
        examples/jsm/curves/CurveExtras.cpp
        examples/jsm/geometries/ParametricFunctions.cpp
        examples/jsm/geometries/ParametricGeometry.cpp
        examples/jsm/geometries/BoxLineGeometry.cpp
        examples/jsm/geometries/RoundedBoxGeometry.cpp
        examples/jsm/math/ConvexHull.cpp
        examples/jsm/geometries/ConvexGeometry.cpp
        examples/jsm/geometries/LoftGeometry.cpp
        examples/jsm/geometries/DecalGeometry.cpp
        examples/jsm/geometries/TeapotGeometry.cpp
    examples/jsm/loaders/XYZLoader.cpp
  examples/jsm/loaders/STLLoader.cpp
        examples/jsm/shaders/ACESFilmicToneMappingShader.cpp
        examples/jsm/shaders/AfterimageShader.cpp
        examples/jsm/shaders/BasicShader.cpp
        examples/jsm/shaders/BleachBypassShader.cpp
        examples/jsm/shaders/BlendShader.cpp
        examples/jsm/shaders/BokehShader.cpp
        examples/jsm/shaders/BokehShader2.cpp
        examples/jsm/shaders/BrightnessContrastShader.cpp
        examples/jsm/shaders/ColorCorrectionShader.cpp
        examples/jsm/shaders/ColorifyShader.cpp
        examples/jsm/shaders/ConvolutionShader.cpp
        examples/jsm/shaders/CopyShader.cpp
        examples/jsm/shaders/DOFMipMapShader.cpp
        examples/jsm/shaders/DepthLimitedBlurShader.cpp
        examples/jsm/shaders/DigitalGlitch.cpp
        examples/jsm/shaders/DotScreenShader.cpp
        examples/jsm/shaders/ExposureShader.cpp
        examples/jsm/shaders/FXAAShader.cpp
        examples/jsm/shaders/FilmShader.cpp
        examples/jsm/shaders/FocusShader.cpp
        examples/jsm/shaders/FreiChenShader.cpp
        examples/jsm/shaders/GTAOShader.cpp
        examples/jsm/shaders/GammaCorrectionShader.cpp
        examples/jsm/shaders/HalftoneShader.cpp
        examples/jsm/shaders/HorizontalBlurShader.cpp
        examples/jsm/shaders/HorizontalTiltShiftShader.cpp
        examples/jsm/shaders/HueSaturationShader.cpp
        examples/jsm/shaders/KaleidoShader.cpp
        examples/jsm/shaders/LuminosityHighPassShader.cpp
        examples/jsm/shaders/LuminosityShader.cpp
        examples/jsm/shaders/MirrorShader.cpp
        examples/jsm/shaders/NormalMapShader.cpp
        examples/jsm/shaders/OutputShader.cpp
        examples/jsm/postprocessing/AfterimagePass.cpp
        examples/jsm/postprocessing/BloomPass.cpp
        examples/jsm/postprocessing/BokehPass.cpp
        examples/jsm/postprocessing/ClearPass.cpp
        examples/jsm/postprocessing/CubeTexturePass.cpp
        examples/jsm/postprocessing/DotScreenPass.cpp
        examples/jsm/postprocessing/EffectComposer.cpp
        examples/jsm/postprocessing/FilmPass.cpp
        examples/jsm/postprocessing/FXAAPass.cpp
        examples/jsm/postprocessing/GlitchPass.cpp
        examples/jsm/postprocessing/GTAOPass.cpp
        examples/jsm/postprocessing/HalftonePass.cpp
        examples/jsm/postprocessing/LUTPass.cpp
        examples/jsm/postprocessing/MaskPass.cpp
        examples/jsm/postprocessing/OutlinePass.cpp
        examples/jsm/postprocessing/OutputPass.cpp
        examples/jsm/postprocessing/Pass.cpp
        examples/jsm/postprocessing/RenderPass.cpp
        examples/jsm/postprocessing/RenderPixelatedPass.cpp
        examples/jsm/postprocessing/RenderTransitionPass.cpp
        examples/jsm/postprocessing/SAOPass.cpp
        examples/jsm/postprocessing/SavePass.cpp
        examples/jsm/postprocessing/ShaderPass.cpp
        examples/jsm/postprocessing/SMAAPass.cpp
        examples/jsm/postprocessing/SSAARenderPass.cpp
        examples/jsm/postprocessing/SSAOPass.cpp
        examples/jsm/postprocessing/SSRPass.cpp
        examples/jsm/postprocessing/TAARenderPass.cpp
        examples/jsm/postprocessing/TexturePass.cpp
        examples/jsm/postprocessing/UnrealBloomPass.cpp
        examples/jsm/shaders/PoissonDenoiseShader.cpp
        examples/jsm/shaders/RGBShiftShader.cpp
        examples/jsm/shaders/SAOShader.cpp
        examples/jsm/shaders/SMAAShader.cpp
        examples/jsm/shaders/SSAOShader.cpp
        examples/jsm/shaders/SSRShader.cpp
        examples/jsm/shaders/SepiaShader.cpp
        examples/jsm/shaders/SobelOperatorShader.cpp
        examples/jsm/shaders/SubsurfaceScatteringShader.cpp
        examples/jsm/shaders/TechnicolorShader.cpp
        examples/jsm/shaders/ToonShader.cpp
        examples/jsm/shaders/TriangleBlurShader.cpp
        examples/jsm/shaders/UnpackDepthRGBAShader.cpp
        examples/jsm/shaders/VelocityShader.cpp
        examples/jsm/shaders/VolumeShader.cpp
        examples/jsm/shaders/VerticalBlurShader.cpp
        examples/jsm/shaders/VerticalTiltShiftShader.cpp
        examples/jsm/shaders/VignetteShader.cpp
        examples/jsm/shaders/WaterRefractionShader.cpp)
    add_library(threecpp::addons ALIAS threecpp_addons)
    target_link_libraries(threecpp_addons
        PUBLIC threecpp::threecpp threecpp_materialx_parser
        PRIVATE meshoptimizer)
    target_include_directories(threecpp_addons PUBLIC
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/examples/jsm>")
    if(MSVC)
        target_compile_options(threecpp_addons PRIVATE /W4 /fp:strict)
    else()
        target_compile_options(threecpp_addons PRIVATE -Wall -Wextra -Wpedantic -ffp-contract=off)
    endif()
endif()
add_executable(threecpp_example examples/math_basic.cpp)
set_target_properties(threecpp_example PROPERTIES OUTPUT_NAME THREECPP)
target_link_libraries(threecpp_example PRIVATE threecpp::threecpp)
add_executable(animation_keyframes examples/animation_keyframes.cpp)
target_link_libraries(animation_keyframes PRIVATE threecpp::threecpp)

if(THREECPP_BUILD_VULKAN)
    # The SDK may also be vendored in the tree (third_party/vulkan), so a checkout
    # builds without installing anything or setting an environment variable.
    set(THREECPP_VENDORED_VULKAN "${CMAKE_CURRENT_SOURCE_DIR}/third_party/vulkan")
    find_path(THREECPP_VULKAN_INCLUDE_DIR vulkan/vulkan.h
        HINTS "${THREECPP_VENDORED_VULKAN}/include" "$ENV{VULKAN_SDK}"
        PATH_SUFFIXES Include include)
    find_program(THREECPP_GLSLANG_VALIDATOR NAMES glslangValidator glslang
        HINTS "${THREECPP_VENDORED_VULKAN}/bin" "$ENV{VULKAN_SDK}"
        PATH_SUFFIXES Bin bin)
    if(NOT THREECPP_VULKAN_INCLUDE_DIR OR NOT THREECPP_GLSLANG_VALIDATOR)
        message(FATAL_ERROR "Vulkan requires headers and glslangValidator. Set THREECPP_VULKAN_INCLUDE_DIR and THREECPP_GLSLANG_VALIDATOR, or install the Vulkan SDK.")
    endif()
    set(THREECPP_SHADER_OUTPUTS)
    # Every built-in program is compiled the same way; PMREM needs its own pair.
    foreach(program basic pmrem_equirect pmrem_blur stencil_clear)
    # The basic program is sourced from meshbasic.glsl but keeps its historical spv name.
    if(program STREQUAL "basic")
        set(program_source meshbasic)
    else()
        set(program_source "${program}")
    endif()
    foreach(stage vert frag)
        set(shader "${program}.${stage}")
        if(program STREQUAL "stencil_clear")
            set(shader_source "${CMAKE_CURRENT_SOURCE_DIR}/src/renderers/vulkan/shaders/${shader}.glsl")
        else()
            set(shader_source "${CMAKE_CURRENT_SOURCE_DIR}/src/renderers/shaders/ShaderLib/${program_source}.${stage}.glsl")
        endif()
        set(output "${CMAKE_CURRENT_BINARY_DIR}/shaders/${shader}.spv")
        add_custom_command(OUTPUT "${output}"
            COMMAND "${CMAKE_COMMAND}" -E make_directory "${CMAKE_CURRENT_BINARY_DIR}/shaders"
            COMMAND "${THREECPP_GLSLANG_VALIDATOR}" -V --target-env vulkan1.1 -S "${stage}" "${shader_source}" -o "${output}"
            DEPENDS "${shader_source}" VERBATIM)
        list(APPEND THREECPP_SHADER_OUTPUTS "${output}")
    endforeach()
    endforeach()
    add_custom_target(threecpp_shaders DEPENDS ${THREECPP_SHADER_OUTPUTS})
    add_library(threecpp_spirv_reflect STATIC src/renderers/vulkan/lib/spirv_reflect/spirv_reflect.cpp)
    target_include_directories(threecpp_spirv_reflect PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/src/renderers/vulkan/lib/spirv_reflect")
    set_target_properties(threecpp_spirv_reflect PROPERTIES POSITION_INDEPENDENT_CODE ON)
    add_library(threecpp_vulkan src/renderers/VulkanRenderer.cpp
        src/renderers/common/Renderer.cpp src/renderers/common/RendererComputeProgram.cpp
        src/renderers/webgpu/WebGPURenderer.cpp src/renderers/webgpu/nodes/WGSLNodeBuilder.cpp
        src/renderers/vulkan/VulkanBufferCommands.cpp src/renderers/vulkan/VulkanBindingCommands.cpp
        src/renderers/vulkan/VulkanComputeDispatchSize.cpp
        src/renderers/vulkan/VulkanProgramCommands.cpp
        src/renderers/vulkan/VulkanTextureCommands.cpp
        src/renderers/vulkan/VulkanXRImage.cpp
        src/renderers/vulkan/OpenXRVulkanGraphics.cpp
        src/renderers/vulkan/OpenXRProjection.cpp
        src/renderers/vulkan/OpenXRRendererSession.cpp
        src/renderers/vulkan/OpenXRSessionResources.cpp
        src/renderers/vulkan/VulkanShaderCompiler.cpp
        src/renderers/vulkan/VulkanShaderInterface.cpp src/renderers/vulkan/VulkanPipelineLayout.cpp
        src/renderers/vulkan/VulkanShaderModules.cpp src/renderers/vulkan/VulkanUniformBuffer.cpp
        src/renderers/vulkan/VulkanProgramUniforms.cpp src/renderers/vulkan/CubeCameraVulkan.cpp)
    add_library(threecpp::vulkan ALIAS threecpp_vulkan)
    target_link_libraries(threecpp_vulkan PUBLIC threecpp::threecpp
        PRIVATE threecpp_spirv_reflect ${CMAKE_DL_LIBS})
    if(WIN32)
        target_link_libraries(threecpp_vulkan PRIVATE user32)
    endif()
    target_include_directories(threecpp_vulkan PUBLIC "${THREECPP_VULKAN_INCLUDE_DIR}"
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/openxr/include")
    target_compile_definitions(threecpp_vulkan PRIVATE THREECPP_SHADER_DIRECTORY="${CMAKE_CURRENT_BINARY_DIR}/shaders")
    target_compile_definitions(threecpp_vulkan PUBLIC THREECPP_HAS_VULKAN=1)
    add_dependencies(threecpp_vulkan threecpp_shaders)
    option(THREECPP_NATIVE_ESSL "Build the pinned native ESSL compiler for source GLSL rendering" ON)
    if(THREECPP_NATIVE_ESSL)
        include(cmake/essl/NativeEssl.cmake)
        target_sources(threecpp_vulkan PRIVATE src/renderers/vulkan/VulkanShaderCompilerESSL.cpp
            src/renderers/vulkan/VulkanShaderCompilerCompute.cpp)
        target_link_libraries(threecpp_vulkan PRIVATE threecpp_essl_native)
        target_compile_definitions(threecpp_vulkan PUBLIC THREECPP_HAS_NATIVE_ESSL=1)
    endif()
    option(THREECPP_NATIVE_TINT "Build the pinned native Tint compiler for WGSL node shaders" ${THREECPP_NATIVE_ESSL})
    if(THREECPP_NATIVE_TINT)
        if(NOT THREECPP_NATIVE_ESSL)
            message(FATAL_ERROR "THREECPP_NATIVE_TINT uses the SPIRV-Tools build provided by THREECPP_NATIVE_ESSL. Enable THREECPP_NATIVE_ESSL or disable THREECPP_NATIVE_TINT.")
        endif()
        add_subdirectory(cmake/tint EXCLUDE_FROM_ALL)
        target_link_libraries(threecpp_vulkan PRIVATE threecpp_tint_native)
    endif()
    add_executable(vulkan_basic examples/vulkan_basic.cpp)
    target_link_libraries(vulkan_basic PRIVATE threecpp::vulkan)
endif()
# Append after the existing threecpp / threecpp_addons targets are declared.
# Controls.cpp and NativeObject.cpp already belong to threecpp; replace their
# reviewed source in place without registering either translation unit twice.
target_sources(threecpp PRIVATE
    src/extras/ControlsHost.cpp
    src/extras/ControlsHostWin32.cpp)

# ControlsHostWin32.cpp has _WIN32 implementation and a non-Windows error stub.
# Compile it on every platform so the declared adapter always has a definition.
if(WIN32)
    target_link_libraries(threecpp PRIVATE user32)
endif()

if(THREECPP_BUILD_ADDONS)
    target_sources(threecpp_addons PRIVATE
        examples/jsm/controls/FirstPersonControls.cpp
        examples/jsm/controls/FlyControls.cpp
        examples/jsm/controls/MapControls.cpp
        examples/jsm/controls/OrbitControls.cpp
        examples/jsm/controls/PointerLockControls.cpp)
endif()

# VulkanRenderer.cpp already belongs to threecpp_vulkan.
# TSLCoreRuntime.cpp already belongs to threecpp.
# Their new headers/source include are applied in place; no extra source entry,
# private overlay directory, forced include, or Three.h replacement is needed.

if(THREECPP_BUILD_TESTS)
    include(CTest)
    add_subdirectory(test)
endif()

target_sources(threecpp PRIVATE
    src/renderers/common/Lighting.cpp
    src/renderers/common/RenderList.cpp
    src/renderers/common/RenderLists.cpp
)

# Add only after this isolated source candidate passes ROOT native validation.
target_sources(threecpp PRIVATE src/renderers/common/QuadMesh.cpp)
target_sources(threecpp PRIVATE src/nodes/materialx/MaterialXCore.cpp)
target_sources(threecpp PRIVATE
    src/nodes/materialx/MaterialXColor.cpp
    src/nodes/materialx/MaterialXColorTransform.cpp
    src/nodes/materialx/MaterialXNoise.cpp
    src/nodes/materialx/MaterialXNodes.cpp
)

# Original native resource factories used by the managed Vulkan renderer.
target_sources(threecpp PRIVATE
    src/renderers/webgl/WebGLEnvironments.cpp
    src/renderers/webgl/WebGLMorphtargets.cpp
    src/renderers/shaders/DFGLUTData.cpp)
