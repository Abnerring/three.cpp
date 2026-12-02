#include "animation/AnimationUtils.h"
#include "core/JSWeakMap.h"
#include "renderers/common/Info.h"
#include "utils.h"

#include <iostream>
#include <iterator>
#include <string>
#include <vector>

namespace {
using Args = std::vector<JSValue>;
JSValue call(const JSValue& receiver, const char* name, const Args& args = {}) {
    return receiver.get(name).call(receiver, args);
}
JSValue keys(const std::vector<std::string>& names) {
    auto array = JSValue::array();
    for (const auto& key : names) array.set(array.length(), key);
    return array;
}
JSValue copy(const JSValue& object) {
    auto result = JSValue::object();
    for (const auto& key : object.keys()) result.set(key, object.get(key));
    return result;
}
JSValue snapshot(const JSValue& info) {
    auto result = JSValue::object();
    for (const char* key : {"frame", "autoReset", "calls"}) result.set(key, info.get(key));
    for (const char* key : {"render", "compute", "memory"}) result.set(key, copy(info.get(key)));
    return result;
}
JSValue observe(const JSValue& fixture) {
    auto result = JSValue::object();
    auto messages = JSValue::array();
    ThreeUtils::setConsoleFunction(JSValue::function(+[](const JSValue&, const Args& args, const Args& captures) -> JSValue {
        auto output = captures[0];
        auto message = JSValue::array();
        for (const auto& arg : args) message.set(message.length(), arg);
        output.set(output.length(), message);
        return {};
    }, {messages}));
    result.set("messages", messages);
    const auto ctor = nativeInfoConstructor();
    auto info = ctor.construct();
    const auto other = ctor.construct();
    auto prototype = ctor.get("prototype");
    auto methods = JSValue::object();
    for (const auto& key : prototype.ownPropertyNames()) {
        const auto desc = *prototype.getOwnPropertyDescriptor(key);
        const auto fn = prototype.get(key);
        auto method = JSValue::object();
        method.set("name", fn.get("name"));
        method.set("length", fn.get("length"));
        method.set("writable", desc.writable.value_or(false));
        method.set("enumerable", desc.enumerable.value_or(false));
        method.set("configurable", desc.configurable.value_or(false));
        method.set("source", call(fn, "toString"));
        methods.set(key, method);
    }
    result.set("methods", methods);
    result.set("keys", keys(info.keys()));
    result.set("default", snapshot(info));
    result.set("weakMap", isNativeWeakMap(info.get("memoryMap")));
    auto separate = JSValue::object();
    for (auto key : {"render", "compute", "memory", "memoryMap"})
        separate.set(key, !info.get(key).strictEquals(other.get(key)));
    result.set("separate", separate);

    const auto textures = fixture.get("textures");
    auto sizes = JSValue::array();
    for (unsigned i = 0; i < textures.length(); ++i)
        sizes.set(i, call(info, "_getTextureMemorySize", {textures.get(i)}));
    result.set("sizes", sizes);

    const auto objects = fixture.get("objects"), steps = fixture.get("steps");
    auto records = JSValue::array();
    for (unsigned i = 0; i < steps.length(); ++i) {
        const auto step = steps.get(i), resource = objects.get(step.get("id"));
        auto record = JSValue::object();
        const auto memory = info.get("memory"), map = info.get("memoryMap");
        if (step.has("set")) {
            const auto fields = step.get("set");
            for (const auto& name : fields.keys()) {
                const auto split = name.find('.');
                if (split == std::string::npos) info.set(name, fields.get(name));
                else info.get(name.substr(0, split)).set(name.substr(split+1), fields.get(name));
            }
        } else if (step.has("overrideReset")) {
            info.set("reset", JSValue::function(+[](const JSValue& self, const Args&, const Args&) -> JSValue {
                self.get("render").set("drawCalls", 73);
                return {};
            }));
        } else {
            Args args;
            if (step.has("id")) args.push_back(resource);
            const auto extras = step.get("args");
            if (!extras.isUndefined()) for (unsigned j = 0; j < extras.length(); ++j) args.push_back(extras.get(j));
            try {
                const auto value = call(info, step.get("method").toString().c_str(), args);
                if (!value.isUndefined()) record.set("value", value);
            } catch (const JSTypeError&) {
                record.set("error", "TypeError");
            }
        }
        record.set("state", snapshot(info));
        record.set("sameMap", map.strictEquals(info.get("memoryMap")));
        record.set("sameMemory", memory.strictEquals(info.get("memory")));
        if (step.has("id")) record.set("entry", call(info.get("memoryMap"), "get", {resource}));
        records.set(i, record);
    }
    result.set("records", records);
    return result;
}
}

int main() {
    try {
        const std::string input(std::istreambuf_iterator<char>(std::cin), {});
        std::cout << observe(Animation_detail::parseJSON(input)).toJSON()->dump() << '\n';
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
