#pragma once
#include "app/studio_assets.h"
#include <slang/slang.h>
#include <slang/slang-com-ptr.h>

class RenderPipeline : protected StudioAssets {
protected:
    struct SplatParams {
        uint32_t count,groups,shift,width,height;
    } splatParams{};
    VkPipelineLayout splatLayout{};
    VkPipeline hairPass{}, browPass{}, gtaoPass{}, aoBlurPass{}, aoCompositePass{};
    std::array<VkDescriptorSet,3> previewAo{}, exportAo{};
    VkDescriptorSet exportShadowSet{};
    VkPipeline accumPass{}, mergePass{};
    VkDescriptorSet previewMerge{}, exportMerge{};
    VkPipeline splatColor{},splatCore{},catcherPass{},resetCharacterDepth{},resetOutlineDepth{},splatDecals{};
    std::array<VkPipeline,4> splatCompute{};
    void prepare_splats(VkCommandBuffer,VkExtent2D,bool,bool capture=false);
    void draw_splats(VkCommandBuffer,VkPipeline,bool capture=false);
    void init_splat_compute();
    void verify_splat_order();
    struct ProbeCube {
        GradedImage image;
        std::array<VkImageView,6> faces{};
        std::array<VkImageView,5> mipViews{};
    };
    ProbeCube probeRaw{},probeGloss{};
    VkSampler probeSampler{};
    VkPipeline probeDraw{},probeConvert{},probeProject{},probeReduce{},probeFilter{};
    VkPipelineLayout probeLayout{};
    VkDescriptorSetLayout probeBindings{};
    VkDescriptorPool probePool{};
    std::array<VkDescriptorSet,5> probeSets{};
    ShaderDataBuffer probeSums{};
    bool probeDirty=true,probeReady=false;
    studio::BackdropState priorProbe{};
    glm::vec3 probeCenter{},probeMean{};
    VkBuffer probeSource{};
    VkImage probePanorama{};
    double probeMs=0;
    void create_probe();
    void update_probe();
    void destroy_probe();
    void dump_probe(const std::filesystem::path&);
    void destroy_renderer();
    VkImage depthImage = VK_NULL_HANDLE;
    VkImageView depthImageView = VK_NULL_HANDLE;
    VmaAllocation depthImageAllocation = VK_NULL_HANDLE;
    VkFormat depthFormat = VK_FORMAT_UNDEFINED;
    VkExtent2D previewExtent{};
    VkExtent2D preview_extent();
    void release_preview_targets();
    bool depthInitialized = false;
    // 场景先写入线性 HDR 颜色图，再由后处理 pass 合成到 sRGB swapchain。
    static constexpr VkFormat hdrColorFormat = VK_FORMAT_R16G16B16A16_SFLOAT;
    VkImage hdrColorImage = VK_NULL_HANDLE;
    VkImageView hdrColorImageView = VK_NULL_HANDLE;
    VmaAllocation hdrColorAllocation = VK_NULL_HANDLE;
    bool hdrColorInitialized = false;
    // Pipeline 是 shader 和固定功能状态的组合；layout 描述 shader 能看见哪些资源。
    VkPipelineLayout pipelineLayout = VK_NULL_HANDLE;
    VkPipeline pipeline = VK_NULL_HANDLE;
    VkPipeline alphaBlendPipeline = VK_NULL_HANDLE;
    VkPipelineLayout postPipelineLayout = VK_NULL_HANDLE;
    VkPipeline postPipeline = VK_NULL_HANDLE;
    VkShaderModule vertexShaderModule = VK_NULL_HANDLE;
    VkShaderModule fragmentShaderModule = VK_NULL_HANDLE;
    VkShaderModule postVertexShaderModule = VK_NULL_HANDLE;
    VkShaderModule postFragmentShaderModule = VK_NULL_HANDLE;
    VkShaderModule shadowVertexShaderModule = VK_NULL_HANDLE;
    VkShaderModule outlineVertexShaderModule = VK_NULL_HANDLE;
    VkShaderModule outlineFragmentShaderModule = VK_NULL_HANDLE;
    Slang::ComPtr<slang::IGlobalSession> slangGlobalSession;
    VkDescriptorPool postDescriptorPool = VK_NULL_HANDLE;
    VkDescriptorSetLayout postSetLayout = VK_NULL_HANDLE;
    struct OpticalTargets {
        GradedImage hairDepth{}, aoRaw{}, aoFiltered{}, aoColor{};
        VkExtent2D half{};
        GradedImage msColor{}, msDepth{}, hardDepth{}, accum{};
        std::array<GradedImage,9> bloom{};
        std::array<VkExtent2D,9> size{};
    };
    void bind_anime(const OpticalTargets&,VkImageView,VkImageView,bool);
    void record_hair_depth(VkCommandBuffer,const OpticalTargets&,VkExtent2D);
    OpticalTargets previewOptics{};
    std::array<VkDescriptorSet,9> previewBloomSets{}, exportBloomSets{};
    int requestedSamples=0;
    VkSampleCountFlagBits sampleCount=VK_SAMPLE_COUNT_1_BIT;
    VkResolveModeFlagBits depthResolve=VK_RESOLVE_MODE_SAMPLE_ZERO_BIT;
    VkPipeline bloomPrefilter{}, bloomDown{}, bloomUp{};
    GradedImage previewGrade{};
    VkDescriptorSet previewAaSet{}, exportAaSet{};
    VkPipeline aaPipeline{}, cutoutPipeline{}, resetCutoutDepth{}, resolvePipeline{};
    VkDescriptorSet previewResolve{}, exportResolve{};
    VkDescriptorSet postSet = VK_NULL_HANDLE;
    VkDescriptorSet exportPostSet = VK_NULL_HANDLE;
    VkSampler hdrColorSampler = VK_NULL_HANDLE;
    static constexpr std::uint32_t shadowMapSize = 2048;
    VkImage shadowImage = VK_NULL_HANDLE;
    VkImageView shadowImageView = VK_NULL_HANDLE;
    VmaAllocation shadowImageAllocation = VK_NULL_HANDLE;
    VkSampler shadowSampler = VK_NULL_HANDLE;
    VkDescriptorPool shadowDescriptorPool = VK_NULL_HANDLE;
    VkDescriptorSetLayout shadowSetLayout = VK_NULL_HANDLE;
    VkDescriptorSet shadowSet = VK_NULL_HANDLE;
    VkPipelineLayout shadowPipelineLayout = VK_NULL_HANDLE;
    VkPipeline shadowPipeline = VK_NULL_HANDLE;
    bool shadowInitialized = false;
    VkPipelineLayout outlinePipelineLayout = VK_NULL_HANDLE;
    VkPipeline outlinePipeline = VK_NULL_HANDLE;
    struct PhotoViewport {
        VkViewport viewport{};
        VkRect2D scissor{};
    };
    struct StageRect {
        float x = 0.0f;
        float y = 0.0f;
        float width = 0.0f;
        float height = 0.0f;
    };
    struct ExportResources {
        VkExtent2D extent{};
        OpticalTargets optics{};
        GradedImage grade{};
        VkImage hdrImage = VK_NULL_HANDLE;
        VkImageView hdrView = VK_NULL_HANDLE;
        VmaAllocation hdrAllocation = VK_NULL_HANDLE;
        VkImage depth = VK_NULL_HANDLE;
        VkImageView depthView = VK_NULL_HANDLE;
        VmaAllocation depthAllocation = VK_NULL_HANDLE;
        VkImage ldrImage = VK_NULL_HANDLE;
        VkImageView ldrView = VK_NULL_HANDLE;
        VmaAllocation ldrAllocation = VK_NULL_HANDLE;
        VkBuffer readback = VK_NULL_HANDLE;
        VmaAllocation readbackAllocation = VK_NULL_HANDLE;
        VmaAllocationInfo readbackInfo{};
    };
    
    std::vector<std::uint32_t> read_spirv_file(const std::filesystem::path& path);
    VkShaderModule create_shader_module_from_spirv(const std::filesystem::path& path);
    void create_depth_resources();
    void create_graded_image(GradedImage& target, VkExtent2D extent);
    void destroy_optics(OpticalTargets& t);
    void create_optics(OpticalTargets& t,VkExtent2D size);
    void create_hdr_color_resources();
    void create_shadow_resources();
    void create_shadow_descriptors();
    VkSampleCountFlagBits supported_samples(int wanted);
    void update_post_set(
        VkDescriptorSet set,
        VkImageView colorView,
        VkImageView exportDepthView, VkImageView bloomView=VK_NULL_HANDLE
    );
    void bind_bloom(const OpticalTargets& t,const std::array<VkDescriptorSet,9>& sets,VkImageView hdr);
    void update_post_descriptor();
    void create_post_descriptors();
    void create_shader_module();
    void create_pipeline_layout();
    void fill_vertex_input(
        VkPipelineVertexInputStateCreateInfo& outState,
        VkVertexInputBindingDescription& binding,
        std::array<VkVertexInputAttributeDescription, 10>& attrs
    );
    void create_graphics_pipeline();
    void create_shadow_pipeline();
    void create_outline_pipeline();
    void create_post_pipeline();
    virtual StageRect stage_safe_rect_pixels() const;
    PhotoViewport calculate_photo_viewport();

    void sync_optics();
    std::array<glm::mat4,studio::poseBones.size()> boneWorld{};
    bool showHistogram=false, needBoneWorld=false;
    std::array<float,64> histogramBins{};
    std::array<ShaderDataBuffer,maxFramesInFlight> histogramBuffers{};
    std::array<bool,maxFramesInFlight> histogramPending{};
    Uint64 histogramTime=0;
    void record_histogram(VkCommandBuffer);
    void collect_histogram();
    bool previewPeaking=false, previewSplit=false;
    float splitFraction=.5f;
    void update_shader_data(bool preview=true, VkExtent2D extent={});
    void create_export_image(
        VkExtent2D extent,
        VkFormat format,
        VkImageUsageFlags usage,
        VkImageAspectFlags aspect,
        VkImage& image,
        VmaAllocation& allocation,
        VkImageView& view, VkSampleCountFlagBits samples=VK_SAMPLE_COUNT_1_BIT
    );
    void destroy_export_resources(ExportResources& resources);
    std::filesystem::path next_export_path(std::string& error);
    void record_shadow_map(VkCommandBuffer cb);
    void record_character_outline(VkCommandBuffer cb);
    void record_environment(VkCommandBuffer cb);
    void record_scene(VkCommandBuffer cb,VkDescriptorSet shadows);
    void record_fullscreen(VkCommandBuffer cb, VkPipeline pass, VkDescriptorSet set, VkDeviceAddress address);
    void record_grade(VkCommandBuffer cb, const GradedImage& target, VkExtent2D extent,
                      VkDescriptorSet set, VkDeviceAddress address, VkPipeline effect);
    void record_photo(VkCommandBuffer cb,const ExportResources& resources,VkExtent2D extent,
                      const OpticalTargets& optics,const std::array<VkDescriptorSet,9>& sets,
                      VkDescriptorSet gradeSet,VkDeviceAddress dataAddress);
    void record_export_commands(
        VkCommandBuffer cb,
        const ExportResources& resources,
        VkExtent2D extent
    );
    bool prepare_export(ExportResources&,std::string&,bool supersample=false);
    bool render_export_frame(ExportResources&,std::vector<uint8_t>&,std::string&);
    bool export_photo_to(const std::filesystem::path& targetPath, std::string& error);
    bool export_photo(std::filesystem::path& exportedPath, std::string& error);
    bool capture_ui_to(
        const std::filesystem::path& targetPath,
        int logicalW,
        int logicalH,
        float dpiScale,
        int uiFrames,
        const std::function<void(int)>& beginFrame,
        std::string& error
    );
    void record_command_buffer(VkCommandBuffer cb);
    void draw_frame();
    void destroy_swapchain_resources();
    virtual void composite_editor(VkCommandBuffer)=0;
};
