#include "studio/character_asset.h"
#include "studio/spring_bone.h"

#define CGLTF_IMPLEMENTATION
#include <cgltf.h>

#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>

#include <nlohmann/json.hpp>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <memory>
#include <fstream>
#include <sstream>
#include <string_view>
#include <unordered_map>

namespace studio {
namespace {

const glm::vec3 vrmBasis{-1,1,-1};
glm::mat4 flipBasis(glm::mat4 m){
    glm::mat4 r(1);r[0][0]=r[2][2]=-1;
    return r*m*r;
}
glm::vec3 triple(const nlohmann::json& a,glm::vec3 fallback={}){
    return a.is_array() && a.size()==3?glm::vec3(a[0].get<float>(),a[1].get<float>(),a[2].get<float>()):fallback;
}

using Json = nlohmann::json;

struct CgltfDeleter {
    void operator()(cgltf_data* data) const {
        cgltf_free(data);
    }
};

using CgltfPtr = std::unique_ptr<cgltf_data, CgltfDeleter>;

using ExpressionWeights = std::array<std::unordered_map<std::size_t, std::vector<float>>,12>;

std::string cgltfError(cgltf_result result) {
    switch (result) {
    case cgltf_result_success: return "success";
    case cgltf_result_data_too_short: return "file is too short";
    case cgltf_result_unknown_format: return "unknown file format";
    case cgltf_result_invalid_json: return "invalid glTF JSON";
    case cgltf_result_invalid_gltf: return "invalid glTF data";
    case cgltf_result_invalid_options: return "invalid loader options";
    case cgltf_result_file_not_found: return "file not found";
    case cgltf_result_io_error: return "file I/O error";
    case cgltf_result_out_of_memory: return "out of memory";
    case cgltf_result_legacy_gltf: return "legacy glTF is unsupported";
    default: return "unknown loader error";
    }
}

template <typename T>
std::size_t pointerIndex(const T* pointer, const T* base, std::size_t count) {
    if (pointer == nullptr || pointer < base || pointer >= base + count) {
        return std::numeric_limits<std::size_t>::max();
    }
    return static_cast<std::size_t>(pointer - base);
}

const cgltf_accessor* findAttribute(
    const cgltf_attribute* attributes,
    cgltf_size count,
    cgltf_attribute_type type,
    cgltf_int setIndex = 0
) {
    for (cgltf_size i = 0; i < count; ++i) {
        if (attributes[i].type == type && attributes[i].index == setIndex) {
            return attributes[i].data;
        }
    }
    return nullptr;
}

bool readVec2(const cgltf_accessor* accessor, std::size_t index, glm::vec2& out) {
    std::array<cgltf_float, 2> value{};
    if (accessor == nullptr ||
        !cgltf_accessor_read_float(accessor, index, value.data(), value.size())) {
        return false;
    }
    out = {value[0], value[1]};
    return true;
}

bool readVec3(const cgltf_accessor* accessor, std::size_t index, glm::vec3& out) {
    std::array<cgltf_float, 3> value{};
    if (accessor == nullptr ||
        !cgltf_accessor_read_float(accessor, index, value.data(), value.size())) {
        return false;
    }
    out = {value[0], value[1], value[2]};
    return true;
}

bool readVec4(const cgltf_accessor* accessor, std::size_t index, glm::vec4& out) {
    std::array<cgltf_float, 4> value{};
    if (accessor == nullptr ||
        !cgltf_accessor_read_float(accessor, index, value.data(), value.size())) {
        return false;
    }
    out = {value[0], value[1], value[2], value[3]};
    return true;
}

bool readUvec4(const cgltf_accessor* accessor, std::size_t index, glm::uvec4& out) {
    std::array<cgltf_uint, 4> value{};
    if (accessor == nullptr ||
        !cgltf_accessor_read_uint(accessor, index, value.data(), value.size())) {
        return false;
    }
    out = {value[0], value[1], value[2], value[3]};
    return true;
}

bool readMat4(const cgltf_accessor* accessor, std::size_t index, glm::mat4& out) {
    std::array<cgltf_float, 16> value{};
    if (accessor == nullptr ||
        !cgltf_accessor_read_float(accessor, index, value.data(), value.size())) {
        return false;
    }
    out = glm::make_mat4(value.data());
    return true;
}

glm::vec4 jsonVec4(const Json& object, std::string_view key, glm::vec4 fallback) {
    const auto it = object.find(key);
    if (it == object.end() || !it->is_array() || it->size() < 4) {
        return fallback;
    }
    try {
        return {
            (*it)[0].get<float>(), (*it)[1].get<float>(),
            (*it)[2].get<float>(), (*it)[3].get<float>(),
        };
    } catch (const Json::exception&) {
        return fallback;
    }
}

float jsonFloat(const Json& object, std::string_view key, float fallback) {
    const auto it = object.find(key);
    if (it == object.end() || !it->is_number()) {
        return fallback;
    }
    return it->get<float>();
}

void addExpressionGroup(
    const Json& group,
    std::unordered_map<std::size_t, std::vector<float>>& destination,
    const cgltf_data& data
) {
    const auto binds = group.find("binds");
    if (binds == group.end() || !binds->is_array()) {
        return;
    }

    for (const Json& bind : *binds) {
        if (!bind.is_object()) {
            continue;
        }
        const std::size_t meshIndex = bind.value("mesh", data.meshes_count);
        const std::size_t targetIndex = bind.value("index", std::size_t{0});
        const float weight = bind.value("weight", 0.0f) * 0.01f;
        if (meshIndex >= data.meshes_count) {
            continue;
        }

        auto& weights = destination[meshIndex];
        weights.resize(
            std::max(weights.size(), targetIndex + 1),
            0.0f
        );
        weights[targetIndex] = std::clamp(weight, 0.0f, 1.0f);
    }
}

ExpressionWeights readExpressions(const Json& vrm, const cgltf_data& data) {
    ExpressionWeights result;
    if(vrm.contains("expressions")){
        const auto presets=vrm["expressions"].value("preset",Json::object());
        const std::array<std::string,12> names={"happy","angry","sad","relaxed","surprised","blinkLeft","blinkRight","aa","ih","ou","ee","oh"};
        for(size_t c=0;c<names.size();++c){
            auto key=names[c];
            if((c==5 || c==6) && !presets.contains(key)) key="blink";
            if(!presets.contains(key))continue;
            for(const auto& bind:presets[key].value("morphTargetBinds",Json::array())){
                auto node=bind.value("node",data.nodes_count), index=bind.value("index",size_t(-1));
                if(node>=data.nodes_count || !data.nodes[node].mesh)continue;
                size_t count=0;
                for(size_t p=0;p<data.nodes[node].mesh->primitives_count;++p)
                    count=std::max(count,data.nodes[node].mesh->primitives[p].targets_count);
                if(index>=count)continue;
                auto& weights=result[c][node];weights.resize(std::max(weights.size(),index+1));
                weights[index]+=std::clamp(bind.value("weight",0.f),0.f,1.f);
            }
        }
        return result;
    }
    const auto master = vrm.find("blendShapeMaster");
    if (master == vrm.end() || !master->is_object()) {
        return result;
    }
    const auto groups = master->find("blendShapeGroups");
    if (groups == master->end() || !groups->is_array()) {
        return result;
    }

    for (const Json& group : *groups) {
        if (!group.is_object()) {
            continue;
        }
        static const std::array<std::string,12> names = {"joy","angry","sorrow","fun","surprised","blink_l","blink_r","a","i","u","e","o"};
        auto name = group.value("presetName", "");
        if (name.empty() || name == "unknown") name = group.value("name","");
        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c){return char(std::tolower(c));});
        auto channel = std::find(names.begin(),names.end(),name);
        if (channel != names.end()) addExpressionGroup(group,result[channel-names.begin()],data);
    }
    return result;
}

glm::vec3 readMorphDelta(
    const cgltf_primitive& primitive,
    std::size_t vertexIndex,
    const std::vector<float>* weights,cgltf_attribute_type attribute=cgltf_attribute_type_position
) {
    glm::vec3 result{};
    if (weights == nullptr) {
        return result;
    }
    const std::size_t count = std::min<std::size_t>(
        primitive.targets_count,
        weights->size()
    );
    for (std::size_t targetIndex = 0; targetIndex < count; ++targetIndex) {
        const float weight = (*weights)[targetIndex];
        if (weight == 0.0f) {
            continue;
        }
        const cgltf_morph_target& target = primitive.targets[targetIndex];
        const cgltf_accessor* positions = findAttribute(
            target.attributes,
            target.attributes_count,
            attribute
        );
        glm::vec3 delta{};
        if (readVec3(positions, vertexIndex, delta)) {
            result += delta * weight;
        }
    }
    return result;
}

const std::vector<float>* expressionForMesh(
    const std::unordered_map<std::size_t, std::vector<float>>& expression,
    std::size_t meshIndex
) {
    const auto it = expression.find(meshIndex);
    return it == expression.end() ? nullptr : &it->second;
}

bool loadImages(const cgltf_data& data, CharacterAsset& asset, std::string& error) {
    asset.images.reserve(data.images_count);
    for (cgltf_size imageIndex = 0; imageIndex < data.images_count; ++imageIndex) {
        const cgltf_image& source = data.images[imageIndex];
        if (source.uri != nullptr || source.buffer_view == nullptr ||
            source.buffer_view->buffer == nullptr ||
            source.buffer_view->buffer->data == nullptr) {
            error = "Only images embedded in the VRM binary are supported.";
            return false;
        }

        const auto* bytes = static_cast<const stbi_uc*>(
            source.buffer_view->buffer->data
        ) + source.buffer_view->offset;
        int width = 0;
        int height = 0;
        int sourceComponents = 0;
        stbi_uc* decoded = stbi_load_from_memory(
            bytes,
            static_cast<int>(source.buffer_view->size),
            &width,
            &height,
            &sourceComponents,
            STBI_rgb_alpha
        );
        if (decoded == nullptr || width <= 0 || height <= 0) {
            error = "Failed to decode embedded character image " +
                std::to_string(imageIndex) + ".";
            stbi_image_free(decoded);
            return false;
        }

        CharacterImage image;
        image.name = source.name != nullptr ? source.name :
            "image_" + std::to_string(imageIndex);
        image.width = static_cast<std::uint32_t>(width);
        image.height = static_cast<std::uint32_t>(height);
        const std::size_t byteCount =
            static_cast<std::size_t>(width) *
            static_cast<std::size_t>(height) * 4;
        image.rgba.assign(decoded, decoded + byteCount);
        stbi_image_free(decoded);
        asset.images.push_back(std::move(image));
    }
    return true;
}

bool containsCaseInsensitive(std::string_view haystack, std::string_view needle) {
    if (needle.empty() || haystack.size() < needle.size()) {
        return false;
    }
    for (std::size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
        bool match = true;
        for (std::size_t j = 0; j < needle.size(); ++j) {
            char a = haystack[i + j];
            char b = needle[j];
            if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
            if (b >= 'A' && b <= 'Z') b = static_cast<char>(b - 'A' + 'a');
            if (a != b) {
                match = false;
                break;
            }
        }
        if (match) {
            return true;
        }
    }
    return false;
}

std::int32_t resolveTextureImage(
    const Json& textures,
    std::string_view key,
    const std::vector<std::int32_t>& textureImages
) {
    const auto it = textures.find(key);
    if (it == textures.end() || !it->is_number_integer()) {
        return -1;
    }
    const auto rawIndex = it->get<long long>();
    if (rawIndex < 0 || static_cast<std::size_t>(rawIndex) >= textureImages.size()) {
        return -1;
    }
    return textureImages[static_cast<std::size_t>(rawIndex)];
}

float sampleOutlineMask(
    const std::vector<CharacterImage>& images,
    std::int32_t imageIndex,
    const glm::vec2& uv
) {
    if (imageIndex < 0 || static_cast<std::size_t>(imageIndex) >= images.size()) {
        return 1.0f;
    }
    const CharacterImage& img = images[static_cast<std::size_t>(imageIndex)];
    if (img.width == 0 || img.height == 0 || img.rgba.size() < img.width * img.height * 4u) {
        return 1.0f;
    }
    const float u = uv.x - std::floor(uv.x);
    const float v = uv.y - std::floor(uv.y);
    const std::uint32_t x = std::min(
        static_cast<std::uint32_t>(u * static_cast<float>(img.width)),
        img.width - 1u
    );
    const std::uint32_t y = std::min(
        static_cast<std::uint32_t>(v * static_cast<float>(img.height)),
        img.height - 1u
    );
    const std::size_t pixelOffset =
        (static_cast<std::size_t>(y) * img.width + x) * 4u;
    return static_cast<float>(img.rgba[pixelOffset + 1]) / 255.0f;
}

void classifyMaterialFlags(CharacterMaterial& material) {
    std::uint32_t flags = CharacterMaterialFlag_None;
    if (containsCaseInsensitive(material.name, "eyehighlight")) {
        flags |= CharacterMaterialFlag_EyeHighlight | CharacterMaterialFlag_FaceOrEye;
    } else if (containsCaseInsensitive(material.name, "face") ||
               containsCaseInsensitive(material.name, "eye") ||
               containsCaseInsensitive(material.name, "mouth") ||
               containsCaseInsensitive(material.name, "brow") ||
               containsCaseInsensitive(material.name, "lash")) {
        flags |= CharacterMaterialFlag_FaceOrEye;
    }
    if (containsCaseInsensitive(material.name, "hair")) {
        flags |= CharacterMaterialFlag_Hair;
    }
    auto has=[&](const char* token){return containsCaseInsensitive(material.name,token);};
    if(has("skin") && !has("eye") && !has("brow") && !has("lash") && !has("hair")) {
        flags |= CharacterMaterialFlag_Skin;
        if(has("face")) flags |= CharacterMaterialFlag_FaceSkin;
    }
    if(has("iris") || has("瞳")) flags |= CharacterMaterialFlag_EyeIris;
    if(has("face") && !has("eye") && !has("brow") && !has("lash") && !has("hair") && !has("mouth")) flags |= CharacterMaterialFlag_FaceSkin|CharacterMaterialFlag_Skin;
    if(has("brow") || has("眉")) flags |= CharacterMaterialFlag_FaceBrow;
    material.flags = flags;
}

// AvatarSample's back-hair atlas has a sawtooth alpha boundary underneath the
// orange clip. Reconstruct that short arc from its neighboring column heights
// before mip generation, keeping strand tips elsewhere and the VRM on disk intact.
void softenClipHairline(CharacterImage& image) {
    int w = static_cast<int>(image.width), h = static_cast<int>(image.height);
    if (w < 64 || h < 64) return;
    auto alpha = [&](int x, int y) -> std::uint8_t& {
        return image.rgba[(static_cast<size_t>(y)*w+x)*4+3];
    };
    std::vector<int> edge(w, h/2);
    for (int x=w/8; x<w/2; ++x)
        for (int y=0; y<h/2; ++y)
            if (alpha(x,y)>127) { edge[x]=y; break; }
    const int radius = std::max(2,w/42);
    for (int x=w/5; x<9*w/20; ++x) {
        const float u = float(x)/w;
        const float blend = glm::smoothstep(0.20f,0.23f,u)*(1-glm::smoothstep(0.40f,0.45f,u));
        float sum=0, weight=0;
        for (int dx=-radius; dx<=radius; ++dx) {
            float k = float(radius+1-std::abs(dx));
            sum += k*edge[x+dx]; weight += k;
        }
        float boundary = glm::mix(float(edge[x]),sum/weight-h*0.010f,blend);
        for (int y=std::max(0,std::min(edge[x],int(boundary))-2);
             y<std::min(h,std::max(edge[x],int(boundary))+3); ++y)
            alpha(x,y) = static_cast<uint8_t>(255*glm::smoothstep(boundary-1,boundary+1,float(y)));
    }
}

void loadMaterials(const cgltf_data& data, const Json& vrm, CharacterAsset& asset) {
    asset.materials.resize(std::max<cgltf_size>(data.materials_count, 1));
    std::vector<std::int32_t> textureImages(data.textures_count, -1);
    for (cgltf_size i = 0; i < data.textures_count; ++i) {
        textureImages[i] = static_cast<std::int32_t>(pointerIndex(
            data.textures[i].image,
            data.images,
            data.images_count
        ));
        if (data.textures[i].image == nullptr ||
            data.textures[i].image < data.images ||
            data.textures[i].image >= data.images + data.images_count) {
            textureImages[i] = -1;
        }
    }

    for (cgltf_size i = 0; i < data.materials_count; ++i) {
        const cgltf_material& source = data.materials[i];
        CharacterMaterial& destination = asset.materials[i];
        destination.name = source.name != nullptr ? source.name :
            "material_" + std::to_string(i);
        destination.doubleSided = source.double_sided != 0;
        destination.transparent = source.alpha_mode == cgltf_alpha_mode_blend;
        destination.alphaCutoff = source.alpha_cutoff;
        destination.blendMode = source.alpha_mode == cgltf_alpha_mode_mask
            ? 1u
            : (source.alpha_mode == cgltf_alpha_mode_blend ? 2u : 0u);
        destination.zWrite = !destination.transparent;
        destination.renderQueue = destination.blendMode == 0u
            ? 2000
            : (destination.blendMode == 1u ? 2450 : 3000);
        if (source.has_pbr_metallic_roughness) {
            const auto& pbr = source.pbr_metallic_roughness;
            destination.baseColor = {
                pbr.base_color_factor[0], pbr.base_color_factor[1],
                pbr.base_color_factor[2], pbr.base_color_factor[3],
            };
            const std::size_t textureIndex = pointerIndex(
                pbr.base_color_texture.texture,
                data.textures,
                data.textures_count
            );
            if (textureIndex < textureImages.size()) {
                destination.mainImageIndex = textureImages[textureIndex];
            }
        }
        classifyMaterialFlags(destination);
    }

    const auto properties = vrm.find("materialProperties");
    if (properties == vrm.end() || !properties->is_array()) {
        return;
    }
    const std::size_t count = std::min(properties->size(), asset.materials.size());
    for (std::size_t i = 0; i < count; ++i) {
        const Json& property = (*properties)[i];
        if (!property.is_object()) {
            continue;
        }
        CharacterMaterial& material = asset.materials[i];
        if (property.contains("name") && property["name"].is_string()) {
            material.name = property["name"].get<std::string>();
        }
        material.mtoon = property.value("shader", "") == "VRM/MToon";
        material.renderQueue = property.value("renderQueue", material.renderQueue);

        const Json vectors = property.value("vectorProperties", Json::object());
        material.baseColor = jsonVec4(vectors, "_Color", material.baseColor);
        const glm::vec4 shade = jsonVec4(
            vectors,
            "_ShadeColor",
            glm::vec4(material.shadeColor, 1.0f)
        );
        material.shadeColor = glm::vec3(shade);
        const glm::vec4 emission = jsonVec4(
            vectors,
            "_EmissionColor",
            glm::vec4(material.emissionColor, 1.0f)
        );
        material.emissionColor = glm::vec3(emission);
        const glm::vec4 outline = jsonVec4(
            vectors,
            "_OutlineColor",
            glm::vec4(material.outlineColor, 1.0f)
        );
        material.outlineColor = glm::vec3(outline);

        const Json floats = property.value("floatProperties", Json::object());
        material.shadeShift = jsonFloat(floats, "_ShadeShift", 0.0f);
        material.shadeToony = jsonFloat(floats, "_ShadeToony", 0.9f);
        material.outlineWidth = jsonFloat(floats, "_OutlineWidth", 0.0f);
        material.outlineWidthMode = static_cast<std::uint32_t>(std::clamp(
            jsonFloat(floats, "_OutlineWidthMode", 0.0f),
            0.0f,
            2.0f
        ));
        material.alphaCutoff = jsonFloat(
            floats,
            "_Cutoff",
            material.alphaCutoff
        );
        material.blendMode = static_cast<std::uint32_t>(std::clamp(
            jsonFloat(floats, "_BlendMode", static_cast<float>(material.blendMode)),
            0.0f,
            3.0f
        ));
        material.cullMode = static_cast<std::uint32_t>(std::clamp(
            jsonFloat(floats, "_CullMode", 0.0f),
            0.0f,
            2.0f
        ));
        material.doubleSided = material.cullMode == 0u;
        material.zWrite = jsonFloat(
            floats,
            "_ZWrite",
            material.blendMode >= 2u ? 0.0f : 1.0f
        ) > 0.5f;
        material.transparent = material.blendMode >= 2u;

        const Json textures = property.value("textureProperties", Json::object());
        const std::int32_t mainTex = resolveTextureImage(textures, "_MainTex", textureImages);
        if (mainTex >= 0) {
            material.mainImageIndex = mainTex;
        }
        material.shadeImageIndex = resolveTextureImage(textures, "_ShadeTexture", textureImages);
        material.sphereAddImageIndex = resolveTextureImage(textures, "_SphereAdd", textureImages);
        material.emissionImageIndex = resolveTextureImage(textures, "_EmissionMap", textureImages);
        material.outlineWidthImageIndex = resolveTextureImage(textures, "_OutlineWidthTexture", textureImages);
        classifyMaterialFlags(material);
    }
}

bool loadNodesAndHumanoid(
    const cgltf_data& data,
    const Json& vrm,
    CharacterAsset& asset,
    std::string& error
) {
    asset.nodes.resize(data.nodes_count);
    for (cgltf_size i = 0; i < data.nodes_count; ++i) {
        const cgltf_node& source = data.nodes[i];
        CharacterNode& destination = asset.nodes[i];
        destination.name = source.name != nullptr ? source.name :
            "node_" + std::to_string(i);
        const std::size_t parent = pointerIndex(
            source.parent,
            data.nodes,
            data.nodes_count
        );
        destination.parentIndex = parent < data.nodes_count
            ? static_cast<std::int32_t>(parent)
            : -1;
        destination.restTranslation = {
            source.translation[0], source.translation[1], source.translation[2],
        };
        destination.restRotation = glm::quat(
            source.rotation[3],
            source.rotation[0],
            source.rotation[1],
            source.rotation[2]
        );
        destination.restScale = {
            source.scale[0], source.scale[1], source.scale[2],
        };
        std::array<cgltf_float, 16> local{};
        cgltf_node_transform_local(&source, local.data());
        destination.restLocalMatrix = glm::make_mat4(local.data());
        if(source.has_matrix){
            const auto& localMatrix=destination.restLocalMatrix;
            destination.restTranslation=glm::vec3(localMatrix[3]);
            auto axes=glm::mat3(localMatrix);
            destination.restScale={glm::length(axes[0]),glm::length(axes[1]),glm::length(axes[2])};
            if(glm::determinant(axes)<0)destination.restScale.x*=-1;
            for(int axis=0;axis<3;++axis){
                if(std::abs(destination.restScale[axis])<1.e-8f){error="Degenerate VRM node transform";return false;}
                axes[axis]/=destination.restScale[axis];
            }
            destination.restRotation=glm::normalize(glm::quat_cast(axes));
        }
        if(asset.vrm1){
            destination.restLocalMatrix=flipBasis(destination.restLocalMatrix);
            destination.restTranslation*=vrmBasis;
            destination.restRotation.x*=-1;destination.restRotation.z*=-1;
        }
    }

    const auto humanoid = vrm.find("humanoid");
    if (humanoid == vrm.end() || !humanoid->is_object()) {
        error = "The VRM0 humanoid section is missing.";
        return false;
    }
    const auto bones = humanoid->find("humanBones");
    if (bones == humanoid->end() || !(asset.vrm1?bones->is_object():bones->is_array())) {
        error = "The VRM0 humanoid bone map is missing.";
        return false;
    }
    for (const auto& [key,bone] : bones->items()) {
        if (!bone.is_object()) {
            continue;
        }
        std::string name = asset.vrm1?key:bone.value("bone", "");
        if(asset.vrm1) for(std::string side:{"left","right"}){
            if(name==side+"ThumbProximal") name=side+"ThumbIntermediate";
            else if(name==side+"ThumbMetacarpal") name=side+"ThumbProximal";
        }
        const std::size_t nodeIndex = bone.value("node", data.nodes_count);
        if (!name.empty() && nodeIndex < data.nodes_count) {
            asset.humanoidBones[name] = static_cast<std::uint32_t>(nodeIndex);
        }
    }
    if (!asset.humanoidBones.contains("hips") ||
        !asset.humanoidBones.contains("head") ||
        !asset.humanoidBones.contains("leftUpperArm") ||
        !asset.humanoidBones.contains("rightUpperArm")) {
        error = "The VRM0 humanoid map lacks required full-body bones.";
        return false;
    }
    return true;
}

bool appendJointPalette(
    const cgltf_data& data,
    const cgltf_skin& skin,
    std::vector<std::uint32_t>& remap,
    CharacterAsset& asset,
    std::string& error
) {
    if (skin.joints_count == 0 || (skin.inverse_bind_matrices && skin.inverse_bind_matrices->count < skin.joints_count)) {
        error = "Every character skin must provide inverse bind matrices.";
        return false;
    }
    remap.resize(skin.joints_count);
    for (cgltf_size i = 0; i < skin.joints_count; ++i) {
        CharacterJoint joint;
        const std::size_t nodeIndex = pointerIndex(
            skin.joints[i],
            data.nodes,
            data.nodes_count
        );
        if (nodeIndex >= data.nodes_count ||
            (skin.inverse_bind_matrices && !readMat4(skin.inverse_bind_matrices, i, joint.inverseBindMatrix))) {
            error = "Character skin contains an invalid joint.";
            return false;
        }
        if(asset.vrm1) joint.inverseBindMatrix=flipBasis(joint.inverseBindMatrix);
        joint.nodeIndex = static_cast<std::uint32_t>(nodeIndex);
        const auto existing = std::find_if(
            asset.joints.begin(),
            asset.joints.end(),
            [&](const CharacterJoint& candidate) {
                return candidate.nodeIndex == joint.nodeIndex;
            }
        );
        if (existing != asset.joints.end()) {
            const float* a = glm::value_ptr(existing->inverseBindMatrix);
            const float* b = glm::value_ptr(joint.inverseBindMatrix);
            bool equal = true;
            for (std::size_t component = 0; component < 16; ++component) {
                equal = equal && std::abs(a[component] - b[component]) < 0.0001f;
            }
            if (!equal) {
                remap[i]=uint32_t(asset.joints.size());asset.joints.push_back(joint);
                continue;
            }
            remap[i] = static_cast<std::uint32_t>(
                std::distance(asset.joints.begin(), existing)
            );
            continue;
        }

        remap[i] = static_cast<std::uint32_t>(asset.joints.size());
        asset.joints.push_back(joint);
    }
    return true;
}

struct QuantizedPos {
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t z = 0;
    bool operator==(const QuantizedPos& other) const = default;
};

struct QuantizedPosHash {
    std::size_t operator()(const QuantizedPos& p) const noexcept {
        std::size_t h = static_cast<std::size_t>(static_cast<std::uint32_t>(p.x));
        h ^= static_cast<std::size_t>(static_cast<std::uint32_t>(p.y)) * 0x9e3779b9u + (h << 6) + (h >> 2);
        h ^= static_cast<std::size_t>(static_cast<std::uint32_t>(p.z)) * 0x85ebca6bu + (h << 6) + (h >> 2);
        return h;
    }
};

std::vector<glm::vec3> computeSmoothNormals(
    const cgltf_accessor* positions,
    const cgltf_accessor* normals
) {
    std::vector<glm::vec3> result;
    if (positions == nullptr || normals == nullptr || positions->count != normals->count) {
        return result;
    }
    result.resize(positions->count, glm::vec3(0.0f, 1.0f, 0.0f));
    std::unordered_map<QuantizedPos, glm::vec3, QuantizedPosHash> welded;
    welded.reserve(positions->count);
    std::vector<QuantizedPos> keys(positions->count);

    for (cgltf_size i = 0; i < positions->count; ++i) {
        glm::vec3 pos{};
        glm::vec3 nrm{0.0f, 1.0f, 0.0f};
        readVec3(positions, i, pos);
        readVec3(normals, i, nrm);
        const QuantizedPos key{
            static_cast<std::int32_t>(std::lround(pos.x * 50000.0f)),
            static_cast<std::int32_t>(std::lround(pos.y * 50000.0f)),
            static_cast<std::int32_t>(std::lround(pos.z * 50000.0f)),
        };
        keys[i] = key;
        const float len2 = glm::dot(nrm, nrm);
        if (len2 > 1.0e-8f) {
            welded[key] += nrm * glm::inversesqrt(len2);
        }
    }
    for (cgltf_size i = 0; i < positions->count; ++i) {
        const glm::vec3 sum = welded[keys[i]];
        const float len2 = glm::dot(sum, sum);
        if (len2 > 1.0e-8f) {
            result[i] = sum * glm::inversesqrt(len2);
        } else {
            readVec3(normals, i, result[i]);
        }
    }
    return result;
}

bool appendPrimitive(
    const cgltf_data& data,
    const cgltf_node& meshNode,
    const cgltf_primitive& primitive,
    std::size_t meshIndex,
    const ExpressionWeights& expressions,
    const std::vector<std::uint32_t>* jointRemap,
    std::unordered_map<const cgltf_accessor*, std::vector<glm::vec3>>& smoothNormalCache,
    CharacterAsset& asset,
    std::string& error
) {
    if (primitive.type != cgltf_primitive_type_triangles ||
        primitive.indices == nullptr) {
        error = "Only indexed triangle primitives are supported.";
        return false;
    }
    const cgltf_accessor* positions = findAttribute(
        primitive.attributes,
        primitive.attributes_count,
        cgltf_attribute_type_position
    );
    const cgltf_accessor* normals = findAttribute(
        primitive.attributes,
        primitive.attributes_count,
        cgltf_attribute_type_normal
    );
    const cgltf_accessor* texcoords = findAttribute(
        primitive.attributes,
        primitive.attributes_count,
        cgltf_attribute_type_texcoord
    );
    const cgltf_accessor* joints = findAttribute(
        primitive.attributes,
        primitive.attributes_count,
        cgltf_attribute_type_joints
    );
    const auto* tangents=findAttribute(primitive.attributes,primitive.attributes_count,cgltf_attribute_type_tangent);
    const cgltf_accessor* weights = findAttribute(
        primitive.attributes,
        primitive.attributes_count,
        cgltf_attribute_type_weights
    );
    if (positions == nullptr || normals == nullptr || texcoords == nullptr ||
        positions->count != normals->count || positions->count != texcoords->count) {
        error = "Every character primitive needs POSITION, NORMAL and TEXCOORD_0.";
        return false;
    }
    if ((joints == nullptr) != (weights == nullptr) ||
        ((joints != nullptr) && jointRemap == nullptr)) {
        error = "Character skin attributes do not match the node skin.";
        return false;
    }

    auto smoothIt = smoothNormalCache.find(positions);
    if (smoothIt == smoothNormalCache.end()) {
        smoothIt = smoothNormalCache.emplace(
            positions,
            computeSmoothNormals(positions, normals)
        ).first;
    }
    const std::vector<glm::vec3>& smoothNormals = smoothIt->second;

    const std::size_t rawMaterialIndex = pointerIndex(
        primitive.material,
        data.materials,
        data.materials_count
    );
    const std::uint32_t resolvedMaterialIndex = rawMaterialIndex < asset.materials.size()
        ? static_cast<std::uint32_t>(rawMaterialIndex)
        : 0u;
    const CharacterMaterial& material = asset.materials[resolvedMaterialIndex];

    std::array<const std::vector<float>*,12> channels{};
    for (size_t i=0;i<channels.size();++i) channels[i]=expressionForMesh(expressions[i],meshIndex);

    std::array<cgltf_float, 16> nodeWorldValues{};
    cgltf_node_transform_world(&meshNode, nodeWorldValues.data());
    const glm::mat4 nodeWorld = glm::make_mat4(nodeWorldValues.data());


    constexpr std::uint32_t unmappedVertex = std::numeric_limits<std::uint32_t>::max();
    std::vector<std::uint32_t> remapVertex(positions->count, unmappedVertex);

    CharacterPrimitive destination;
    destination.firstIndex = static_cast<std::uint32_t>(asset.indices.size());
    destination.indexCount = static_cast<std::uint32_t>(primitive.indices->count);
    destination.materialIndex = resolvedMaterialIndex;

    asset.indices.reserve(asset.indices.size() + primitive.indices->count);
    for (cgltf_size i = 0; i < primitive.indices->count; ++i) {
        const cgltf_size vertexIndex = cgltf_accessor_read_index(primitive.indices, i);
        if (vertexIndex >= positions->count) {
            error = "Character primitive contains an invalid index.";
            return false;
        }
        if (remapVertex[vertexIndex] == unmappedVertex) {
            CharacterVertex vertex;
            if (!readVec3(positions, vertexIndex, vertex.position) ||
                !readVec3(normals, vertexIndex, vertex.normal) ||
                !readVec2(texcoords, vertexIndex, vertex.uv)) {
                error = "Failed to read a character vertex.";
                return false;
            }
            if(tangents && readVec4(tangents,vertexIndex,vertex.tangent) && asset.vrm1) vertex.tangent*=glm::vec4(vrmBasis,1);
            glm::vec3 smoothNrm = vertexIndex < smoothNormals.size()
                ? smoothNormals[vertexIndex]
                : vertex.normal;

            std::array<glm::vec4,24> row{};
            bool deformed = false;
            for (size_t c=0;c<channels.size();++c) {
                auto delta = readMorphDelta(primitive,vertexIndex,channels[c]);
                auto normalDelta=readMorphDelta(primitive,vertexIndex,channels[c],cgltf_attribute_type_normal);
                if(asset.vrm1){delta*=vrmBasis;normalDelta*=vrmBasis;}
                row[12+c]=glm::vec4(normalDelta,0);
                deformed |= glm::dot(normalDelta,normalDelta)>0;
                row[c] = glm::vec4(delta,0);
                deformed |= glm::dot(delta,delta)>0;
            }
            if (deformed) {
                asset.faceMorphDeltas.push_back(row);
                vertex.morphRow = static_cast<unsigned>(asset.faceMorphDeltas.size());
            }

            if (joints != nullptr) {
                if (!readUvec4(joints, vertexIndex, vertex.joints) ||
                    !readVec4(weights, vertexIndex, vertex.weights)) {
                    error = "Failed to read character skin weights.";
                    return false;
                }
                for (glm::length_t component = 0; component < 4; ++component) {
                    if (vertex.joints[component] >= jointRemap->size()) {
                        error = "A vertex references a joint outside its skin.";
                        return false;
                    }
                    vertex.joints[component] = (*jointRemap)[vertex.joints[component]];
                }
                const float sum = vertex.weights.x + vertex.weights.y +
                    vertex.weights.z + vertex.weights.w;
                if (sum > 0.00001f) {
                    vertex.weights /= sum;
                }
            } else {
                vertex.joints.x=jointRemap->front();
                vertex.weights.x=1;
            }

            if(asset.vrm1){vertex.position*=vrmBasis;vertex.normal*=vrmBasis;smoothNrm*=vrmBasis;}
            float outlineScale = 0.0f;
            if (material.outlineWidthMode > 0u && material.outlineWidth > 0.0f) {
                outlineScale = material.outlineWidth * sampleOutlineMask(
                    asset.images,
                    material.outlineWidthImageIndex,
                    vertex.uv
                );
            }
            // Thin ink in the thumb web where the two skinned surfaces converge.
            float thumbWeight = 0;
            for (int i = 0; i < 4; ++i) {
                if (vertex.weights[i] <= 0 || vertex.joints[i] >= asset.joints.size()) continue;
                const auto& bone = asset.nodes[asset.joints[vertex.joints[i]].nodeIndex].name;
                if (bone.find("Thumb") != std::string::npos) thumbWeight += vertex.weights[i];
            }
            outlineScale *= 1 - 0.7f * thumbWeight;
            vertex.outlineNormalScale = glm::vec4(smoothNrm, outlineScale);

            auto restPos=joints?vertex.position:glm::vec3((asset.vrm1?flipBasis(nodeWorld):nodeWorld)*glm::vec4(vertex.position,1));
            asset.boundsMin = glm::min(asset.boundsMin, restPos);
            asset.boundsMax = glm::max(asset.boundsMax, restPos);
            const auto emittedIndex = static_cast<std::uint32_t>(asset.vertices.size());
            remapVertex[vertexIndex] = emittedIndex;
            asset.vertices.push_back(vertex);
        }
        asset.indices.push_back(remapVertex[vertexIndex]);
    }
    asset.primitives.push_back(destination);
    return true;
}

glm::mat4 localTransform(const CharacterNode& node, const glm::quat& rotation) {
    return glm::translate(glm::mat4(1.0f), node.restTranslation) *
        glm::mat4_cast(rotation) *
        glm::scale(glm::mat4(1.0f), node.restScale);
}

void rotateBone(
    const CharacterAsset& asset,
    std::vector<glm::quat>& rotations,
    std::string_view boneName,
    const glm::vec3& degrees
) {
    const auto it = asset.humanoidBones.find(std::string(boneName));
    if (it == asset.humanoidBones.end() || it->second >= rotations.size()) {
        return;
    }
    const glm::vec3 radians = glm::radians(degrees);
    rotations[it->second] = rotations[it->second] * glm::inverse(asset.nodes[it->second].restWorldRotation) * glm::quat(radians) * asset.nodes[it->second].restWorldRotation;
}

} // namespace

static bool decodeCharacterAsset(
    const std::filesystem::path& path,
    CharacterAsset& asset,
    std::string& error
) {
    asset = {};
    error.clear();
    if (path.extension() != ".vrm") {
        error = "The character must be a binary .vrm file.";
        return false;
    }

    cgltf_options options{};
    cgltf_data* rawData = nullptr;
    const std::u8string pathU8 = path.u8string();
    const std::string pathUtf8(
        reinterpret_cast<const char*>(pathU8.data()),
        pathU8.size()
    );
    // Open the native path so Windows filenames survive the active ANSI code page.
    std::ifstream input(path,std::ios::binary|std::ios::ate);
    auto length=input.tellg();
    if(length<=0) {error="无法读取 VRM 文件："+pathUtf8;return false;}
    std::vector<char> bytes(static_cast<size_t>(length));
    input.seekg(0);
    if(!input.read(bytes.data(),bytes.size())) {error="VRM 文件读取不完整";return false;}
    cgltf_result result = cgltf_parse(&options, bytes.data(), bytes.size(), &rawData);
    CgltfPtr data(rawData);
    if (result != cgltf_result_success) {
        error = "Could not parse character: " + cgltfError(result) + ".";
        return false;
    }
    if (data->file_type != cgltf_file_type_glb) {
        error = "The character must use the binary VRM/GLB container.";
        return false;
    }
    result = cgltf_load_buffers(&options, data.get(), pathUtf8.c_str());
    if (result != cgltf_result_success) {
        error = "Could not load character buffers: " + cgltfError(result) + ".";
        return false;
    }
    result = cgltf_validate(data.get());
    if (result != cgltf_result_success) {
        error = "Character glTF validation failed: " + cgltfError(result) + ".";
        return false;
    }
    if (data->json == nullptr || data->json_size == 0) {
        error = "The character has no glTF JSON chunk.";
        return false;
    }

    Json document;
    try {
        document = Json::parse(data->json, data->json + data->json_size);
    } catch (const Json::exception& exception) {
        error = std::string("Could not read VRM metadata: ") + exception.what();
        return false;
    }
    const auto extensions = document.find("extensions");
    if (extensions == document.end() || !extensions->is_object() ||
        (!extensions->contains("VRM") && !extensions->contains("VRMC_vrm"))) {
        error = "Missing VRM or VRMC_vrm extension.";
        return false;
    }
    asset.vrm1=extensions->contains("VRMC_vrm");
    const Json& vrm = (*extensions)[asset.vrm1?"VRMC_vrm":"VRM"];
    if (!vrm.is_object()) {
        error = "The VRM0 extension is invalid.";
        return false;
    }


    asset.sourcePath = path;
    if (!loadImages(*data, asset, error) ||
        !loadNodesAndHumanoid(*data, vrm, asset, error)) {
        return false;
    }
    // Content identity also rejects snapshots from a different revision of the rig.
    uint64_t hash = 14695981039346656037ull;
    for (size_t i=0;i<data->json_size;++i) hash=(hash^uint8_t(data->json[i]))*1099511628211ull;
    asset.rigId = std::to_string(hash);
    const Json secondary = vrm.value("secondaryAnimation", Json::object());
    auto vectorField = [](const Json& field) {
        // VRM0 secondary-animation vectors use the opposite Z axis to the glTF nodes.
        return glm::vec3(field.value("x",0.f),field.value("y",0.f),-field.value("z",0.f));
    };
    for (auto& group : secondary.value("colliderGroups",Json::array())) {
        auto& spheres = asset.colliderGroups.emplace_back();
        unsigned node = group.value("node",~0u);
        if (node >= asset.nodes.size()) continue;
        for (auto& sphere : group.value("colliders",Json::array()))
            spheres.push_back({node,vectorField(sphere.value("offset",Json::object())),sphere.value("radius",0.f)});
    }
    std::vector<std::vector<unsigned>> children(asset.nodes.size());
    for (unsigned i=0;i<asset.nodes.size();++i) {
        auto parent=asset.nodes[i].parentIndex;
        if (parent>=0) children[parent].push_back(i);
    }
    auto collectOrder = [&](auto& self,unsigned node)->void {
        asset.nodeOrder.push_back(node);
        for (unsigned child : children[node]) self(self,child);
    };
    for (unsigned i=0;i<asset.nodes.size();++i) if(asset.nodes[i].parentIndex<0) collectOrder(collectOrder,i);
    for(unsigned n:asset.nodeOrder){
        auto& node=asset.nodes[n];
        node.restWorldRotation=node.parentIndex<0?node.restRotation:asset.nodes[node.parentIndex].restWorldRotation*node.restRotation;
    }
    asset.nodeLink.assign(asset.nodes.size(),-1);
    for (auto& group : secondary.value("boneGroups",Json::array())) {
        unsigned index=unsigned(asset.springGroups.size());
        asset.springGroups.push_back({group.value("stiffiness",group.value("stiffness",1.f)),
            std::clamp(group.value("dragForce",.4f),0.f,1.f),group.value("gravityPower",0.f),
            group.value("hitRadius",0.f),vectorField(group.value("gravityDir",Json::object())),
            group.value("colliderGroups",std::vector<unsigned>{})});
        auto collect = [&](auto& self,unsigned n)->void {
            if(n>=children.size() || asset.nodeLink[n]>=0) return;
            glm::vec3 tail = children[n].empty() ? asset.nodes[n].restTranslation*.5f :
                asset.nodes[children[n].front()].restTranslation;
            if(glm::length(tail)>1e-6f) {
                asset.nodeLink[n]=int(asset.links.size());
                asset.links.push_back({n,index,tail});
            }
            for(unsigned child : children[n]) self(self,child);
        };
        for(unsigned root : group.value("bones",std::vector<unsigned>{})) collect(collect,root);
    }
    if(asset.vrm1 && extensions->contains("VRMC_springBone")){
        std::vector<glm::mat4> restWorld(asset.nodes.size());
        for(auto n:asset.nodeOrder){
            auto& node=asset.nodes[n];
            restWorld[n]=node.parentIndex<0?node.restLocalMatrix:restWorld[node.parentIndex]*node.restLocalMatrix;
        }
        const auto& spring=extensions->at("VRMC_springBone");
        std::vector<SpringCollider> colliders;
        for(const auto& item:spring.value("colliders",Json::array())){
            auto node=item.at("node").get<unsigned>();
            if(node>=asset.nodes.size()){error="Invalid collider node";return false;}
            const auto& shape=item.at("shape");
            bool capsule=shape.contains("capsule");
            const auto& props=shape.at(capsule?"capsule":"sphere");
            colliders.push_back({node,triple(props.value("offset",Json{}))*vrmBasis,props.value("radius",0.f),
                triple(props.value("tail",Json{}))*vrmBasis,capsule});
        }
        for(const auto& group:spring.value("colliderGroups",Json::array())){
            auto& set=asset.colliderGroups.emplace_back();
            for(unsigned idx:group.at("colliders")) set.push_back(colliders.at(idx));
        }
        for(const auto& chain:spring.value("springs",Json::array())){
            const auto& joints=chain.at("joints");
            for(size_t i=0;i+1<joints.size();++i){
                const auto& joint=joints[i];unsigned n=joint.at("node"),child=joints[i+1].at("node");
                glm::vec3 tail=asset.nodes.at(child).parentIndex==int(n)?asset.nodes[child].restTranslation:
                    glm::vec3(glm::inverse(restWorld.at(n))*restWorld.at(child)[3]);
                asset.nodeLink.at(n)=int(asset.links.size());
                asset.links.push_back({n,unsigned(asset.springGroups.size()),tail});
                asset.springGroups.push_back({joint.value("stiffness",1.f),joint.value("dragForce",.5f),
                    joint.value("gravityPower",0.f),joint.value("hitRadius",0.f),
                    triple(joint.value("gravityDir",Json{}),{0,-1,0})*vrmBasis,chain.value("colliderGroups",std::vector<unsigned>{})});
            }
        }
    }
    loadMaterials(*data, vrm, asset);
    std::unordered_map<int,int> linearImages;
    auto textureImage=[&](const Json& texture)->int{
        int index=texture.value("index",-1);
        if(index<0 || size_t(index)>=data->textures_count || !data->textures[index].image) return -1;
        return int(data->textures[index].image-data->images);
    };
    for(size_t i=0;i<data->materials_count;++i){
        auto& m=asset.materials[i];
        const auto& desc=document.at("materials").at(i);
        const Json ext=desc.value("extensions",Json::object());
        const auto normal=desc.value("normalTexture",Json::object());
        m.normalScale=normal.value("scale",1.f);m.normalImageIndex=textureImage(normal);
        if(asset.vrm1){
            m.emissionColor=triple(desc.value("emissiveFactor",Json{}))*ext.value("KHR_materials_emissive_strength",Json::object()).value("emissiveStrength",1.f);
            m.emissionImageIndex=textureImage(desc.value("emissiveTexture",Json::object()));
            if(ext.contains("VRMC_materials_mtoon")){
                const auto& a=ext.at("VRMC_materials_mtoon");m.mtoon=true;
                m.shadeColor=triple(a.value("shadeColorFactor",Json{}),{1,1,1});
                m.shadeImageIndex=textureImage(a.value("shadeMultiplyTexture",Json::object()));
                m.shadeShift=a.value("shadingShiftFactor",0.f);m.shadeToony=a.value("shadingToonyFactor",.9f);
                m.matcapFactor=triple(a.value("matcapFactor",Json{}));
                m.sphereAddImageIndex=textureImage(a.value("matcapTexture",Json::object()));
                auto mode=a.value("outlineWidthMode",std::string("none"));
                m.outlineWidthMode=mode=="worldCoordinates"?1:mode=="screenCoordinates"?2:0;
                m.outlineWidth=a.value("outlineWidthFactor",0.f)*100.f;
                m.outlineWidthImageIndex=textureImage(a.value("outlineWidthMultiplyTexture",Json::object()));
                m.outlineColor=triple(a.value("outlineColorFactor",Json{}));
                m.outlineLightingMix=a.value("outlineLightingMixFactor",1.f);
                m.rimColor=triple(a.value("parametricRimColorFactor",Json{}));
                m.rimPower=a.value("parametricRimFresnelPowerFactor",1.f);
                m.rimLift=a.value("parametricRimLiftFactor",0.f);
                m.rimLightingMix=a.value("rimLightingMixFactor",1.f);
                m.zWrite=!m.transparent || a.value("transparentWithZWrite",false);
                if(m.transparent && m.zWrite){m.blendMode=3;m.renderQueue=2501;}
                m.renderQueue+=a.value("renderQueueOffsetNumber",0);
            }
        }else{
            auto linear=[](glm::vec3 rgb){
                for(int j=0;j<3;++j){float v=rgb[j];rgb[j]=v<=.04045f?v/12.92f:std::pow((v+.055f)/1.055f,2.4f);}
                return rgb;
            };
            m.baseColor=glm::vec4(linear(m.baseColor),m.baseColor.a);m.shadeColor=linear(m.shadeColor);
            m.emissionColor=linear(m.emissionColor);m.outlineColor=linear(m.outlineColor);
            if(vrm.contains("materialProperties") && i<vrm["materialProperties"].size()){
                const auto& prop=vrm["materialProperties"][i];
                int bump=prop.value("textureProperties",Json::object()).value("_BumpMap",-1);
                if(bump>=0)m.normalImageIndex=textureImage(Json{{"index",bump}});
                m.normalScale=prop.value("floatProperties",Json::object()).value("_BumpScale",m.normalScale);
            }
        }
        if(m.normalImageIndex>=0){
            // Separate allocations also support independent linear-space mip generation.
            auto [it,added]=linearImages.emplace(m.normalImageIndex,int(asset.images.size()));
            if(added){auto copy=asset.images.at(m.normalImageIndex);copy.linear=true;asset.images.push_back(std::move(copy));}
            m.normalImageIndex=it->second;
        }
    }
    for (const auto& material : asset.materials) {
        if (material.name == "F00_000_HairBack_00_HAIR" && material.mainImageIndex >= 0)
            softenClipHairline(asset.images.at(material.mainImageIndex));
    }
    const ExpressionWeights expressions = readExpressions(vrm, *data);

    asset.boundsMin = glm::vec3(std::numeric_limits<float>::max());
    asset.boundsMax = glm::vec3(std::numeric_limits<float>::lowest());
    std::vector<std::vector<std::uint32_t>> skinRemaps(data->skins_count);
    std::vector<bool> skinLoaded(data->skins_count, false);
    std::unordered_map<const cgltf_accessor*, std::vector<glm::vec3>> smoothNormalCache;

    for (cgltf_size nodeIndex = 0; nodeIndex < data->nodes_count; ++nodeIndex) {
        const cgltf_node& node = data->nodes[nodeIndex];
        if (node.mesh == nullptr) {
            continue;
        }
        const std::size_t meshIndex = pointerIndex(
            node.mesh,
            data->meshes,
            data->meshes_count
        );
        if (meshIndex >= data->meshes_count) {
            error = "A character node references an invalid mesh.";
            return false;
        }

        std::vector<uint32_t> rigid;
        const std::vector<std::uint32_t>* remap = nullptr;
        if (node.skin != nullptr) {
            const std::size_t skinIndex = pointerIndex(
                node.skin,
                data->skins,
                data->skins_count
            );
            if (skinIndex >= data->skins_count) {
                error = "A character node references an invalid skin.";
                return false;
            }
            if (!skinLoaded[skinIndex]) {
                if (!appendJointPalette(
                        *data,
                        data->skins[skinIndex],
                        skinRemaps[skinIndex],
                        asset,
                        error)) {
                    return false;
                }
                skinLoaded[skinIndex] = true;
            }
            remap = &skinRemaps[skinIndex];
        } else {
            rigid.push_back(uint32_t(asset.joints.size()));
            asset.joints.push_back({uint32_t(nodeIndex),glm::mat4(1)});remap=&rigid;
        }

        for (cgltf_size primitiveIndex = 0;
             primitiveIndex < node.mesh->primitives_count;
             ++primitiveIndex) {
            if (!appendPrimitive(
                    *data,
                    node,
                    node.mesh->primitives[primitiveIndex],
                    asset.vrm1?nodeIndex:meshIndex,
                    expressions,
                    remap,
                    smoothNormalCache,
                    asset,
                    error)) {
                return false;
            }
        }
    }
    if (asset.vertices.empty() || asset.indices.empty() || asset.joints.empty()) {
        error = "The VRM0 file contains no usable skinned character geometry.";
        return false;
    }

    // Sort primitives by MToon render queue so opaque/cutout geometry writes
    // depth first and alpha-blended makeup/lashes/highlights composite cleanly.
    std::vector<std::size_t> order(asset.primitives.size());
    for (std::size_t i = 0; i < order.size(); ++i) {
        order[i] = i;
    }
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        const CharacterMaterial& matA = asset.materials[asset.primitives[a].materialIndex];
        const CharacterMaterial& matB = asset.materials[asset.primitives[b].materialIndex];
        if (matA.transparent != matB.transparent) {
            return !matA.transparent;
        }
        return matA.renderQueue < matB.renderQueue;
    });

    std::vector<CharacterPrimitive> sortedPrimitives;
    sortedPrimitives.reserve(asset.primitives.size());
    std::vector<std::uint32_t> sortedIndices;
    sortedIndices.reserve(asset.indices.size());
    for (std::size_t idx : order) {
        const CharacterPrimitive& src = asset.primitives[idx];
        CharacterPrimitive dst = src;
        dst.firstIndex = static_cast<std::uint32_t>(sortedIndices.size());
        sortedIndices.insert(
            sortedIndices.end(),
            asset.indices.begin() + src.firstIndex,
            asset.indices.begin() + src.firstIndex + src.indexCount
        );
        sortedPrimitives.push_back(dst);
    }
    asset.primitives = std::move(sortedPrimitives);
    asset.indices = std::move(sortedIndices);
    for(size_t i=0;i<asset.vertices.size();++i)
        if(asset.vertices[i].position.y<=asset.boundsMin.y+.09f) asset.soleVertices.push_back(i);
    for (unsigned pose = 0; pose < 5; ++pose) {
        std::vector<glm::mat4> palette;
        evaluateCharacterPose(asset, pose, palette);
        glm::vec2 soles(std::numeric_limits<float>::max());
        for (const auto& vertex : asset.vertices) {
            if (vertex.position.y > asset.boundsMin.y + 0.09f) continue;
            float y = 0;
            for (int i = 0; i < 4; ++i) {
                if (vertex.weights[i] > 0 && vertex.joints[i] < palette.size())
                    y += vertex.weights[i] * (palette[vertex.joints[i]] * glm::vec4(vertex.position, 1)).y;
            }
            auto& sole = soles[vertex.position.x < 0 ? 0 : 1];
            sole = std::min(sole, y);
        }
        for (int i = 0; i < 2; ++i)
            if (soles[i] == std::numeric_limits<float>::max()) soles[i] = asset.boundsMin.y;
        asset.soleHeights[pose] = soles - glm::vec2(asset.boundsMin.y);
    }
    return true;
}

bool loadCharacterAsset(const std::filesystem::path& path,CharacterAsset& asset,std::string& error){
    try { return decodeCharacterAsset(path,asset,error); }
    catch(const std::exception& e){asset={};error=e.what();return false;}
}

void evaluateCharacterPose(
    const CharacterAsset& asset,
    std::uint32_t poseIndex,
    std::vector<glm::mat4>& jointMatrices,
    glm::vec3 cameraLocal,
    float gazeWeight, CharacterState* animation, unsigned steps,
    std::array<glm::mat4, poseBones.size()>* controls
) {
    std::vector<glm::quat> rotations;
    rotations.reserve(asset.nodes.size());
    for (const CharacterNode& node : asset.nodes) {
        rotations.push_back(node.restRotation);
    }

    poseIndex = std::min(poseIndex, 4u);
    // Natural relaxed finger curl so T-pose paddle hands never appear in photos.
    const auto applyNaturalHands = [&](float curlScale) {
        rotateBone(asset, rotations, "leftThumbProximal", {8.0f * curlScale, -12.0f * curlScale, 10.0f * curlScale});
        rotateBone(asset, rotations, "leftThumbIntermediate", {0.0f, -10.0f * curlScale, 8.0f * curlScale});
        rotateBone(asset, rotations, "leftIndexProximal", {0.0f, 0.0f, 12.0f * curlScale});
        rotateBone(asset, rotations, "leftIndexIntermediate", {0.0f, 0.0f, 16.0f * curlScale});
        rotateBone(asset, rotations, "leftIndexDistal", {0.0f, 0.0f, 10.0f * curlScale});
        rotateBone(asset, rotations, "leftMiddleProximal", {0.0f, 0.0f, 16.0f * curlScale});
        rotateBone(asset, rotations, "leftMiddleIntermediate", {0.0f, 0.0f, 20.0f * curlScale});
        rotateBone(asset, rotations, "leftMiddleDistal", {0.0f, 0.0f, 12.0f * curlScale});
        rotateBone(asset, rotations, "leftRingProximal", {0.0f, 0.0f, 20.0f * curlScale});
        rotateBone(asset, rotations, "leftRingIntermediate", {0.0f, 0.0f, 24.0f * curlScale});
        rotateBone(asset, rotations, "leftRingDistal", {0.0f, 0.0f, 14.0f * curlScale});
        rotateBone(asset, rotations, "leftLittleProximal", {0.0f, 0.0f, 24.0f * curlScale});
        rotateBone(asset, rotations, "leftLittleIntermediate", {0.0f, 0.0f, 26.0f * curlScale});
        rotateBone(asset, rotations, "leftLittleDistal", {0.0f, 0.0f, 16.0f * curlScale});

        rotateBone(asset, rotations, "rightThumbProximal", {8.0f * curlScale, 12.0f * curlScale, -10.0f * curlScale});
        rotateBone(asset, rotations, "rightThumbIntermediate", {0.0f, 10.0f * curlScale, -8.0f * curlScale});
        rotateBone(asset, rotations, "rightIndexProximal", {0.0f, 0.0f, -12.0f * curlScale});
        rotateBone(asset, rotations, "rightIndexIntermediate", {0.0f, 0.0f, -16.0f * curlScale});
        rotateBone(asset, rotations, "rightIndexDistal", {0.0f, 0.0f, -10.0f * curlScale});
        rotateBone(asset, rotations, "rightMiddleProximal", {0.0f, 0.0f, -16.0f * curlScale});
        rotateBone(asset, rotations, "rightMiddleIntermediate", {0.0f, 0.0f, -20.0f * curlScale});
        rotateBone(asset, rotations, "rightMiddleDistal", {0.0f, 0.0f, -12.0f * curlScale});
        rotateBone(asset, rotations, "rightRingProximal", {0.0f, 0.0f, -20.0f * curlScale});
        rotateBone(asset, rotations, "rightRingIntermediate", {0.0f, 0.0f, -24.0f * curlScale});
        rotateBone(asset, rotations, "rightRingDistal", {0.0f, 0.0f, -14.0f * curlScale});
        rotateBone(asset, rotations, "rightLittleProximal", {0.0f, 0.0f, -24.0f * curlScale});
        rotateBone(asset, rotations, "rightLittleIntermediate", {0.0f, 0.0f, -26.0f * curlScale});
        rotateBone(asset, rotations, "rightLittleDistal", {0.0f, 0.0f, -16.0f * curlScale});
    };
    applyNaturalHands(poseIndex == 2 ? 0.55f : 0.82f);

    // Relaxed natural silhouette instead of stiff 45-degree A-pose arms.
    rotateBone(asset, rotations, "leftShoulder", {0.0f, 0.0f, 5.0f});
    rotateBone(asset, rotations, "rightShoulder", {0.0f, 0.0f, -5.0f});
    rotateBone(asset, rotations, "leftUpperArm", {2.0f, -9.0f, 59.0f});
    rotateBone(asset, rotations, "rightUpperArm", {2.0f, 7.0f, -61.0f});
    rotateBone(asset, rotations, "leftLowerArm", {0.0f, -10.0f, 4.0f});
    rotateBone(asset, rotations, "rightLowerArm", {0.0f, 10.0f, -4.0f});
    rotateBone(asset, rotations, "leftHand", {0.0f, 0.0f, -6.0f});
    rotateBone(asset, rotations, "rightHand", {0.0f, 0.0f, 6.0f});
    if (poseIndex == 0) {
        rotateBone(asset, rotations, "hips", {0.0f, 5.0f, -1.0f});
        rotateBone(asset, rotations, "spine", {0.0f, -2.0f, 2.0f});
        rotateBone(asset, rotations, "head", {1.0f, -2.0f, -2.0f});
        rotateBone(asset, rotations, "rightUpperLeg", {3.0f, -3.0f, 1.0f});
        rotateBone(asset, rotations, "rightFoot", {-3.0f, 0.0f, 0.0f});
    } else if (poseIndex == 1) {
        rotateBone(asset, rotations, "hips", {0.0f, 15.0f, -4.0f});
        rotateBone(asset, rotations, "chest", {0.0f, -11.0f, 7.0f});
        rotateBone(asset, rotations, "head", {1.0f, -3.0f, -3.0f});
        rotateBone(asset, rotations, "leftUpperLeg", {12.0f, -4.0f, -2.0f});
        rotateBone(asset, rotations, "leftLowerLeg", {-17.0f, 0.0f, 0.0f});
        rotateBone(asset, rotations, "leftFoot", {5.0f, 0.0f, 0.0f});
        rotateBone(asset, rotations, "rightUpperLeg", {0.0f, 0.0f, 3.0f});
        rotateBone(asset, rotations, "leftUpperArm", {0.0f, 0.0f, 7.0f});
        rotateBone(asset, rotations, "leftLowerArm", {0.0f, -13.0f, 2.0f});
        rotateBone(asset, rotations, "rightUpperArm", {0.0f, 0.0f, -5.0f});
        rotateBone(asset, rotations, "rightLowerArm", {0.0f, 12.0f, -4.0f});
    } else if (poseIndex == 2) {
        rotateBone(asset, rotations, "hips", {0.0f, -7.0f, 0.0f});
        rotateBone(asset, rotations, "chest", {0.0f, 7.0f, -2.0f});
        rotateBone(asset, rotations, "rightShoulder", {0.0f, -6.0f, 14.0f});
        rotateBone(asset, rotations, "rightUpperArm", {-9.0f, -10.0f, 71.0f});
        rotateBone(asset, rotations, "rightLowerArm", {8.0f, -24.0f, 105.0f});
        rotateBone(asset, rotations, "rightHand", {8.0f, 20.0f, -13.0f});
        rotateBone(asset, rotations, "head", {0.0f, 3.0f, -5.0f});
    } else if (poseIndex == 3) {
        rotateBone(asset, rotations, "hips", {0.0f, 36.0f, 0.0f});
        rotateBone(asset, rotations, "chest", {0.0f, 5.0f, 1.0f});
        rotateBone(asset, rotations, "neck", {0.0f, -8.0f, 0.0f});
        rotateBone(asset, rotations, "head", {4.0f, -17.0f, -4.0f});
        rotateBone(asset, rotations, "leftLowerArm", {0.0f, -18.0f, -3.0f});
    } else if (poseIndex == 4) {
        rotateBone(asset, rotations, "hips", {0.0f, -20.0f, -2.0f});
        rotateBone(asset, rotations, "chest", {-5.0f, 18.0f, 8.0f});
        rotateBone(asset, rotations, "leftShoulder", {0.0f, 0.0f, -6.0f});
        rotateBone(asset, rotations, "leftUpperArm", {-12.0f, 6.0f, -33.0f});
        rotateBone(asset, rotations, "rightUpperArm", {10.0f, -10.0f, 14.0f});
        rotateBone(asset, rotations, "leftUpperLeg", {14.0f, 0.0f, 2.0f});
        rotateBone(asset, rotations, "leftLowerLeg", {-7.0f, 0.0f, 0.0f});
        rotateBone(asset, rotations, "leftFoot", {-7.0f, 0.0f, 0.0f});
        rotateBone(asset, rotations, "rightUpperLeg", {-8.0f, 0.0f, 2.0f});
        rotateBone(asset, rotations, "rightFoot", {8.0f, 0.0f, 0.0f});
    }

    if(animation) {
        for(size_t i=0;i<poseBones.size();++i)
            rotateBone(asset,rotations,poseBones[i],animation->boneOffsets[i]);
        for(bool left:{true,false}) {
            int gesture=left?animation->leftHandGesture:animation->rightHandGesture;
            if(!gesture) continue;
            float side=left?1.f:-1.f;
            int finger=0;
            for(auto digit:{"Thumb","Index","Middle","Ring","Little"}) {
                float curl=gesture==2?53.f:gesture==1 && finger>=3?60.f:gesture==4 && finger>=2?29.f:0.f;
                float spread=gesture==1?(finger==1?-11.f:finger==2?11.f:0.f):gesture==3?(finger-2)*5.f:0.f;
                int segment=0;
                for(auto part:{"Proximal","Intermediate","Distal"}) {
                    auto name=std::string(left?"left":"right")+digit+part;
                    auto bone=asset.humanoidBones.find(name);
                    if(bone!=asset.humanoidBones.end()) {
                        rotations[bone->second]=asset.nodes[bone->second].restRotation;
                        glm::vec3 angles=finger==0 ? glm::vec3(4,-side*(gesture==2?15.f:8.f),side*8.f)
                            : glm::vec3(0,segment==0?side*spread:0,side*curl*(segment==2?.7f:1.f));
                        rotateBone(asset,rotations,name,angles);
                    }
                    ++segment;
                }
                ++finger;
            }
        }
    }
    if (animation && animation->breathingEnabled) {
        float pulse=std::sin(float(animation->animationStep/60.0)*1.52f);
        rotateBone(asset,rotations,"spine",{.38f*pulse,0,0});
        rotateBone(asset,rotations,"chest",{.56f*pulse,0,0});
        rotateBone(asset,rotations,"upperChest",{.24f*pulse,0,0});
        rotateBone(asset,rotations,"leftShoulder",{0,0,.38f*pulse});
        rotateBone(asset,rotations,"rightShoulder",{0,0,-.38f*pulse});
    }
    std::vector<glm::mat4> globals(asset.nodes.size(), glm::mat4(1.0f));
    std::vector<std::uint8_t> state(asset.nodes.size(), 0);
    const auto evaluateNode = [&](const auto& self, std::size_t nodeIndex) -> void {
        if (state[nodeIndex] == 2) {
            return;
        }
        if (state[nodeIndex] == 1) {
            globals[nodeIndex] = asset.nodes[nodeIndex].restLocalMatrix;
            state[nodeIndex] = 2;
            return;
        }
        state[nodeIndex] = 1;
        const CharacterNode& node = asset.nodes[nodeIndex];
        const glm::mat4 local = localTransform(node, rotations[nodeIndex]);
        if (node.parentIndex >= 0 &&
            static_cast<std::size_t>(node.parentIndex) < asset.nodes.size()) {
            self(self, static_cast<std::size_t>(node.parentIndex));
            globals[nodeIndex] = globals[node.parentIndex] * local;
        } else {
            globals[nodeIndex] = local;
        }
        state[nodeIndex] = 2;
    };
    for (std::size_t i = 0; i < asset.nodes.size(); ++i) {
        evaluateNode(evaluateNode, i);
    }

    const auto head = asset.humanoidBones.find("head");
    if (gazeWeight > 0.0f && head != asset.humanoidBones.end()) {
        const auto leftEye = asset.humanoidBones.find("leftEye");
        const auto rightEye = asset.humanoidBones.find("rightEye");
        glm::vec3 origin = glm::vec3(globals[head->second] * glm::vec4(0, 0.06f, -0.08f, 1));
        if (leftEye != asset.humanoidBones.end() && rightEye != asset.humanoidBones.end())
            origin = 0.5f * glm::vec3(globals[leftEye->second][3] + globals[rightEye->second][3]);
        const glm::vec3 direction = asset.nodes[head->second].restWorldRotation * (glm::inverse(glm::mat3(globals[head->second])) * (cameraLocal - origin));
        const float yaw = glm::degrees(std::atan2(-direction.x, -direction.z));
        const float pitch = glm::degrees(std::atan2(direction.y, std::hypot(direction.x, direction.z)));
        const float gain = gazeWeight * (1.0f - glm::smoothstep(55.0f, 110.0f, std::abs(yaw)));
        const auto aim = [&](const char* bone, float share, float horizontal, float vertical) {
            rotateBone(asset, rotations, bone, {
                gain * std::clamp(share * pitch, -vertical, vertical),
                gain * std::clamp(share * yaw, -horizontal, horizontal), 0.0f});
        };
        aim("neck", 0.25f, 12, 7);
        aim("head", 0.45f, 22, 12);
        aim("leftEye", 0.30f, 7, 4);
        aim("rightEye", 0.30f, 7, 4);
        std::fill(state.begin(), state.end(), 0);
        for (std::size_t i = 0; i < globals.size(); ++i) evaluateNode(evaluateNode, i);
    }
    if (animation && animation->springBoneEnabled)
        solveSpringBones(asset,*animation,globals,rotations,steps);
    const auto soles = asset.soleHeights[poseIndex];
    const auto left = asset.humanoidBones.find("leftUpperLeg");
    const auto right = asset.humanoidBones.find("rightUpperLeg");
    auto soleCorrection=[&](int node) {
        float correction = (soles.x + soles.y) * 0.5f;
        for (std::size_t depth = 0; node >= 0 && node < static_cast<int>(asset.nodes.size()) && depth < asset.nodes.size(); ++depth) {
            if (left != asset.humanoidBones.end() && node == left->second) { correction = soles.x; break; }
            if (right != asset.humanoidBones.end() && node == right->second) { correction = soles.y; break; }
            node = asset.nodes[node].parentIndex;
        }
        return correction;
    };
    jointMatrices.resize(asset.joints.size());
    for (std::size_t i = 0; i < asset.joints.size(); ++i) {
        const CharacterJoint& joint = asset.joints[i];
        jointMatrices[i] = joint.nodeIndex < globals.size()
            ? globals[joint.nodeIndex] * joint.inverseBindMatrix
            : glm::mat4(1.0f);
        jointMatrices[i][3].y -= soleCorrection(int(joint.nodeIndex));
    }
    float floorShift=0;
    if(animation && !asset.soleVertices.empty() &&
       (animation->boneOffsets[0]!=glm::vec3(0) ||
        std::any_of(animation->boneOffsets.begin()+13,animation->boneOffsets.end(),[](auto v){return v!=glm::vec3(0);}))) {
        float bottom=std::numeric_limits<float>::max();
        for(auto index:asset.soleVertices) {
            const auto& vertex=asset.vertices[index];
            float y=0;
            for(int i=0;i<4;++i) if(vertex.weights[i]>0 && vertex.joints[i]<jointMatrices.size())
                y+=vertex.weights[i]*(jointMatrices[vertex.joints[i]]*glm::vec4(vertex.position,1)).y;
            bottom=std::min(bottom,y);
        }
        floorShift=bottom-asset.boundsMin.y;
        for(auto& joint:jointMatrices) joint[3].y-=floorShift;
    }
    if(controls) for(size_t i=0;i<poseBones.size();++i) {
        auto found=asset.humanoidBones.find(poseBones[i]);
        auto& transform=(*controls)[i];
        transform=glm::mat4(1);
        if(found==asset.humanoidBones.end()) {
            transform[3].x=std::numeric_limits<float>::quiet_NaN();
            continue;
        }
        transform=globals[found->second];
        transform[3].y-=soleCorrection(int(found->second))+floorShift;
    }
}

} // namespace studio
