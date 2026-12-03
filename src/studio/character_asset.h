#pragma once

#include "studio/shot_state.h"
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

namespace studio {

enum CharacterMaterialFlags : std::uint32_t {
    CharacterMaterialFlag_None = 0u,
    CharacterMaterialFlag_FaceOrEye = 1u << 0,
    CharacterMaterialFlag_EyeHighlight = 1u << 1,
    CharacterMaterialFlag_Hair = 1u << 2,
    CharacterMaterialFlag_FaceSkin = 1u << 3,
    CharacterMaterialFlag_Skin = 1u << 4,
    CharacterMaterialFlag_EyeIris = 1u << 5,
    CharacterMaterialFlag_FaceBrow = 1u << 6,
};

// Both VRM generations share this linear-color, studio-space representation.
struct CharacterVertex {
    glm::vec3 position{};
    glm::vec3 normal{0.0f, 1.0f, 0.0f};
    glm::vec2 uv{};
    glm::vec4 tangent{};
    glm::uvec4 joints{};
    glm::vec4 weights{};
    std::uint32_t morphRow = 0;
    // xyz: position-welded smooth normal for seam-free outlines, w: baked width scale.
    glm::vec4 outlineNormalScale{0.0f, 1.0f, 0.0f, 0.0f};
};

struct CharacterPrimitive {
    std::uint32_t firstIndex = 0;
    std::uint32_t indexCount = 0;
    std::uint32_t materialIndex = 0;
};

struct CharacterImage {
    std::string name;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    bool linear=false;
    std::vector<std::uint8_t> rgba;
};

struct CharacterMaterial {
    std::string name;
    glm::vec4 baseColor{1.0f};
    glm::vec3 shadeColor{0.82f, 0.82f, 0.82f};
    glm::vec3 emissionColor{0.0f};
    glm::vec3 outlineColor{0.05f, 0.04f, 0.06f};
    std::int32_t mainImageIndex = -1;
    std::int32_t shadeImageIndex = -1;
    std::int32_t sphereAddImageIndex = -1;
    std::int32_t emissionImageIndex = -1;
    std::int32_t outlineWidthImageIndex = -1;
    int normalImageIndex=-1;
    float normalScale=1, outlineLightingMix=0, rimPower=1, rimLift=0, rimLightingMix=1;
    glm::vec3 matcapFactor{1},rimColor{};
    float shadeShift = 0.0f;
    float shadeToony = 0.9f;
    float outlineWidth = 0.0f;
    float alphaCutoff = 0.5f;
    std::uint32_t outlineWidthMode = 0;
    std::uint32_t blendMode = 0;
    std::uint32_t cullMode = 0;
    std::int32_t renderQueue = 2000;
    std::uint32_t flags = CharacterMaterialFlag_None;
    bool zWrite = true;
    bool mtoon = false;
    bool doubleSided = false;
    bool transparent = false;
};

struct CharacterNode {
    std::string name;
    std::int32_t parentIndex = -1;
    glm::vec3 restTranslation{};
    glm::quat restWorldRotation{1,0,0,0};
    glm::quat restRotation{1.0f, 0.0f, 0.0f, 0.0f};
    glm::vec3 restScale{1.0f};
    glm::mat4 restLocalMatrix{1.0f};
};

struct CharacterJoint {
    std::uint32_t nodeIndex = 0;
    glm::mat4 inverseBindMatrix{1.0f};
};

struct SpringCollider { unsigned node; glm::vec3 offset; float radius; glm::vec3 tail{}; bool capsule=false; };
struct SpringGroup {
    float stiffness, drag, gravity, radius;
    glm::vec3 direction;
    std::vector<unsigned> colliders;
};
struct SpringLink { unsigned node, group; glm::vec3 localTail; };

struct CharacterAsset {
    bool vrm1=false;
    std::vector<std::array<glm::vec4,24>> faceMorphDeltas;
    std::vector<SpringGroup> springGroups;
    std::vector<SpringLink> links;
    std::vector<std::vector<SpringCollider>> colliderGroups;
    std::vector<unsigned> nodeOrder;
    std::vector<int> nodeLink;
    std::string rigId;
    std::filesystem::path sourcePath;
    std::vector<CharacterVertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<CharacterPrimitive> primitives;
    std::vector<CharacterImage> images;
    std::vector<CharacterMaterial> materials;
    std::vector<CharacterNode> nodes;
    std::vector<CharacterJoint> joints;
    std::unordered_map<std::string, std::uint32_t> humanoidBones;
    // Per-pose sole height, sampled from skinned shoe geometry at load time.
    glm::vec2 soleHeights[5]{};
    glm::vec3 boundsMin{};
    glm::vec3 boundsMax{};
    std::vector<size_t> soleVertices;
};

// Imports embedded binary VRM 0.x or VRM 1.0 into the common studio rig.
bool loadCharacterAsset(
    const std::filesystem::path& path,
    CharacterAsset& asset,
    std::string& error
);

// Produces the skin palette for one of the five built-in full-body poses.
// Pose 0 is a relaxed standing pose; out-of-range values are treated as 0.
void evaluateCharacterPose(
    const CharacterAsset& asset,
    std::uint32_t poseIndex,
    std::vector<glm::mat4>& jointMatrices,
    glm::vec3 cameraLocal = {},
    float gazeWeight = 0.0f,
    CharacterState* animation = nullptr, unsigned steps = 0,
    std::array<glm::mat4, poseBones.size()>* controls = nullptr
);

} // namespace studio
