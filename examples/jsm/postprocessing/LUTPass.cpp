// Pinned examples/jsm/postprocessing/LUTPass.js SHA-256: 6d9e03e8d9f481880c1f557fcd0ffb5099a56ac659bd7163168dc0c792c73d34
#include "postprocessing/LUTPass.h"

#include "geometries/GeometryRuntime.h"
#include "postprocessing/ShaderPass.h"

namespace {
using GeometryRuntime::Args;
using GeometryRuntime::arg;

JSValue makeShader() {
    auto shader = JSValue::object();
    shader.set("name", "LUTShader");
    auto uniforms = JSValue::object();
    for (const auto& [key, value] : std::initializer_list<std::pair<const char*, JSValue>>{
            {"lut", nullptr}, {"lutSize", 0}, {"tDiffuse", nullptr}, {"intensity", 1.0}}) {
        auto uniform = JSValue::object();
        uniform.set("value", value);
        uniforms.set(key, uniform);
    }
    shader.set("uniforms", uniforms);
    shader.set("vertexShader", R"GLSL(

		varying vec2 vUv;

		void main() {

			vUv = uv;
			gl_Position = projectionMatrix * modelViewMatrix * vec4( position, 1.0 );

		}

	)GLSL");
    shader.set("fragmentShader", R"GLSL(

		uniform float lutSize;
		uniform sampler3D lut;

		varying vec2 vUv;
		uniform float intensity;
		uniform sampler2D tDiffuse;
		void main() {

			vec4 val = texture2D( tDiffuse, vUv );
			vec4 lutVal;

			// pull the sample in by half a pixel so the sample begins
			// at the center of the edge pixels.
			float pixelWidth = 1.0 / lutSize;
			float halfPixelWidth = 0.5 / lutSize;
			vec3 uvw = vec3( halfPixelWidth ) + val.rgb * ( 1.0 - pixelWidth );


			lutVal = vec4( texture( lut, uvw ).rgb, val.a );

			gl_FragColor = vec4( mix( val, lutVal, intensity ) );

		}

	)GLSL");

    return shader;
}

JSValue materialUniforms(const JSValue& self) {
    return self.get("material").get("uniforms");
}

JSValue construct(const JSValue& newTarget, const Args& args, const Args& captures) {
    auto options = arg(args, 0);
    if (options.isUndefined()) options = JSValue::object();
    const auto base = captures[0].getInternalSlot("constructor").getPrototype();
    auto self = base.construct({captures[1]}, newTarget);
    const auto lut = options.get("lut");
    self.set("lut", lut.toBoolean() ? lut : JSValue(nullptr));
    self.set("intensity", options.has("intensity") ? options.get("intensity") : JSValue(1));
    return self;
}

JSValue getLut(const JSValue& self, const Args&, const Args&) {
    return materialUniforms(self).get("lut").get("value");
}

JSValue setLut(const JSValue& self, const Args& args, const Args&) {
    const auto value = arg(args, 0);
    const auto material = self.get("material");
    if (!value.strictEquals(self.get("lut"))) {
        material.get("uniforms").get("lut").set("value", nullptr);
        if (value.toBoolean()) {
            material.get("uniforms").get("lutSize").set("value", value.get("image").get("width"));
            material.get("uniforms").get("lut").set("value", value);
        }
    }
    return {};
}

JSValue getIntensity(const JSValue& self, const Args&, const Args&) {
    return materialUniforms(self).get("intensity").get("value");
}

JSValue setIntensity(const JSValue& self, const Args& args, const Args&) {
    materialUniforms(self).get("intensity").set("value", arg(args, 0));
    return {};
}

void accessor(JSValue& prototype, const char* property,
              JSValue::NativeFunction getter, JSValue::NativeFunction setter,
              const char* getterSource, const char* setterSource) {
    JSPropertyDescriptor desc;
    desc.getter = JSValue::function(getter, {}, std::string("get ") + property, 0);
    desc.setter = JSValue::function(setter, {}, std::string("set ") + property, 1);
    desc.getter->setFunctionSourceText(getterSource);
    desc.setter->setFunctionSourceText(setterSource);
    desc.configurable = true;
    prototype.defineProperty(property, desc);
}

constexpr auto classSource =
    "class LUTPass extends ShaderPass {\r\n"
    "\r\n"
    "\t/**\r\n"
    "\t * Constructs a LUT pass.\r\n"
    "\t *\r\n"
    "\t * @param {{lut:Data3DTexture,intensity:number}} [options={}] - The pass options.\r\n"
    "\t */\r\n"
    "\tconstructor( options = {} ) {\r\n"
    "\r\n"
    "\t\tsuper( LUTShader );\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The LUT as a 3D texture.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {?Data3DTexture}\r\n"
    "\t\t * @default null\r\n"
    "\t\t */\r\n"
    "\t\tthis.lut = options.lut || null;\r\n"
    "\r\n"
    "\t\t/**\r\n"
    "\t\t * The intensity.\r\n"
    "\t\t *\r\n"
    "\t\t * @type {?number}\r\n"
    "\t\t * @default 1\r\n"
    "\t\t */\r\n"
    "\t\tthis.intensity = 'intensity' in options ? options.intensity : 1;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\tset lut( v ) {\r\n"
    "\r\n"
    "\t\tconst material = this.material;\r\n"
    "\r\n"
    "\t\tif ( v !== this.lut ) {\r\n"
    "\r\n"
    "\t\t\tmaterial.uniforms.lut.value = null;\r\n"
    "\r\n"
    "\t\t\tif ( v ) {\r\n"
    "\r\n"
    "\t\t\t\tmaterial.uniforms.lutSize.value = v.image.width;\r\n"
    "\t\t\t\tmaterial.uniforms.lut.value = v;\r\n"
    "\r\n"
    "\t\t\t}\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\tget lut() {\r\n"
    "\r\n"
    "\t\treturn this.material.uniforms.lut.value;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\tset intensity( v ) {\r\n"
    "\r\n"
    "\t\tthis.material.uniforms.intensity.value = v;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "\tget intensity() {\r\n"
    "\r\n"
    "\t\treturn this.material.uniforms.intensity.value;\r\n"
    "\r\n"
    "\t}\r\n"
    "\r\n"
    "}";

constexpr auto getLutSource =
    "get lut() {\r\n"
    "\r\n"
    "\t\treturn this.material.uniforms.lut.value;\r\n"
    "\r\n"
    "\t}";

constexpr auto setLutSource =
    "set lut( v ) {\r\n"
    "\r\n"
    "\t\tconst material = this.material;\r\n"
    "\r\n"
    "\t\tif ( v !== this.lut ) {\r\n"
    "\r\n"
    "\t\t\tmaterial.uniforms.lut.value = null;\r\n"
    "\r\n"
    "\t\t\tif ( v ) {\r\n"
    "\r\n"
    "\t\t\t\tmaterial.uniforms.lutSize.value = v.image.width;\r\n"
    "\t\t\t\tmaterial.uniforms.lut.value = v;\r\n"
    "\r\n"
    "\t\t\t}\r\n"
    "\r\n"
    "\t\t}\r\n"
    "\r\n"
    "\t}";

constexpr auto getIntensitySource =
    "get intensity() {\r\n"
    "\r\n"
    "\t\treturn this.material.uniforms.intensity.value;\r\n"
    "\r\n"
    "\t}";

constexpr auto setIntensitySource =
    "set intensity( v ) {\r\n"
    "\r\n"
    "\t\tthis.material.uniforms.intensity.value = v;\r\n"
    "\r\n"
    "\t}";
} // namespace

JSValue nativeLUTPassModule() {
    static thread_local JSWeakValue weak;
    if (const auto module = weak.lock(); module && module->isObject()) return *module;
    static thread_local bool initializing = false;
    JSModuleInitializationScope guard(initializing, "LUTPass");

    auto home = JSValue::object(nullptr);
    const auto base = nativeShaderPassConstructor();
    auto constructor = JSValue::builtinConstructor(construct, {home, makeShader()}, "LUTPass", 0);
    home.setInternalSlot("constructor", constructor);
    constructor.setPrototype(base);
    constructor.setFunctionSourceText(classSource);
    auto prototype = constructor.get("prototype");
    prototype.setPrototype(base.get("prototype"));
    accessor(prototype, "lut", getLut, setLut, getLutSource, setLutSource);
    accessor(prototype, "intensity", getIntensity, setIntensity, getIntensitySource, setIntensitySource);

    auto module = JSValue::object();
    module.set("LUTPass", constructor);
    module.retainForHeapLifetime();
    weak = JSWeakValue(module);
    return module;
}

JSValue nativeLUTPassBinding(const std::string& name) {
    return nativeLUTPassModule().get(name);
}

JSValue nativeLUTPassConstructor() {
    return nativeLUTPassBinding("LUTPass");
}
