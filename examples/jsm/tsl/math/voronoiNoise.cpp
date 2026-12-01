// Native TSL port of examples/jsm/tsl/math/voronoiNoise.js at 11738a9d55e502fb484cefffcea3a66dc44e9fe9.
#include "tsl/math/voronoiNoise.h"
#include "nodes/tsl/TSLBase.h"
#include "nodes/tsl/TSLFunctionRuntime.h"
#include "nodes/utils/LoopNode.h"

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

JSValue object(std::initializer_list<std::pair<const char*, JSValue>> properties) {
    auto result = JSValue::object();
    for (const auto& [key, value] : properties) own(result, key, value);
    return result;
}

constexpr const char* hash2dBodySource = "( [ p ] ) => {\r\n\r\n\treturn fract( sin( vec2( dot( p, vec2( 127.1, 311.7 ) ), dot( p, vec2( 269.5, 183.3 ) ) ) ).mul( 18.5453 ) );\r\n\r\n}";
JSValue hash2dBody(const JSValue&, const Args& args, const Args& captures) {
    const auto& module = captures[0];
    auto inputs = getJSIterator(arg(args, 0));
    const auto p = nextInput(inputs);
    if (!inputs.done) closeJSIterator(inputs);

    return module.get("fract").call({}, {invoke(module.get("sin").call({}, {module.get("vec2").call({}, {
        module.get("dot").call({}, {p, module.get("vec2").call({}, {127.1, 311.7})}),
        module.get("dot").call({}, {p, module.get("vec2").call({}, {269.5, 183.3})})
    })}), "mul")({18.5453})});
}

constexpr const char* callback2Source = "( { y } ) => {\r\n\r\n\t\t\tconst g = vec2( float( x ), float( y ) ).toConst();\r\n\t\t\tconst o = hash2d( n.add( g ) ).toConst();\r\n\t\t\tconst r = g.sub( f ).add( sin( time.add( o.mul( TWO_PI ) ) ).mul( 0.5 ).add( 0.5 ) );\r\n\r\n\t\t\tminDist.assign( min( minDist, dot( r, r ) ) );\r\n\r\n\t\t}";
JSValue callback2(const JSValue&, const Args& args, const Args& captures) {
    const auto& module = captures[0];
    const auto& time = captures[1];
    const auto& n = captures[2];
    const auto& f = captures[3];
    const auto& minDist = captures[4];
    const auto& x = captures[5];
    const auto y = arg(args, 0).get("y");

    const auto g = invoke(module.get("vec2").call({}, {module.get("float").call({}, {x}), module.get("float").call({}, {y})}), "toConst")({});
    const auto o = invoke(module.get("hash2d").call({}, {invoke(n, "add")({g})}), "toConst")({});
    const auto r = invoke(invoke(g, "sub")({f}), "add")({invoke(invoke(module.get("sin").call({}, {invoke(time, "add")({invoke(o, "mul")({module.get("TWO_PI")})})}), "mul")({0.5}), "add")({0.5})});
    invoke(minDist, "assign")({module.get("min").call({}, {minDist, module.get("dot").call({}, {r, r})})});
    return {};
}

constexpr const char* callback3Source = "( { x } ) => {\r\n\r\n\t\tLoop( { start: int( - 1 ), end: int( 1 ), name: 'y', condition: '<=' }, ( { y } ) => {\r\n\r\n\t\t\tconst g = vec2( float( x ), float( y ) ).toConst();\r\n\t\t\tconst o = hash2d( n.add( g ) ).toConst();\r\n\t\t\tconst r = g.sub( f ).add( sin( time.add( o.mul( TWO_PI ) ) ).mul( 0.5 ).add( 0.5 ) );\r\n\r\n\t\t\tminDist.assign( min( minDist, dot( r, r ) ) );\r\n\r\n\t\t} );\r\n\r\n\t}";
JSValue callback3(const JSValue&, const Args& args, const Args& captures) {
    const auto& module = captures[0];
    const auto& time = captures[1];
    const auto& n = captures[2];
    const auto& f = captures[3];
    const auto& minDist = captures[4];
    const auto x = arg(args, 0).get("x");

    module.get("Loop").call({}, {
        object({{"start", module.get("int").call({}, {-1.0})}, {"end", module.get("int").call({}, {1.0})}, {"name", "y"}, {"condition", "<="}}),
        withSource(JSValue::function(callback2, {module, time, n, f, minDist, x}, "", 1), callback2Source)
    });
    return {};
}

constexpr const char* voronoi2dBodySource = "( [ p, time ] ) => {\r\n\r\n\tconst n = p.floor().toConst();\r\n\tconst f = p.fract().toConst();\r\n\tconst minDist = float( 8 ).toVar();\r\n\r\n\tLoop( { start: int( - 1 ), end: int( 1 ), name: 'x', condition: '<=' }, ( { x } ) => {\r\n\r\n\t\tLoop( { start: int( - 1 ), end: int( 1 ), name: 'y', condition: '<=' }, ( { y } ) => {\r\n\r\n\t\t\tconst g = vec2( float( x ), float( y ) ).toConst();\r\n\t\t\tconst o = hash2d( n.add( g ) ).toConst();\r\n\t\t\tconst r = g.sub( f ).add( sin( time.add( o.mul( TWO_PI ) ) ).mul( 0.5 ).add( 0.5 ) );\r\n\r\n\t\t\tminDist.assign( min( minDist, dot( r, r ) ) );\r\n\r\n\t\t} );\r\n\r\n\t} );\r\n\r\n\treturn minDist;\r\n\r\n}";
JSValue voronoi2dBody(const JSValue&, const Args& args, const Args& captures) {
    const auto& module = captures[0];
    auto inputs = getJSIterator(arg(args, 0));
    const auto p = nextInput(inputs);
    const auto time = nextInput(inputs);
    if (!inputs.done) closeJSIterator(inputs);

    const auto n = invoke(invoke(p, "floor")({}), "toConst")({});
    const auto f = invoke(invoke(p, "fract")({}), "toConst")({});
    const auto minDist = invoke(module.get("float").call({}, {8.0}), "toVar")({});
    module.get("Loop").call({}, {
        object({{"start", module.get("int").call({}, {-1.0})}, {"end", module.get("int").call({}, {1.0})}, {"name", "x"}, {"condition", "<="}}),
        withSource(JSValue::function(callback3, {module, time, n, f, minDist}, "", 1), callback3Source)
    });
    return minDist;
}

constexpr const char* hash3dBodySource = "( [ p ] ) => {\r\n\r\n\treturn fract( sin( vec3( dot( p, vec3( 127.1, 311.7, 74.7 ) ), dot( p, vec3( 269.5, 183.3, 246.1 ) ), dot( p, vec3( 113.5, 271.9, 124.6 ) ) ) ).mul( 18.5453 ) );\r\n\r\n}";
JSValue hash3dBody(const JSValue&, const Args& args, const Args& captures) {
    const auto& module = captures[0];
    auto inputs = getJSIterator(arg(args, 0));
    const auto p = nextInput(inputs);
    if (!inputs.done) closeJSIterator(inputs);

    return module.get("fract").call({}, {invoke(module.get("sin").call({}, {module.get("vec3").call({}, {
        module.get("dot").call({}, {p, module.get("vec3").call({}, {127.1, 311.7, 74.7})}),
        module.get("dot").call({}, {p, module.get("vec3").call({}, {269.5, 183.3, 246.1})}),
        module.get("dot").call({}, {p, module.get("vec3").call({}, {113.5, 271.9, 124.6})})
    })}), "mul")({18.5453})});
}

constexpr const char* callback6Source = "( { z } ) => {\r\n\r\n\t\t\t\tconst g = vec3( float( x ), float( y ), float( z ) ).toConst();\r\n\t\t\t\tconst o = hash3d( n.add( g ) ).toConst();\r\n\t\t\t\tconst r = g.sub( f ).add( sin( time.add( o.mul( TWO_PI ) ) ).mul( 0.5 ).add( 0.5 ) );\r\n\r\n\t\t\t\tminDist.assign( min( minDist, dot( r, r ) ) );\r\n\r\n\t\t\t}";
JSValue callback6(const JSValue&, const Args& args, const Args& captures) {
    const auto& module = captures[0];
    const auto& time = captures[1];
    const auto& n = captures[2];
    const auto& f = captures[3];
    const auto& minDist = captures[4];
    const auto& x = captures[5];
    const auto& y = captures[6];
    const auto z = arg(args, 0).get("z");

    const auto g = invoke(module.get("vec3").call({}, {module.get("float").call({}, {x}), module.get("float").call({}, {y}), module.get("float").call({}, {z})}), "toConst")({});
    const auto o = invoke(module.get("hash3d").call({}, {invoke(n, "add")({g})}), "toConst")({});
    const auto r = invoke(invoke(g, "sub")({f}), "add")({invoke(invoke(module.get("sin").call({}, {invoke(time, "add")({invoke(o, "mul")({module.get("TWO_PI")})})}), "mul")({0.5}), "add")({0.5})});
    invoke(minDist, "assign")({module.get("min").call({}, {minDist, module.get("dot").call({}, {r, r})})});
    return {};
}

constexpr const char* callback7Source = "( { y } ) => {\r\n\r\n\t\t\tLoop( { start: int( - 1 ), end: int( 1 ), name: 'z', condition: '<=' }, ( { z } ) => {\r\n\r\n\t\t\t\tconst g = vec3( float( x ), float( y ), float( z ) ).toConst();\r\n\t\t\t\tconst o = hash3d( n.add( g ) ).toConst();\r\n\t\t\t\tconst r = g.sub( f ).add( sin( time.add( o.mul( TWO_PI ) ) ).mul( 0.5 ).add( 0.5 ) );\r\n\r\n\t\t\t\tminDist.assign( min( minDist, dot( r, r ) ) );\r\n\r\n\t\t\t} );\r\n\r\n\t\t}";
JSValue callback7(const JSValue&, const Args& args, const Args& captures) {
    const auto& module = captures[0];
    const auto& time = captures[1];
    const auto& n = captures[2];
    const auto& f = captures[3];
    const auto& minDist = captures[4];
    const auto& x = captures[5];
    const auto y = arg(args, 0).get("y");

    module.get("Loop").call({}, {
        object({{"start", module.get("int").call({}, {-1.0})}, {"end", module.get("int").call({}, {1.0})}, {"name", "z"}, {"condition", "<="}}),
        withSource(JSValue::function(callback6, {module, time, n, f, minDist, x, y}, "", 1), callback6Source)
    });
    return {};
}

constexpr const char* callback8Source = "( { x } ) => {\r\n\r\n\t\tLoop( { start: int( - 1 ), end: int( 1 ), name: 'y', condition: '<=' }, ( { y } ) => {\r\n\r\n\t\t\tLoop( { start: int( - 1 ), end: int( 1 ), name: 'z', condition: '<=' }, ( { z } ) => {\r\n\r\n\t\t\t\tconst g = vec3( float( x ), float( y ), float( z ) ).toConst();\r\n\t\t\t\tconst o = hash3d( n.add( g ) ).toConst();\r\n\t\t\t\tconst r = g.sub( f ).add( sin( time.add( o.mul( TWO_PI ) ) ).mul( 0.5 ).add( 0.5 ) );\r\n\r\n\t\t\t\tminDist.assign( min( minDist, dot( r, r ) ) );\r\n\r\n\t\t\t} );\r\n\r\n\t\t} );\r\n\r\n\t}";
JSValue callback8(const JSValue&, const Args& args, const Args& captures) {
    const auto& module = captures[0];
    const auto& time = captures[1];
    const auto& n = captures[2];
    const auto& f = captures[3];
    const auto& minDist = captures[4];
    const auto x = arg(args, 0).get("x");

    module.get("Loop").call({}, {
        object({{"start", module.get("int").call({}, {-1.0})}, {"end", module.get("int").call({}, {1.0})}, {"name", "y"}, {"condition", "<="}}),
        withSource(JSValue::function(callback7, {module, time, n, f, minDist, x}, "", 1), callback7Source)
    });
    return {};
}

constexpr const char* voronoi3dBodySource = "( [ p, time ] ) => {\r\n\r\n\tconst n = p.floor().toConst();\r\n\tconst f = p.fract().toConst();\r\n\tconst minDist = float( 8 ).toVar();\r\n\r\n\tLoop( { start: int( - 1 ), end: int( 1 ), name: 'x', condition: '<=' }, ( { x } ) => {\r\n\r\n\t\tLoop( { start: int( - 1 ), end: int( 1 ), name: 'y', condition: '<=' }, ( { y } ) => {\r\n\r\n\t\t\tLoop( { start: int( - 1 ), end: int( 1 ), name: 'z', condition: '<=' }, ( { z } ) => {\r\n\r\n\t\t\t\tconst g = vec3( float( x ), float( y ), float( z ) ).toConst();\r\n\t\t\t\tconst o = hash3d( n.add( g ) ).toConst();\r\n\t\t\t\tconst r = g.sub( f ).add( sin( time.add( o.mul( TWO_PI ) ) ).mul( 0.5 ).add( 0.5 ) );\r\n\r\n\t\t\t\tminDist.assign( min( minDist, dot( r, r ) ) );\r\n\r\n\t\t\t} );\r\n\r\n\t\t} );\r\n\r\n\t} );\r\n\r\n\treturn minDist;\r\n\r\n}";
JSValue voronoi3dBody(const JSValue&, const Args& args, const Args& captures) {
    const auto& module = captures[0];
    auto inputs = getJSIterator(arg(args, 0));
    const auto p = nextInput(inputs);
    const auto time = nextInput(inputs);
    if (!inputs.done) closeJSIterator(inputs);

    const auto n = invoke(invoke(p, "floor")({}), "toConst")({});
    const auto f = invoke(invoke(p, "fract")({}), "toConst")({});
    const auto minDist = invoke(module.get("float").call({}, {8.0}), "toVar")({});
    module.get("Loop").call({}, {
        object({{"start", module.get("int").call({}, {-1.0})}, {"end", module.get("int").call({}, {1.0})}, {"name", "x"}, {"condition", "<="}}),
        withSource(JSValue::function(callback8, {module, time, n, f, minDist}, "", 1), callback8Source)
    });
    return minDist;
}

}

JSValue nativeVoronoiNoiseModule() {
    static thread_local JSWeakValue cached;
    if (const auto existing = cached.lock(); existing && existing->isObject()) return *existing;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "voronoiNoise module");
    const auto module = JSValue::object(nullptr);
    own(module, "Fn", nativeTSLBaseBinding("Fn"));
    own(module, "Loop", nativeLoopNodeBinding("Loop"));
    own(module, "dot", nativeTSLBaseBinding("dot"));
    own(module, "float", nativeTSLBaseBinding("float"));
    own(module, "fract", nativeTSLBaseBinding("fract"));
    own(module, "int", nativeTSLBaseBinding("int"));
    own(module, "min", nativeTSLBaseBinding("min"));
    own(module, "sin", nativeTSLBaseBinding("sin"));
    own(module, "vec2", nativeTSLBaseBinding("vec2"));
    own(module, "vec3", nativeTSLBaseBinding("vec3"));
    own(module, "TWO_PI", nativeTSLBaseBinding("TWO_PI"));
    const auto exports = JSValue::object();
    {
        const auto callback = withSource(JSValue::function(hash2dBody, {module}, "", 1), hash2dBodySource);
        const auto shader = module.get("Fn").call({}, {callback, object({{"p", "vec2"}, {"return", "vec2"}})});
        own(module, "hash2d", shader);
        own(exports, "hash2d", shader);
    }
    {
        const auto callback = withSource(JSValue::function(voronoi2dBody, {module}, "", 1), voronoi2dBodySource);
        const auto shader = module.get("Fn").call({}, {callback, object({{"p", "vec2"}, {"time", "float"}, {"return", "float"}})});
        own(module, "voronoi2d", shader);
        own(exports, "voronoi2d", shader);
    }
    {
        const auto callback = withSource(JSValue::function(hash3dBody, {module}, "", 1), hash3dBodySource);
        const auto shader = module.get("Fn").call({}, {callback, object({{"p", "vec3"}, {"return", "vec3"}})});
        own(module, "hash3d", shader);
        own(exports, "hash3d", shader);
    }
    {
        const auto callback = withSource(JSValue::function(voronoi3dBody, {module}, "", 1), voronoi3dBodySource);
        const auto shader = module.get("Fn").call({}, {callback, object({{"p", "vec3"}, {"time", "float"}, {"return", "float"}})});
        own(module, "voronoi3d", shader);
        own(exports, "voronoi3d", shader);
    }
    exports.retainForHeapLifetime();
    cached = JSWeakValue(exports);
    return exports;
}

JSValue nativeVoronoiNoiseBinding(const std::string& name) {
    return nativeVoronoiNoiseModule().get(name);
}
