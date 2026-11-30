#include "core/JSNumber.h"
#include "core/JSParseInt.h"
#include "core/JSSymbol.h"
#include <bit>
#include <cstdint>
#include "core/JSGlobal.h"
#include "core/JSPromise.h"
#include "core/JSHostPerformance.h"
#include "core/JSFunction.h"
#include "core/JSJSON.h"
#include "math/JSNumberMath.h"
#include "core/JSString.h"
#include "core/JSStringEncoding.h"
#include "core/JSIterator.h"
#include "core/JSMap.h"
#include "core/JSWeakMap.h"
#include "core/JSWeakRef.h"
#include "core/JSFinalizationRegistry.h"
#include "core/JSSet.h"
#include "core/JSBoolean.h"
#include "core/JSError.h"
#include "core/NativeArray.h"
#include <cmath>
#include <limits>
#include <random>

namespace {
JSValue initialStringConstructor(){
    static thread_local JSWeakValue weak;if(const auto cached=weak.lock();cached&&cached->isConstructible())return *cached;
    const auto prototype=nativeStringPrototype();
    auto constructor=JSValue::callableBuiltinConstructor(+[](const JSValue&,const JSValue& target,const std::vector<JSValue>& args,const std::vector<JSValue>&)->JSValue{
        JSValue text="";
        if(!args.empty()){
            if(target.isUndefined()&&args[0].isSymbol())text="Symbol("+args[0].symbolDescription().value_or("")+")";
            else text=args[0].toString();
        }
        if(target.isUndefined())return text;
        auto proto=target.get("prototype");if(!proto.isObject())proto=nativeStringPrototype();auto result=createNativeStringObject(text);result.setPrototype(proto);return result;
    },{},"String",1,prototype);
    auto fromCharCode=JSValue::function(+[](const JSValue&,const std::vector<JSValue>& args,const std::vector<JSValue>&)->JSValue{
        std::u16string result;result.reserve(args.size());for(const auto& arg:args){const auto number=arg.toNumber();double code=0;if(std::isfinite(number)&&number!=0){code=std::fmod(std::trunc(number),65536.0);if(code<0)code+=65536.0;}result.push_back(static_cast<char16_t>(code));}return jsUTF8(result);
    },{},"fromCharCode",1);
    JSPropertyDescriptor property;property.value=fromCharCode;property.writable=property.configurable=true;constructor.defineProperty("fromCharCode",property);constructor.retainForHeapLifetime();weak=JSWeakValue(constructor);return constructor;
}
JSValue initialMathObject(){
    auto math=JSValue::object();
    for(const auto* name:{"sin","cos","ceil","sqrt","round","abs","acos","asin","floor","tan","atan","exp","log","log2","trunc"}){
        auto function=JSValue::function(+[](const JSValue&,const std::vector<JSValue>& args,const std::vector<JSValue>& captures)->JSValue{
            const auto input=(args.empty()?JSValue{}:args[0]).toNumber();
            if(captures[0].strictEquals("sin"))return JSNumberMath::sin(input);
            if(captures[0].strictEquals("cos"))return JSNumberMath::cos(input);
            if(captures[0].strictEquals("acos"))return JSNumberMath::acos(input);
            if(captures[0].strictEquals("asin"))return JSNumberMath::asin(input);
            if(captures[0].strictEquals("tan"))return JSNumberMath::tan(input);
            if(captures[0].strictEquals("atan"))return JSNumberMath::atan(input);
            if(captures[0].strictEquals("exp"))return JSNumberMath::exp(input);
            if(captures[0].strictEquals("log"))return JSNumberMath::log(input);
            if(captures[0].strictEquals("log2"))return JSNumberMath::log2(input);
            if(captures[0].strictEquals("sqrt"))return std::sqrt(input);
            if(captures[0].strictEquals("abs"))return std::fabs(input);
            if(captures[0].strictEquals("floor"))return std::floor(input);
            if(captures[0].strictEquals("trunc"))return std::trunc(input);
            if(captures[0].strictEquals("round")){
                if(!std::isfinite(input)||input==0)return input;
                const auto floor=std::floor(input);const auto result=input-floor>=0.5?floor+1:floor;
                return result==0&&input<0?-0.0:result;
            }
            return std::ceil(input);
        },{name},name,1);
        JSPropertyDescriptor d;d.value=function;d.writable=d.configurable=true;math.defineProperty(name,d);
    }

    auto power=JSValue::function(+[](const JSValue&,const std::vector<JSValue>& args,const std::vector<JSValue>&)->JSValue{
        const auto x=(args.empty()?JSValue{}:args[0]).toNumber();
        const auto y=(args.size()<2?JSValue{}:args[1]).toNumber();
        return JSNumberMath::pow(x,y);
    },{},"pow",2);
    JSPropertyDescriptor powerProperty;powerProperty.value=power;powerProperty.writable=powerProperty.configurable=true;math.defineProperty("pow",powerProperty);
    auto multiply=JSValue::function(+[](const JSValue&,const std::vector<JSValue>& args,const std::vector<JSValue>&)->JSValue{
        const auto uint32=[](double value)->std::uint32_t{if(!std::isfinite(value)||value==0)return 0;auto n=std::fmod(std::trunc(value),4294967296.0);if(n<0)n+=4294967296.0;return static_cast<std::uint32_t>(n);};
        const auto left=uint32((args.empty()?JSValue{}:args[0]).toNumber());
        const auto right=uint32((args.size()<2?JSValue{}:args[1]).toNumber());
        return std::bit_cast<std::int32_t>(left*right);
    },{},"imul",2);
    JSPropertyDescriptor multiplyProperty;multiplyProperty.value=multiply;multiplyProperty.writable=multiplyProperty.configurable=true;math.defineProperty("imul",multiplyProperty);
    JSPropertyDescriptor ln2;ln2.value=0x1.62e42fefa39efp-1;math.defineProperty("LN2",ln2);

    auto atan2=JSValue::function(+[](const JSValue&,const std::vector<JSValue>& args,const std::vector<JSValue>&)->JSValue{
        // Both conversions are observable, in y/x order, even when y is NaN.
        const auto y=(args.empty()?JSValue{}:args[0]).toNumber();
        const auto x=(args.size()<2?JSValue{}:args[1]).toNumber();
        return JSNumberMath::atan2(y,x);
    },{},"atan2",2);
    JSPropertyDescriptor atan2Property;atan2Property.value=atan2;atan2Property.writable=atan2Property.configurable=true;math.defineProperty("atan2",atan2Property);
    // Exact binary64 Math.PI; the omitted descriptor attributes default to false.
    JSPropertyDescriptor pi;pi.value=0x1.921fb54442d18p+1;math.defineProperty("PI",pi);
    JSPropertyDescriptor sqrt2;sqrt2.value=0x1.6a09e667f3bcdp+0;math.defineProperty("SQRT2",sqrt2);
    auto maximum=JSValue::function(+[](const JSValue&,const std::vector<JSValue>& args,const std::vector<JSValue>&)->JSValue{
        // Conversion of later arguments is observable even after an earlier NaN.
        std::vector<double> numbers;numbers.reserve(args.size());for(const auto& value:args)numbers.push_back(value.toNumber());
        double result=-std::numeric_limits<double>::infinity();
        for(const auto number:numbers){if(std::isnan(number))return number;if(number>result||(number==0&&result==0&&!std::signbit(number)))result=number;}
        return result;
    },{},"max",2);
    JSPropertyDescriptor maximumProperty;maximumProperty.value=maximum;maximumProperty.writable=maximumProperty.configurable=true;math.defineProperty("max",maximumProperty);
    auto minimum=JSValue::function(+[](const JSValue&,const std::vector<JSValue>& args,const std::vector<JSValue>&)->JSValue{
        // ToNumber runs left to right for every argument before NaN is examined.
        std::vector<double> numbers;numbers.reserve(args.size());for(const auto& value:args)numbers.push_back(value.toNumber());
        double result=std::numeric_limits<double>::infinity();
        for(const auto number:numbers){if(std::isnan(number))return number;if(number<result||(number==0&&result==0&&std::signbit(number)))result=number;}
        return result;
    },{},"min",2);
    JSPropertyDescriptor minimumProperty;minimumProperty.value=minimum;minimumProperty.writable=minimumProperty.configurable=true;math.defineProperty("min",minimumProperty);
    auto random=JSValue::function(+[](const JSValue&,const std::vector<JSValue>&,const std::vector<JSValue>&)->JSValue{
        static thread_local std::mt19937_64 engine(std::random_device{}());return std::generate_canonical<double,53>(engine);
    },{},"random",0);
    JSPropertyDescriptor randomProperty;randomProperty.value=random;randomProperty.writable=randomProperty.configurable=true;math.defineProperty("random",randomProperty);
    JSPropertyDescriptor tag;tag.value="Math";tag.configurable=true;math.defineProperty(JSValue::wellKnownSymbol("toStringTag"),tag);return math;
}
}

JSValue nativeGlobalObject(){
    static thread_local JSWeakValue weak;
    if(const auto object=weak.lock();object&&object->isObject())return *object;
    auto object=JSValue::object(nullptr);JSPropertyDescriptor math;math.value=initialMathObject();math.writable=math.configurable=true;object.defineProperty("Math",math);
    JSPropertyDescriptor string;string.value=initialStringConstructor();string.writable=string.configurable=true;object.defineProperty("String",string);
    JSPropertyDescriptor array;array.value=JSValue::intrinsicArrayConstructor();array.writable=array.configurable=true;object.defineProperty("Array",array);
    JSPropertyDescriptor map;map.value=nativeMapConstructor();map.writable=map.configurable=true;object.defineProperty("Map",map);
    for (const auto& entry : std::initializer_list<std::pair<const char*, JSValue>>{
             {"WeakRef", nativeWeakRefConstructor()}, {"FinalizationRegistry", nativeFinalizationRegistryConstructor()}}) {
        JSPropertyDescriptor property; property.value = entry.second;
        property.writable = property.configurable = true; object.defineProperty(entry.first, property);
    }
    for(const auto& entry:std::initializer_list<std::pair<const char*,JSValue>>{{"Promise",nativePromiseConstructor()},{"performance",nativeHostPerformanceObject()},{"Number",nativeNumberConstructor()},{"Symbol",nativeSymbolConstructor()},{"JSON",nativeJSONObject()},{"Function",nativeFunctionConstructor()},{"Boolean",nativeBooleanConstructor()},{"Error",nativeErrorConstructor()},{"EvalError",nativeEvalErrorConstructor()},{"RangeError",nativeRangeErrorConstructor()},{"ReferenceError",nativeReferenceErrorConstructor()},{"SyntaxError",nativeSyntaxErrorConstructor()},{"TypeError",nativeTypeErrorConstructor()},{"URIError",nativeURIErrorConstructor()},{"Object",JSValue::intrinsicObjectConstructor()},{"WeakMap",nativeWeakMapConstructor()},{"Set",nativeSetConstructor()},{"ArrayBuffer",nativeArrayBufferConstructor()}}){
        JSPropertyDescriptor property;property.value=entry.second;property.writable=property.configurable=true;object.defineProperty(entry.first,property);
    }
    JSPropertyDescriptor parseInt;parseInt.value=nativeParseIntFunction();parseInt.writable=parseInt.configurable=true;object.defineProperty("parseInt",parseInt);
    for(const auto* name:{"isNaN","isFinite"}){
        auto function=JSValue::function(+[](const JSValue&,const std::vector<JSValue>& args,const std::vector<JSValue>& captures)->JSValue{
            const auto value=(args.empty()?JSValue{}:args[0]).toNumber();
            return captures[0].strictEquals("isNaN")?std::isnan(value):std::isfinite(value);
        },{name},name,1);
        JSPropertyDescriptor property;property.value=function;property.writable=property.configurable=true;object.defineProperty(name,property);
    }
    for(const auto& entry:std::initializer_list<std::pair<const char*,JSValue>>{{"Infinity",std::numeric_limits<double>::infinity()},{"NaN",std::numeric_limits<double>::quiet_NaN()},{"undefined",JSValue{}}}){
        JSPropertyDescriptor property;property.value=entry.second;object.defineProperty(entry.first,property);
    }
    constexpr const char* typedNames[]={"Int8Array","Uint8Array","Int16Array","Uint16Array","Int32Array","Uint32Array","Float32Array","Float64Array","Uint8ClampedArray"};
    for(std::size_t i=0;i<9;++i){JSPropertyDescriptor property;property.value=NativeArray_detail::constructor(i);property.writable=property.configurable=true;object.defineProperty(typedNames[i],property);}
    object.retainForHeapLifetime();weak=JSWeakValue(object);return object;
}
JSValue nativeGlobalBinding(const std::string& name){
    const auto global=nativeGlobalObject();
    if(!global.has(name))throw JSReferenceError(name+" is not defined");
    return global.get(name);
}
