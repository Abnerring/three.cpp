// Native TSL port of examples/jsm/tsl/math/curlNoise.js at 11738a9d55e502fb484cefffcea3a66dc44e9fe9.
#include "tsl/math/curlNoise.h"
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

JSValue object(std::initializer_list<std::pair<const char*, JSValue>> properties) {
    auto result = JSValue::object();
    for (const auto& [key, value] : properties) own(result, key, value);
    return result;
}

constexpr const char* permuteBodySource = "( [ x ] ) => {\r\n\r\n\treturn mod( x.mul( x ).mul( 34. ).add( x ), 289. );\r\n\r\n}";
JSValue permuteBody(const JSValue&, const Args& args, const Args& captures) {
    const auto& module = captures[0];
    auto inputs = getJSIterator(arg(args, 0));
    const auto x = nextInput(inputs);
    if (!inputs.done) closeJSIterator(inputs);

    return module.get("mod").call({}, {invoke(invoke(invoke(x, "mul")({x}), "mul")({34.0}), "add")({x}), 289.0});
}

constexpr const char* snoiseBodySource = "( [ v ] ) => {\r\n\r\n\tconst C = div( 1., vec2( 6, 3 ) );\r\n\tconst D = vec4( 0, .5, 1, 2 );\r\n\tconst i = floor( v.add( dot( v, C.yyy ) ) );\r\n\tconst x0 = v.sub( i ).add( dot( i, C.xxx ) );\r\n\tconst g = step( x0.yzx, x0.xyz );\r\n\tconst l = sub( 1., g );\r\n\tconst i1 = min( g.xyz, l.zxy );\r\n\tconst i2 = max( g.xyz, l.zxy );\r\n\tconst x1 = x0.sub( i1 ).add( C.x );\r\n\tconst x2 = x0.sub( i2 ).add( C.y );\r\n\tconst x3 = x0.sub( D.yyy );\r\n\ti.assign( mod( i, 289. ) );\r\n\tconst p = permute( permute( permute( i.z.add( vec4( 0., i1.z, i2.z, 1. ) ) ).add( i.y ).add( vec4( 0., i1.y, i2.y, 1. ) ) ).add( i.x ).add( vec4( 0., i1.x, i2.x, 1. ) ) );\r\n\tconst ns = mul( .142857142857, D.wyz ).sub( D.xzx );\r\n\tconst j = p.sub( mul( 49., floor( p.mul( ns.z ).mul( ns.z ) ) ) );\r\n\tconst x_ = floor( j.mul( ns.z ) );\r\n\tconst x = x_.mul( ns.x ).add( ns.yyyy );\r\n\tconst y = floor( j.sub( mul( 7., x_ ) ) ).mul( ns.x ).add( ns.yyyy );\r\n\tconst h = sub( 1., abs( x ) ).sub( abs( y ) );\r\n\tconst b0 = vec4( x.xy, y.xy );\r\n\tconst b1 = vec4( x.zw, y.zw );\r\n\tconst sh = step( h, vec4( 0 ) ).negate();\r\n\tconst a0 = b0.xzyw.add( floor( b0 ).mul( 2. ).add( 1. ).xzyw.mul( sh.xxyy ) );\r\n\tconst a1 = b1.xzyw.add( floor( b1 ).mul( 2. ).add( 1. ).xzyw.mul( sh.zzww ) );\r\n\tconst p0 = vec3( a0.xy, h.x );\r\n\tconst p1 = vec3( a0.zw, h.y );\r\n\tconst p2 = vec3( a1.xy, h.z );\r\n\tconst p3 = vec3( a1.zw, h.w );\r\n\tconst norm = inverseSqrt( vec4( dot( p0, p0 ), dot( p1, p1 ), dot( p2, p2 ), dot( p3, p3 ) ) );\r\n\tp0.mulAssign( norm.x );\r\n\tp1.mulAssign( norm.y );\r\n\tp2.mulAssign( norm.z );\r\n\tp3.mulAssign( norm.w );\r\n\tconst m = max( sub( .6, vec4( dot( x0, x0 ), dot( x1, x1 ), dot( x2, x2 ), dot( x3, x3 ) ) ), 0. );\r\n\r\n\treturn add( .5, mul( 12., dot( m.mul( m ).mul( m ), vec4( dot( p0, x0 ), dot( p1, x1 ), dot( p2, x2 ), dot( p3, x3 ) ) ) ) );\r\n\r\n}";
JSValue snoiseBody(const JSValue&, const Args& args, const Args& captures) {
    const auto& module = captures[0];
    auto inputs = getJSIterator(arg(args, 0));
    const auto v = nextInput(inputs);
    if (!inputs.done) closeJSIterator(inputs);

    const auto C = module.get("div").call({}, {1.0, module.get("vec2").call({}, {6.0, 3.0})});
    const auto D = module.get("vec4").call({}, {0.0, 0.5, 1.0, 2.0});
    const auto i = module.get("floor").call({}, {invoke(v, "add")({module.get("dot").call({}, {v, C.get("yyy")})})});
    const auto x0 = invoke(invoke(v, "sub")({i}), "add")({module.get("dot").call({}, {i, C.get("xxx")})});
    const auto g = module.get("step").call({}, {x0.get("yzx"), x0.get("xyz")});
    const auto l = module.get("sub").call({}, {1.0, g});
    const auto i1 = module.get("min").call({}, {g.get("xyz"), l.get("zxy")});
    const auto i2 = module.get("max").call({}, {g.get("xyz"), l.get("zxy")});
    const auto x1 = invoke(invoke(x0, "sub")({i1}), "add")({C.get("x")});
    const auto x2 = invoke(invoke(x0, "sub")({i2}), "add")({C.get("y")});
    const auto x3 = invoke(x0, "sub")({D.get("yyy")});
    invoke(i, "assign")({module.get("mod").call({}, {i, 289.0})});
    const auto permute = module.get("permute");
    const auto permutedZ = permute.call({}, {invoke(i.get("z"), "add")({
        module.get("vec4").call({}, {0.0, i1.get("z"), i2.get("z"), 1.0})
    })});
    const auto permutedY = permute.call({}, {invoke(invoke(permutedZ, "add")({i.get("y")}), "add")({
        module.get("vec4").call({}, {0.0, i1.get("y"), i2.get("y"), 1.0})
    })});
    const auto p = permute.call({}, {invoke(invoke(permutedY, "add")({i.get("x")}), "add")({
        module.get("vec4").call({}, {0.0, i1.get("x"), i2.get("x"), 1.0})
    })});
    const auto ns = invoke(module.get("mul").call({}, {0.142857142857, D.get("wyz")}), "sub")({D.get("xzx")});
    const auto j = invoke(p, "sub")({module.get("mul").call({}, {49.0, module.get("floor").call({}, {invoke(invoke(p, "mul")({ns.get("z")}), "mul")({ns.get("z")})})})});
    const auto x_ = module.get("floor").call({}, {invoke(j, "mul")({ns.get("z")})});
    const auto x = invoke(invoke(x_, "mul")({ns.get("x")}), "add")({ns.get("yyyy")});
    const auto y = invoke(invoke(module.get("floor").call({}, {invoke(j, "sub")({module.get("mul").call({}, {7.0, x_})})}), "mul")({ns.get("x")}), "add")({ns.get("yyyy")});
    const auto h = invoke(module.get("sub").call({}, {1.0, module.get("abs").call({}, {x})}), "sub")({module.get("abs").call({}, {y})});
    const auto b0 = module.get("vec4").call({}, {x.get("xy"), y.get("xy")});
    const auto b1 = module.get("vec4").call({}, {x.get("zw"), y.get("zw")});
    const auto sh = invoke(module.get("step").call({}, {h, module.get("vec4").call({}, {0.0})}), "negate")({});
    const auto a0 = invoke(b0.get("xzyw"), "add")({invoke(invoke(invoke(module.get("floor").call({}, {b0}), "mul")({2.0}), "add")({1.0}).get("xzyw"), "mul")({sh.get("xxyy")})});
    const auto a1 = invoke(b1.get("xzyw"), "add")({invoke(invoke(invoke(module.get("floor").call({}, {b1}), "mul")({2.0}), "add")({1.0}).get("xzyw"), "mul")({sh.get("zzww")})});
    const auto p0 = module.get("vec3").call({}, {a0.get("xy"), h.get("x")});
    const auto p1 = module.get("vec3").call({}, {a0.get("zw"), h.get("y")});
    const auto p2 = module.get("vec3").call({}, {a1.get("xy"), h.get("z")});
    const auto p3 = module.get("vec3").call({}, {a1.get("zw"), h.get("w")});
    const auto norm = module.get("inverseSqrt").call({}, {module.get("vec4").call({}, {
        module.get("dot").call({}, {p0, p0}),
        module.get("dot").call({}, {p1, p1}),
        module.get("dot").call({}, {p2, p2}),
        module.get("dot").call({}, {p3, p3})
    })});
    invoke(p0, "mulAssign")({norm.get("x")});
    invoke(p1, "mulAssign")({norm.get("y")});
    invoke(p2, "mulAssign")({norm.get("z")});
    invoke(p3, "mulAssign")({norm.get("w")});
    const auto squaredDistances = module.get("vec4").call({}, {
        module.get("dot").call({}, {x0, x0}),
        module.get("dot").call({}, {x1, x1}),
        module.get("dot").call({}, {x2, x2}),
        module.get("dot").call({}, {x3, x3})
    });
    const auto m = module.get("max").call({}, {module.get("sub").call({}, {0.6, squaredDistances}), 0.0});
    const auto weights = invoke(invoke(m, "mul")({m}), "mul")({m});
    const auto gradients = module.get("vec4").call({}, {
        module.get("dot").call({}, {p0, x0}),
        module.get("dot").call({}, {p1, x1}),
        module.get("dot").call({}, {p2, x2}),
        module.get("dot").call({}, {p3, x3})
    });
    const auto noise = module.get("dot").call({}, {weights, gradients});
    return module.get("add").call({}, {0.5, module.get("mul").call({}, {12.0, noise})});
}

constexpr const char* snoiseVec3BodySource = "( [ x ] ) => {\r\n\r\n\treturn vec3( snoise( vec3( x ).mul( 2. ).sub( 1. ) ), snoise( vec3( x.y.sub( 19.1 ), x.z.add( 33.4 ), x.x.add( 47.2 ) ) ).mul( 2. ).sub( 1. ), snoise( vec3( x.z.add( 74.2 ), x.x.sub( 124.5 ), x.y.add( 99.4 ) ).mul( 2. ).sub( 1. ) ) );\r\n\r\n}";
JSValue snoiseVec3Body(const JSValue&, const Args& args, const Args& captures) {
    const auto& module = captures[0];
    auto inputs = getJSIterator(arg(args, 0));
    const auto x = nextInput(inputs);
    if (!inputs.done) closeJSIterator(inputs);

    return module.get("vec3").call({}, {
        module.get("snoise").call({}, {invoke(invoke(module.get("vec3").call({}, {x}), "mul")({2.0}), "sub")({1.0})}),
        invoke(invoke(module.get("snoise").call({}, {module.get("vec3").call({}, {invoke(x.get("y"), "sub")({19.1}), invoke(x.get("z"), "add")({33.4}), invoke(x.get("x"), "add")({47.2})})}), "mul")({2.0}), "sub")({1.0}),
        module.get("snoise").call({}, {invoke(invoke(module.get("vec3").call({}, {invoke(x.get("z"), "add")({74.2}), invoke(x.get("x"), "sub")({124.5}), invoke(x.get("y"), "add")({99.4})}), "mul")({2.0}), "sub")({1.0})})
    });
}

constexpr const char* curlNoiseBodySource = "( [ p ] ) => {\r\n\r\n\tconst e = float( .1 );\r\n\tconst dx = vec3( e, 0.0, 0.0 );\r\n\tconst dy = vec3( 0.0, e, 0.0 );\r\n\tconst dz = vec3( 0.0, 0.0, e );\r\n\tconst p_x0 = snoiseVec3( p.sub( dx ) );\r\n\tconst p_x1 = snoiseVec3( p.add( dx ) );\r\n\tconst p_y0 = snoiseVec3( p.sub( dy ) );\r\n\tconst p_y1 = snoiseVec3( p.add( dy ) );\r\n\tconst p_z0 = snoiseVec3( p.sub( dz ) );\r\n\tconst p_z1 = snoiseVec3( p.add( dz ) );\r\n\tconst x = p_y1.z.sub( p_y0.z ).sub( p_z1.y ).add( p_z0.y );\r\n\tconst y = p_z1.x.sub( p_z0.x ).sub( p_x1.z ).add( p_x0.z );\r\n\tconst z = p_x1.y.sub( p_x0.y ).sub( p_y1.x ).add( p_y0.x );\r\n\tconst divisor = div( 1.0, mul( 2.0, e ) );\r\n\r\n\treturn vec3( x, y, z ).mul( divisor );\r\n\r\n}";
JSValue curlNoiseBody(const JSValue&, const Args& args, const Args& captures) {
    const auto& module = captures[0];
    auto inputs = getJSIterator(arg(args, 0));
    const auto p = nextInput(inputs);
    if (!inputs.done) closeJSIterator(inputs);

    const auto e = module.get("float").call({}, {0.1});
    const auto dx = module.get("vec3").call({}, {e, 0.0, 0.0});
    const auto dy = module.get("vec3").call({}, {0.0, e, 0.0});
    const auto dz = module.get("vec3").call({}, {0.0, 0.0, e});
    const auto p_x0 = module.get("snoiseVec3").call({}, {invoke(p, "sub")({dx})});
    const auto p_x1 = module.get("snoiseVec3").call({}, {invoke(p, "add")({dx})});
    const auto p_y0 = module.get("snoiseVec3").call({}, {invoke(p, "sub")({dy})});
    const auto p_y1 = module.get("snoiseVec3").call({}, {invoke(p, "add")({dy})});
    const auto p_z0 = module.get("snoiseVec3").call({}, {invoke(p, "sub")({dz})});
    const auto p_z1 = module.get("snoiseVec3").call({}, {invoke(p, "add")({dz})});
    const auto x = invoke(invoke(invoke(p_y1.get("z"), "sub")({p_y0.get("z")}), "sub")({p_z1.get("y")}), "add")({p_z0.get("y")});
    const auto y = invoke(invoke(invoke(p_z1.get("x"), "sub")({p_z0.get("x")}), "sub")({p_x1.get("z")}), "add")({p_x0.get("z")});
    const auto z = invoke(invoke(invoke(p_x1.get("y"), "sub")({p_x0.get("y")}), "sub")({p_y1.get("x")}), "add")({p_y0.get("x")});
    const auto divisor = module.get("div").call({}, {1.0, module.get("mul").call({}, {2.0, e})});
    return invoke(module.get("vec3").call({}, {x, y, z}), "mul")({divisor});
}

}

JSValue nativeCurlNoiseModule() {
    static thread_local JSWeakValue cached;
    if (const auto existing = cached.lock(); existing && existing->isObject()) return *existing;
    static thread_local bool initializing = false;
    JSModuleInitializationScope scope(initializing, "curlNoise module");
    const auto module = JSValue::object(nullptr);
    own(module, "mod", nativeTSLBaseBinding("mod"));
    own(module, "Fn", nativeTSLBaseBinding("Fn"));
    own(module, "vec2", nativeTSLBaseBinding("vec2"));
    own(module, "div", nativeTSLBaseBinding("div"));
    own(module, "vec4", nativeTSLBaseBinding("vec4"));
    own(module, "dot", nativeTSLBaseBinding("dot"));
    own(module, "floor", nativeTSLBaseBinding("floor"));
    own(module, "step", nativeTSLBaseBinding("step"));
    own(module, "sub", nativeTSLBaseBinding("sub"));
    own(module, "min", nativeTSLBaseBinding("min"));
    own(module, "max", nativeTSLBaseBinding("max"));
    own(module, "mul", nativeTSLBaseBinding("mul"));
    own(module, "abs", nativeTSLBaseBinding("abs"));
    own(module, "vec3", nativeTSLBaseBinding("vec3"));
    own(module, "inverseSqrt", nativeTSLBaseBinding("inverseSqrt"));
    own(module, "add", nativeTSLBaseBinding("add"));
    own(module, "float", nativeTSLBaseBinding("float"));
    const auto exports = JSValue::object();
    {
        const auto callback = withSource(JSValue::function(permuteBody, {module}, "", 1), permuteBodySource);
        const auto shader = module.get("Fn").call({}, {callback, object({{"x", "vec4"}, {"return", "vec4"}})});
        own(module, "permute", shader);
        own(exports, "permute", shader);
    }
    {
        const auto callback = withSource(JSValue::function(snoiseBody, {module}, "", 1), snoiseBodySource);
        const auto shader = module.get("Fn").call({}, {callback, object({{"v", "vec3"}, {"return", "float"}})});
        own(module, "snoise", shader);
        own(exports, "snoise", shader);
    }
    {
        const auto callback = withSource(JSValue::function(snoiseVec3Body, {module}, "", 1), snoiseVec3BodySource);
        const auto shader = module.get("Fn").call({}, {callback, object({{"x", "vec3"}, {"return", "vec3"}})});
        own(module, "snoiseVec3", shader);
        own(exports, "snoiseVec3", shader);
    }
    {
        const auto callback = withSource(JSValue::function(curlNoiseBody, {module}, "", 1), curlNoiseBodySource);
        const auto shader = module.get("Fn").call({}, {callback, object({{"p", "vec3"}, {"return", "vec3"}})});
        own(module, "curlNoise", shader);
        own(exports, "curlNoise", shader);
    }
    exports.retainForHeapLifetime();
    cached = JSWeakValue(exports);
    return exports;
}

JSValue nativeCurlNoiseBinding(const std::string& name) {
    return nativeCurlNoiseModule().get(name);
}
