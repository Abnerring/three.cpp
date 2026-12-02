#include "loaders/materialx/MaterialXNodeInterfaceRegistry.h"
#include "core/JSJSON.h"

namespace {
// Split at nodedef boundaries to stay within compiler string-literal limits.
constexpr const char* rows[] = {
#include "loaders/materialx/MaterialXNodeInterfaceRegistryData.inc"
};
}

JSValue nativeMaterialXNodeInterfaceRegistry() {
    static thread_local JSWeakValue cached;
    if (const auto registry = cached.lock(); registry && registry->isObject()) return *registry;
    std::string json = "{\"nodedefs\":{";
    for (const auto* row : rows) {
        json += row;
        json += ',';
    }
    json.pop_back();
    json += "}}";
    auto registry = nativeJSONParse(json);
    registry.retainForHeapLifetime();
    cached = JSWeakValue(registry);
    return registry;
}
