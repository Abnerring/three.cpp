#include "core/JSJSON.h"
#include "loaders/materialx/parse/MaterialXParser.h"
#include <iostream>

namespace {
using Args = std::vector<JSValue>;

void record(JSValue events, const Args& values) {
    auto entry = JSValue::array();
    for (const auto& value : values) entry.set(entry.length(), value);
    events.set(events.length(), entry);
}

JSValue evaluate(const JSValue& input) {
    auto events = JSValue::array();
    auto result = JSValue::object();
    result.set("events", events);
    const auto create = JSValue::function(+[](const JSValue&, const Args& args, const Args& context) -> JSValue {
        const auto& xml = args.at(0);
        const auto& path = args.at(1);
        const auto name = xml.get("nodeName");
        auto details = JSValue::array();
        if (context[1].has("text")) {
            const auto read = xml.get("getAttribute");
            for (const auto* attr : {"name","value","missing","mx:filename","xmlns","xmlns:mx","constructor","__proto__"})
                details.set(details.length(), read.call(xml, {attr}));
            for (const auto* field : {"localName","prefix","namespaceURI","textContent"})
                details.set(details.length(), xml.get(field));
            const auto parent = xml.get("parentElement");
            details.set(details.length(), parent.isNull() ? parent : parent.get("nodeName"));
        }
        record(context[0], {"create",name,path,details});
        if (name.strictEquals(context[1].get("failCreate"))) throw std::runtime_error("create");
        auto node = JSValue::object();
        node.set("name", name);
        node.set("children", JSValue::array());
        node.set("nodePath", name.strictEquals("skip") ? JSValue("") : JSValue(path.toString()+"/"+name.toString()));
        node.set("add", JSValue::function(+[](const JSValue& self, const Args& args, const Args& c) -> JSValue {
            const auto child = args.at(0);
            record(c[0], {"attach",self.get("name"),child.get("name")});
            if (child.get("name").strictEquals(c[1].get("failAttach"))) throw std::runtime_error("attach");
            auto children = self.get("children");
            children.set(children.length(),child);
            return {};
        }, context));
        return node;
    }, {events,input});
    const auto add = JSValue::function(+[](const JSValue&, const Args& args, const Args& c) -> JSValue {
        record(c[0], {"register",args.at(0).get("nodePath")});
        if (args.at(0).get("name").strictEquals(c[1].get("failRegister"))) throw std::runtime_error("register");
        return {};
    }, {events,input});
    try {
        const auto root = input.has("text") ? MaterialXParser::parseMaterialXText(input.get("text"),create,add) :
            MaterialXParser::parseMaterialXNodeTree(input.get("tree"),create,add,input.get("path"));
        result.set("root",root);
    } catch (const std::exception& error) {
        result.set("error",error.what());
    }
    return result;
}
}

int main() {
    std::string line;
    while (std::getline(std::cin,line))
        std::cout << nativeJSONStringify(evaluate(nativeJSONParse(line))).string() << '\n';
}
