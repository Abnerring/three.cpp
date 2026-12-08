#include "renderers/webgpu/nodes/WGSLNodeBuilder.h"

#include "constants.h"
#include "nodes/accessors/Camera.h"
#include "nodes/code/CodeNode.h"
#include "nodes/code/ExpressionNode.h"
#include "nodes/core/NodeBuilder.h"
#include "nodes/core/VarNode.h"
#include "renderers/webgpu/nodes/WGSLNodeParser.h"
#include "renderers/webgpu/utils/WebGPUTextureUtils.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace {
using Args = std::vector<JSValue>;

JSValue arg(const Args& args, std::size_t index, JSValue fallback = {}) {
    return index < args.size() && !args[index].isUndefined() ? args[index] : fallback;
}

JSValue call(const JSValue& object, const char* member, const Args& args = {}) {
    return object.get(member).call(object, args);
}

JSValue moduloMethod(const JSValue& builder, const std::string& method) {
    static constexpr std::pair<std::string_view, std::string_view> variants[] = {
        {"mod_float", "f32"}, {"mod_vec2", "vec2f"}, {"mod_vec3", "vec3f"}, {"mod_vec4", "vec4f"}
    };
    static thread_local JSWeakValue helpers[4];
    for (std::size_t i = 0; i < std::size(variants); ++i) {
        if (variants[i].first != method) continue;
        const auto name = "tsl_" + method;
        auto helper = helpers[i].lock();
        if (!helper || !helper->isObject()) {
            const std::string type(variants[i].second);
            const auto code = "fn " + name + "( x : " + type + ", y : " + type + " ) -> " + type +
                " { return x - y * floor( x / y ); }";
            helper = nativeCodeNodeConstructor().construct({code});
            helper->retainForHeapLifetime();
            helpers[i] = JSWeakValue(*helper);
        }
        call(*helper, "build", {builder});
        call(builder, "addInclude", {*helper});
        return name;
    }
    return {};
}

std::string typeName(std::string_view type) {
    static constexpr std::pair<std::string_view, std::string_view> types[] = {
        {"float", "f32"}, {"int", "i32"}, {"uint", "u32"}, {"color", "vec3<f32>"},
        {"vec2", "vec2<f32>"}, {"ivec2", "vec2<i32>"}, {"uvec2", "vec2<u32>"}, {"bvec2", "vec2<bool>"},
        {"vec3", "vec3<f32>"}, {"ivec3", "vec3<i32>"}, {"uvec3", "vec3<u32>"}, {"bvec3", "vec3<bool>"},
        {"vec4", "vec4<f32>"}, {"ivec4", "vec4<i32>"}, {"uvec4", "vec4<u32>"}, {"bvec4", "vec4<bool>"},
        {"mat2", "mat2x2<f32>"}, {"mat3", "mat3x3<f32>"}, {"mat4", "mat4x4<f32>"}
    };
    for (const auto& [key, value] : types) {
        if (key == type) return std::string(value);
    }
    return std::string(type);
}

bool isStorage(std::string_view type) {
    return type == "storageBuffer" || type == "indirectStorageBuffer";
}

bool isTexture(std::string_view type) {
    return type == "texture" || type == "texture3D" || type == "cubeTexture" || type == "storageTexture";
}

bool isDepthTexture(const JSValue& texture) {
    return texture.get("isDepthTexture").strictEquals(true);
}

bool isMultisampledDepthTexture(const JSValue& builder, const JSValue& texture) {
    if (!isDepthTexture(texture)) return false;
    const auto target = texture.get("renderTarget");
    if (target.isObject())
        return !texture.get("isArrayTexture").strictEquals(true) && target.get("samples").toNumber() >= 4;

    const auto renderer = builder.get("renderer");
    const auto backend = renderer.get("backend");
    if (backend.isObject()) {
        const auto lookup = backend.getInternalSlot("VulkanBackend.textureSampleCount");
        if (lookup.isCallable()) {
            // Standalone textures keep their allocated sample count when the active target changes.
            const auto samples = lookup.call(backend, {texture});
            if (!samples.isUndefined()) return samples.toNumber() > 1;
        }
    }
    return renderer.get("currentSamples").toNumber() >= 4;
}

bool supportsTextureComparison(const JSValue& builder, const JSValue& texture) {
    if (!isDepthTexture(texture) || texture.get("compareFunction").isNull()) return false;
    const auto renderer = builder.get("renderer");
    const auto compatibility = renderer.get("hasCompatibility");
    return compatibility.isCallable() &&
        compatibility.call(renderer, {nativeConstantsBinding("Compatibility").get("TEXTURE_COMPARE")}).toBoolean();
}

bool usesTextureLoad(const JSValue& builder, const JSValue& texture) {
    if (isMultisampledDepthTexture(builder, texture) || !call(builder, "getComponentTypeFromTexture", {texture}).strictEquals("float"))
        return true;
    // The backend does not expose WebGPU's optional float32-filterable feature.
    const bool comparison = supportsTextureComparison(builder, texture);
    if (texture.get("type").strictEquals(FloatType) &&
        !comparison)
        return true;
    return !comparison && texture.get("minFilter").strictEquals(NearestFilter) &&
        texture.get("magFilter").strictEquals(NearestFilter);
}

enum class TextureDimension { TwoD, TwoDArray, ThreeD, Cube };

TextureDimension textureDimension(const JSValue& texture) {
    if (texture.get("isCubeTexture").toBoolean()) return TextureDimension::Cube;
    if (texture.get("is3DTexture").toBoolean() || texture.get("isData3DTexture").toBoolean())
        return TextureDimension::ThreeD;
    if (texture.get("isArrayTexture").toBoolean() || texture.get("isDataArrayTexture").toBoolean())
        return TextureDimension::TwoDArray;
    return TextureDimension::TwoD;
}

const char* textureDimensionName(TextureDimension dimension) {
    switch (dimension) {
        case TextureDimension::TwoD: return "2d";
        case TextureDimension::TwoDArray: return "2d_array";
        case TextureDimension::ThreeD: return "3d";
        case TextureDimension::Cube: return "cube";
    }
    throw std::logic_error("WGSLNodeBuilder: unknown texture dimension");
}

std::string_view requireTexture(const JSValue& builder, const JSValue& texture, bool storageBinding = false) {
    if (!texture.isObject() || !texture.get("isTexture").strictEquals(true) ||
        texture.get("isCompressedTexture").toBoolean())
        throw std::invalid_argument("WGSLNodeBuilder: unsupported texture type");
    if (texture.get("isStorageTexture").strictEquals(true))
        return webGPUStorageTextureFormat(texture).name;
    if (storageBinding)
        throw std::invalid_argument("WGSLNodeBuilder: storage binding requires a StorageTexture");
    if (isDepthTexture(texture)) {
        const auto dimension = textureDimension(texture);
        if (dimension == TextureDimension::TwoDArray && isMultisampledDepthTexture(builder, texture))
            throw std::invalid_argument("WGSLNodeBuilder: WGSL does not support sampling multisampled depth arrays");
        if (dimension != TextureDimension::TwoD && dimension != TextureDimension::TwoDArray)
            throw std::invalid_argument("WGSLNodeBuilder: expected a 2D DepthTexture or depth array");
        return {};
    }
    const auto dimension = textureDimension(texture);
    const bool renderTargetTexture = texture.get("isRenderTargetTexture").strictEquals(true);
    if (texture.get("isFramebufferTexture").strictEquals(true) && dimension == TextureDimension::TwoD) return {};
    const bool dataVolume = dimension == TextureDimension::ThreeD && texture.get("isData3DTexture").strictEquals(true);
    const bool dataArray = dimension == TextureDimension::TwoDArray && texture.get("isDataArrayTexture").strictEquals(true);
    if (dimension != TextureDimension::TwoD && !renderTargetTexture && !dataVolume && !dataArray)
        throw std::invalid_argument("WGSLNodeBuilder: unsupported sampled color texture dimension");
    const auto type = texture.get("type");
    const auto format = texture.get("format");
    if (!(type.strictEquals(UnsignedByteType) || type.strictEquals(HalfFloatType) || type.strictEquals(FloatType)) ||
        !(format.strictEquals(RedFormat) || format.strictEquals(RGFormat) || format.strictEquals(RGBAFormat)))
        throw std::invalid_argument("WGSLNodeBuilder: unsupported sampled color texture format or type");
    return {};
}

const char* storageTextureAccess(const JSValue& node, std::string_view stage) {
    // WebGPU's getNodeAccess uses read-only access for texture nodes in both graphics stages.
    if (stage != "compute") return "read";
    const auto access = node.get("access");
    if (access.strictEquals("readOnly")) return "read";
    if (access.strictEquals("writeOnly")) return "write";
    if (access.strictEquals("readWrite")) return "read_write";
    throw std::invalid_argument("WGSLNodeBuilder: unknown storage texture access");
}

std::string wrapCoordinate(const std::string& coordinate, const JSValue& mode) {
    if (mode.strictEquals(RepeatWrapping)) return "fract( " + coordinate + " )";
    if (mode.strictEquals(MirroredRepeatWrapping))
        return "( 1.0 - abs( 1.0 - fract( " + coordinate + " * 0.5 ) * 2.0 ) )";
    return "clamp( " + coordinate + ", 0.0, 1.0 )";
}

std::string textureLayer(TextureDimension dimension, const JSValue& layer) {
    if (dimension == TextureDimension::TwoDArray) return layer.toBoolean() ? ", " + layer.toString() : ", 0";
    if (layer.toBoolean()) throw std::invalid_argument("WGSLNodeBuilder: a texture layer requires a 2D array texture");
    return {};
}

std::string textureLoad(const std::string& property, const std::string& uv, const std::string& level,
                        const std::string& layer) {
    return "textureLoad( " + property + ", " + uv + layer + ", u32( " + level + " ) )";
}

std::string textureDimensions(const JSValue& builder, const JSValue& texture,
                              const std::string& property, const std::string& level) {
    // Both sampled and storage views of a StorageTexture query the base extent.
    if (texture.get("isStorageTexture").strictEquals(true) || isMultisampledDepthTexture(builder, texture))
        return "textureDimensions( " + property + " )";
    return "textureDimensions( " + property + ", " + level + " )";
}

std::string nearestTextureSample(const JSValue& builder, const JSValue& texture, const std::string& property,
                                 std::string uv, const std::string& level, const std::string& layer,
                                 const JSValue& offset) {
    const bool is3D = textureDimension(texture) == TextureDimension::ThreeD;
    const std::string vectorType = is3D ? "vec3" : "vec2";
    const auto floatVector = vectorType + "<f32>";
    const auto uintVector = vectorType + "<u32>";
    const auto dimensions = textureDimensions(builder, texture, property, "u32( " + level + " )");
    const auto extent = floatVector + "( " + dimensions + " )";
    if (offset.toBoolean()) uv += " + " + floatVector + "( " + offset.toString() + " ) / " + extent;
    auto wrapped = wrapCoordinate("( " + uv + " ).x", texture.get("wrapS")) + ", " +
        wrapCoordinate("( " + uv + " ).y", texture.get("wrapT"));
    if (is3D) wrapped += ", " + wrapCoordinate("( " + uv + " ).z", texture.get("wrapR"));
    const auto texel = uintVector + "( clamp( floor( " + floatVector + "( " + wrapped + " ) * " + extent +
        " ), " + floatVector + "( 0.0 ), " + floatVector + "( " + dimensions + " - " + uintVector + "( 1u ) ) ) )";
    return textureLoad(property, texel, level, layer);
}

std::string multisampledDepthGather(const JSValue& builder, const JSValue& texture, const std::string& property,
                                   const std::string& uv, const JSValue& offset) {
    const auto expression = nativeExpressionNodeConstructor();
    const auto variable = nativeVarNodeConstructor();
    const auto extent = expression.construct({textureDimensions(builder, texture, property, "0u"), "uvec2"});
    const auto dimensions = call(variable.construct({extent}), "build", {builder}).toString();
    auto coordSnippet = "vec2<i32>( floor( " + uv + " * vec2<f32>( " + dimensions + " ) - 0.5 ) )";
    if (offset.toBoolean()) coordSnippet += " + " + offset.toString();
    const auto coord = call(variable.construct({expression.construct({coordSnippet, "ivec2"})}), "build", {builder}).toString();
    const auto coordMax = "vec2<i32>( " + dimensions + " ) - 1";
    const auto load = [&](int x, int y) {
        const auto texel = "clamp( " + coord + " + vec2<i32>( " + std::to_string(x) + ", " + std::to_string(y) +
            " ), vec2<i32>( 0 ), " + coordMax + " )";
        return textureLoad(property, texel, "0u", {});
    };
    return "vec4<f32>( " + load(0, 1) + ", " + load(1, 1) + ", " + load(1, 0) + ", " + load(0, 0) + " )";
}

bool isCustomStruct(const JSValue& uniform) {
    const auto node = uniform.get("node"), attribute = node.get("value");
    if (node.get("structTypeNode").isNull()) return false;
    if (!attribute.get("isBufferAttribute").toBoolean() && !attribute.get("isInstancedBufferAttribute").toBoolean()) return false;
    const auto array = attribute.get("array");
    return !array.toBoolean() || array.get("length").toNumber() <= attribute.get("itemSize").toNumber();
}

struct UniformLayout {
    std::size_t rows;
    std::size_t columns = 1;

    std::size_t alignment() const { return rows == 3 ? 16 : 4 * rows; }
    std::size_t columnStride() const { return columns == 1 ? 4 * rows : alignment(); }
    std::size_t size() const { return columns * columnStride(); }
};

UniformLayout uniformLayout(std::string_view type) {
    if (type == "uint" || type == "int" || type == "float") return {1};
    if (type == "color") return {3};
    for (std::size_t i = 2; i <= 4; ++i) {
        const auto n = static_cast<char>('0' + i);
        if ((type.starts_with("vec") || type.starts_with("uvec") || type.starts_with("ivec")) && type.back() == n)
            return {i};
        if (type.starts_with("mat") && type.back() == n) return {i, i};
    }
    throw std::invalid_argument("WGSLNodeBuilder: unsupported compute binding type " + std::string(type));
}

std::size_t alignTo(std::size_t size, std::size_t alignment) {
    return (size + alignment - 1) / alignment * alignment;
}

std::uint32_t toUint32(double value) {
    if (!std::isfinite(value)) return 0;
    constexpr double modulus = 4294967296.0;
    const auto reduced = std::fmod(std::trunc(value), modulus);
    return static_cast<std::uint32_t>(reduced < 0 ? reduced + modulus : reduced);
}

std::array<std::uint32_t, 3> workgroupSize(const JSValue& node) {
    const auto size = node.get("workgroupSize");
    std::array<std::uint32_t, 3> result{1, 1, 1};
    if (size.type() != JSValue::Type::Array || size.length() == 0 || size.length() > 3)
        throw std::invalid_argument("WGSLNodeBuilder: workgroupSize must have one to three elements");
    for (std::uint32_t i = 0; i < size.length(); ++i) {
        const auto value = size.get(JSValue(i));
        if (value.type() != JSValue::Type::Number || !(value.number() >= 1) ||
            value.number() > std::numeric_limits<std::uint32_t>::max() || std::trunc(value.number()) != value.number())
            throw std::invalid_argument("WGSLNodeBuilder: workgroupSize elements must be positive integers");
        result[i] = static_cast<std::uint32_t>(value.number());
    }
    return result;
}

struct Group {
    std::string name;
    double order;
    std::uint32_t nextBinding = 0;
    std::size_t uniformIndex = std::numeric_limits<std::size_t>::max();
    std::size_t uniformAlignment = 4;
    std::string uniformMembers;
};

Group& findGroup(std::vector<Group>& groups, const JSValue& uniform) {
    const auto name = uniform.get("groupNode").get("name").toString();
    return *std::find_if(groups.begin(), groups.end(), [&](const Group& group) { return group.name == name; });
}

std::string bindingDeclaration(std::uint32_t group, std::uint32_t binding) {
    return "@binding( " + std::to_string(binding) + " ) @group( " + std::to_string(group) + " )";
}

std::string structBinding(const std::string& name, const std::string& members, const std::string& access,
                          std::uint32_t group, std::uint32_t binding) {
    const auto type = name + "Struct";
    return "struct " + type + " {\n" + members + "\n};\n" + bindingDeclaration(group, binding) +
        " var<" + access + "> " + name + " : " + type + ";\n";
}

std::string getBindings(const JSValue& builder, std::initializer_list<const char*> stages,
                        std::vector<WGSLComputeUniformBinding>& uniformBindings,
                        std::vector<WGSLTextureBinding>* textureBindings,
                        std::vector<WGSLComputeStorageBinding>* computeStorageBindings,
                        std::vector<WGSLGraphicsStorageBinding>* graphicsStorageBindings) {
    std::vector<std::pair<JSValue, std::string_view>> uniforms;
    for (const auto* stage : stages) {
        const auto stageUniforms = builder.get("uniforms").get(stage);
        for (std::uint32_t i = 0; i < stageUniforms.length(); ++i)
            uniforms.emplace_back(stageUniforms.get(JSValue(i)), stage);
    }

    std::vector<Group> groups;
    for (const auto& [uniform, stage] : uniforms) {
        const auto node = uniform.get("groupNode");
        const auto name = node.get("name").toString();
        if (std::none_of(groups.begin(), groups.end(), [&](const Group& group) { return group.name == name; }))
            groups.push_back({name, node.get("order").toNumber()});
    }
    std::stable_sort(groups.begin(), groups.end(), [](const Group& a, const Group& b) { return a.order < b.order; });

    std::string declarations;
    std::vector<std::vector<std::string>> fieldNames;
    std::vector<std::string> textureNames;
    std::vector<std::string> storageNames;
    std::vector<std::string> uniformArrayNames;
    for (const auto& [uniform, stage] : uniforms) {
        const auto node = uniform.get("node");
        const auto inputType = uniform.get("type").toString();
        const auto name = uniform.get("name").toString();
        auto& group = findGroup(groups, uniform);
        const auto groupIndex = static_cast<std::uint32_t>(&group - groups.data());
        if (isTexture(inputType)) {
            if (!textureBindings)
                throw std::logic_error("WGSLNodeBuilder: expected texture bindings");
            const auto texture = node.get("value");
            const bool storageImage = inputType == "storageTexture";
            const auto storageFormat = requireTexture(builder, texture, storageImage);
            const std::string dimension = textureDimensionName(textureDimension(texture));
            if (std::find(textureNames.begin(), textureNames.end(), name) != textureNames.end()) continue;
            textureNames.push_back(name);
            std::uint32_t mipLevel = 0;
            if (storageImage) {
                const auto level = std::trunc(uniform.getInternalSlot("WGSLNodeBuilder.storageMipLevel").toNumber());
                if (!std::isfinite(level) || level < 0 || level > std::numeric_limits<std::uint32_t>::max())
                    throw JSRangeError("WGSLNodeBuilder: invalid storage texture mip level");
                // The storage binding selects a single mip view. Shader coordinates are relative to it.
                mipLevel = static_cast<std::uint32_t>(level);
            }
            std::optional<std::uint32_t> sampler;
            bool comparison = false;
            const auto gather = builder.get("_textureGatherSamplers").get(name);
            if (!storageImage && (dimension == "cube" || gather.toBoolean() || !usesTextureLoad(builder, texture))) {
                comparison = gather.strictEquals("comparison") ||
                    (gather.isUndefined() && supportsTextureComparison(builder, texture) && call(node, "isSampleCompare").toBoolean());
                sampler = group.nextBinding++;
                const auto samplerType = comparison ? "sampler_comparison" : "sampler";
                declarations += bindingDeclaration(groupIndex, *sampler) + " var " + name + "_sampler : " + samplerType + ";\n";
            }
            const auto image = group.nextBinding++;
            const auto type = storageImage ?
                "texture_storage_" + dimension + "<" + std::string(storageFormat) + ", " + storageTextureAccess(node, stage) + ">" :
                isDepthTexture(texture) ? (isMultisampledDepthTexture(builder, texture) ? "texture_depth_multisampled_2d" : "texture_depth_" + dimension) :
                "texture_" + dimension + "<" + typeName(call(builder, "getComponentTypeFromTexture", {texture}).toString()) + ">";
            declarations += bindingDeclaration(groupIndex, image) + " var " + name + " : " + type + ";\n";
            textureBindings->push_back({groupIndex, image, sampler, node, mipLevel, comparison});
        } else if (isStorage(inputType)) {
            if (std::find(storageNames.begin(), storageNames.end(), name) != storageNames.end()) continue;
            storageNames.push_back(name);
            const auto binding = group.nextBinding++;
            const auto attribute = computeStorageBindings ? node.get("value") : JSValue{};
            const bool readOnly = stage == "compute" ? node.get("access").strictEquals("readOnly")
                : stage == "vertex" || !node.get("isAtomic").strictEquals(true);
            const auto access = std::string(readOnly ? "storage, read" : "storage, read_write");
            auto type = typeName(call(node, "getNodeType", {builder}).toString());
            if (isCustomStruct(uniform)) {
                declarations += bindingDeclaration(groupIndex, binding) + " var<" + access + "> " + name + " : " + type + ";\n";
            } else {
                if (node.get("isAtomic").strictEquals(true)) type = "atomic<" + type + ">";
                declarations += structBinding(name, "\tvalue : array< " + type + " >", access, groupIndex, binding);
            }
            if (computeStorageBindings != nullptr)
                computeStorageBindings->push_back({groupIndex, binding, attribute, readOnly});
            else
                graphicsStorageBindings->push_back({groupIndex, binding, node});
        } else if (inputType == "buffer" && node.get("isArrayBufferNode").strictEquals(true)) {
            if (std::find(uniformArrayNames.begin(), uniformArrayNames.end(), name) != uniformArrayNames.end()) continue;
            uniformArrayNames.push_back(name);
            const auto type = node.get("bufferType").toString();
            const auto layout = uniformLayout(type);
            const auto stride = alignTo(layout.size(), layout.alignment());
            const auto count = node.get("bufferCount").toNumber();
            if (!(count > 0) || count > std::numeric_limits<std::uint32_t>::max() ||
                count != std::trunc(count) || stride % 16 != 0)
                throw std::invalid_argument("WGSLNodeBuilder: invalid uniform array size or stride");
            const auto arrayCount = static_cast<std::uint32_t>(count);
            const auto binding = group.nextBinding++;
            declarations += structBinding(name, "\tvalue : array< " + typeName(type) + ", " +
                std::to_string(arrayCount) + " >", "uniform", groupIndex, binding);
            uniformBindings.push_back({groupIndex, binding, stride * arrayCount, {{node, type, 0, arrayCount}}});
            fieldNames.emplace_back();
        } else {
            const auto layout = uniformLayout(inputType);
            if (group.uniformMembers.empty()) {
                group.uniformIndex = uniformBindings.size();
                uniformBindings.push_back({groupIndex, group.nextBinding++, 0, {}});
                fieldNames.emplace_back();
            } else {
                const auto& names = fieldNames[group.uniformIndex];
                if (std::find(names.begin(), names.end(), name) != names.end()) continue;
                group.uniformMembers += ",\n";
            }
            fieldNames[group.uniformIndex].push_back(name);
            auto& binding = uniformBindings[group.uniformIndex];
            const auto offset = alignTo(binding.byteSize, layout.alignment());
            binding.fields.push_back({node, inputType, offset, 0,
                group.name == "cameraIndex" && name == CameraNames::kIndexName && inputType == CameraNames::kIndexType});
            binding.byteSize = offset + layout.size();
            group.uniformAlignment = std::max(group.uniformAlignment, layout.alignment());
            group.uniformMembers += "\t" + name + " : " + typeName(inputType);
        }
    }

    for (const auto& group : groups) {
        if (group.uniformMembers.empty()) continue;
        auto& binding = uniformBindings[group.uniformIndex];
        binding.byteSize = alignTo(binding.byteSize, group.uniformAlignment);
        declarations += structBinding(group.name, group.uniformMembers, "uniform", binding.group, binding.binding);
    }
    return declarations;
}

std::string getStageParameters(const JSValue& builder, const char* stage);

std::string getStructs(const JSValue& builder, const char* stage) {
    const auto structs = builder.get("structs").get(stage);
    std::string code;
    for (std::uint32_t i = 0; i < structs.length(); ++i) {
        const auto entry = structs.get(JSValue(i));
        code += "struct " + entry.get("name").toString() + " {\n";
        const bool isOutput = entry.get("output").strictEquals(true);
        const auto members = entry.get("members");
        for (std::uint32_t j = 0; j < members.length(); ++j) {
            const auto member = members.get(JSValue(j));
            auto type = typeName(member.get("type").toString());
            if (member.get("atomic").toBoolean()) type = "atomic<" + type + ">";
            code += '\t';
            if (isOutput) code += "@location( " + member.get("index").toString() + " ) ";
            code += member.get("name").toString() + " : " + type + ",\n";
        }
        if (isOutput) {
            const auto builtins = getStageParameters(builder, "output");
            if (!builtins.empty()) code += "\t" + builtins + ",\n";
        }
        code += "};\n";
    }
    return code;
}

std::string getVars(const JSValue& builder, const Args& args) {
    const auto vars = builder.get("vars").get(arg(args, 0));
    const auto global = arg(args, 1, false).toBoolean();
    std::string code;
    if (vars.isUndefined()) return code;
    for (std::uint32_t i = 0; i < vars.length(); ++i) {
        const auto variable = vars.get(JSValue(i));
        if (!global) code += "\t";
        code += call(builder, "getVar", {variable.get("type"), variable.get("name"), variable.get("count"),
                                         global ? "<private>" : ""}).toString() + ";\n";
    }
    return code;
}

JSValue getBuiltin(const JSValue& builder, const char* stage, const char* name,
                   const char* property, const char* type) {
    auto builtins = builder.get("_builtins").get(stage);
    builtins.set(property, std::string("@builtin(") + name + ") " + property + " : " + type);
    return property;
}

JSValue dispatch(const JSValue& receiver, const Args& args, const Args& captures) {
    auto builder = receiver;
    const auto& method = captures[0].string();
    const auto a = arg(args, 0);
    if (method == "getType") return typeName(a.toString());
    if (method == "getInstanceIndex") {
        if (builder.get("shaderStage").strictEquals("vertex"))
            return getBuiltin(builder, "vertex", "instance_index", "instanceIndex", "u32");
        return "instanceIndex";
    }
    if (method == "getVertexIndex") return getBuiltin(builder, "vertex", "vertex_index", "vertexIndex", "u32");
    if (method == "getFragCoord") return getBuiltin(builder, "fragment", "position", "fragCoord", "vec4<f32>").toString() + ".xy";
    if (method == "getFragDepth") return "output." + getBuiltin(builder, "output", "frag_depth", "depth", "f32").toString();
    if (method == "getFrontFacing") return getBuiltin(builder, "fragment", "front_facing", "frontFacing", "bool");
    if (method == "getOutputStructName") return "output";
    // WebGPU keeps the UV unchanged. The Vulkan upload handles the image's flipY flag.
    if (method == "isFlipY") return false;
    if (method == "generateStorageTextureLoad" || method == "generateTextureStore") {
        requireTexture(builder, a, true);
        const auto dimension = textureDimension(a);
        const auto property = arg(args, 1).toString();
        auto coord = arg(args, 2).toString();
        if (method == "generateTextureStore") {
            if (!builder.get("shaderStage").strictEquals("compute"))
                throw std::invalid_argument("WGSLNodeBuilder: storage textures are read-only in vertex and fragment shaders");
            const auto depth = arg(args, 3);
            if (dimension == TextureDimension::TwoDArray && !depth.toBoolean())
                throw std::invalid_argument("WGSLNodeBuilder: storage texture array writes require a layer");
            const auto layer = textureLayer(dimension, depth);
            return "textureStore( " + property + ", " + coord + layer + ", " + arg(args, 4).toString() + " )";
        }
        const auto layer = textureLayer(dimension, arg(args, 4));
        const auto vectorType = dimension == TextureDimension::ThreeD ? "vec3<i32>" : "vec2<i32>";
        coord = vectorType + ("( " + coord + " )");
        const auto offset = arg(args, 5);
        if (offset.toBoolean()) coord += " + " + offset.toString();
        return "textureLoad( " + property + ", " + coord + layer + " )";
    }
    if (method == "generateTextureGather" || method == "generateTextureGatherCompare") {
        requireTexture(builder, a);
        const auto dimension = textureDimension(a);
        if (dimension == TextureDimension::ThreeD)
            throw std::invalid_argument("WGSLNodeBuilder: texture gather requires a 2D texture or 2D texture array");
        const auto property = arg(args, 1).toString();
        const auto uv = arg(args, 2).toString();
        const auto layer = textureLayer(dimension, arg(args, 4));
        const auto offset = arg(args, 5);
        const bool compare = method == "generateTextureGatherCompare";
        if (isMultisampledDepthTexture(builder, a)) {
            if (compare)
                throw std::invalid_argument("WGSLNodeBuilder: multisampled depth textures cannot use a comparison sampler");
            return multisampledDepthGather(builder, a, property, uv, offset);
        }
        if (compare && !supportsTextureComparison(builder, a))
            throw std::invalid_argument("WGSLNodeBuilder: depth comparison requires a DepthTexture with a comparison function");

        // A gather needs a sampler even when ordinary sampling of this texture uses textureLoad.
        auto samplers = builder.get("_textureGatherSamplers");
        const auto samplerType = compare ? "comparison" : "regular";
        const auto sampler = samplers.get(property);
        if (!sampler.isUndefined() && !sampler.strictEquals(samplerType))
            throw std::invalid_argument("WGSLNodeBuilder: a texture binding cannot share regular and comparison gather samplers");
        samplers.set(property, samplerType);

        const auto value = arg(args, 3).toString();
        const auto extra = offset.toBoolean() ? ", " + offset.toString() : std::string{};
        const auto sampleArgs = property + ", " + property + "_sampler, " + uv + layer;
        if (compare) return "textureGatherCompare( " + sampleArgs + ", " + value + extra + " )";
        const auto component = isDepthTexture(a) ? std::string{} : value + ", ";
        return "textureGather( " + component + sampleArgs + extra + " )";
    }
    if (method == "generateTexture" || method == "generateTextureCompare" || method == "generateTextureLevel" ||
        method == "generateTextureBias" || method == "generateTextureGrad" ||
        method == "generateTextureSize" || method == "generateTextureLoad") {
        requireTexture(builder, a);
        const auto dimension = textureDimension(a);
        const auto property = arg(args, 1).toString();
        const auto coord = arg(args, 2).toString();
        if (method == "generateTextureSize") {
            const auto size = textureDimensions(builder, a, property, coord);
            // TextureSizeNode's public result is uvec2 even for a 3D texture.
            return dimension == TextureDimension::ThreeD ? size + ".xy" : size;
        }

        if (method == "generateTextureLoad") {
            if (dimension == TextureDimension::Cube)
                throw std::invalid_argument("WGSLNodeBuilder: cube textures require a sample direction");
            const auto level = arg(args, 3, nullptr), depth = arg(args, 4), offset = arg(args, 5);
            const auto layer = textureLayer(dimension, depth);
            return textureLoad(property, offset.toBoolean() ? coord + " + " + offset.toString() : coord,
                               level.isNull() ? "0u" : level.toString(), layer);
        }

        const bool basicSample = method == "generateTexture";
        const auto depth = arg(args, basicSample ? 3 : 4);
        const auto offset = arg(args, basicSample ? 4 : 5);
        const auto layer = textureLayer(dimension, depth);
        const bool fragment = builder.get("shaderStage").strictEquals("fragment");
        if (method == "generateTextureCompare") {
            if (isMultisampledDepthTexture(builder, a))
                throw std::invalid_argument("WGSLNodeBuilder: multisampled depth textures cannot use a comparison sampler");
            if (!supportsTextureComparison(builder, a))
                throw std::invalid_argument("WGSLNodeBuilder: depth comparison requires a DepthTexture with a comparison function");
            if (!fragment)
                throw std::invalid_argument("WGSLNodeBuilder: depth comparison requires the fragment stage");
            const auto compare = arg(args, 3).toString();
            const auto extra = offset.toBoolean() ? ", " + offset.toString() : std::string{};
            return "textureSampleCompare( " + property + ", " + property + "_sampler, " + coord + layer + ", " + compare + extra + " )";
        }

        const auto level = method == "generateTextureLevel" ? arg(args, 3).toString() : "0";
        const bool load = usesTextureLoad(builder, a);
        if ((method == "generateTextureBias" || method == "generateTextureGrad") && (!fragment || load || isDepthTexture(a)))
            throw std::invalid_argument("WGSLNodeBuilder: texture bias and gradient require filterable color textures in the fragment stage");
        if (dimension == TextureDimension::Cube && load) {
            // WGSL cube textures require a sampler even when both filters are nearest.
            const auto direction = offset.toBoolean() ? coord + " + vec3<f32>(" + offset.toString() + ")" : coord;
            return "textureSampleLevel( " + property + ", " + property + "_sampler, " +
                direction + ", f32( " + level + " ) )";
        }
        if (dimension == TextureDimension::Cube && offset.toBoolean())
            throw std::invalid_argument("WGSLNodeBuilder: a cube sample does not support a texel offset");
        if (load) return nearestTextureSample(builder, a, property, coord, level, layer, offset);
        if (method == "generateTextureGrad" && dimension == TextureDimension::ThreeD)
            throw std::invalid_argument("WGSLNodeBuilder: 3D textures require three-component gradients");

        std::string operation = "textureSampleLevel";
        std::string extra = isDepthTexture(a) ? ", u32( " + level + " )" : ", " + level;
        if (fragment && basicSample) {
            operation = "textureSample";
            extra.clear();
        } else if (fragment && method == "generateTextureBias") {
            operation = "textureSampleBias";
            extra = ", " + arg(args, 3).toString();
        } else if (fragment && method == "generateTextureGrad") {
            const auto gradients = arg(args, 3);
            operation = "textureSampleGrad";
            extra = ", " + gradients.get("0").toString() + ", " + gradients.get("1").toString();
        }
        if (offset.toBoolean() && (!basicSample || fragment)) extra += ", " + offset.toString();
        return operation + "( " + property + ", " + property + "_sampler, " + coord + layer + extra + " )";
    }
    if (method == "getInvocationLocalIndex") {
        builder.set("_invocationLocalIndex", true);
        return "invocationLocalIndex";
    }
    if (method == "isAvailable")
        return a.strictEquals("storageBuffer") || a.strictEquals("indirectStorageBuffer") || a.strictEquals("instance");
    if (method == "hasBuiltin") {
        const auto name = a.toString();
        return name == "globalId" || name == "localId" || name == "workgroupId" || name == "numWorkgroups";
    }
    if (method == "getUniformFromNode") {
        auto uniform = captures[1].get("getUniformFromNode").call(builder, args);
        const auto type = uniform.get("type").toString();
        if (isStorage(type) || type == "buffer") {
            const auto name = arg(args, 3, nullptr);
            uniform.set("name", name.toBoolean() ? name : JSValue("NodeBuffer_" + uniform.get("id").toString()));
        } else if (type == "storageTexture" && uniform.getInternalSlot("WGSLNodeBuilder.storageMipLevel").isUndefined()) {
            // Capture the selected mip on first registration, as the upstream binding does.
            const auto level = uniform.get("node").get("mipLevel");
            uniform.setInternalSlot("WGSLNodeBuilder.storageMipLevel", level.isUndefined() ? JSValue(0) : level);
        }
        return uniform;
    }
    if (method == "getPropertyName") {
        const auto name = a.get("name");
        if (a.get("isNodeVarying").strictEquals(true) && a.get("needsInterpolation").strictEquals(true) &&
            arg(args, 1, builder.get("shaderStage")).strictEquals("vertex"))
            return "varyings." + name.toString();
        if (!a.get("isNodeUniform").toBoolean()) return name;
        const auto type = a.get("type").toString();
        if (isTexture(type)) return name;
        if (isStorage(type) || type == "buffer") return isCustomStruct(a) ? name : JSValue(name.toString() + ".value");
        return a.get("groupNode").get("name").toString() + "." + name.toString();
    }
    if (method == "generateArrayDeclaration") return "array< " + typeName(a.toString()) + ", " + arg(args, 1).toString() + " >";
    if (method == "getVar") {
        const auto count = arg(args, 2, nullptr);
        const auto type = count.isNull() ? typeName(a.toString()) :
            call(builder, "generateArrayDeclaration", {a, count}).toString();
        return "var" + arg(args, 3, "").toString() + " " + arg(args, 1).toString() + " : " + type;
    }
    if (method == "getVars") return getVars(builder, args);
    if (method == "generateConstStatement") return "const " + arg(args, 1).toString();
    if (method == "generateLetStatement") return "let " + arg(args, 1).toString();
    if (method == "getBitcastMethod") return "bitcast<" + typeName(a.toString()) + ">";
    if (method == "getTernary") return "select( " + arg(args, 2).toString() + ", " + arg(args, 1).toString() + ", " + a.toString() + " )";
    if (method == "getScopedArray") {
        auto arrays = builder.get("_scopedArrays");
        const auto name = a.toString();
        if (!arrays.has(name)) {
            auto type = typeName(arg(args, 2).toString());
            if (arg(args, 4).toBoolean()) type = "atomic<" + type + ">";
            arrays.set(name, "var<" + arg(args, 1).toString() + "> " + name +
                      " : array< " + type + ", " + arg(args, 3).toString() + " >;\n");
        }
        return a;
    }
    if (method == "buildFunctionCode") {
        const auto layout = a.get("layout");
        const auto flow = call(builder, "flowShaderNode", {a});
        auto code = "fn " + layout.get("name").toString() + "( ";
        const auto inputs = layout.get("inputs");
        for (std::uint32_t i = 0; i < inputs.length(); ++i) {
            if (i != 0) code += ", ";
            const auto input = inputs.get(JSValue(i));
            code += input.get("name").toString() + " : " + typeName(input.get("type").toString());
        }
        code += " )";
        const auto type = layout.get("type").toString();
        if (type != "void") code += " -> " + typeName(type);
        code += " {\n" + flow.get("vars").toString() + flow.get("code").toString();
        if (type != "void" && flow.get("result").toBoolean()) code += "\treturn " + flow.get("result").toString() + ";\n";
        return code + "}\n";
    }
    if (method == "getMethod") {
        const auto name = a.toString();
        const auto output = arg(args, 1, nullptr);
        if (name == "mod" && !output.isNull()) {
            const auto helper = moduloMethod(builder, name + "_" + output.toString());
            if (!helper.isUndefined()) return helper;
        } else if (name.starts_with("mod_")) {
            const auto helper = moduloMethod(builder, name);
            if (!helper.isUndefined()) return helper;
        }
        static constexpr std::pair<std::string_view, std::string_view> names[] = {
            {"dFdx", "dpdx"}, {"dFdy", "- dpdy"}, {"inversesqrt", "inverseSqrt"},
            {"faceforward", "faceForward"}, {"floatBitsToUint", "bitcast<u32>"},
            {"intBitsToFloat", "bitcast<f32>"}, {"uintBitsToFloat", "bitcast<f32>"}
        };
        for (const auto& [from, to] : names) {
            if (name == from) return std::string(to);
        }
        return a;
    }
    throw std::logic_error("WGSLNodeBuilder: unknown method " + method);
}

JSValue createBuilder(const JSValue& object, const JSValue& renderer) {
    const auto base = nativeNodeBuilderConstructor();
    auto builder = base.construct({object, renderer, nativeWGSLNodeParserConstructor().construct()});
    auto prototype = JSValue::object(base.get("prototype"));
    for (const auto* name : {"getType", "getInstanceIndex", "getInvocationLocalIndex", "isAvailable",
         "hasBuiltin", "getUniformFromNode", "getPropertyName", "generateArrayDeclaration", "getVar", "getVars",
         "generateConstStatement", "generateLetStatement", "getBitcastMethod", "getTernary", "getScopedArray",
         "buildFunctionCode", "getMethod", "getVertexIndex", "getFragCoord", "getFragDepth", "getFrontFacing", "getOutputStructName", "isFlipY",
         "generateTexture", "generateTextureCompare", "generateTextureGather", "generateTextureGatherCompare",
         "generateTextureLevel", "generateTextureBias", "generateTextureGrad",
         "generateTextureSize", "generateTextureLoad", "generateStorageTextureLoad", "generateTextureStore"}) {
        prototype.set(name, JSValue::function(dispatch, {name, base.get("prototype")}, name, 0));
    }
    // Assembly runs after traversal so the C++ reflection layout and WGSL
    // declarations are built from the same resources in the same order.
    prototype.set("buildCode", JSValue::function(+[](const JSValue&, const Args&, const Args&) -> JSValue { return {}; }));
    builder.setPrototype(prototype);
    builder.set("allowEarlyReturns", true);
    builder.set("_scopedArrays", JSValue::object(nullptr));
    builder.set("_textureGatherSamplers", JSValue::object(nullptr));
    auto builtins = JSValue::object(nullptr);
    builtins.set("vertex", JSValue::object(nullptr));
    builtins.set("fragment", JSValue::object(nullptr));
    builtins.set("output", JSValue::object(nullptr));
    builder.set("_builtins", builtins);
    return builder;
}

void appendMember(std::string& members, const std::string& member) {
    if (!members.empty()) members += ",\n\t";
    members += member;
}

std::string getStageParameters(const JSValue& builder, const char* stage) {
    const auto builtins = builder.get("_builtins").get(stage);
    std::string parameters;
    for (const auto& property : builtins.ownPropertyNames())
        appendMember(parameters, builtins.get(property).toString());
    return parameters;
}

std::string getVertexInputs(const JSValue& builder, std::vector<WGSLVertexAttribute>& attributes) {
    auto parameters = getStageParameters(builder, "vertex");
    const auto inputs = call(builder, "getAttributesArray");
    for (std::uint32_t i = 0; i < inputs.length(); ++i) {
        const auto input = inputs.get(JSValue(i));
        WGSLVertexAttribute inputBinding{i, input.get("name").toString(), input.get("type").toString(),
                                         input.get("node"), {}};
        const auto attribute = inputBinding.resolve(builder.get("geometry"));
        if (!attribute.isObject())
            throw std::invalid_argument("WGSLNodeBuilder: missing vertex attribute " + inputBinding.name);
        inputBinding.inferredType = WGSLVertexAttribute::inferType(attribute);
        appendMember(parameters, "@location( " + std::to_string(i) + " ) " + inputBinding.name + " : " +
                     typeName(inputBinding.type));
        attributes.push_back(std::move(inputBinding));
    }
    return parameters;
}

std::string getVaryings(const JSValue& builder) {
    const auto varyings = builder.get("varyings");
    std::string members;
    std::uint32_t location = 0;
    for (std::uint32_t i = 0; i < varyings.length(); ++i) {
        const auto varying = varyings.get(JSValue(i));
        if (!varying.get("needsInterpolation").toBoolean()) {
            auto vars = builder.get("vars").get("vertex");
            if (vars.isUndefined()) {
                vars = JSValue::array();
                auto stageVars = builder.get("vars");
                stageVars.set("vertex", vars);
            }
            if (!call(vars, "includes", {varying}).toBoolean())
                call(vars, "push", {varying});
            continue;
        }
        const auto type = varying.get("type").toString();
        auto member = "@location( " + std::to_string(location++) + " )";
        const auto interpolation = varying.get("interpolationType");
        if (!interpolation.isNull()) {
            member += " @interpolate( " + interpolation.toString();
            const auto sampling = varying.get("interpolationSampling");
            if (!sampling.isNull()) member += ", " + sampling.toString();
            member += " )";
        } else if (type == "int" || type == "uint" || type.starts_with("ivec") || type.starts_with("uvec")) {
            member += " @interpolate(flat, either)";
        }
        appendMember(members, member + " " + varying.get("name").toString() + " : " + typeName(type));
    }
    return members;
}

std::string getStageFlow(const JSValue& builder, const char* stage, JSValue* value = nullptr) {
    auto code = builder.get("flowCode").get(stage).toString();
    const auto flows = builder.get("flowNodes").get(stage);
    for (std::uint32_t i = 0; i < flows.length(); ++i) {
        const auto node = flows.get(JSValue(i));
        const auto flow = call(builder, "getFlowData", {node});
        code += flow.get("code").toString();
        if (value) *value = flow.get("result");
    }
    return code;
}
} // namespace

JSValue WGSLVertexAttribute::resolve(const JSValue& geometry) const {
    return node.toBoolean() ? node.get("attribute") : call(geometry, "getAttribute", {name});
}

std::string WGSLVertexAttribute::inferType(const JSValue& attribute) {
    if (!attribute.isObject()) return {};
    const auto data = attribute.get("isInterleavedBufferAttribute").toBoolean() ? attribute.get("data") : attribute;
    if (!data.isObject() || !data.get("array").isObject()) return {};
    const auto type = call(NodeBuilder::prototype(), "getTypeFromAttribute", {attribute});
    return type.type() == JSValue::Type::String ? type.string() : std::string{};
}

std::vector<std::byte> WGSLComputeUniformBinding::bytes() const {
    std::vector<std::byte> result(byteSize);
    for (const auto& field : fields) {
        const auto value = field.node.get("value");
        const auto layout = uniformLayout(field.type);
        const bool integer = field.type == "uint" || field.type == "int" ||
            field.type.starts_with("uvec") || field.type.starts_with("ivec");
        const auto writeWord = [&](std::byte* destination, double number) {
            if (integer) {
                const auto word = toUint32(number);
                std::memcpy(destination, &word, sizeof(word));
            } else {
                const auto word = static_cast<float>(number);
                std::memcpy(destination, &word, sizeof(word));
            }
        };
        if (field.arrayCount) {
            const auto words = field.arrayCount * alignTo(layout.size(), layout.alignment()) / sizeof(float);
            if (value.get("length").toNumber() != static_cast<double>(words))
                throw std::invalid_argument("WGSLNodeBuilder: uniform array size changed after shader creation");
            for (std::size_t i = 0; i < words; ++i)
                writeWord(result.data() + field.offset + i * sizeof(float), value.get(JSValue(i)).toNumber());
            continue;
        }
        for (std::size_t column = 0; column < layout.columns; ++column) {
            for (std::size_t row = 0; row < layout.rows; ++row) {
                auto component = value;
                if (layout.columns > 1) {
                    component = value.get("elements").get(JSValue(static_cast<unsigned>(column * layout.rows + row)));
                } else if (layout.rows > 1) {
                    component = value.get(field.type == "color" ? std::string("rgb").substr(row, 1) :
                                                               std::string("xyzw").substr(row, 1));
                }
                auto* destination = result.data() + field.offset + column * layout.columnStride() + row * 4;
                writeWord(destination, component.toNumber());
            }
        }
    }
    return result;
}

WGSLComputeProgram buildWGSLComputeProgram(const JSValue& computeNode, const JSValue& renderer) {
    if (!computeNode.isObject() || !computeNode.get("isComputeNode").strictEquals(true))
        throw std::invalid_argument("WGSLNodeBuilder: compute() requires a TSL ComputeNode");
    WGSLComputeProgram result{};
    result.workgroupSize = workgroupSize(computeNode);
    auto builder = createBuilder(computeNode, renderer);
    builder.set("compute", computeNode);
    const auto onNodeBuilderCreated = renderer.get("debug").get("onNodeBuilderCreated");
    if (!onNodeBuilderCreated.isNull() && !onNodeBuilderCreated.isUndefined())
        onNodeBuilderCreated.call({}, {builder, computeNode});
    call(builder, "build");
    builder.set("shaderStage", "compute");
    const auto groups = getBindings(builder, {"compute"}, result.uniformBindings, &result.textureBindings,
                                     &result.storageBindings, nullptr);
    const auto& [x, y, z] = result.workgroupSize;
    const auto sx = std::to_string(x), sy = std::to_string(y), sz = std::to_string(z);
    auto source = call(builder, "getSignature").toString() + "\nvar<private> instanceIndex : u32;\n";
    const auto arrays = builder.get("_scopedArrays");
    for (const auto& key : arrays.ownPropertyNames()) source += arrays.get(key).toString();
    source += getStructs(builder, "compute") + groups;
    source += call(builder, "getVars", {"compute", true}).toString();
    source += call(builder, "getCodes", {"compute"}).toString();
    source += "\n@compute @workgroup_size( " + sx + ", " + sy + ", " + sz + " )\n"
        "fn main( @builtin(global_invocation_id) globalId : vec3<u32>,\n"
        "\t@builtin(workgroup_id) workgroupId : vec3<u32>,\n"
        "\t@builtin(local_invocation_id) localId : vec3<u32>,\n"
        "\t@builtin(num_workgroups) numWorkgroups : vec3<u32>";
    if (builder.get("_invocationLocalIndex").toBoolean())
        source += ",\n\t@builtin(local_invocation_index) invocationLocalIndex : u32";
    source += " ) {\n\tinstanceIndex = globalId.x\n"
              "\t\t+ globalId.y * ( " + sx + " * numWorkgroups.x )\n"
              "\t\t+ globalId.z * ( " + sx + " * numWorkgroups.x ) * ( " + sy + " * numWorkgroups.y );\n";
    source += getStageFlow(builder, "compute");
    result.source = std::move(source) + "}\n";
    builder.set("computeShader", result.source);
    result.updateNodes = builder.get("updateNodes");
    result.updateBeforeNodes = builder.get("updateBeforeNodes");
    result.updateAfterNodes = builder.get("updateAfterNodes");
    return result;
}

WGSLGraphicsProgram buildWGSLGraphicsProgram(const JSValue& object, const JSValue& renderer,
                                             const JSValue& scene, const JSValue& camera,
                                             const JSValue& lightsNode, const JSValue& material,
                                             const JSValue& clippingContext) {
    if (!object.isObject() || !object.get("geometry").isObject())
        throw std::invalid_argument("WGSLNodeBuilder: expected an object with material and geometry");
    const auto activeMaterial = material.isUndefined() ? object.get("material") : material;
    if (!activeMaterial.isObject())
        throw std::invalid_argument("WGSLNodeBuilder: expected an active material");
    auto builder = createBuilder(object, renderer);
    builder.set("material", activeMaterial);
    auto context = builder.get("context");
    context.set("material", activeMaterial);
    builder.set("scene", scene);
    builder.set("camera", camera);
    builder.set("lightsNode", lightsNode);
    builder.set("clippingContext", clippingContext);
    const auto onBuilderCreated = renderer.get("debug").get("onNodeBuilderCreated");
    if (onBuilderCreated.isCallable()) onBuilderCreated.call({}, {builder, object});
    call(builder, "build");

    WGSLGraphicsProgram result{};
    const auto bindings = getBindings(builder, {"fragment", "vertex"}, result.uniformBindings,
                                      &result.textureBindings, nullptr, &result.storageBindings);
    const auto vertexInputs = getVertexInputs(builder, result.attributes);
    const auto varyings = getVaryings(builder);
    auto vertexMembers = varyings;
    appendMember(vertexMembers, "@builtin(position) builtinClipSpace : vec4<f32>");
    auto fragmentInputs = varyings;
    const auto fragmentBuiltins = getStageParameters(builder, "fragment");
    if (!fragmentBuiltins.empty()) appendMember(fragmentInputs, fragmentBuiltins);
    const auto signature = call(builder, "getSignature").toString();
    JSValue vertexValue, fragmentValue;
    const auto vertexFlow = getStageFlow(builder, "vertex", &vertexValue);
    const auto fragmentFlow = getStageFlow(builder, "fragment", &fragmentValue);
    if (!vertexValue.toBoolean() || !fragmentValue.toBoolean())
        throw std::runtime_error("WGSLNodeBuilder: node material did not produce a vertex and fragment result");

    result.vertexSource = signature + getStructs(builder, "vertex") + bindings +
        "struct VaryingsStruct {\n\t" + vertexMembers + "\n};\n"
        "var<private> varyings : VaryingsStruct;\n" +
        call(builder, "getVars", {"vertex", true}).toString() +
        call(builder, "getCodes", {"vertex"}).toString() +
        "\n@vertex fn main( " + vertexInputs + " ) -> VaryingsStruct {\n" +
        vertexFlow + "\tvaryings.builtinClipSpace = " + vertexValue.toString() + ";\n"
        "\treturn varyings;\n}\n";

    builder.set("shaderStage", "fragment");
    const auto fragmentNodes = builder.get("flowNodes").get("fragment");
    const auto fragmentRoot = fragmentNodes.get(JSValue(fragmentNodes.length() - 1));
    const auto rootOutput = fragmentRoot.get("outputNode");
    const auto outputNode = rootOutput.isObject() ? rootOutput : fragmentRoot;
    std::string fragmentType, fragmentDeclarations, fragmentReturn;
    if (outputNode.get("isOutputStructNode").strictEquals(true)) {
        fragmentType = typeName(call(outputNode, "getNodeType", {builder}).toString());
        fragmentDeclarations = "var<private> output : " + fragmentType + ";\n";
        fragmentReturn = "\treturn " + fragmentValue.toString() + ";\n";
    } else {
        const auto outputType = call(builder, "getOutputType");
        const auto valueType = call(fragmentRoot, "getNodeType", {builder});
        fragmentValue = call(builder, "format", {fragmentValue, valueType, outputType});
        fragmentType = "OutputStruct";
        auto members = "@location(0) color : " + typeName(outputType.toString());
        const auto builtins = getStageParameters(builder, "output");
        if (!builtins.empty()) appendMember(members, builtins);
        fragmentDeclarations = "struct OutputStruct {\n\t" + members + "\n};\n"
            "var<private> output : OutputStruct;\n";
        fragmentReturn = "\toutput.color = " + fragmentValue.toString() + ";\n\treturn output;\n";
    }
    builder.set("shaderStage", nullptr);
    result.fragmentSource = signature + "diagnostic( off, derivative_uniformity );\n" +
        getStructs(builder, "fragment") + bindings + fragmentDeclarations +
        call(builder, "getVars", {"fragment", true}).toString() +
        call(builder, "getCodes", {"fragment"}).toString() +
        "\n@fragment fn main( " + fragmentInputs + " ) -> " + fragmentType + " {\n" +
        fragmentFlow + fragmentReturn + "}\n";
    builder.set("vertexShader", result.vertexSource);
    builder.set("fragmentShader", result.fragmentSource);
    result.updateNodes = builder.get("updateNodes");
    result.updateBeforeNodes = builder.get("updateBeforeNodes");
    result.updateAfterNodes = builder.get("updateAfterNodes");
    return result;
}
