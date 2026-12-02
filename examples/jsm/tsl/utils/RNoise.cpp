// Native TSL port of examples/jsm/tsl/utils/RNoise.js at 11738a9d55e502fb484cefffcea3a66dc44e9fe9.
#include "tsl/utils/RNoise.h"

#include "nodes/tsl/TSLBase.h"
#include "nodes/tsl/TSLFunctionRuntime.h"

namespace {
using namespace TSLFunctionRuntime;

JSValue withSource(JSValue function, const char* source) {
    function.setFunctionSourceText(source);
    return function;
}

JSValue nextInput(JSIteratorRecord& iterator) {
    if (iterator.done) return {};
    const auto item = stepJSIterator(iterator);
    return item ? *item : JSValue{};
}

constexpr const char* noiseBodySource = R"JS(( [ uvCoord, sampleIndex ] ) => {

		const index = int( sampleIndex ).add( seedOffset );
		const noise = vec4().toVar();

		const tileSize = float( 32 );

		const screenPixel = uvCoord.mul( resolution ).floor();
		const offset = fract( vec2(
			float( index ).mul( 0.7548776662 ),
			float( index ).mul( 0.5698402910 )
		) ).mul( tileSize ).floor();
		const coords = screenPixel.add( offset ).mod( tileSize );

		noise.assign( r4( coords ) );

		return noise;

	})JS";

JSValue r4(const JSValue& module, const JSValue& coords, const JSValue& seed) {
    const auto P = 1.32471795724474602596;
    const auto t = invoke(
        invoke(coords.get("x"), "mul")({1.0 / P}), "add")({
            invoke(invoke(coords.get("y"), "mul")({1.0 / (P * P)}), "add")({seed})});
    return module.get("vec4").call({}, {
        module.get("fract").call({}, {invoke(invoke(t, "mul")({P}), "mul")({1.0 / P})}),
        module.get("fract").call({}, {invoke(invoke(t, "mul")({P * 2.0}), "mul")({1.0 / (P * P)})}),
        module.get("fract").call({}, {invoke(invoke(t, "mul")({P * 3.0}), "mul")({0.4198754210})}),
        module.get("fract").call({}, {invoke(invoke(t, "mul")({P * 4.0}), "mul")({1.0 / (P * P * P)})})
    });
}

JSValue noiseBody(const JSValue&, const Args& args, const Args& captures) {
    const auto& module = captures[0];
    const auto& resolution = captures[1];
    const auto& seed = captures[2];
    const auto& seedOffset = captures[3];

    auto inputs = getJSIterator(arg(args, 0));
    const auto uvCoord = nextInput(inputs);
    const auto sampleIndex = nextInput(inputs);
    if (!inputs.done) closeJSIterator(inputs);

    const auto index = invoke(invoke(module.get("int").call({}, {sampleIndex}), "add")({seedOffset}), "toConst")();
    const auto noise = invoke(module.get("vec4").call({}, {}), "toVar")();
    const auto tileSize = module.get("float").call({}, {32.0});
    const auto screenPixel = invoke(invoke(uvCoord, "mul")({resolution}), "floor")();
    const auto floatIndex = module.get("float").call({}, {index});
    const auto offset = invoke(module.get("vec2").call({}, {
        invoke(floatIndex, "mul")({0.7548776662}),
        invoke(floatIndex, "mul")({0.5698402910})
    }), "fract")();
    const auto tiledOffset = invoke(invoke(offset, "mul")({tileSize}), "floor")();
    const auto coords = invoke(invoke(screenPixel, "add")({tiledOffset}), "mod")({tileSize});
    invoke(noise, "assign")({r4(module, coords, seed)});
    return noise;
}

constexpr const char* factorySource = R"JS(( resolution, seed = 0 ) => {

	const seedOffset = int( seed );
	return Fn( ( [ uvCoord, sampleIndex ] ) => {

		const P = 1.32471795724474602596;
		const t = uvCoord.x.mul( 1 / P ).add( uvCoord.y.mul( 1 / P ** 2 ) ).add( float( seed ) );
		return vec4(
			fract( t.mul( P ).mul( 1 / P ) ),
			fract( t.mul( P * 2 ).mul( 1 / P ** 2 ) ),
			fract( t.mul( P * 3 ).mul( 0.4198754210 ) ),
			fract( t.mul( P * 4 ).mul( 1 / P ** 3 ) )
		);
	} );
})JS";

JSValue bindAnalyticNoiseBody(const JSValue&, const Args& args, const Args& captures) {
    const auto& fn = captures[0];
    const auto resolution = arg(args, 0);
    auto seed = arg(args, 1);
    if (seed.isUndefined()) seed = JSValue(0.0);
    const auto seedOffset = nativeTSLBaseBinding("int").call({}, {seed});
    const auto callback = withSource(JSValue::function(noiseBody, {
        captures[1], resolution, seed, seedOffset
    }, "", 1), noiseBodySource);
    return fn.call({}, {callback});
}

} // namespace

JSValue nativeRNoiseModule() {
    static thread_local JSWeakValue cached;
    if (const auto existing = cached.lock(); existing && existing->isObject()) return *existing;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "RNoise module");

    const auto module = JSValue::object(nullptr);
    own(module, "Fn", nativeTSLBaseBinding("Fn"));
    own(module, "fract", nativeTSLBaseBinding("fract"));
    own(module, "float", nativeTSLBaseBinding("float"));
    own(module, "int", nativeTSLBaseBinding("int"));
    own(module, "vec2", nativeTSLBaseBinding("vec2"));
    own(module, "vec4", nativeTSLBaseBinding("vec4"));

    const auto factory = withSource(JSValue::function(bindAnalyticNoiseBody, {
        module.get("Fn"), module
    }, "bindAnalyticNoise", 2), factorySource);
    own(module, "bindAnalyticNoise", factory);
    module.retainForHeapLifetime();
    cached = JSWeakValue(module);
    return module;
}

JSValue nativeRNoiseBinding(const std::string& name) {
    return nativeRNoiseModule().get(name);
}

JSValue bindAnalyticNoise(const JSValue& resolution, const JSValue& seed) {
    if (seed.isUndefined()) return nativeRNoiseBinding("bindAnalyticNoise").call({}, {resolution});
    return nativeRNoiseBinding("bindAnalyticNoise").call({}, {resolution, seed});
}
