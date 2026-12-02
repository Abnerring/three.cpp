#include "loaders/materialx/parse/MaterialXParser.h"
#include "core/JSGlobal.h"
#include "core/JSIterator.h"
#include <expat.h>
#include <algorithm>
#include <exception>
#include <memory>
#include <string_view>
#include <type_traits>
#include <vector>

namespace {
using Args = std::vector<JSValue>;
constexpr char separator = '\x1f';
constexpr const char* attributesSlot = "MaterialXParser.attributes";
constexpr const char* contentSlot = "MaterialXParser.content";

struct Name {
    std::string local, prefix, uri;
    std::string qualified() const { return prefix.empty() ? local : prefix + ":" + local; }
};

Name expandedName(std::string_view name) {
    const auto first = name.find(separator);
    if (first == name.npos) return {std::string(name), {}, {}};
    const auto uri = std::string(name.substr(0, first));
    name.remove_prefix(first + 1);
    const auto last = name.find(separator);
    return {std::string(name.substr(0, last)), last == name.npos ? "" : std::string(name.substr(last + 1)), uri};
}

JSValue elementPrototype() {
    auto proto = JSValue::object();
    proto.set("getAttribute", JSValue::function(+[](const JSValue& self, const Args& args, const Args&) -> JSValue {
        if (args.empty()) throw JSTypeError("getAttribute requires an attribute name");
        const auto value = self.getInternalSlot(attributesSlot).get(args[0].toString());
        return value.isUndefined() ? JSValue(nullptr) : value;
    }, {}, "getAttribute", 1));
    JSPropertyDescriptor descriptor;
    descriptor.getter = JSValue::function(+[](const JSValue& self, const Args&, const Args&) -> JSValue {
        struct Position { JSValue content; unsigned index; };
        std::vector<Position> pending{{self.getInternalSlot(contentSlot), 0}};
        std::string result;
        while (!pending.empty()) {
            auto& cursor = pending.back();
            if (cursor.index == cursor.content.length()) {
                pending.pop_back();
                continue;
            }
            const auto item = cursor.content.get(cursor.index++);
            if (item.type() == JSValue::Type::String) result += item.string();
            else pending.push_back({item.getInternalSlot(contentSlot), 0});
        }
        return result;
    });
    descriptor.enumerable = descriptor.configurable = true;
    proto.defineProperty("textContent", descriptor);
    return proto;
}

JSValue createElement(const JSValue& prototype, const Name& name, const JSValue& attrs) {
    auto element = JSValue::object(prototype);
    element.set("nodeName", name.qualified());
    element.set("tagName", name.qualified());
    element.set("localName", name.local);
    element.set("prefix", name.prefix.empty() ? JSValue(nullptr) : JSValue(name.prefix));
    element.set("namespaceURI", name.uri.empty() ? JSValue(nullptr) : JSValue(name.uri));
    element.set("nodeType", 1);
    element.set("children", JSValue::array());
    element.set("parentElement", nullptr);
    element.setInternalSlot(attributesSlot, attrs);
    element.setInternalSlot(contentSlot, JSValue::array());
    return element;
}

void append(JSValue list, const JSValue& item) { list.set(list.length(), item); }

// Keep exceptions on the C++ side of the Expat callbacks.
struct Document {
    std::unique_ptr<std::remove_pointer_t<XML_Parser>, decltype(&XML_ParserFree)> parser{
        XML_ParserCreateNS("UTF-8", separator), XML_ParserFree};
    JSValue prototype = elementPrototype(), root;
    std::vector<JSValue> stack;
    std::vector<std::pair<std::string,std::string>> declarations;
    std::exception_ptr failure;

    template<class Operation>
    static void handle(void* context, Operation op) noexcept {
        auto& document = *static_cast<Document*>(context);
        if (document.failure) return;
        try {
            op(document);
        } catch (...) {
            document.failure = std::current_exception();
            XML_StopParser(document.parser.get(), XML_FALSE);
        }
    }

    void open(const char* rawName, const char** attributes) {
        auto attrs = JSValue::object(nullptr);
        for (const auto& [key,value] : declarations) attrs.set(key,value);
        declarations.clear();
        for (; *attributes; attributes += 2) attrs.set(expandedName(attributes[0]).qualified(), attributes[1]);
        auto element = createElement(prototype, expandedName(rawName), attrs);
        if (stack.empty()) root = element;
        else {
            auto& parent = stack.back();
            element.set("parentElement", parent);
            append(parent.get("children"), element);
            append(parent.getInternalSlot(contentSlot), element);
        }
        stack.push_back(element);
    }

    JSValue parse(const std::string& source) {
        if (!parser) throw std::bad_alloc();
        XML_SetUserData(parser.get(), this);
        XML_SetReturnNSTriplet(parser.get(), 1);
        XML_SetNamespaceDeclHandler(parser.get(), +[](void* ctx, const char* prefix, const char* uri) {
            handle(ctx, [&](Document& doc) {
                doc.declarations.emplace_back(prefix ? std::string("xmlns:") + prefix : "xmlns", uri ? uri : "");
            });
        }, nullptr);
        XML_SetElementHandler(parser.get(), +[](void* ctx, const char* name, const char** attrs) {
            handle(ctx, [&](Document& doc) { doc.open(name, attrs); });
        }, +[](void* ctx, const char*) { handle(ctx, [](Document& doc) { doc.stack.pop_back(); }); });
        XML_SetCharacterDataHandler(parser.get(), +[](void* ctx, const char* str, int length) {
            handle(ctx, [&](Document& doc) {
                if (!doc.stack.empty())
                    append(doc.stack.back().getInternalSlot(contentSlot), std::string(str, length));
            });
        });
        size_t position = 0;
        do {
            const auto length = std::min<size_t>(source.size() - position, 64 * 1024);
            const auto status = XML_Parse(parser.get(), source.data() + position, static_cast<int>(length),
                                          position + length == source.size());
            if (failure) std::rethrow_exception(failure);
            if (status == XML_STATUS_ERROR) {
                const auto error = XML_GetErrorCode(parser.get());
                if (error == XML_ERROR_NO_MEMORY) throw std::bad_alloc();
                auto element = createElement(prototype, {"parsererror", {}, "http://www.mozilla.org/newlayout/xml/parsererror.xml"},
                                             JSValue::object(nullptr));
                append(element.getInternalSlot(contentSlot), XML_ErrorString(error));
                return element;
            }
            position += length;
        } while (position < source.size());
        return root;
    }
};
}

namespace MaterialXParser {
JSValue parseMaterialXNodeTree(const JSValue& nodeXML, const JSValue& createNode,
                               const JSValue& addNode, const JSValue& nodePath) {
    struct Frame { JSValue node; JSIteratorRecord children; };
    const auto enter = [&](const JSValue& xml, const JSValue& path) -> Frame {
        const auto node = createNode.call({}, {xml, path.isUndefined() ? JSValue("") : path});
        if (node.get("nodePath").toBoolean()) addNode.call({}, {node});
        return {node, getJSIterator(xml.get("children"))};
    };
    std::vector<Frame> stack{enter(nodeXML, nodePath)};
    try {
        for (;;) {
            auto& frame = stack.back();
            if (auto child = stepJSIterator(frame.children)) {
                stack.push_back(enter(*child, frame.node.get("nodePath")));
                continue;
            }
            const auto node = frame.node;
            stack.pop_back();
            if (stack.empty()) return node;
            const auto& parent = stack.back().node;
            parent.get("add").call(parent, {node});
        }
    } catch (...) {
        const auto error = std::current_exception();
        for (auto i = stack.rbegin(); i != stack.rend(); ++i) {
            if (!i->children.done) {
                try { closeJSIterator(i->children); } catch (...) {}
            }
        }
        std::rethrow_exception(error);
    }
}

JSValue parseMaterialXText(const JSValue& text, const JSValue& createNode, const JSValue& addNode) {
    const auto ctor = nativeGlobalObject().get("DOMParser");
    JSValue root;
    if (ctor.isUndefined()) root = Document{}.parse(text.toString());
    else {
        const auto parser = ctor.construct();
        root = parser.get("parseFromString").call(parser, {text, "application/xml"}).get("documentElement");
    }
    return parseMaterialXNodeTree(root, createNode, addNode);
}
}
