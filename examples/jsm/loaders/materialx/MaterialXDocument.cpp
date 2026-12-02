#include "loaders/materialx/MaterialXDocument.h"
#include "core/JSError.h"
#include "core/JSIterator.h"
#include "core/JSMap.h"
#include "core/JSPromise.h"
#include "core/JSRegExp.h"
#include "loaders/ImageBitmapLoader.h"
#include "loaders/ImageLoader.h"
#include "loaders/LoaderUtils.h"
#include "loaders/materialx/MaterialXHextile.h"
#include "loaders/materialx/MaterialXLog.h"
#include "loaders/materialx/MaterialXNodeDefs.h"
#include "loaders/materialx/MaterialXNodeLibrary.h"
#include "loaders/materialx/MaterialXSurfaceMappings.h"
#include "loaders/materialx/MaterialXUtils.h"
#include "loaders/materialx/compile/MaterialXCompileRegistry.h"
#include "loaders/materialx/parse/MaterialXParser.h"
#include "materials/nodes/MeshBasicNodeMaterial.h"
#include "materials/nodes/MeshPhysicalNodeMaterial.h"
#include "math/Matrix3.h"
#include "math/Matrix4.h"
#include "nodes/accessors/Bitangent.h"
#include "nodes/accessors/Normal.h"
#include "nodes/accessors/Position.h"
#include "nodes/accessors/Tangent.h"
#include "nodes/accessors/TextureNode.h"
#include "nodes/accessors/UV.h"
#include "nodes/materialx/MaterialXNodes.h"
#include "nodes/tsl/TSLBase.h"
#include "textures/Texture.h"
#include <cmath>
#include <string_view>

namespace {
using Value = JSValue;
using Args = std::vector<Value>;
Value arg(const Args& a, size_t i, Value fallback = {}) {
    return i < a.size() && !a[i].isUndefined() ? a[i] : fallback;
}
Value invoke(const Value& object, const char* method, const Args& args = {}) {
    return object.get(method).call(object, args);
}
Value tsl(const char* name, const Args& args) {
    return nativeTSLBaseBinding(name).call({}, args);
}
Value fallback(const Value& value, const Value& other) {
    return value.toBoolean() ? value : other;
}
Value record(std::initializer_list<std::pair<const char*, Value>> fields) {
    auto result = Value::object();
    for (const auto& [key, value] : fields)
        result.set(key, value);
    return result;
}
void defineMethod(Value proto, const char* key, unsigned arity, Value::NativeFunction fn,
                  bool getter = false) {
    auto method = Value::function(fn, {key}, getter ? std::string("get ") + key : key, arity);
    JSPropertyDescriptor property;
    property.configurable = true;
    if (getter)
        property.getter = method;
    else {
        property.writable = true;
        property.value = method;
    }
    proto.defineProperty(key, property);
}
template <class Visitor> void visit(const Value& values, Visitor fn) {
    auto it = getJSIterator(values);
    while (auto value = stepJSIterator(it)) {
        try {
            fn(*value);
        } catch (...) {
            closeJSIterator(it, std::current_exception());
        }
    }
}
void spread(Value dst, const Value& src) {
    for (const auto& key : src.ownPropertyKeys()) {
        auto prop = src.getOwnPropertyDescriptor(key);
        if (prop && prop->enumerable.value_or(false)) {
            JSPropertyDescriptor field;
            field.writable = field.configurable = field.enumerable = true;
            field.value = src.get(key);
            dst.defineProperty(key, field);
        }
    }
}
Value identityArray(unsigned size) {
    auto result = Value::array();
    for (unsigned i = 0; i < size * size; ++i)
        result.set(std::to_string(i), i % (size + 1) == 0 ? 1 : 0);
    return result;
}
Value module() {
    static thread_local JSWeakValue cached;
    if (auto existing = cached.lock(); existing && existing->isObject())
        return *existing;
    auto types = Value::object();
    for (auto [key, type] : {std::pair{"integer", "int"},
                             {"float", "float"},
                             {"vector2", "vec2"},
                             {"vector3", "vec3"},
                             {"vector4", "vec4"},
                             {"color4", "vec4"},
                             {"color3", "color"},
                             {"matrix33", "mat3"},
                             {"matrix44", "mat4"}})
        types.set(key, nativeTSLBaseBinding(type));
    types.set("boolean", nullptr);
    auto channels = record({{"outx", 0},
                            {"outr", 0},
                            {"outy", 1},
                            {"outg", 1},
                            {"outz", 2},
                            {"outb", 2},
                            {"outw", 3},
                            {"outa", 3}});
    auto geom = record({{"Pobject", nativePositionBinding("positionLocal")},
                        {"Pworld", nativePositionBinding("positionWorld")},
                        {"Nobject", nativeNormalBinding("normalLocal")},
                        {"Nworld", nativeNormalBinding("normalWorld")},
                        {"Tobject", nativeTangentBinding("tangentLocal")},
                        {"Tworld", nativeTangentBinding("tangentWorld")},
                        {"Bobject", nativeBitangentBinding("bitangentLocal")},
                        {"Bworld", nativeBitangentBinding("bitangentWorld")}});
    auto value =
        record({{"types", types},
                {"channels", channels},
                {"geom", geom},
                {"identity3", identityArray(3)},
                {"identity4", identityArray(4)},
                {"compileRegistry", MaterialXCompileRegistry::createMaterialXCompileRegistry()}});
    value.retainForHeapLifetime();
    cached = JSWeakValue(value);
    return value;
}
Value parseVector(const Value& text) {
    auto result = Value::array();
    auto parts = invoke(text, "split", {createNativeRegExp(R"([,|\s])")});
    visit(parts, [&](const Value& part) {
        if (!part.strictEquals(""))
            invoke(result, "push", {invoke(part, "trim").toNumber()});
    });
    return result;
}
Args arrayArgs(const Value& array) {
    Args args;
    visit(array, [&](const Value& value) { args.push_back(value); });
    return args;
}
Value createValueNode(const Value& type, const Value& rawValue) {
    auto trimmed = invoke(rawValue, "trim");
    if (type.strictEquals("string") || type.strictEquals("filename"))
        return trimmed;
    if (type.strictEquals("boolean")) {
        const auto normalized = invoke(trimmed, "toLowerCase");
        return tsl("bool", {normalized.strictEquals("true") || normalized.strictEquals("1")});
    }
    if (type.strictEquals("matrix33") || type.strictEquals("matrix44")) {
        const unsigned size = type.strictEquals("matrix33") ? 3 : 4;
        auto values = parseVector(trimmed);
        Args args;
        if (values.length() == size * size) {
            for (unsigned r = 0; r < size; ++r)
                for (unsigned c = 0; c < size; ++c)
                    args.push_back(values.get(std::to_string(c * size + r)));
        } else
            args = arrayArgs(module().get(size == 3 ? "identity3" : "identity4"));
        return tsl(size == 3 ? "mat3" : "mat4", args);
    }
    auto ctor = module().get("types").get(type);
    return ctor.toBoolean() ? ctor.call({}, arrayArgs(parseVector(trimmed))) : tsl("float", {0});
}
bool hasDefault(const Value& input) {
    return !input.get("value").isUndefined() &&
           (!input.get("value").strictEquals("") || input.get("type").strictEquals("string"));
}
Value nodeAttribute(const Value& self, const Value& name) {
    auto v = invoke(self.get("nodeXML"), "getAttribute", {name});
    if (v.isNull() && self.get("element").strictEquals("materialx") &&
        name.strictEquals("colorspace"))
        return "lin_rec709";
    return v;
}
Value nodeGetter(const Value& self, const Args&, const Args& captures) {
    const auto& key = captures[0].string();
    if (key == "element")
        return self.get("nodeXML").get("nodeName");
    if (key == "nodeDef") {
        Value node = self;
        if (self.get("_nodeDef").isUndefined())
            node.set("_nodeDef", MaterialXNodeDefs::resolveNodeDef(self));
        return node.get("_nodeDef");
    }
    if (key == "isConst")
        return self.get("element").strictEquals("input") && !self.get("value").isNull() &&
               !self.get("type").strictEquals("filename");
    if (key == "hasReference")
        return !self.get("referencePath").isNull();
    if (key == "referencePath") {
        if (!self.get("nodeGraph").isNull() && !self.get("output").isNull()) {
            auto prefix = self.get("nodeGraph").toString() + "/";
            return prefix + self.get("output").toString();
        }
        if (!self.get("nodeName").isNull() || !self.get("interfaceName").isNull()) {
            auto graph = invoke(self, "getNodeGraph");
            auto scoped = self.get("nodeName");
            if (!scoped.toBoolean())
                scoped = self.get("interfaceName");
            if (graph.toBoolean() && scoped.toBoolean())
                return graph.get("nodePath").toString() + "/" + scoped.toString();
            if (!self.get("nodeName").isNull())
                return self.get("nodeName");
        }
        return nullptr;
    }
    return invoke(self, "getAttribute",
                  {key == "nodeGraph"       ? "nodegraph"
                   : key == "nodeName"      ? "nodename"
                   : key == "interfaceName" ? "interfacename"
                                            : key});
}
void logNode(const Value& node, const char* code, const std::string& message) {
    invoke(node.get("materialX").get("log"), "add",
           {nativeMaterialXLogCodes().get(code), message, node.get("name")});
}
Value getNode(Value self, Value out) {
    if (!self.get("node").isNull() && out.isNull())
        return self.get("node");
    auto category = self.get("element");
    auto channels = module().get("channels");
    if (category.strictEquals("separate2") || category.strictEquals("separate3") ||
        category.strictEquals("separate4"))
        return tsl("element",
                   {invoke(self, "getNodeByName", {"in"}), fallback(channels.get(out), 0)});
    auto type = self.get("type");
    bool channel = !category.strictEquals("input") && channels.has(out) &&
                   invoke(self, "hasDeclaredOutput", {out}).strictEquals(false);
    Value result;
    auto document = self.get("materialX");
    if (self.get("isConst").toBoolean())
        result = createValueNode(type, invoke(self, "getValue"));
    else if (self.get("hasReference").toBoolean()) {
        if (category.strictEquals("output") && self.get("output").toBoolean() && out.isNull())
            out = self.get("output");
        auto requested = category.strictEquals("input") && !self.get("nodeGraph").isNull() &&
                                 !self.get("output").isNull()
                             ? Value(nullptr)
                             : out;
        auto reference = invoke(document, "getMaterialXNode", {self.get("referencePath")});
        if (reference.toBoolean())
            result = invoke(reference, "getNode", {requested});
        else {
            logNode(self, "MISSING_REFERENCE",
                    "Missing MaterialX reference \"" + self.get("referencePath").toString() +
                        "\" from \"" + self.get("name").toString() + "\".");
            result = tsl("float", {0});
        }
    } else if (category.strictEquals("input") &&
               !invoke(self, "getAttribute", {"defaultgeomprop"}).isNull())
        result = invoke(document.get("compileContext"), "getGeomPropNode",
                        {invoke(self, "getAttribute", {"defaultgeomprop"})});
    else {
        if (!document.get("nodeResolver").isNull())
            result = invoke(document, "nodeResolver", {self, out});
        if (result.isNull() || result.isUndefined())
            result = MaterialXCompileRegistry::compileNodeFromRegistry(
                self, out, document.get("compileContext"));
    }
    if (result.isNull() || result.isUndefined()) {
        invoke(self, "logUnsupportedNode");
        result = tsl("float", {0});
    }
    if (channel)
        result = tsl("element", {result, fallback(channels.get(out), 0)});
    const auto resolved = channel ? Value("float") : type;
    if (resolved.strictEquals("boolean"))
        result = invoke(self, "toBooleanNode", {result});
    else if (resolved.strictEquals("string")) {
        if (result.type() != Value::Type::String)
            result = invoke(self, "getValue");
    } else {
        auto ctor = invoke(self, "getClassFromType", {resolved});
        if (!ctor.isNull())
            result = ctor.call({}, {result});
        else if (!resolved.isNull() && !resolved.isUndefined() &&
                 !resolved.strictEquals("multioutput")) {
            logNode(self, "INVALID_VALUE",
                    "Unexpected type \"" + resolved.toString() + "\" on node \"" +
                        self.get("name").toString() + "\".");
            result = tsl("float", {0});
        }
    }
    if (result.isObject() && !result.isCallable())
        result.set("name", self.get("name"));
    self.set("node", result);
    return result;
}

Value getTexture(Value node) {
    const auto document = node.get("materialX");
    auto uri =
        invoke(document, "resolveTextureURI",
               {fallback(invoke(node, "getRecursiveAttribute", {"fileprefix"}), "").toString() +
                node.get("value").toString()});
    bool svg = uri.type() == Value::Type::String &&
               !jsRegExpExec(createNativeRegExp(R"(\.svg(?:$|[?#]))", "i"), uri).isNull();
    auto parent = node.get("parent");
    auto source =
        parent.toBoolean() && parent.get("getTextureAddressModes").isCallable() ? parent : node;
    const auto modes = invoke(source, "getTextureAddressModes");
    auto key = uri.toString() + "|" + modes.get("u").toString() + "|" + modes.get("v").toString();
    auto cache = document.get("textureCache");
    if (invoke(cache, "has", {key}).toBoolean())
        return invoke(cache, "get", {key});
    auto loader = document.get(svg ? "imageLoader" : "textureLoader");
    auto url = uri;
    if (uri.toBoolean() && !svg) {
        auto handler = invoke(document.get("manager"), "getHandler", {uri});
        if (!handler.isNull()) {
            loader = handler;
            url = LoaderUtils::resolveURL(uri, document.get("path"));
        }
    }
    auto texture =
        nativeTextureNodeBinding("texture").call({}, {nativeTextureConstructor().construct()});
    auto image = texture.get("value");
    auto wrapping = MaterialXUtils::textureAddressModeWrapping();
    image.set("wrapS", wrapping.get(modes.get("u")));
    image.set("wrapT", wrapping.get(modes.get("v")));
    image.set("flipY", false);
    invoke(cache, "set", {key, texture});
    auto executor = Value::function(
        [](const Value&, const Args& args, const Args& cap) -> Value {
            const auto success = Value::function(
                [](const Value&, const Args& args, const Args& cap) -> Value {
                    auto texture = cap[0];
                    auto data = arg(args, 0);
                    auto value = texture.get("value");
                    if (data.get("isTexture").toBoolean()) {
                        value = invoke(data, "clone");
                        texture.set("value", value);
                        auto wrapping = MaterialXUtils::textureAddressModeWrapping();
                        value.set("wrapS", wrapping.get(cap[1].get("u")));
                        value.set("wrapT", wrapping.get(cap[1].get("v")));
                        if (!data.get("isCompressedTexture").strictEquals(true))
                            value.set("flipY", !data.get("flipY").toBoolean());
                    } else
                        value.set("image", data);
                    value.set("needsUpdate", true);
                    return cap[2].call({}, {});
                },
                {cap[0], cap[1], arg(args, 0)});
            const auto failure = Value::function(
                [](const Value&, const Args&, const Args& cap) -> Value {
                    invoke(cap[0].get("log"), "add",
                           {nativeMaterialXLogCodes().get("TEXTURE_LOAD_FAILED"),
                            "Failed to load texture \"" + cap[1].toString() + "\".", cap[2]});
                    return cap[3].call({}, {});
                },
                {cap[2], cap[3], cap[4], arg(args, 0)});
            invoke(cap[5], "load", {cap[6], success, {}, failure});
            return {};
        },
        {texture, modes, document, uri, node.get("name"), loader, url});
    invoke(document.get("pendingResources"), "push", {createNativePromise(executor)});
    return texture;
}
Value nodeMethod(const Value& receiver, const Args& a, const Args& caps) {
    const std::string_view key = caps[0].string();
    auto self = receiver;
    const auto first = arg(a, 0);
    if (key == "getAttribute")
        return nodeAttribute(self, first);
    if (key == "getRecursiveAttribute") {
        auto value = invoke(self.get("nodeXML"), "getAttribute", {first});
        if (value.isNull() && !self.get("parent").isNull())
            return invoke(self.get("parent"), "getRecursiveAttribute", {first});
        return value;
    }
    if (key == "getNodeGraph") {
        while (!self.isNull() && !self.get("element").strictEquals("nodegraph"))
            self = self.get("parent");
        return self;
    }
    if (key == "getRoot") {
        while (!self.get("parent").isNull())
            self = self.get("parent");
        return self;
    }
    if (key == "getValue")
        return self.get("value").toBoolean() ? invoke(self.get("value"), "trim") : Value("");
    if (key == "getVector")
        return parseVector(invoke(self, "getValue"));
    if (key == "getClassFromType")
        return fallback(module().get("types").get(first), nullptr);
    if (key == "toBooleanNode")
        return MaterialXUtils::toBooleanNode(first);
    if (key == "getNode")
        return getNode(self, arg(a, 0, nullptr));
    if (key == "getTexture")
        return getTexture(self);
    if (key == "hasDeclaredOutput")
        return !self.get("nodeDef").isNull() && self.get("nodeDef").get("outputs").has(first);
    if (key == "getNodeDefInputType" || key == "getDefaultInputNode") {
        const auto def = self.get("nodeDef");
        auto input = def.toBoolean() ? def.get("inputs").get(first) : Value{};
        if (key == "getNodeDefInputType")
            return input.toBoolean() ? input.get("type") : Value(nullptr);
        if (!input.toBoolean())
            return {};
        if (input.get("defaultgeomprop").toBoolean())
            return invoke(self.get("materialX").get("compileContext"), "getGeomPropNode",
                          {input.get("defaultgeomprop")});
        if (!hasDefault(input))
            return {};
        auto type = input.get("type");
        return createValueNode(type, input.get("value"));
    }
    if (key == "getDefaultInputNodes") {
        auto nodes = Value::object();
        auto def = self.get("nodeDef");
        if (def.isNull())
            return nodes;
        auto inputs = def.get("inputs");
        std::vector<std::pair<Value, Value>> entries;
        for (const auto& name : inputs.ownPropertyNames()) {
            auto prop = inputs.getOwnPropertyDescriptor(name);
            if (prop && prop->enumerable.value_or(false))
                entries.emplace_back(name, inputs.get(name));
        }
        for (const auto& [name, input] : entries) {
            if (!input.get("defaultgeomprop").toBoolean() && hasDefault(input)) {
                auto type = input.get("type");
                nodes.set(name, createValueNode(type, input.get("value")));
            }
        }
        return nodes;
    }
    if (key == "getColorSpaceNode") {
        auto from = invoke(self, "getAttribute", {"colorspace"});
        auto to = invoke(invoke(self, "getRoot"), "getAttribute", {"colorspace"});
        if (from.strictEquals("srgb_texture") && to.strictEquals("lin_rec709"))
            return nativeMaterialXNodesBinding("mx_srgb_texture_to_lin_rec709");
        return nullptr;
    }
    if (key == "logUnsupportedNode") {
        logNode(self, "UNSUPPORTED_NODE",
                "Unsupported MaterialX node category \"" + self.get("element").toString() +
                    "\" on \"" + self.get("name").toString() + "\".");
        return {};
    }
    if (key == "getTextureAddressMode") {
        if (invoke(self, "declaresInput", {first}).strictEquals(false))
            return "periodic";
        auto raw = invoke(self, "getNodeByName", {first});
        auto mode = MaterialXUtils::resolveTextureAddressMode(raw);
        if (mode.toBoolean())
            return mode;
        logNode(self, "INVALID_VALUE",
                "Unsupported texture address mode \"" + raw.toString() + "\" on input \"" +
                    first.toString() + "\". Expected constant, clamp, periodic, or mirror.");
        return "periodic";
    }
    if (key == "getTextureAddressModes")
        return record({{"u", invoke(self, "getTextureAddressMode", {"uaddressmode"})},
                       {"v", invoke(self, "getTextureAddressMode", {"vaddressmode"})}});
    if (key == "getChildByName") {
        auto it = getJSIterator(self.get("children"));
        while (auto v = stepJSIterator(it))
            if (v->get("name").strictEquals(first)) {
                closeJSIterator(it);
                return *v;
            }
        return {};
    }
    if (key == "getNodes" || key == "getInputTypes") {
        auto nodes = Value::object();
        visit(self.get("children"), [&](const Value& child) {
            if (key == "getNodes") {
                auto value = child.get("getNode").call(child, {child.get("output")});
                nodes.set(child.get("name"), value);
            } else {
                auto name = child.get("name");
                nodes.set(name, child.get("type"));
            }
        });
        return nodes;
    }
    if (key == "declaresInput")
        return !invoke(self, "getChildByName", {first}).isUndefined() ||
               self.get("nodeDef").isNull() || self.get("nodeDef").get("inputs").has(first);
    if (key == "getNodeByName") {
        auto child = invoke(self, "getChildByName", {first});
        if (child.toBoolean())
            return invoke(child, "getNode", {child.get("output")});
        if (invoke(self, "declaresInput", {first}).strictEquals(false)) {
            logNode(self, "UNKNOWN_INPUT",
                    "\"" + self.get("element").toString() + "\" reads input \"" + first.toString() +
                        "\", which nodedef \"" + self.get("nodeDef").get("name").toString() +
                        "\" does not declare. Using fallback 0.");
            return tsl("float", {0});
        }
        return invoke(self, "getDefaultInputNode", {first});
    }
    if (key == "getNodesByNames") {
        auto nodes = Value::array();
        for (const auto& name : a)
            invoke(nodes, "push", {invoke(self, "getNodeByName", {name})});
        return nodes;
    }
    if (key == "add") {
        auto child = first;
        child.set("parent", self);
        invoke(self.get("children"), "push", {child});
        return {};
    }
    throw std::logic_error("Unregistered MaterialX node method");
}
Value materialMethod(const Value& self, const Args& a, const Args& caps) {
    const std::string_view key = caps[0].string();
    auto first = arg(a, 0);
    if (key == "setMaterial") {
        auto mapper = MaterialXSurfaceMappings::getSurfaceMapper(self.get("element"));
        if (!mapper.toBoolean()) {
            invoke(self, "logUnsupportedNode");
            return {};
        }
        auto authored = invoke(self, "getNodes");
        auto combined = Value::object();
        spread(combined, invoke(self, "getDefaultInputNodes"));
        spread(combined, authored);
        invoke(mapper, "apply",
               {first, combined, self.get("materialX").get("log"), self.get("name"), authored,
                invoke(self, "getInputTypes")});
        return {};
    }
    if (key == "resolveSurfaceShaderNode") {
        if (first.get("hasReference").toBoolean())
            return fallback(
                invoke(self.get("materialX"), "getMaterialXNode", {first.get("referencePath")}),
                nullptr);
        if (first.get("nodeName").toBoolean())
            return fallback(
                invoke(self.get("materialX"), "getMaterialXNode", {first.get("nodeName")}),
                nullptr);
        return nullptr;
    }
    if (key == "toBasicMaterial") {
        auto material = nativeMeshBasicNodeMaterialConstructor().construct();
        material.set("name", self.get("name"));
        auto children = self.get("children");
        auto reversed = arrayArgs(children);
        for (auto it = reversed.rbegin(); it != reversed.rend(); ++it) {
            if (it->get("name").strictEquals("out")) {
                material.set("colorNode", invoke(*it, "getNode"));
                break;
            }
        }
        return material;
    }
    if (key == "toPhysicalMaterial") {
        auto material = nativeMeshPhysicalNodeMaterialConstructor().construct();
        material.set("name", self.get("name"));
        visit(self.get("children"), [&](const Value& child) {
            auto shader = invoke(self, "resolveSurfaceShaderNode", {child});
            if (shader.isNull()) {
                auto path = child.get("referencePath");
                if (!path.toBoolean())
                    path = fallback(child.get("nodeName"), "(unknown)");
                invoke(self.get("materialX").get("log"), "add",
                       {nativeMaterialXLogCodes().get("MISSING_REFERENCE"),
                        "Missing MaterialX reference \"" + path.toString() + "\" from \"" +
                            child.get("name").toString() + "\".",
                        child.get("name")});
            } else
                invoke(shader, "setMaterial", {material});
        });
        return material;
    }
    auto materials = Value::object();
    Args surfaces;
    visit(self.get("children"), [&](const Value& child) {
        if (child.get("element").strictEquals("surfacematerial") &&
            (!first.toBoolean() || child.get("name").strictEquals(first)))
            surfaces.push_back(child);
    });
    if (first.toBoolean() && surfaces.empty())
        invoke(self.get("materialX").get("log"), "add",
               {nativeMaterialXLogCodes().get("MISSING_MATERIAL"),
                "Could not find surfacematerial named \"" + first.toString() + "\"."});
    for (const auto& surface : surfaces) {
        auto material = invoke(surface, "toPhysicalMaterial");
        materials.set(material.get("name"), material);
    }
    if (materials.ownPropertyNames().empty())
        visit(self.get("children"), [&](const Value& child) {
            if (child.get("element").strictEquals("nodegraph")) {
                auto material = invoke(child, "toBasicMaterial");
                materials.set(material.get("name"), material);
            }
        });
    return materials;
}
Value nodeConstructor() {
    static thread_local JSWeakValue cached;
    if (auto existing = cached.lock(); existing && existing->isObject())
        return *existing;
    auto ctor = Value::constructor(
        [](const Value& receiver, const Args& a, const Args&) -> Value {
            auto self = receiver;
            self.set("materialX", arg(a, 0));
            self.set("nodeXML", arg(a, 1));
            auto path = arg(a, 2, "");
            self.set("nodePath", path.toBoolean()
                                     ? Value(path.toString() + "/" + self.get("name").toString())
                                     : self.get("name"));
            self.set("parent", nullptr);
            self.set("node", nullptr);
            self.set("children", Value::array());
            self.set("_nodeDef", {});
            return self;
        },
        {}, "MaterialXNode", 2);
    auto proto = ctor.get("prototype");
    for (const char* name :
         {"element", "nodeGraph", "nodeName", "interfaceName", "output", "name", "type", "value",
          "referencePath", "hasReference", "isConst", "nodeDef"})
        defineMethod(proto, name, 0, nodeGetter, true);
    for (auto [key, n] : {std::pair{"getNodeGraph", 0},
                          {"getRoot", 0},
                          {"hasDeclaredOutput", 1},
                          {"getNodeDefInputType", 1},
                          {"getDefaultInputNode", 1},
                          {"getDefaultInputNodes", 0},
                          {"getColorSpaceNode", 0},
                          {"logUnsupportedNode", 0},
                          {"getTextureAddressMode", 1},
                          {"getTextureAddressModes", 0},
                          {"getTexture", 0},
                          {"getClassFromType", 1},
                          {"toBooleanNode", 1},
                          {"getNode", 0},
                          {"getChildByName", 1},
                          {"getNodes", 0},
                          {"getInputTypes", 0},
                          {"declaresInput", 1},
                          {"getNodeByName", 1},
                          {"getNodesByNames", 0},
                          {"getValue", 0},
                          {"getVector", 0},
                          {"getAttribute", 1},
                          {"getRecursiveAttribute", 1},
                          {"add", 1}})
        defineMethod(proto, key, n, nodeMethod);
    for (auto [key, n] : {std::pair{"setMaterial", 1},
                          {"toBasicMaterial", 0},
                          {"resolveSurfaceShaderNode", 1},
                          {"toPhysicalMaterial", 0},
                          {"toMaterials", 0}})
        defineMethod(proto, key, n, materialMethod);
    ctor.retainForHeapLifetime();
    cached = JSWeakValue(ctor);
    return ctor;
}

Value documentDefs(Value self) {
    if (!self.get("documentNodeDefs").isNull())
        return self.get("documentNodeDefs");
    self.set("documentNodeDefs", Value::object());
    visit(invoke(self.get("nodesXLib"), "values"), [&](const Value& node) {
        if (!node.get("element").strictEquals("nodedef"))
            return;
        auto inputs = Value::object();
        auto outputs = Value::object();
        auto def = record({{"node", invoke(node, "getAttribute", {"node"})},
                           {"inputs", inputs},
                           {"outputs", outputs}});
        auto version = invoke(node, "getAttribute", {"version"});
        if (version.toBoolean())
            def.set("version", version);
        if (invoke(node, "getAttribute", {"isdefaultversion"}).strictEquals("true"))
            def.set("isdefaultversion", true);
        if (node.get("type").toBoolean() && !node.get("type").strictEquals("multioutput"))
            outputs.set("out", node.get("type"));
        visit(node.get("children"), [&](const Value& child) {
            if (child.get("element").strictEquals("output")) {
                auto name = child.get("name");
                outputs.set(name, child.get("type"));
            } else if (child.get("element").strictEquals("input")) {
                auto input = record({{"type", child.get("type")}});
                if (!child.get("value").isNull())
                    input.set("value", child.get("value"));
                auto geom = invoke(child, "getAttribute", {"defaultgeomprop"});
                if (geom.toBoolean())
                    input.set("defaultgeomprop", geom);
                inputs.set(child.get("name"), input);
            }
        });
        self.get("documentNodeDefs").set(node.get("name"), def);
    });
    return self.get("documentNodeDefs");
}
Value documentMethod(const Value& receiver, const Args& a, const Args& cap) {
    const std::string_view name = cap[0].string();
    auto self = receiver;
    if (name == "resolveTextureURI") {
        if (self.get("archiveResolver").toBoolean()) {
            auto uri = invoke(self, "archiveResolver", {arg(a, 0)});
            if (uri.toBoolean())
                return uri;
        }
        return arg(a, 0);
    }
    if (name == "waitForResources") {
        auto ready = invoke(nativePromiseConstructor(), "all", {self.get("pendingResources")});
        return invoke(
            ready, "then",
            {Value::function([](const Value&, const Args&, const Args&) -> Value { return {}; })});
    }
    if (name == "addMaterialXNode") {
        auto node = arg(a, 0);
        invoke(self.get("nodesXLib"), "set", {node.get("nodePath"), node});
        return {};
    }
    if (name == "getMaterialXNode") {
        auto names = Value::array();
        for (const auto& value : a)
            names.set(names.length(), value);
        return invoke(self.get("nodesXLib"), "get", {invoke(names, "join", {"/"})});
    }
    if (name == "getDocumentNodeDefs")
        return documentDefs(self);
    auto createNode = Value::function(
        [](const Value&, const Args& a, const Args& c) -> Value {
            return nodeConstructor().construct({c[0], arg(a, 0), arg(a, 1)});
        },
        {self}, "", 2);
    auto addNode = Value::function(
        [](const Value&, const Args& a, const Args& c) -> Value {
            return invoke(c[0], "addMaterialXNode", {arg(a, 0)});
        },
        {self}, "", 1);
    if (name == "parseNode")
        return MaterialXParser::parseMaterialXNodeTree(arg(a, 0), createNode, addNode,
                                                       arg(a, 1, ""));
    auto options = arg(a, 2, Value::object());
    self.set("nodeResolver", fallback(options.get("nodeResolver"), nullptr));
    self.set("documentNodeDefs", nullptr);
    auto root = MaterialXParser::parseMaterialXText(arg(a, 0), createNode, addNode);
    if (options.get("interfaceValidator").toBoolean())
        invoke(options, "interfaceValidator", {root, self.get("log")});
    auto materials = invoke(root, "toMaterials", {arg(a, 1, nullptr)});
    return record({{"materials", materials},
                   {"log", self.get("log").get("entries")},
                   {"errors", self.get("log").get("errors")},
                   {"warnings", self.get("log").get("warnings")}});
}
Value compileContext(Value uvSpace) {
    auto shared = module();
    const auto transformName = uvSpace.strictEquals("top-left") ? "mxFlipUvY" : "mxIdentityUv";
    auto transform = shared.get(transformName);
    if (transform.isUndefined()) {
        transform = Value::function(
            [](const Value&, const Args& a, const Args& c) -> Value {
                auto input = arg(a, 0);
                if (!c[0].strictEquals("top-left"))
                    return input;
                auto x = tsl("element", {input, 0});
                auto y = tsl("sub", {1, tsl("element", {input, 1})});
                return tsl("vec2", {x, y});
            },
            {uvSpace}, transformName, 1);
        shared.set(transformName, transform);
    }
    auto makeUV = Value::function(
        [](const Value&, const Args& a, const Args& c) -> Value {
            return c[0].call({}, {nativeUVBinding("uv").call({}, {arg(a, 0, 0)})});
        },
        {transform}, "getTexcoordNode", 0);
    auto geom = Value::function(
        [](const Value&, const Args& a, const Args& c) -> Value {
            auto name = arg(a, 0);
            auto match = jsRegExpExec(createNativeRegExp(R"(^UV(\d+)$)"), name);
            if (!match.isNull())
                return c[0].call({}, {match.get("1").toNumber()});
            return module().get("geom").get(name);
        },
        {makeUV}, "getGeomPropNode", 1);
    auto invert = shared.get("invertConstantMatrixValues");
    if (invert.isUndefined()) {
        invert = Value::function(
            [](const Value&, const Args& a, const Args&) -> Value {
                const auto values = arg(a, 0), size = arg(a, 1);
                if (values.type() != Value::Type::Array ||
                    (!size.strictEquals(3) && !size.strictEquals(4)) ||
                    values.length() != size.toNumber() * size.toNumber())
                    return nullptr;
                auto matrix = invoke(
                    (size.strictEquals(3) ? nativeMatrix3Constructor() : nativeMatrix4Constructor())
                        .construct(),
                    "setFromArray", {values});
                if (std::abs(invoke(matrix, "determinant").toNumber()) < 1e-8)
                    return nullptr;
                invoke(matrix, "invert");
                return invoke(matrix, "transpose").get("elements");
            },
            {}, "invertConstantMatrixValues", 2);
        shared.set("invertConstantMatrixValues", invert);
    }
    auto coord = shared.get("mxHextileCoord");
    if (coord.isUndefined()) {
        coord = Value::function(
            [](const Value&, const Args& a, const Args&) -> Value {
                return MaterialXHextile::mxHextileCoord(arg(a, 0), arg(a, 1), arg(a, 2), arg(a, 3),
                                                        arg(a, 4), arg(a, 5), arg(a, 6));
            },
            {}, "mxHextileCoord", 7);
        shared.set("mxHextileCoord", coord);
    }
    auto weights = shared.get("mxHextileComputeBlendWeights");
    if (weights.isUndefined()) {
        weights = Value::function(
            [](const Value&, const Args& a, const Args&) -> Value {
                return MaterialXHextile::mxHextileComputeBlendWeights(arg(a, 0), arg(a, 1),
                                                                      arg(a, 2));
            },
            {}, "mxHextileComputeBlendWeights", 3);
        shared.set("mxHextileComputeBlendWeights", weights);
    }
    return record({{"compileRegistry", shared.get("compileRegistry")},
                   {"nodeLibrary", MaterialXNodeLibrary::library()},
                   {"mxToBottomLeftUvSpace", transform},
                   {"mxFromBottomLeftUvSpace", transform},
                   {"getTexcoordNode", makeUV},
                   {"getGeomPropNode", geom},
                   {"mxTransformUv", nativeMaterialXNodesBinding("mx_transform_uv")},
                   {"mxHextileCoord", coord},
                   {"mxHextileComputeBlendWeights", weights},
                   {"invertConstantMatrixValues", invert},
                   {"IDENTITY_MAT3_VALUES", shared.get("identity3")},
                   {"IDENTITY_MAT4_VALUES", shared.get("identity4")}});
}
} // namespace

JSValue nativeMaterialXDocumentConstructor() {
    static thread_local JSWeakValue cached;
    if (auto ctor = cached.lock(); ctor && ctor->isConstructible())
        return *ctor;
    auto ctor = Value::constructor(
        [](const Value& receiver, const Args& a, const Args&) -> Value {
            auto self = receiver;
            auto manager = arg(a, 0), path = arg(a, 1), uvSpace = arg(a, 4, "bottom-left");
            self.set("manager", manager);
            self.set("path", path);
            self.set("log", arg(a, 2));
            self.set("archiveResolver", arg(a, 3, nullptr));
            if (uvSpace.isNull())
                uvSpace = "bottom-left";
            if (!uvSpace.strictEquals("bottom-left") && !uvSpace.strictEquals("top-left"))
                throw JSThrownValue(nativeErrorConstructor().construct(
                    {"Unsupported MaterialX uvSpace \"" + uvSpace.toString() +
                     "\". Expected \"bottom-left\" or \"top-left\"."}));
            self.set("uvSpace", uvSpace);
            self.set("nodesXLib", createNativeMap());
            auto image = nativeImageLoaderConstructor().construct({manager});
            self.set("imageLoader", image);
            invoke(image, "setPath", {path});
            auto bitmap = ImageBitmapLoader(manager).object();
            self.set("textureLoader", bitmap);
            invoke(bitmap, "setOptions", {record({{"imageOrientation", "none"}})});
            invoke(bitmap, "setPath", {path});
            self.set("textureCache", createNativeMap());
            self.set("pendingResources", Value::array());
            self.set("nodeResolver", nullptr);
            self.set("documentNodeDefs", nullptr);
            self.set("compileContext", compileContext(uvSpace));
            return self;
        },
        {}, "MaterialXDocument", 3);
    auto proto = ctor.get("prototype");
    for (auto [key, n] : {std::pair{"resolveTextureURI", 1},
                          {"waitForResources", 0},
                          {"addMaterialXNode", 1},
                          {"getMaterialXNode", 0},
                          {"getDocumentNodeDefs", 0},
                          {"parseNode", 1},
                          {"parse", 1}})
        defineMethod(proto, key, n, documentMethod);
    ctor.retainForHeapLifetime();
    cached = JSWeakValue(ctor);
    return ctor;
}
