#pragma once
#include "app/vulkan_context.h"
#include <stb_image.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include "studio/shot_state.h"
#include "studio/lut_loader.h"
#include "studio/shot_io.h"
#include "studio/png_writer.h"
#include "studio/studio_geometry.h"
#include "studio/character_asset.h"
#include <ktx.h>
#include <ktxvulkan.h>
#include <tiny_obj_loader.h>

class StudioAssets : protected VulkanContext {
protected:
    void sync_character();
    void swap_character_resources(StudioAssets&);
    bool apply_import(studio::ShotState candidate);
    void destroy_assets();
    void destroy_character_resources();
    // 纹理通过 descriptor set 暴露给 fragment shader 的 textures[] 数组。
    VkDescriptorPool descriptorPool = VK_NULL_HANDLE;
    VkDescriptorSetLayout textureSetLayout = VK_NULL_HANDLE;
    VkDescriptorSet textureSet = VK_NULL_HANDLE;
    struct GradedImage {
        VkImage image{};
        VmaAllocation allocation{};
        VkImageView view{};
    };
    GradedImage lutImage{};
    studio::ColorLut lutInfo{};
    std::string activeLut, failedLut;
    // CPU 里的顶点布局必须和 shader 里的 location(0/1/2) 对上。
    struct Vertex {
        glm::vec3 pos;
        glm::vec3 normal;
        glm::vec2 uv;
        std::uint32_t objectIndex;
        std::uint32_t materialIndex;
        glm::uvec4 joints;
        glm::vec4 weights;
        uint32_t morphRow{};
        glm::vec4 tangent{};
        glm::vec4 outlineNormalScale{0.0f, 1.0f, 0.0f, 0.0f};
    };
    VkBuffer meshBuffer = VK_NULL_HANDLE;
    VmaAllocation meshAllocation = VK_NULL_HANDLE;
    VkDeviceSize vertexBytes = 0;
    VkDeviceSize indexBytes = 0;
    VkDeviceSize indexCount = 0;
    studio::MeshSpan characterMeshSpan{};
    studio::MeshSpan characterOpaqueSpan{};
    studio::MeshSpan characterBlendSpan{};
    studio::MeshSpan cycloramaMeshSpan{};
    studio::MeshSpan platformMeshSpan{};
    studio::MeshSpan practicalMeshSpan{}, skySpan{};
    // 这块数据每帧写入 GPU buffer，shader 通过 buffer device address 读取。
    // projection/view/model 对应常见 MVP 变换，selected 用来高亮当前模型。
    struct ShaderData {
        glm::mat4 projection{1.0f};
        glm::mat4 view{1.0f};
        glm::mat4 model[8]{
            glm::mat4(1.0f), glm::mat4(1.0f), glm::mat4(1.0f), glm::mat4(1.0f),
            glm::mat4(1.0f), glm::mat4(1.0f), glm::mat4(1.0f), glm::mat4(1.0f),
        };
        glm::vec4 materialColor[8]{};
        glm::vec4 characterParams{};
        // x: toon transition softness, y: outline width in pixels,
        // z: outline enabled, w: reserved.
        glm::vec4 characterStyle{};
        glm::vec4 characterOutline{0.08f, 0.06f, 0.09f, 1.0f};
        glm::mat4 lightViewProjection{1.0f};
        // Three independently controlled studio lights, stored in view space.
        // Position.w is intensity; color.w is enabled; direction.w is role.
        glm::vec4 lightPositionIntensity[3]{};
        glm::vec4 lightColorEnabled[3]{};
        glm::vec4 lightDirectionRole[3]{};
        uint32_t selected{1};
        uint32_t padding[3]{};
        glm::vec4 shadowParams{1.0f, 0.0012f, 2.0f, 0.82f};
        // x: exposure EV, y: white-balance Kelvin, z: tint, w: contrast.
        glm::vec4 colorGrade{0.0f, 6500.0f, 0.0f, 1.0f};
        // x: saturation, y: vignette strength, z: output aspect, w: reserved.
        glm::vec4 postProcess{1.0f, 0.12f, 16.0f / 9.0f, 0.0f};
        // x: enabled, y: focus distance (m), z: f-number, w: focal length (mm).
        glm::vec4 depthOfField{1.0f, 6.0f, 4.0f, 50.0f};
        // x: enabled, y: threshold, z: intensity, w: reserved.
        glm::vec4 bloom{1.0f, 1.0f, 0.12f, 0.0f};
        // x: near plane, y: far plane, z/w: reserved.
        glm::vec4 atmosphere{};
        glm::vec4 cameraClip{0.05f, 200.0f, 0.0f, 0.0f};
        glm::mat4 invViewProj{1};
        glm::vec4 eyeGround{}, environment{};
        glm::vec4 expressionWeights[3]{};
        VkDeviceAddress morphAddress{};
        uint32_t reserved[2]{};
        glm::vec4 optics{},lutMin{},lutScale{};
        glm::mat4 splatModel{1}, splatInverse{1};
        glm::vec4 splatTuning{}, anime{}, occlusion{};
        glm::vec4 irisUvBounds[2]{};
        glm::vec4 renderExtent{}, aaSettings{};
        glm::vec4 probeSH[9]{},probeControl{};
    };
    struct ShaderDataBuffer {
        VkBuffer buffer = VK_NULL_HANDLE;
        VmaAllocation allocation = VK_NULL_HANDLE;
        VmaAllocationInfo allocationInfo{};
        VkDeviceAddress deviceAddress = 0;
    };
    struct GpuMaterial {
        glm::vec4 BaseColor{};
        glm::vec4 ShadeColor{};
        glm::vec4 Material{};
        glm::vec4 Render{};
        glm::vec4 ExtraTex{};
        glm::vec4 Emission{};
        glm::vec4 OutlineColor{};
        glm::vec4 Matcap{};
        glm::vec4 Rim{};
        glm::vec4 Normal{};
    };
    std::array<ShaderDataBuffer,maxFramesInFlight> palettes{};
    ShaderDataBuffer materialTable{};
    void bind_character_tables();
    ShaderData shaderData{};
    std::array<ShaderDataBuffer, maxFramesInFlight> shaderDataBuffers{};
    // 每张 KTX 纹理在 Vulkan 里拆成 image / image view / sampler 三个核心对象。
    struct Texture {
        VkImage image = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;
        VkSampler sampler = VK_NULL_HANDLE;
        VmaAllocation allocation = VK_NULL_HANDLE;
        uint32_t width = 0;
        uint32_t height = 0;
        uint32_t mipLevels = 1;
    };
    std::vector<Texture> textures;
    std::vector<VkDescriptorImageInfo> textureDescriptors;
    studio::CharacterAsset characterAsset{};
    bool characterLoaded = false;
    studio::ShotState shotState{};
    unsigned pendingAnimationSteps=0;
    double animationRemainder=0;
    glm::vec3 objectRotation{};
    std::string editorStatus = "Ready";
    VkDescriptorSetLayout frameSetLayout{};
    VkDescriptorPool framePool{};
    std::array<VkDescriptorSet, maxFramesInFlight> frameSets{};
    struct SplatFrame {
        ShaderDataBuffer scratch{}, indirect{};
        VkDescriptorSet sets[2]{};
        glm::mat4 lastView{},lastProjection{},lastModel{};
        glm::vec4 lastTuning{};
        VkExtent2D lastExtent{};
    };
    struct SplatScene {
        VkDescriptorPool pool{};
        ShaderDataBuffer source{};
        ShaderDataBuffer captureCamera{};
        std::array<SplatFrame,maxFramesInFlight+1> frames{};
        uint32_t count{};
        std::string file;
    } splatScene;
    studio::BackgroundMode lastEnvironmentMode=studio::BackgroundMode::StudioCyclorama;
    VkDescriptorSetLayout splatSetLayout{};
    unsigned visibleSplats=0;
    void sync_splats();
    void release_splats(SplatScene&);
    ShaderDataBuffer make_splat_buffer(VkDeviceSize bytes,VkBufferUsageFlags usage,VmaAllocationCreateFlags flags);
    std::vector<std::string> hdriFiles;
    std::string activeHdri, attemptedHdri;
    
    void resetPhysics();
    void destroy_graded_image(GradedImage& target);
    void load_mesh();
    void create_shader_data_buffers();
    void create_texture_image(uint32_t i, ktxTexture* ktxTex);
    void upload_texture(uint32_t i, ktxTexture* ktxTex);
    void create_texture_sampler(Texture& target, uint32_t mipLevels);
    void create_rgba_texture(
        Texture& texture,
        unsigned width, unsigned height, VkFormat format, const void* pixels, size_t bytes
    );
    void discoverEnvironments();
    bool useEnvironment(const std::string& name);
    void load_textures();
    void create_texture_descriptors();
    bool load_lut(const std::string& name);
    void release_texture(Texture& tex);
};
