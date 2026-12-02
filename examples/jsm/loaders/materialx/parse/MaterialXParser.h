#pragma once
#include "core/JSValue.h"

namespace MaterialXParser {
JSValue parseMaterialXNodeTree(const JSValue& nodeXML, const JSValue& createNode,
                               const JSValue& addNode, const JSValue& nodePath = {});
// The native XML host supplies element names, qualified attributes, text and element children.
JSValue parseMaterialXText(const JSValue& text, const JSValue& createNode, const JSValue& addNode);
}
