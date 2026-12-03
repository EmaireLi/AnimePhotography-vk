#include "app/render_pipeline.h"
#include "app/studio_tokens.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>
#include <iomanip>
std::vector<std::uint32_t> RenderPipeline::read_spirv_file(const std::filesystem::path& path) {
    // SPIR-V 是 uint32_t word 流，所以文件大小必须能被 4 整除。
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file) {
        std::cerr << "Could not open " << path.string() << "\n";
        std::exit(-1);
    }

    std::streamsize size = file.tellg();
    file.seekg(0, std::ios::beg);
    if (size <= 0 || (size % 4) != 0) {
        std::cerr << "Invalid SPIR-V file size: " << path.string() << "\n";
        std::exit(-1);
    }

    std::vector<std::uint32_t> words(static_cast<std::size_t>(size) / 4);
    if (!file.read(reinterpret_cast<char*>(words.data()), size)) {
        std::cerr << "Could not read " << path.string() << "\n";
        std::exit(-1);
    }
    return words;
}

VkShaderModule RenderPipeline::create_shader_module_from_spirv(const std::filesystem::path& path) {
    // CMake 构建时已经用 slangc 编译出 .spv；运行时这里只把字节码交给 Vulkan。
    std::vector<std::uint32_t> words = read_spirv_file(path);

    VkShaderModuleCreateInfo ci{};
    ci.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    ci.codeSize = words.size() * sizeof(std::uint32_t);
    ci.pCode = words.data();

    VkShaderModule module = VK_NULL_HANDLE;
    chk(vkCreateShaderModule(device, &ci, nullptr, &module));
    return module;
}

VkExtent2D RenderPipeline::preview_extent(){
    // Allocate exactly the pixels visible inside the photographic gate across all BackgroundModes.
    return calculate_photo_viewport().scissor.extent;
}
void RenderPipeline::create_depth_resources() {
    previewExtent=preview_extent();
    // 深度格式不是随便写死的，要从设备支持的候选格式里挑一个。
    std::array<VkFormat, 3> candidates{
        VK_FORMAT_D32_SFLOAT,
        VK_FORMAT_D32_SFLOAT_S8_UINT,
        VK_FORMAT_D24_UNORM_S8_UINT,
    };

    for (VkFormat candidate : candidates) {
        VkFormatProperties props{};
        vkGetPhysicalDeviceFormatProperties(physicalDevice, candidate, &props);
        const VkFormatFeatureFlags required =
            VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT |
            VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
            VK_FORMAT_FEATURE_TRANSFER_SRC_BIT;
        if ((props.optimalTilingFeatures & required) == required) {
            depthFormat = candidate;
            break;
        }
    }
    assert(depthFormat != VK_FORMAT_UNDEFINED);

    VkImageCreateInfo imageCI{};
    imageCI.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    imageCI.imageType = VK_IMAGE_TYPE_2D;
    imageCI.format = depthFormat;
    imageCI.extent = {previewExtent.width, previewExtent.height, 1};
    imageCI.mipLevels = 1;
    imageCI.arrayLayers = 1;
    imageCI.samples = VK_SAMPLE_COUNT_1_BIT;
    imageCI.tiling = VK_IMAGE_TILING_OPTIMAL;
    imageCI.usage =
        VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT |
        VK_IMAGE_USAGE_SAMPLED_BIT |
        VK_IMAGE_USAGE_TRANSFER_SRC_BIT;

    // 深度图只在 GPU 侧作为 attachment 使用，用 VMA 自动挑合适显存。
    VmaAllocationCreateInfo allocCI{};
    allocCI.usage = VMA_MEMORY_USAGE_AUTO;
    allocCI.flags = VMA_ALLOCATION_CREATE_DEDICATED_MEMORY_BIT;

    chk(vmaCreateImage(
        allocator,
        &imageCI,
        &allocCI,
        &depthImage,
        &depthImageAllocation,
        nullptr
    ));

    VkImageViewCreateInfo viewCI{};
    viewCI.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    viewCI.image = depthImage;
    viewCI.viewType = VK_IMAGE_VIEW_TYPE_2D;
    viewCI.format = depthFormat;
    viewCI.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
    viewCI.subresourceRange.levelCount = 1;
    viewCI.subresourceRange.layerCount = 1;

    chk(vkCreateImageView(device, &viewCI, nullptr, &depthImageView));
}

void RenderPipeline::create_graded_image(GradedImage& target, VkExtent2D extent) {
    create_export_image(extent, swapchainFormat,
        VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
        VK_IMAGE_ASPECT_COLOR_BIT, target.image, target.allocation, target.view);
}

void RenderPipeline::destroy_optics(OpticalTargets& t) {
    for(auto image:{&t.aoRaw,&t.aoFiltered,&t.aoColor,&t.hairDepth}) destroy_graded_image(*image);
    destroy_graded_image(t.hardDepth); destroy_graded_image(t.accum);
    destroy_graded_image(t.msColor); destroy_graded_image(t.msDepth);
    for(auto& image:t.bloom) destroy_graded_image(image);
}

void RenderPipeline::create_optics(OpticalTargets& t,VkExtent2D size) {
    t.half={std::max(1u,(size.width+1)/2),std::max(1u,(size.height+1)/2)};
    for(auto image:{&t.aoRaw,&t.aoFiltered,&t.aoColor}) {
        bool full=image==&t.aoColor;
        create_export_image(full?size:t.half,full?hdrColorFormat:VK_FORMAT_R16_SFLOAT,
            VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_SAMPLED_BIT,VK_IMAGE_ASPECT_COLOR_BIT,
            image->image,image->allocation,image->view);
    }
    create_export_image(size,depthFormat,VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT|VK_IMAGE_USAGE_SAMPLED_BIT,
        VK_IMAGE_ASPECT_DEPTH_BIT,t.hairDepth.image,t.hairDepth.allocation,t.hairDepth.view);
    create_export_image(size,depthFormat,VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT|VK_IMAGE_USAGE_SAMPLED_BIT,
        VK_IMAGE_ASPECT_DEPTH_BIT,t.hardDepth.image,t.hardDepth.allocation,t.hardDepth.view);
    create_export_image(size,VK_FORMAT_R32G32_SFLOAT,VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_SAMPLED_BIT,
        VK_IMAGE_ASPECT_COLOR_BIT,t.accum.image,t.accum.allocation,t.accum.view);
    auto attachment=[&](GradedImage& img,VkFormat fmt,VkImageUsageFlags usage,VkImageAspectFlags aspect){
        create_export_image(size,fmt,usage,aspect,img.image,img.allocation,img.view,sampleCount);
    };
    if(sampleCount!=VK_SAMPLE_COUNT_1_BIT) {
        attachment(t.msColor,hdrColorFormat,VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,VK_IMAGE_ASPECT_COLOR_BIT);
        attachment(t.msDepth,depthFormat,VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT|VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT,VK_IMAGE_ASPECT_DEPTH_BIT);
    }
    for(int i=0;i<9;++i) {
        int shift=i<5?i+1:9-i;
        t.size[i]={std::max(1u,size.width>>shift),std::max(1u,size.height>>shift)};
        auto& img=t.bloom[i];
        create_export_image(t.size[i],hdrColorFormat,VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_SAMPLED_BIT,
            VK_IMAGE_ASPECT_COLOR_BIT,img.image,img.allocation,img.view);
    }
}

void RenderPipeline::create_hdr_color_resources() {
    create_optics(previewOptics,previewExtent);
    create_graded_image(previewGrade, previewExtent);
    VkFormatProperties formatProperties{};
    vkGetPhysicalDeviceFormatProperties(
        physicalDevice,
        hdrColorFormat,
        &formatProperties
    );
    const VkFormatFeatureFlags requiredFeatures =
        VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT |
        VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT;
    chk(
        (formatProperties.optimalTilingFeatures & requiredFeatures) ==
        requiredFeatures
    );

    VkImageCreateInfo imageCI{};
    imageCI.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    imageCI.imageType = VK_IMAGE_TYPE_2D;
    imageCI.format = hdrColorFormat;
    imageCI.extent = {previewExtent.width, previewExtent.height, 1};
    imageCI.mipLevels = 1;
    imageCI.arrayLayers = 1;
    imageCI.samples = VK_SAMPLE_COUNT_1_BIT;
    imageCI.tiling = VK_IMAGE_TILING_OPTIMAL;
    imageCI.usage =
        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
        VK_IMAGE_USAGE_SAMPLED_BIT |
        VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    imageCI.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    VmaAllocationCreateInfo allocCI{};
    allocCI.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;

    chk(vmaCreateImage(
        allocator,
        &imageCI,
        &allocCI,
        &hdrColorImage,
        &hdrColorAllocation,
        nullptr
    ));

    VkImageViewCreateInfo viewCI{};
    viewCI.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    viewCI.image = hdrColorImage;
    viewCI.viewType = VK_IMAGE_VIEW_TYPE_2D;
    viewCI.format = hdrColorFormat;
    viewCI.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    viewCI.subresourceRange.levelCount = 1;
    viewCI.subresourceRange.layerCount = 1;

    chk(vkCreateImageView(device, &viewCI, nullptr, &hdrColorImageView));
    hdrColorInitialized = false;
}

void RenderPipeline::create_shadow_resources() {
    VkImageCreateInfo imageCI{};
    imageCI.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    imageCI.imageType = VK_IMAGE_TYPE_2D;
    imageCI.format = depthFormat;
    imageCI.extent = {shadowMapSize, shadowMapSize, 1};
    imageCI.mipLevels = 1;
    imageCI.arrayLayers = 1;
    imageCI.samples = VK_SAMPLE_COUNT_1_BIT;
    imageCI.tiling = VK_IMAGE_TILING_OPTIMAL;
    imageCI.usage =
        VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT |
        VK_IMAGE_USAGE_SAMPLED_BIT;
    imageCI.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    VmaAllocationCreateInfo allocationCI{};
    allocationCI.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
    chk(vmaCreateImage(
        allocator,
        &imageCI,
        &allocationCI,
        &shadowImage,
        &shadowImageAllocation,
        nullptr
    ));

    VkImageViewCreateInfo viewCI{};
    viewCI.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    viewCI.image = shadowImage;
    viewCI.viewType = VK_IMAGE_VIEW_TYPE_2D;
    viewCI.format = depthFormat;
    viewCI.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
    viewCI.subresourceRange.levelCount = 1;
    viewCI.subresourceRange.layerCount = 1;
    chk(vkCreateImageView(device, &viewCI, nullptr, &shadowImageView));

    VkSamplerCreateInfo samplerCI{};
    samplerCI.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    samplerCI.magFilter = VK_FILTER_NEAREST;
    samplerCI.minFilter = VK_FILTER_NEAREST;
    samplerCI.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    samplerCI.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    samplerCI.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    samplerCI.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    samplerCI.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
    samplerCI.maxLod = 0.0f;
    chk(vkCreateSampler(device, &samplerCI, nullptr, &shadowSampler));
    shadowInitialized = false;
}

void RenderPipeline::create_shadow_descriptors() {
    VkDescriptorSetLayoutBinding binding{};
    binding.binding = 0;
    binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    binding.descriptorCount = 1;
    binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

    VkDescriptorSetLayoutCreateInfo layoutCI{};
    layoutCI.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    auto bindings=std::array{binding,binding,binding};bindings[1].binding=1;bindings[2].binding=2;
    layoutCI.bindingCount=3;layoutCI.pBindings=bindings.data();
    chk(vkCreateDescriptorSetLayout(
        device,
        &layoutCI,
        nullptr,
        &shadowSetLayout
    ));

    VkDescriptorPoolSize poolSize{};
    poolSize.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    poolSize.descriptorCount = 6;
    VkDescriptorPoolCreateInfo poolCI{};
    poolCI.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolCI.maxSets = 2;
    poolCI.poolSizeCount = 1;
    poolCI.pPoolSizes = &poolSize;
    chk(vkCreateDescriptorPool(
        device,
        &poolCI,
        nullptr,
        &shadowDescriptorPool
    ));

    VkDescriptorSetAllocateInfo allocateInfo{};
    allocateInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocateInfo.descriptorPool = shadowDescriptorPool;
    allocateInfo.descriptorSetCount = 1;
    allocateInfo.pSetLayouts = &shadowSetLayout;
    chk(vkAllocateDescriptorSets(device, &allocateInfo, &shadowSet));

    chk(vkAllocateDescriptorSets(device,&allocateInfo,&exportShadowSet));
    VkDescriptorImageInfo imageInfo{};
    imageInfo.sampler = shadowSampler;
    imageInfo.imageView = shadowImageView;
    imageInfo.imageLayout = VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL;
    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = shadowSet;
    write.dstBinding = 0;
    write.descriptorCount = 1;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = &imageInfo;
    vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
    write.dstSet=exportShadowSet;vkUpdateDescriptorSets(device,1,&write,0,nullptr);
}

VkSampleCountFlagBits RenderPipeline::supported_samples(int wanted) {
    VkPhysicalDeviceDepthStencilResolveProperties resolve{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DEPTH_STENCIL_RESOLVE_PROPERTIES};
    VkPhysicalDeviceProperties2 props{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2,&resolve};
    vkGetPhysicalDeviceProperties2(physicalDevice,&props);
    depthResolve=(resolve.supportedDepthResolveModes&VK_RESOLVE_MODE_MIN_BIT)?VK_RESOLVE_MODE_MIN_BIT:VK_RESOLVE_MODE_SAMPLE_ZERO_BIT;
    auto flags=props.properties.limits.framebufferColorSampleCounts & props.properties.limits.framebufferDepthSampleCounts;
    for(auto fmt:{hdrColorFormat,depthFormat}) {
        VkImageFormatProperties image{};
        VkImageUsageFlags usage=fmt==hdrColorFormat
            ? VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_SAMPLED_BIT
            : VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT|VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT;
        if(vkGetPhysicalDeviceImageFormatProperties(physicalDevice,fmt,VK_IMAGE_TYPE_2D,VK_IMAGE_TILING_OPTIMAL,usage,0,&image)==VK_SUCCESS)
            flags&=image.sampleCounts;
        else return VK_SAMPLE_COUNT_1_BIT;
    }
    while(wanted>1 && !(flags&wanted)) wanted/=2;
    return VkSampleCountFlagBits(wanted);
}

void RenderPipeline::update_post_set(
    VkDescriptorSet set,
    VkImageView colorView,
    VkImageView exportDepthView, VkImageView bloomView
) {
    std::array<VkDescriptorImageInfo, 4> imageInfos{};
    imageInfos[0] = {
        hdrColorSampler,
        colorView,
        VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL,
    };
    imageInfos[1] = {
        hdrColorSampler,
        exportDepthView,
        VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL,
    };
    imageInfos[2]={hdrColorSampler,bloomView?bloomView:colorView,VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL};
    imageInfos[3]={hdrColorSampler,lutImage.view,VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL};
    std::array<VkWriteDescriptorSet, 4> writes{};
    for (std::uint32_t binding = 0; binding < writes.size(); ++binding) {
        writes[binding].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[binding].dstSet = set;
        writes[binding].dstBinding = binding;
        writes[binding].descriptorCount = 1;
        writes[binding].descriptorType =
            VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        writes[binding].pImageInfo = &imageInfos[binding];
    }
    vkUpdateDescriptorSets(
        device,
        static_cast<std::uint32_t>(writes.size()),
        writes.data(),
        0,
        nullptr
    );
}

void RenderPipeline::bind_bloom(const OpticalTargets& t,const std::array<VkDescriptorSet,9>& sets,VkImageView hdr) {
    for(int i=0;i<9;++i) {
        auto source=i?t.bloom[i-1].view:hdr;
        update_post_set(sets[i],source,i>=5?t.bloom[8-i].view:source);
    }
}

void RenderPipeline::bind_anime(const OpticalTargets& t,VkImageView hdr,VkImageView depth,bool exporting) {
    if(t.msColor.view){
        auto set=exporting?exportResolve:previewResolve;
        update_post_set(set,hdr,depth);
        VkDescriptorImageInfo source{{},t.msColor.view,VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL};
        VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        write.dstSet=set; write.dstBinding=4; write.descriptorCount=1;
        write.descriptorType=VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE; write.pImageInfo=&source;
        vkUpdateDescriptorSets(device,1,&write,0,nullptr);
    }
    auto& sets=exporting?exportAo:previewAo;
    update_post_set(sets[0],depth,depth);
    update_post_set(sets[1],t.aoRaw.view,depth);
    update_post_set(sets[2],hdr,depth,t.aoFiltered.view);
    VkDescriptorImageInfo image{shadowSampler,t.hairDepth.view,VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    write.dstSet=exporting?exportShadowSet:shadowSet;write.dstBinding=1;write.descriptorCount=1;
    write.descriptorType=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;write.pImageInfo=&image;
    vkUpdateDescriptorSets(device,1,&write,0,nullptr);
}
void RenderPipeline::update_post_descriptor() {
    bind_anime(previewOptics,hdrColorImageView,depthImageView,false);
    update_post_set(previewMerge,previewOptics.accum.view,previewOptics.hardDepth.view);
    bind_bloom(previewOptics,previewBloomSets,previewOptics.aoColor.view);
    update_post_set(postSet, previewOptics.aoColor.view, depthImageView,previewOptics.bloom.back().view);
    update_post_set(previewAaSet, previewGrade.view, depthImageView);
}

void RenderPipeline::create_post_descriptors() {
    std::array<VkDescriptorSetLayoutBinding, 5> bindings{};
    for (std::uint32_t binding = 0; binding < bindings.size(); ++binding) {
        bindings[binding].binding = binding;
        bindings[binding].descriptorType =
            VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
        bindings[binding].descriptorCount = 1;
        bindings[binding].stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    }

    VkDescriptorSetLayoutCreateInfo layoutCI{};
    layoutCI.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    bindings[4].descriptorType=VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    layoutCI.bindingCount = static_cast<std::uint32_t>(bindings.size());
    layoutCI.pBindings = bindings.data();

    chk(vkCreateDescriptorSetLayout(
        device,
        &layoutCI,
        nullptr,
        &postSetLayout
    ));

    VkSamplerCreateInfo samplerCI{};
    samplerCI.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    samplerCI.magFilter = VK_FILTER_LINEAR;
    samplerCI.minFilter = VK_FILTER_LINEAR;
    samplerCI.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    samplerCI.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    samplerCI.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    samplerCI.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    samplerCI.maxLod = 0.0f;

    chk(vkCreateSampler(device, &samplerCI, nullptr, &hdrColorSampler));


    VkDescriptorPoolCreateInfo poolCI{};
    poolCI.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    const VkDescriptorPoolSize sizes[]={{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,128},{VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,32}};
    poolCI.maxSets = 32;
    poolCI.poolSizeCount = 2;
    poolCI.pPoolSizes = sizes;

    chk(vkCreateDescriptorPool(
        device,
        &poolCI,
        nullptr,
        &postDescriptorPool
    ));

    VkDescriptorSetAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocInfo.descriptorPool = postDescriptorPool;
    std::array<VkDescriptorSetLayout,32> layouts; layouts.fill(postSetLayout);
    std::array<VkDescriptorSet,32> sets{};
    allocInfo.descriptorSetCount = static_cast<std::uint32_t>(layouts.size());
    allocInfo.pSetLayouts = layouts.data();

    chk(vkAllocateDescriptorSets(device, &allocInfo, sets.data()));
    std::copy_n(sets.begin()+24,3,previewAo.begin());std::copy_n(sets.begin()+27,3,exportAo.begin());
    previewResolve=sets[30]; exportResolve=sets[31];
    previewMerge=sets[22]; exportMerge=sets[23];
    postSet = sets[0];
    exportPostSet = sets[1];
    previewAaSet = sets[2];
    exportAaSet = sets[3];
    std::copy_n(sets.begin()+4,9,previewBloomSets.begin());
    std::copy_n(sets.begin()+13,9,exportBloomSets.begin());
    update_post_descriptor();
}

void RenderPipeline::create_shader_module() {
    // shader.slang 由构建脚本分别编成 vertex.spv / fragment.spv。
    vertexShaderModule = create_shader_module_from_spirv("vertex.spv");
    fragmentShaderModule = create_shader_module_from_spirv("fragment.spv");
    postVertexShaderModule =
        create_shader_module_from_spirv("post_vertex.spv");
    postFragmentShaderModule =
        create_shader_module_from_spirv("post_fragment.spv");
    shadowVertexShaderModule =
        create_shader_module_from_spirv("shadow_vertex.spv");
    outlineVertexShaderModule =
        create_shader_module_from_spirv("outline_vertex.spv");
    outlineFragmentShaderModule =
        create_shader_module_from_spirv("outline_fragment.spv");
}

void RenderPipeline::create_pipeline_layout() {
    VkPipelineLayoutCreateInfo ci{};
    ci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    const std::array<VkDescriptorSetLayout, 3> setLayouts{
        textureSetLayout, shadowSetLayout, frameSetLayout,
    };
    ci.setLayoutCount = static_cast<std::uint32_t>(setLayouts.size());
    ci.pSetLayouts = setLayouts.data();


    chk(vkCreatePipelineLayout(device, &ci, nullptr, &pipelineLayout));
}

void RenderPipeline::fill_vertex_input(
    VkPipelineVertexInputStateCreateInfo& outState,
    VkVertexInputBindingDescription& binding,
    std::array<VkVertexInputAttributeDescription, 10>& attrs
) {
    // The single interleaved layout serves the static set and skinned role.
    binding.binding = 0;
    binding.stride = sizeof(Vertex);
    binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

    attrs[0].location = 0;
    attrs[0].binding = 0;
    attrs[0].format = VK_FORMAT_R32G32B32_SFLOAT;
    attrs[0].offset = offsetof(Vertex, pos);

    attrs[1].location = 1;
    attrs[1].binding = 0;
    attrs[1].format = VK_FORMAT_R32G32B32_SFLOAT;
    attrs[1].offset = offsetof(Vertex, normal);

    attrs[2].location = 2;
    attrs[2].binding = 0;
    attrs[2].format = VK_FORMAT_R32G32_SFLOAT;
    attrs[2].offset = offsetof(Vertex, uv);

    attrs[3].location = 3;
    attrs[3].binding = 0;
    attrs[3].format = VK_FORMAT_R32_UINT;
    attrs[3].offset = offsetof(Vertex, objectIndex);

    attrs[4] = {4, 0, VK_FORMAT_R32_UINT,
        static_cast<std::uint32_t>(offsetof(Vertex, materialIndex))};
    attrs[5] = {5, 0, VK_FORMAT_R32G32B32A32_UINT,
        static_cast<std::uint32_t>(offsetof(Vertex, joints))};
    attrs[6] = {6, 0, VK_FORMAT_R32G32B32A32_SFLOAT,
        static_cast<std::uint32_t>(offsetof(Vertex, weights))};
    attrs[7] = {7, 0, VK_FORMAT_R32_UINT, offsetof(Vertex, morphRow)};
    attrs[9]={9,0,VK_FORMAT_R32G32B32A32_SFLOAT,offsetof(Vertex,tangent)};
    attrs[8] = {8, 0, VK_FORMAT_R32G32B32A32_SFLOAT,
        static_cast<std::uint32_t>(offsetof(Vertex, outlineNormalScale))};

    outState = {};
    outState.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    outState.vertexBindingDescriptionCount = 1;
    outState.pVertexBindingDescriptions = &binding;
    outState.vertexAttributeDescriptionCount =
        static_cast<uint32_t>(attrs.size());
    outState.pVertexAttributeDescriptions = attrs.data();
}

void RenderPipeline::create_graphics_pipeline() {
    // Pipeline 固化了 shader、顶点输入、光栅化、深度、混合等状态。
    // 本项目使用 dynamic rendering，所以不需要传统 VkRenderPass。
    create_pipeline_layout();

    std::array<VkPipelineShaderStageCreateInfo, 2> stages{};
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vertexShaderModule;
    stages[0].pName = "main";
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fragmentShaderModule;
    stages[1].pName = "main";

    VkVertexInputBindingDescription binding{};
    std::array<VkVertexInputAttributeDescription, 10> attrs{};
    VkPipelineVertexInputStateCreateInfo vertexInput{};
    fill_vertex_input(vertexInput, binding, attrs);

    VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
    inputAssembly.sType =
        VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    std::array<VkDynamicState, 2> dynamicStates{
        VK_DYNAMIC_STATE_VIEWPORT,
        VK_DYNAMIC_STATE_SCISSOR,
    };

    VkPipelineDynamicStateCreateInfo dynamicState{};
    dynamicState.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamicState.dynamicStateCount = static_cast<uint32_t>(dynamicStates.size());
    dynamicState.pDynamicStates = dynamicStates.data();

    VkPipelineViewportStateCreateInfo viewportState{};
    viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewportState.viewportCount = 1;
    viewportState.scissorCount = 1;

    VkPipelineRasterizationStateCreateInfo rasterState{};
    rasterState.sType =
        VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rasterState.polygonMode = VK_POLYGON_MODE_FILL;
    rasterState.cullMode = VK_CULL_MODE_NONE;
    rasterState.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rasterState.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo msaa{};
    msaa.sType =
        VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    msaa.rasterizationSamples = sampleCount;

    VkPipelineDepthStencilStateCreateInfo depthState{};
    depthState.sType =
        VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depthState.depthTestEnable = VK_TRUE;
    depthState.depthWriteEnable = VK_TRUE;
    depthState.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;

    VkPipelineColorBlendAttachmentState blendAttachment{};
    blendAttachment.colorWriteMask =
        VK_COLOR_COMPONENT_R_BIT |
        VK_COLOR_COMPONENT_G_BIT |
        VK_COLOR_COMPONENT_B_BIT |
        VK_COLOR_COMPONENT_A_BIT;

    VkPipelineColorBlendStateCreateInfo blendState{};
    blendState.sType =
        VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    blendState.attachmentCount = 1;
    blendState.pAttachments = &blendAttachment;

    VkPipelineRenderingCreateInfo renderingInfo{};
    // dynamic rendering 仍然要在创建 pipeline 时声明 attachment format。
    renderingInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    renderingInfo.colorAttachmentCount = 1;
    renderingInfo.pColorAttachmentFormats = &hdrColorFormat;
    renderingInfo.depthAttachmentFormat = depthFormat;

    VkGraphicsPipelineCreateInfo ci{};
    ci.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    ci.pNext = &renderingInfo;
    ci.stageCount = static_cast<uint32_t>(stages.size());
    ci.pStages = stages.data();
    ci.pVertexInputState = &vertexInput;
    ci.pInputAssemblyState = &inputAssembly;
    ci.pViewportState = &viewportState;
    ci.pRasterizationState = &rasterState;
    ci.pMultisampleState = &msaa;
    ci.pDepthStencilState = &depthState;
    ci.pColorBlendState = &blendState;
    ci.pDynamicState = &dynamicState;
    ci.layout = pipelineLayout;

    chk(vkCreateGraphicsPipelines(
        device,
        VK_NULL_HANDLE,
        1,
        &ci,
        nullptr,
        &pipeline
    ));

    msaa.alphaToCoverageEnable = sampleCount != VK_SAMPLE_COUNT_1_BIT;
    chk(vkCreateGraphicsPipelines(device,{},1,&ci,nullptr,&cutoutPipeline));
    msaa.alphaToCoverageEnable = VK_FALSE;
    auto hairShader=create_shader_module_from_spirv("hairDepth.spv");
    stages[1].module=hairShader;
    msaa.rasterizationSamples=VK_SAMPLE_COUNT_1_BIT;
    renderingInfo.colorAttachmentCount=blendState.attachmentCount=0;
    chk(vkCreateGraphicsPipelines(device,{},1,&ci,nullptr,&hairPass));
    vkDestroyShaderModule(device,hairShader,nullptr);
    stages[1].module=fragmentShaderModule;
    msaa.rasterizationSamples=sampleCount;
    renderingInfo.colorAttachmentCount=blendState.attachmentCount=1;
    // Dedicated alpha-blend pipeline for MToon Transparent decals (lashes, brows,
    // eyeline, eye highlights, soft hair fringes) sorted by renderQueue.
    depthState.depthWriteEnable = VK_FALSE;
    blendAttachment.blendEnable = VK_TRUE;
    blendAttachment.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    blendAttachment.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blendAttachment.colorBlendOp = VK_BLEND_OP_ADD;
    blendAttachment.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
    blendAttachment.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    blendAttachment.alphaBlendOp = VK_BLEND_OP_ADD;

    chk(vkCreateGraphicsPipelines(
        device,
        VK_NULL_HANDLE,
        1,
        &ci,
        nullptr,
        &alphaBlendPipeline
    ));
    auto browShader=create_shader_module_from_spirv("browOverlay.spv");
    stages[1].module=browShader;
    chk(vkCreateGraphicsPipelines(device,{},1,&ci,nullptr,&browPass));
    vkDestroyShaderModule(device,browShader,nullptr);stages[1].module=fragmentShaderModule;
    depthState.depthWriteEnable=VK_TRUE;
    chk(vkCreateGraphicsPipelines(device,{},1,&ci,nullptr,&splatDecals));
    blendAttachment.colorWriteMask=0;
    depthState.depthCompareOp=VK_COMPARE_OP_ALWAYS;
    chk(vkCreateGraphicsPipelines(device,{},1,&ci,nullptr,&resetCharacterDepth));
    msaa.alphaToCoverageEnable = sampleCount != VK_SAMPLE_COUNT_1_BIT;
    chk(vkCreateGraphicsPipelines(device,{},1,&ci,nullptr,&resetCutoutDepth));
    msaa.alphaToCoverageEnable = VK_FALSE;
    depthState.depthCompareOp=VK_COMPARE_OP_LESS_OR_EQUAL;
    depthState.depthWriteEnable=VK_FALSE;
    blendAttachment.colorWriteMask=15;
    auto catcherShader=create_shader_module_from_spirv("catcher.spv");
    auto catcherVertex=create_shader_module_from_spirv("catcherVertex.spv");
    vertexInput.vertexBindingDescriptionCount=vertexInput.vertexAttributeDescriptionCount=0;
    stages[0].module=catcherVertex;
    stages[1].module=catcherShader;
    chk(vkCreateGraphicsPipelines(device,{},1,&ci,nullptr,&catcherPass));
    vkDestroyShaderModule(device,catcherShader,nullptr);
    vkDestroyShaderModule(device,catcherVertex,nullptr);
    if(!splatLayout)init_splat_compute();
    ci.layout=splatLayout;
    vertexInput.vertexBindingDescriptionCount=vertexInput.vertexAttributeDescriptionCount=0;
    auto vertex=create_shader_module_from_spirv("splatVertex.spv");
    auto color=create_shader_module_from_spirv("splatColor.spv");
    auto core=create_shader_module_from_spirv("splatCore.spv");
    stages[0].module=vertex;stages[1].module=color;
    chk(vkCreateGraphicsPipelines(device,{},1,&ci,nullptr,&splatColor));
    if(!probeDraw){
        auto capture=create_shader_module_from_spirv("probeSplat.spv");
        stages[1].module=capture;
        msaa.rasterizationSamples=VK_SAMPLE_COUNT_1_BIT;
        renderingInfo.depthAttachmentFormat=VK_FORMAT_UNDEFINED;
        depthState.depthTestEnable=VK_FALSE;
        chk(vkCreateGraphicsPipelines(device,{},1,&ci,nullptr,&probeDraw));
        vkDestroyShaderModule(device,capture,nullptr);
        depthState.depthTestEnable=VK_TRUE;
        renderingInfo.depthAttachmentFormat=depthFormat;
        msaa.rasterizationSamples=sampleCount;
    }
    auto coreVertex=create_shader_module_from_spirv("coreVertex.spv");
    stages[0].module=coreVertex;stages[1].module=core;depthState.depthWriteEnable=VK_TRUE;
    blendAttachment.colorWriteMask=0;blendAttachment.blendEnable=VK_FALSE;
    chk(vkCreateGraphicsPipelines(device,{},1,&ci,nullptr,&splatCore));
    auto accum=create_shader_module_from_spirv("splatAccum.spv");
    auto accumVertex=create_shader_module_from_spirv("accumVertex.spv");
    stages[0].module=accumVertex; stages[1].module=accum;
    VkFormat accumFormat=VK_FORMAT_R32G32_SFLOAT;
    renderingInfo.pColorAttachmentFormats=&accumFormat;
    renderingInfo.depthAttachmentFormat=depthFormat;
    msaa.rasterizationSamples=VK_SAMPLE_COUNT_1_BIT;
    depthState.depthWriteEnable=VK_FALSE;
    blendAttachment.colorWriteMask=VK_COLOR_COMPONENT_R_BIT|VK_COLOR_COMPONENT_G_BIT;
    blendAttachment.blendEnable=VK_TRUE;
    blendAttachment.srcColorBlendFactor=blendAttachment.dstColorBlendFactor=VK_BLEND_FACTOR_ONE;
    chk(vkCreateGraphicsPipelines(device,{},1,&ci,nullptr,&accumPass));
    for(auto module:{vertex,coreVertex,color,core,accum,accumVertex})vkDestroyShaderModule(device,module,nullptr);
}

void RenderPipeline::create_shadow_pipeline() {
    VkPipelineLayoutCreateInfo layoutCI{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    const VkDescriptorSetLayout layouts[]={frameSetLayout,textureSetLayout};
    layoutCI.setLayoutCount = 2;
    layoutCI.pSetLayouts = layouts;
    chk(vkCreatePipelineLayout(
        device,
        &layoutCI,
        nullptr,
        &shadowPipelineLayout
    ));

    VkPipelineShaderStageCreateInfo stage{};
    stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stage.stage = VK_SHADER_STAGE_VERTEX_BIT;
    stage.module = shadowVertexShaderModule;
    stage.pName = "main";

    VkVertexInputBindingDescription binding{};
    binding.binding = 0;
    binding.stride = sizeof(Vertex);
    binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
    std::array<VkVertexInputAttributeDescription, 7> attrs{};
    attrs[5]={2,0,VK_FORMAT_R32G32_SFLOAT,offsetof(Vertex,uv)};
    attrs[6]={4,0,VK_FORMAT_R32_UINT,offsetof(Vertex,materialIndex)};
    attrs[0] = {
        0,
        0,
        VK_FORMAT_R32G32B32_SFLOAT,
        static_cast<std::uint32_t>(offsetof(Vertex, pos)),
    };
    attrs[1] = {
        3,
        0,
        VK_FORMAT_R32_UINT,
        static_cast<std::uint32_t>(offsetof(Vertex, objectIndex)),
    };
    attrs[2] = {5, 0, VK_FORMAT_R32G32B32A32_UINT,
        static_cast<std::uint32_t>(offsetof(Vertex, joints))};
    attrs[3] = {6, 0, VK_FORMAT_R32G32B32A32_SFLOAT,
        static_cast<std::uint32_t>(offsetof(Vertex, weights))};
    attrs[4] = {7, 0, VK_FORMAT_R32_UINT, offsetof(Vertex, morphRow)};
    VkPipelineVertexInputStateCreateInfo vertexInput{};
    vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertexInput.vertexBindingDescriptionCount = 1;
    vertexInput.pVertexBindingDescriptions = &binding;
    vertexInput.vertexAttributeDescriptionCount =
        static_cast<std::uint32_t>(attrs.size());
    vertexInput.pVertexAttributeDescriptions = attrs.data();

    VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
    inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    const std::array<VkDynamicState, 2> dynamicStates{
        VK_DYNAMIC_STATE_VIEWPORT,
        VK_DYNAMIC_STATE_SCISSOR,
    };
    VkPipelineDynamicStateCreateInfo dynamicState{};
    dynamicState.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamicState.dynamicStateCount = static_cast<std::uint32_t>(dynamicStates.size());
    dynamicState.pDynamicStates = dynamicStates.data();

    VkPipelineViewportStateCreateInfo viewportState{};
    viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewportState.viewportCount = 1;
    viewportState.scissorCount = 1;

    VkPipelineRasterizationStateCreateInfo rasterState{};
    rasterState.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rasterState.polygonMode = VK_POLYGON_MODE_FILL;
    rasterState.cullMode = VK_CULL_MODE_NONE;
    rasterState.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rasterState.depthBiasEnable = VK_TRUE;
    rasterState.depthBiasConstantFactor = 1.25f;
    rasterState.depthBiasSlopeFactor = 1.75f;
    rasterState.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo multisample{};
    multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    VkPipelineDepthStencilStateCreateInfo depthState{};
    depthState.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depthState.depthTestEnable = VK_TRUE;
    depthState.depthWriteEnable = VK_TRUE;
    depthState.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;

    VkPipelineRenderingCreateInfo renderingInfo{};
    renderingInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    renderingInfo.depthAttachmentFormat = depthFormat;

    VkGraphicsPipelineCreateInfo pipelineCI{};
    pipelineCI.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    pipelineCI.pNext = &renderingInfo;
    auto fragment=stage;
    fragment.stage=VK_SHADER_STAGE_FRAGMENT_BIT;
    fragment.module=create_shader_module_from_spirv("shadow_cutout.spv");
    VkPipelineShaderStageCreateInfo stages[]={stage,fragment};
    pipelineCI.stageCount = 2;
    pipelineCI.pStages = stages;
    pipelineCI.pVertexInputState = &vertexInput;
    pipelineCI.pInputAssemblyState = &inputAssembly;
    pipelineCI.pViewportState = &viewportState;
    pipelineCI.pRasterizationState = &rasterState;
    pipelineCI.pMultisampleState = &multisample;
    pipelineCI.pDepthStencilState = &depthState;
    pipelineCI.pDynamicState = &dynamicState;
    pipelineCI.layout = shadowPipelineLayout;

    chk(vkCreateGraphicsPipelines(
        device,
        VK_NULL_HANDLE,
        1,
        &pipelineCI,
        nullptr,
        &shadowPipeline
    ));
    vkDestroyShaderModule(device,fragment.module,nullptr);
}

void RenderPipeline::create_outline_pipeline() {
    VkPipelineLayoutCreateInfo layoutCI{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    layoutCI.setLayoutCount = 1;
    layoutCI.pSetLayouts = &frameSetLayout;
    chk(vkCreatePipelineLayout(
        device,
        &layoutCI,
        nullptr,
        &outlinePipelineLayout
    ));

    std::array<VkPipelineShaderStageCreateInfo, 2> stages{};
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = outlineVertexShaderModule;
    stages[0].pName = "main";
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = outlineFragmentShaderModule;
    stages[1].pName = "main";

    VkVertexInputBindingDescription binding{};
    binding.binding = 0;
    binding.stride = sizeof(Vertex);
    binding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
    std::array<VkVertexInputAttributeDescription, 6> attrs{};
    attrs[0] = {0, 0, VK_FORMAT_R32G32B32_SFLOAT,
        static_cast<std::uint32_t>(offsetof(Vertex, pos))};
    attrs[1] = {3, 0, VK_FORMAT_R32_UINT,
        static_cast<std::uint32_t>(offsetof(Vertex, objectIndex))};
    attrs[2] = {4, 0, VK_FORMAT_R32_UINT,
        static_cast<std::uint32_t>(offsetof(Vertex, materialIndex))};
    attrs[3] = {5, 0, VK_FORMAT_R32G32B32A32_UINT,
        static_cast<std::uint32_t>(offsetof(Vertex, joints))};
    attrs[4] = {6, 0, VK_FORMAT_R32G32B32A32_SFLOAT,
        static_cast<std::uint32_t>(offsetof(Vertex, weights))};
    attrs[5] = {7, 0, VK_FORMAT_R32_UINT, offsetof(Vertex, morphRow)};
    std::array<VkVertexInputAttributeDescription, 7> outlineAttrs{};
    std::copy(attrs.begin(), attrs.end(), outlineAttrs.begin());
    outlineAttrs[6] = {8, 0, VK_FORMAT_R32G32B32A32_SFLOAT,
        static_cast<std::uint32_t>(offsetof(Vertex, outlineNormalScale))};
    VkPipelineVertexInputStateCreateInfo vertexInput{};
    vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vertexInput.vertexBindingDescriptionCount = 1;
    vertexInput.pVertexBindingDescriptions = &binding;
    vertexInput.vertexAttributeDescriptionCount =
        static_cast<std::uint32_t>(outlineAttrs.size());
    vertexInput.pVertexAttributeDescriptions = outlineAttrs.data();

    VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
    inputAssembly.sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    const std::array<VkDynamicState, 2> dynamicStates{
        VK_DYNAMIC_STATE_VIEWPORT,
        VK_DYNAMIC_STATE_SCISSOR,
    };
    VkPipelineDynamicStateCreateInfo dynamicState{};
    dynamicState.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamicState.dynamicStateCount = static_cast<std::uint32_t>(dynamicStates.size());
    dynamicState.pDynamicStates = dynamicStates.data();
    VkPipelineViewportStateCreateInfo viewportState{};
    viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewportState.viewportCount = 1;
    viewportState.scissorCount = 1;

    VkPipelineRasterizationStateCreateInfo rasterState{};
    rasterState.sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rasterState.polygonMode = VK_POLYGON_MODE_FILL;
    rasterState.cullMode = VK_CULL_MODE_FRONT_BIT;
    rasterState.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rasterState.lineWidth = 1.0f;
    VkPipelineMultisampleStateCreateInfo multisample{};
    multisample.sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisample.rasterizationSamples = sampleCount;
    VkPipelineDepthStencilStateCreateInfo depthState{};
    depthState.sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    depthState.depthTestEnable = VK_TRUE;
    depthState.depthWriteEnable = VK_TRUE;
    depthState.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    VkPipelineColorBlendAttachmentState blendAttachment{};
    blendAttachment.colorWriteMask =
        VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
        VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    VkPipelineColorBlendStateCreateInfo blendState{};
    blendState.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    blendState.attachmentCount = 1;
    blendState.pAttachments = &blendAttachment;
    VkPipelineRenderingCreateInfo renderingInfo{};
    renderingInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    renderingInfo.colorAttachmentCount = 1;
    renderingInfo.pColorAttachmentFormats = &hdrColorFormat;
    renderingInfo.depthAttachmentFormat = depthFormat;

    VkGraphicsPipelineCreateInfo pipelineCI{};
    pipelineCI.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    pipelineCI.pNext = &renderingInfo;
    pipelineCI.stageCount = static_cast<std::uint32_t>(stages.size());
    pipelineCI.pStages = stages.data();
    pipelineCI.pVertexInputState = &vertexInput;
    pipelineCI.pInputAssemblyState = &inputAssembly;
    pipelineCI.pViewportState = &viewportState;
    pipelineCI.pRasterizationState = &rasterState;
    pipelineCI.pMultisampleState = &multisample;
    pipelineCI.pDepthStencilState = &depthState;
    pipelineCI.pColorBlendState = &blendState;
    pipelineCI.pDynamicState = &dynamicState;
    pipelineCI.layout = outlinePipelineLayout;
    chk(vkCreateGraphicsPipelines(
        device,
        VK_NULL_HANDLE,
        1,
        &pipelineCI,
        nullptr,
        &outlinePipeline
    ));
    depthState.depthCompareOp=VK_COMPARE_OP_ALWAYS;
    blendAttachment.colorWriteMask=0;
    chk(vkCreateGraphicsPipelines(device,{},1,&pipelineCI,nullptr,&resetOutlineDepth));
}

void RenderPipeline::create_post_pipeline() {
    VkPushConstantRange pushRange{};
    pushRange.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;
    pushRange.offset = 0;
    pushRange.size = sizeof(VkDeviceAddress);

    VkPipelineLayoutCreateInfo layoutCI{};
    layoutCI.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    layoutCI.setLayoutCount = 1;
    layoutCI.pSetLayouts = &postSetLayout;
    layoutCI.pushConstantRangeCount = 1;
    layoutCI.pPushConstantRanges = &pushRange;

    chk(vkCreatePipelineLayout(
        device,
        &layoutCI,
        nullptr,
        &postPipelineLayout
    ));

    std::array<VkPipelineShaderStageCreateInfo, 2> stages{};
    stages[0].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = postVertexShaderModule;
    stages[0].pName = "main";
    stages[1].sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = postFragmentShaderModule;
    stages[1].pName = "main";

    VkPipelineVertexInputStateCreateInfo vertexInput{};
    vertexInput.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;

    VkPipelineInputAssemblyStateCreateInfo inputAssembly{};
    inputAssembly.sType =
        VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    inputAssembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    std::array<VkDynamicState, 2> dynamicStates{
        VK_DYNAMIC_STATE_VIEWPORT,
        VK_DYNAMIC_STATE_SCISSOR,
    };
    VkPipelineDynamicStateCreateInfo dynamicState{};
    dynamicState.sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dynamicState.dynamicStateCount =
        static_cast<uint32_t>(dynamicStates.size());
    dynamicState.pDynamicStates = dynamicStates.data();

    VkPipelineViewportStateCreateInfo viewportState{};
    viewportState.sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    viewportState.viewportCount = 1;
    viewportState.scissorCount = 1;

    VkPipelineRasterizationStateCreateInfo rasterState{};
    rasterState.sType =
        VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rasterState.polygonMode = VK_POLYGON_MODE_FILL;
    rasterState.cullMode = VK_CULL_MODE_NONE;
    rasterState.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rasterState.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo multisample{};
    multisample.sType =
        VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    VkPipelineColorBlendAttachmentState blendAttachment{};
    blendAttachment.colorWriteMask =
        VK_COLOR_COMPONENT_R_BIT |
        VK_COLOR_COMPONENT_G_BIT |
        VK_COLOR_COMPONENT_B_BIT |
        VK_COLOR_COMPONENT_A_BIT;

    VkPipelineColorBlendStateCreateInfo blendState{};
    blendState.sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    blendState.attachmentCount = 1;
    blendState.pAttachments = &blendAttachment;

    VkPipelineRenderingCreateInfo renderingInfo{};
    renderingInfo.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    renderingInfo.colorAttachmentCount = 1;
    renderingInfo.pColorAttachmentFormats = &swapchainFormat;

    VkGraphicsPipelineCreateInfo pipelineCI{};
    pipelineCI.sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    pipelineCI.pNext = &renderingInfo;
    pipelineCI.stageCount = static_cast<uint32_t>(stages.size());
    pipelineCI.pStages = stages.data();
    pipelineCI.pVertexInputState = &vertexInput;
    pipelineCI.pInputAssemblyState = &inputAssembly;
    pipelineCI.pViewportState = &viewportState;
    pipelineCI.pRasterizationState = &rasterState;
    pipelineCI.pMultisampleState = &multisample;
    pipelineCI.pColorBlendState = &blendState;
    pipelineCI.pDynamicState = &dynamicState;
    pipelineCI.layout = postPipelineLayout;

    chk(vkCreateGraphicsPipelines(
        device,
        VK_NULL_HANDLE,
        1,
        &pipelineCI,
        nullptr,
        &postPipeline
    ));
    VkShaderModule aaModule = create_shader_module_from_spirv("aa_fragment.spv");
    stages[1].module = aaModule;
    chk(vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &pipelineCI, nullptr, &aaPipeline));
    vkDestroyShaderModule(device, aaModule, nullptr);
    renderingInfo.pColorAttachmentFormats=&hdrColorFormat;
    auto makeBloom=[&](const char* file,VkPipeline& pass) {
        stages[1].module=create_shader_module_from_spirv(file);
        chk(vkCreateGraphicsPipelines(device,VK_NULL_HANDLE,1,&pipelineCI,nullptr,&pass));
        vkDestroyShaderModule(device,stages[1].module,nullptr);
    };
    VkFormat scalarFormat=VK_FORMAT_R16_SFLOAT;
    renderingInfo.pColorAttachmentFormats=&scalarFormat;
    makeBloom("gtao.spv",gtaoPass);makeBloom("aoBlur.spv",aoBlurPass);
    renderingInfo.pColorAttachmentFormats=&hdrColorFormat;
    makeBloom("msaa_resolve.spv",resolvePipeline);
    makeBloom("aoComposite.spv",aoCompositePass);
    makeBloom("prefilter.spv",bloomPrefilter);
    makeBloom("downsample.spv",bloomDown);
    makeBloom("upsample.spv",bloomUp);
    renderingInfo.colorAttachmentCount=blendState.attachmentCount=0;
    renderingInfo.depthAttachmentFormat=depthFormat;
    VkPipelineDepthStencilStateCreateInfo depth{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    depth.depthTestEnable=depth.depthWriteEnable=VK_TRUE;
    depth.depthCompareOp=VK_COMPARE_OP_ALWAYS;
    pipelineCI.pDepthStencilState=&depth;
    makeBloom("mergeDepth.spv",mergePass);
}

RenderPipeline::StageRect RenderPipeline::stage_safe_rect_pixels() const {
    return {
        0.0f,
        0.0f,
        static_cast<float>(std::max(swapchainExtent.width, 1u)),
        static_cast<float>(std::max(swapchainExtent.height, 1u)),
    };
}

RenderPipeline::PhotoViewport RenderPipeline::calculate_photo_viewport() {
    const float targetAspect = studio::outputAspect(shotState.output);
    const StageRect safe = stage_safe_rect_pixels();
    const float safeWidth = std::max(safe.width, 1.0f);
    const float safeHeight = std::max(safe.height, 1.0f);
    const float safeAspect = safeWidth / safeHeight;

    float width = safeWidth;
    float height = safeHeight;
    if (safeAspect > targetAspect) {
        width = safeHeight * targetAspect;
    } else {
        height = safeWidth / targetAspect;
    }

    const float x = safe.x + (safeWidth - width) * 0.5f;
    const float y = safe.y + (safeHeight - height) * 0.5f;
    const std::int32_t maxW = static_cast<std::int32_t>(std::max(swapchainExtent.width, 1u));
    const std::int32_t maxH = static_cast<std::int32_t>(std::max(swapchainExtent.height, 1u));
    const std::int32_t sx = std::clamp(static_cast<std::int32_t>(std::floor(x)), 0, maxW - 1);
    const std::int32_t sy = std::clamp(static_cast<std::int32_t>(std::floor(y)), 0, maxH - 1);
    const std::uint32_t sw = std::clamp(
        std::max(static_cast<std::uint32_t>(std::lround(width)), 1u),
        1u,
        static_cast<std::uint32_t>(maxW - sx)
    );
    const std::uint32_t sh = std::clamp(
        std::max(static_cast<std::uint32_t>(std::lround(height)), 1u),
        1u,
        static_cast<std::uint32_t>(maxH - sy)
    );

    PhotoViewport result{};
    result.viewport = {x, y, std::max(width, 1.0f), std::max(height, 1.0f), 0.0f, 1.0f};
    result.scissor.offset = {sx, sy};
    result.scissor.extent = {sw, sh};
    return result;
}

void RenderPipeline::sync_optics() {
    sync_character();
    sync_splats();
    const auto desired=requestedSamples==shotState.postProcess.msaaSamples?sampleCount:supported_samples(shotState.postProcess.msaaSamples);
    requestedSamples=shotState.postProcess.msaaSamples;
    const auto targetExtent=preview_extent();
    bool resize=targetExtent.width!=previewExtent.width || targetExtent.height!=previewExtent.height;
    const bool changeSamples=sampleCount!=desired;
    if(resize || changeSamples){
        chk(vkDeviceWaitIdle(device));
        sampleCount=desired;
        if(resize){
            release_preview_targets();create_depth_resources();create_hdr_color_resources();
        }else{
            destroy_optics(previewOptics);create_optics(previewOptics,previewExtent);
        }
        if(changeSamples){
            for(auto pass:{pipeline,cutoutPipeline,resetCutoutDepth,alphaBlendPipeline,outlinePipeline,hairPass,browPass,accumPass,splatColor,splatCore,catcherPass,resetCharacterDepth,resetOutlineDepth,splatDecals})
                vkDestroyPipeline(device,pass,nullptr);
            for(auto layout:{pipelineLayout,outlinePipelineLayout})vkDestroyPipelineLayout(device,layout,nullptr);
            create_graphics_pipeline();create_outline_pipeline();
        }
        update_post_descriptor();
    }
    if(load_lut(shotState.postProcess.lutName)) update_post_descriptor();
}

void RenderPipeline::update_shader_data(bool preview,VkExtent2D extent) {
    if(preview) extent=previewExtent;
    shaderData.renderExtent={float(extent.width),float(extent.height),float(preview?extent.width:shotState.output.width),float(preview?extent.height:shotState.output.height)};
    shaderData.aaSettings={float(sampleCount),shotState.postProcess.edgeAA?1.f:0.f,0,0};
    auto& pp=shotState.postProcess;
    shaderData.optics={float(pp.bokehShape),pp.filmGrainIntensity,pp.chromaticAberration,pp.lutName.empty()?0.f:pp.lutIntensity};
    shaderData.lutMin=glm::vec4(lutInfo.minimum,lutInfo.size);
    shaderData.lutScale=glm::vec4(1.f/(lutInfo.maximum-lutInfo.minimum),0);

    // ShotState 是 UI、方案保存和渲染共享的唯一拍摄状态来源。
    studio::sanitize(shotState);
    // Preview framing is driven by the requested photo, not by the editor window.
    const float aspect = studio::outputAspect(shotState.output);

    shaderData.projection = studio::makeProjectionMatrix(
        shotState.camera,
        aspect
    );
    shaderData.view = studio::makeViewMatrix(shotState.camera);
    const auto& env=shotState.backdrop;
    shaderData.splatModel=glm::translate(glm::mat4(1),env.splatPosition)*glm::mat4_cast(glm::quat(glm::radians(env.splatRotationDegrees)))*glm::scale(glm::mat4(1),glm::vec3(env.splatScale));
    const auto& look=shotState.character;
    shaderData.anime={look.hairShadowStrength,look.hairShadowOffset,look.skinSssStrength,look.eyeSpecularIntensity};
    shaderData.occlusion={pp.aoEnabled?pp.aoIntensity:0.f,pp.aoRadiusMeters,look.eyebrowThroughHair,0};
    shaderData.splatInverse=glm::inverse(shaderData.splatModel);
    shaderData.splatTuning={std::exp2(env.splatExposureEv),env.splatOpacityScale,env.splatScaleBias,0};
    bool hasHdr=env.mode!=studio::BackgroundMode::StudioCyclorama && (useEnvironment(env.hdriFile) || !activeHdri.empty());
    shaderData.invViewProj=glm::inverse(shaderData.projection*shaderData.view);
    shaderData.eyeGround=glm::vec4(shotState.camera.position,float(env.mode==studio::BackgroundMode::GaussianSplat3D ? 0 : env.groundMode));
    shaderData.environment={hasHdr?float(textures.size()-1):-1.f,glm::radians(env.hdriRotationDegrees),
                            std::exp2(env.hdriExposureEv),env.iblIntensity};
    for (std::size_t index = 0; index < shotState.lights.size(); ++index) {
        const studio::LightState& light = shotState.lights[index];
        const glm::vec3 viewPosition = glm::vec3(
            shaderData.view * glm::vec4(light.position, 1.0f)
        );
        const glm::vec3 viewTarget = glm::vec3(
            shaderData.view * glm::vec4(light.target, 1.0f)
        );
        glm::vec3 direction = viewTarget - viewPosition;
        if (glm::dot(direction, direction) < 1.0e-8f) {
            direction = {0.0f, 0.0f, -1.0f};
        } else {
            direction = glm::normalize(direction);
        }

        shaderData.lightPositionIntensity[index] = {
            viewPosition,
            light.intensity,
        };
        shaderData.lightColorEnabled[index] = {
            light.color,
            light.enabled ? 1.0f : 0.0f,
        };
        shaderData.lightDirectionRole[index] = {
            direction,
            static_cast<float>(light.role),
        };
    }
    const studio::LightState& keyLight = shotState.lights[0];
    glm::vec3 keyDirection = keyLight.target - keyLight.position;
    if (glm::dot(keyDirection, keyDirection) < 1.0e-8f) {
        keyDirection = {0.0f, -1.0f, 0.0f};
    } else {
        keyDirection = glm::normalize(keyDirection);
    }
    const glm::vec3 shadowUp = std::abs(glm::dot(
        keyDirection,
        glm::vec3(0.0f, 1.0f, 0.0f)
    )) > 0.95f
        ? glm::vec3(0.0f, 0.0f, 1.0f)
        : glm::vec3(0.0f, 1.0f, 0.0f);
    glm::mat4 lightProjection = glm::orthoRH_ZO(
        -4.5f,
        4.5f,
        -4.5f,
        4.5f,
        0.05f,
        20.0f
    );
    lightProjection[1][1] *= -1.0f;
    shaderData.lightViewProjection = lightProjection * glm::lookAtRH(
        keyLight.position,
        keyLight.position + keyDirection,
        shadowUp
    );
    shaderData.shadowParams = {
        keyLight.enabled && keyLight.castsShadow ? 1.0f : 0.0f,
        0.0012f,
        std::clamp(
            1.0f + (keyLight.widthMeters + keyLight.heightMeters) * 0.425f,
            1.0f,
            4.0f
        ),
        0.82f,
    };
    shaderData.colorGrade = {
        shotState.colorGrade.exposureEv,
        shotState.colorGrade.temperatureKelvin,
        shotState.colorGrade.tint,
        shotState.colorGrade.contrast,
    };
    shaderData.postProcess = {
        shotState.colorGrade.saturation,
        shotState.postProcess.vignetteEnabled
            ? shotState.postProcess.vignetteIntensity
            : 0.0f,
        aspect,
        0.0f,
    };
    shaderData.depthOfField = {
        shotState.postProcess.depthOfFieldEnabled ? 1.0f : 0.0f,
        shotState.camera.focusDistanceMeters,
        shotState.camera.apertureFNumber,
        shotState.camera.focalLengthMm,
    };
    shaderData.bloom = {
        shotState.postProcess.bloomEnabled ? 1.0f : 0.0f,
        shotState.postProcess.bloomThreshold,
        shotState.postProcess.bloomIntensity,
        0.0f,
    };
    shaderData.cameraClip = {
        shotState.camera.nearPlaneMeters,
        shotState.camera.farPlaneMeters,
        studio::croppedSensorGateMm(aspect).second * 0.001f,
        float(preview && previewPeaking),
    };

    shaderData.postProcess.w=preview && previewSplit ? splitFraction : -1.f;
    const auto srgbChannelToLinear = [](float c) {
        c = std::max(c, 0.0f);
        return c <= 0.04045f
            ? c / 12.92f
            : std::pow((c + 0.055f) / 1.055f, 2.4f);
    };
    const auto srgbToLinear = [&](const glm::vec3& color) {
        return glm::vec3(
            srgbChannelToLinear(color.r),
            srgbChannelToLinear(color.g),
            srgbChannelToLinear(color.b)
        );
    };

    // Stand the character cleanly on top of the 0.16 m studio platform, and
    // turn VRM's -Z forward convention toward the studio's +Z camera.
    const float platformTopY = 0.16f - shotState.character.scale * std::min(characterAsset.boundsMin.y, 0.0f);
    shaderData.model[0] = characterLoaded
        ? glm::translate(glm::mat4(1.0f), shotState.character.position + glm::vec3(0,platformTopY,0)) *
            glm::rotate(
                glm::mat4(1.0f),
                glm::radians(180.0f + shotState.character.yawDegrees),
                glm::vec3(0.0f, 1.0f, 0.0f)
            ) * glm::scale(glm::mat4(1),glm::vec3(shotState.character.scale))
        : glm::translate(glm::mat4(1.0f), {0.0f, 1.15f, 0.0f}) *
            glm::mat4_cast(glm::quat(objectRotation)) *
            glm::scale(glm::mat4(1.0f), {0.72f, 0.72f, 0.72f});
    auto& character=shotState.character;
    auto steps=character.frozen ? 0u : pendingAnimationSteps;
    pendingAnimationSteps=0;
    character.animationStep+=steps;
    auto weights=character.expressionWeights;
    if(character.autoBlinkEnabled) {
        // Three unequal inter-blink intervals repeat on a fixed-step timeline.
        double phase=std::fmod(character.animationStep/60.,14.1);
        float manualEye=std::max(weights[5],weights[6]);
        for(double start:{3.5,8.9,13.5}) for(unsigned side=0;side<2;++side) {
            float t=float(phase-start)-side*.012f;
            if(t<0 || t>.21f) continue;
            float blink=t<.07f?glm::smoothstep(0.f,.07f,t):1-glm::smoothstep(.07f,.21f,t);
            weights[5+side]+=blink*(1-weights[5+side])*(1-weights[0])*(1-manualEye);
        }
    }
    for(int i=0;i<12;++i) shaderData.expressionWeights[i/4][i%4]=weights[i];
    if (characterLoaded) {
        auto cameraLocal=glm::vec3(glm::inverse(shaderData.model[0])*glm::vec4(shotState.camera.position,1));
        if(!character.frozen || glm::dot(character.frozenCameraLocal,character.frozenCameraLocal)==0)
            character.frozenCameraLocal=cameraLocal;
        std::vector<glm::mat4> poseMatrices;
        studio::evaluateCharacterPose(
            characterAsset,
            shotState.character.poseIndex,
            poseMatrices,
            character.frozenCameraLocal,
            shotState.character.lookAtCamera ? shotState.character.lookAtWeight : 0.0f, &character, steps,
            preview && needBoneWorld ? &boneWorld : nullptr
        );
        if(preview && needBoneWorld)
            for(auto& bone:boneWorld) bone=shaderData.model[0]*bone;
        auto& palette=palettes[frameIndex];
        std::memcpy(palette.allocationInfo.pMappedData,poseMatrices.data(),poseMatrices.size()*sizeof(glm::mat4));
        chk(vmaFlushAllocation(allocator,palette.allocation,0,VK_WHOLE_SIZE));
    }
    shaderData.characterParams = {
        static_cast<float>(shotState.character.expressionIndex),
        shotState.character.expressionWeight,
        shotState.character.toonShadowStrength,
        characterLoaded ? 1.0f : 0.0f,
    };
    shaderData.characterStyle = {
        shotState.character.toonTransitionSoftness,
        shotState.character.outlineWidthPixels,
        shotState.character.outlineEnabled ? 1.0f : 0.0f,
        0.0f,
    };
    shaderData.characterOutline = {
        srgbToLinear(shotState.character.outlineColor),
        1.0f,
    };

    shaderData.model[1] = glm::mat4(1.0f);
    shaderData.model[2] = glm::mat4(1.0f);
    shaderData.materialColor[0] = {1.0f, 1.0f, 1.0f, 0.0f};
    const auto& backdrop = shotState.backdrop;
    shaderData.materialColor[1] = glm::vec4(backdrop.color, 1);
    shaderData.materialColor[2] = glm::vec4(backdrop.pedestalColor, 1);
    float kelvin = backdrop.practicalKelvin;
    glm::vec3 bulb = kelvin < 6500
        ? glm::mix(glm::vec3(1,0.32f,0.08f), glm::vec3(1), (kelvin-2000)/4500)
        : glm::mix(glm::vec3(1), glm::vec3(0.55f,0.75f,1), (kelvin-6500)/3500);
    shaderData.materialColor[3] = glm::vec4(bulb * backdrop.practicalIntensity, 1);
    shaderData.atmosphere = {backdrop.gradation, float(backdrop.goboMode), backdrop.goboScale, backdrop.goboSoftness};

    update_probe();
    std::memcpy(
        // 当前 frameIndex 对应当前可写的 ShaderDataBuffer。
        shaderDataBuffers[frameIndex].allocationInfo.pMappedData,
        &shaderData,
        sizeof(ShaderData)
    );
    chk(vmaFlushAllocation(allocator, shaderDataBuffers[frameIndex].allocation, 0, sizeof(ShaderData)));
}

void RenderPipeline::create_export_image(
    VkExtent2D extent,
    VkFormat format,
    VkImageUsageFlags usage,
    VkImageAspectFlags aspect,
    VkImage& image,
    VmaAllocation& allocation,
    VkImageView& view, VkSampleCountFlagBits samples
) {
    VkImageCreateInfo imageCI{};
    imageCI.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    imageCI.imageType = VK_IMAGE_TYPE_2D;
    imageCI.format = format;
    imageCI.extent = {extent.width, extent.height, 1};
    imageCI.mipLevels = 1;
    imageCI.arrayLayers = 1;
    imageCI.samples = samples;
    imageCI.tiling = VK_IMAGE_TILING_OPTIMAL;
    imageCI.usage = usage;
    imageCI.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;

    VmaAllocationCreateInfo allocationCI{};
    allocationCI.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
    chk(vmaCreateImage(
        allocator,
        &imageCI,
        &allocationCI,
        &image,
        &allocation,
        nullptr
    ));

    VkImageViewCreateInfo viewCI{};
    viewCI.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    viewCI.image = image;
    viewCI.viewType = VK_IMAGE_VIEW_TYPE_2D;
    viewCI.format = format;
    viewCI.subresourceRange.aspectMask = aspect;
    viewCI.subresourceRange.levelCount = 1;
    viewCI.subresourceRange.layerCount = 1;
    chk(vkCreateImageView(device, &viewCI, nullptr, &view));
}

void RenderPipeline::destroy_export_resources(ExportResources& resources) {
    destroy_optics(resources.optics);
    destroy_graded_image(resources.grade);
    if (resources.hdrView) {
        vkDestroyImageView(device, resources.hdrView, nullptr);
    }
    if (resources.depthView) {
        vkDestroyImageView(device, resources.depthView, nullptr);
    }
    if (resources.ldrView) {
        vkDestroyImageView(device, resources.ldrView, nullptr);
    }
    if (resources.hdrImage) {
        vmaDestroyImage(allocator, resources.hdrImage, resources.hdrAllocation);
    }
    if (resources.depth) {
        vmaDestroyImage(allocator, resources.depth, resources.depthAllocation);
    }
    if (resources.ldrImage) {
        vmaDestroyImage(allocator, resources.ldrImage, resources.ldrAllocation);
    }
    if (resources.readback) {
        vmaDestroyBuffer(
            allocator,
            resources.readback,
            resources.readbackAllocation
        );
    }
    resources = {};
}

std::filesystem::path RenderPipeline::next_export_path(std::string& error) {
    const std::filesystem::path directory = "exports";
    std::error_code filesystemError;
    std::filesystem::create_directories(directory, filesystemError);
    if (filesystemError) {
        error = "Could not create exports directory: " +
            filesystemError.message();
        return {};
    }

    for (int index = 1; index <= 9999; ++index) {
        std::ostringstream name;
        name << "photo_" << std::setfill('0') << std::setw(4) << index
             << ".png";
        const std::filesystem::path candidate = directory / name.str();
        if (!std::filesystem::exists(candidate)) {
            return candidate;
        }
    }
    error = "The exports directory already contains 9999 photos.";
    return {};
}

void RenderPipeline::record_shadow_map(VkCommandBuffer cb) {
    VkImageMemoryBarrier2 toAttachment{};
    toAttachment.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
    toAttachment.srcStageMask = shadowInitialized
        ? VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT
        : VK_PIPELINE_STAGE_2_NONE;
    toAttachment.srcAccessMask = shadowInitialized
        ? VK_ACCESS_2_SHADER_SAMPLED_READ_BIT
        : VK_ACCESS_2_NONE;
    toAttachment.dstStageMask =
        VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
        VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    toAttachment.dstAccessMask = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    toAttachment.oldLayout = shadowInitialized
        ? VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL
        : VK_IMAGE_LAYOUT_UNDEFINED;
    toAttachment.newLayout = VK_IMAGE_LAYOUT_ATTACHMENT_OPTIMAL;
    toAttachment.image = shadowImage;
    toAttachment.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
    toAttachment.subresourceRange.levelCount = 1;
    toAttachment.subresourceRange.layerCount = 1;
    VkDependencyInfo toAttachmentDependency{};
    toAttachmentDependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    toAttachmentDependency.imageMemoryBarrierCount = 1;
    toAttachmentDependency.pImageMemoryBarriers = &toAttachment;
    vkCmdPipelineBarrier2(cb, &toAttachmentDependency);

    VkRenderingAttachmentInfo depthAttachment{};
    depthAttachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    depthAttachment.imageView = shadowImageView;
    depthAttachment.imageLayout = VK_IMAGE_LAYOUT_ATTACHMENT_OPTIMAL;
    depthAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    depthAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    depthAttachment.clearValue.depthStencil = {1.0f, 0};

    VkRenderingInfo renderingInfo{};
    renderingInfo.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    renderingInfo.renderArea.extent = {shadowMapSize, shadowMapSize};
    renderingInfo.layerCount = 1;
    renderingInfo.pDepthAttachment = &depthAttachment;
    vkCmdBeginRendering(cb, &renderingInfo);

    VkViewport viewport{
        0.0f,
        0.0f,
        static_cast<float>(shadowMapSize),
        static_cast<float>(shadowMapSize),
        0.0f,
        1.0f,
    };
    VkRect2D scissor{{0, 0}, {shadowMapSize, shadowMapSize}};
    vkCmdSetViewport(cb, 0, 1, &viewport);
    vkCmdSetScissor(cb, 0, 1, &scissor);
    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, shadowPipeline);
    VkDeviceSize vertexOffset = 0;
    vkCmdBindVertexBuffers(cb, 0, 1, &meshBuffer, &vertexOffset);
    vkCmdBindIndexBuffer(cb, meshBuffer, vertexBytes, VK_INDEX_TYPE_UINT32);
    vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, shadowPipelineLayout, 0, 1, &frameSets[frameIndex], 0, nullptr);
    vkCmdBindDescriptorSets(cb,VK_PIPELINE_BIND_POINT_GRAPHICS,shadowPipelineLayout,1,1,&textureSet,0,nullptr);
    vkCmdDrawIndexed(cb, characterOpaqueSpan.indexCount, 1, characterOpaqueSpan.firstIndex, 0, 0);
    if(shaderData.environment.x<0 || shotState.backdrop.groundMode==1)
        vkCmdDrawIndexed(cb,platformMeshSpan.indexCount,1,platformMeshSpan.firstIndex,0,0);
    vkCmdEndRendering(cb);

    VkImageMemoryBarrier2 toSample{};
    toSample.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
    toSample.srcStageMask =
        VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
        VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    toSample.srcAccessMask = VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    toSample.dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
    toSample.dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
    toSample.oldLayout = VK_IMAGE_LAYOUT_ATTACHMENT_OPTIMAL;
    toSample.newLayout = VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL;
    toSample.image = shadowImage;
    toSample.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
    toSample.subresourceRange.levelCount = 1;
    toSample.subresourceRange.layerCount = 1;
    VkDependencyInfo toSampleDependency{};
    toSampleDependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    toSampleDependency.imageMemoryBarrierCount = 1;
    toSampleDependency.pImageMemoryBarriers = &toSample;
    vkCmdPipelineBarrier2(cb, &toSampleDependency);
    shadowInitialized = true;
}

void RenderPipeline::record_character_outline(VkCommandBuffer cb) {
    if (!characterLoaded || !shotState.character.outlineEnabled ||
        shotState.character.outlineWidthPixels <= 0.0f) {
        return;
    }
    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, outlinePipeline);
    VkDeviceSize vertexOffset = 0;
    vkCmdBindVertexBuffers(cb, 0, 1, &meshBuffer, &vertexOffset);
    vkCmdBindIndexBuffer(cb, meshBuffer, vertexBytes, VK_INDEX_TYPE_UINT32);
    vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, outlinePipelineLayout, 0, 1, &frameSets[frameIndex], 0, nullptr);
    vkCmdDrawIndexed(
        cb,
        characterMeshSpan.indexCount,
        1,
        characterMeshSpan.firstIndex,
        0,
        0
    );
}

void RenderPipeline::record_environment(VkCommandBuffer cb) {
    const bool hdr=shaderData.environment.x>=0;
    auto background=hdr?skySpan:cycloramaMeshSpan;
    vkCmdDrawIndexed(cb,background.indexCount,1,background.firstIndex,0,0);
    if(!hdr || shotState.backdrop.groundMode==1) vkCmdDrawIndexed(cb, platformMeshSpan.indexCount, 1, platformMeshSpan.firstIndex, 0, 0);
    if (!hdr && shotState.backdrop.practicalsEnabled)
        vkCmdDrawIndexed(cb, practicalMeshSpan.indexCount, 1, practicalMeshSpan.firstIndex, 0, 0);
}

void RenderPipeline::record_hair_depth(VkCommandBuffer cb,const OpticalTargets& targets,VkExtent2D extent) {
    VkImageMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    barrier.image=targets.hairDepth.image;
    barrier.subresourceRange={VK_IMAGE_ASPECT_DEPTH_BIT,0,1,0,1};
    barrier.srcStageMask=VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
    barrier.srcAccessMask=VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
    barrier.dstStageMask=VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT|VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    barrier.dstAccessMask=VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    barrier.oldLayout=VK_IMAGE_LAYOUT_UNDEFINED;barrier.newLayout=VK_IMAGE_LAYOUT_ATTACHMENT_OPTIMAL;
    VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dep.imageMemoryBarrierCount=1;dep.pImageMemoryBarriers=&barrier;
    vkCmdPipelineBarrier2(cb,&dep);
    VkRenderingAttachmentInfo depth{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    depth.imageView=targets.hairDepth.view;depth.imageLayout=barrier.newLayout;
    depth.loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR;depth.storeOp=VK_ATTACHMENT_STORE_OP_STORE;depth.clearValue.depthStencil.depth=1;
    VkRenderingInfo info{VK_STRUCTURE_TYPE_RENDERING_INFO};
    info.renderArea.extent=extent;info.layerCount=1;info.pDepthAttachment=&depth;
    vkCmdBeginRendering(cb,&info);
    VkViewport vp{0,0,float(extent.width),float(extent.height),0,1};
    vkCmdSetViewport(cb,0,1,&vp);vkCmdSetScissor(cb,0,1,&info.renderArea);
    VkDeviceSize offset=0;
    vkCmdBindVertexBuffers(cb,0,1,&meshBuffer,&offset);
    vkCmdBindIndexBuffer(cb,meshBuffer,vertexBytes,VK_INDEX_TYPE_UINT32);
    vkCmdBindPipeline(cb,VK_PIPELINE_BIND_POINT_GRAPHICS,hairPass);
    vkCmdBindDescriptorSets(cb,VK_PIPELINE_BIND_POINT_GRAPHICS,pipelineLayout,0,1,&textureSet,0,nullptr);
    vkCmdBindDescriptorSets(cb,VK_PIPELINE_BIND_POINT_GRAPHICS,pipelineLayout,2,1,&frameSets[frameIndex],0,nullptr);
    for(auto& prim:characterAsset.primitives)
        if(characterAsset.materials[prim.materialIndex].flags & studio::CharacterMaterialFlag_Hair)
            vkCmdDrawIndexed(cb,prim.indexCount,1,prim.firstIndex,0,0);
    vkCmdEndRendering(cb);
    std::swap(barrier.srcStageMask,barrier.dstStageMask);std::swap(barrier.srcAccessMask,barrier.dstAccessMask);
    barrier.oldLayout=barrier.newLayout;barrier.newLayout=VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL;
    vkCmdPipelineBarrier2(cb,&dep);
}

void RenderPipeline::record_scene(VkCommandBuffer cb,VkDescriptorSet shadows) {
    const VkDeviceSize offset=0;
    vkCmdBindVertexBuffers(cb,0,1,&meshBuffer,&offset);
    vkCmdBindIndexBuffer(cb,meshBuffer,vertexBytes,VK_INDEX_TYPE_UINT32);
    auto bindMesh=[&](VkPipeline pass){
        const VkDescriptorSet sets[]={textureSet,shadows,frameSets[frameIndex]};
        vkCmdBindPipeline(cb,VK_PIPELINE_BIND_POINT_GRAPHICS,pass);
        vkCmdBindDescriptorSets(cb,VK_PIPELINE_BIND_POINT_GRAPHICS,pipelineLayout,0,3,sets,0,nullptr);
    };
    auto draw=[&](studio::MeshSpan span){
        if(span.indexCount)vkCmdDrawIndexed(cb,span.indexCount,1,span.firstIndex,0,0);
    };
    auto drawSolids=[&](VkPipeline opaque,VkPipeline cutout){
        if(!characterLoaded){ bindMesh(opaque); draw(characterOpaqueSpan); return; }
        VkPipeline bound{};
        for(const auto& prim:characterAsset.primitives){
            const auto& mat=characterAsset.materials[prim.materialIndex];
            if(mat.transparent) continue;
            const auto pass=mat.blendMode==1?cutout:opaque;
            if(bound!=pass){bindMesh(pass); bound=pass;}
            vkCmdDrawIndexed(cb,prim.indexCount,1,prim.firstIndex,0,0);
        }
    };
    auto drawTransparent=[&](bool splatMode){
        if(!characterAsset.vrm1){
            bindMesh(splatMode?splatDecals:alphaBlendPipeline);draw(characterBlendSpan);return;
        }
        for(const auto& prim:characterAsset.primitives){
            const auto& mat=characterAsset.materials[prim.materialIndex];
            if(!mat.transparent)continue;
            bindMesh(mat.zWrite?splatDecals:alphaBlendPipeline);
            vkCmdDrawIndexed(cb,prim.indexCount,1,prim.firstIndex,0,0);
        }
    };
    auto brows=[&] {
        if(shotState.character.eyebrowThroughHair<=0) return;
        bindMesh(browPass);
        for(auto& prim:characterAsset.primitives)
            if(characterAsset.materials[prim.materialIndex].flags & studio::CharacterMaterialFlag_FaceBrow)
                vkCmdDrawIndexed(cb,prim.indexCount,1,prim.firstIndex,0,0);
    };
    if(shotState.backdrop.mode!=studio::BackgroundMode::GaussianSplat3D || !splatScene.count){
        record_character_outline(cb);
        drawSolids(pipeline,cutoutPipeline);
        bindMesh(pipeline);
        record_environment(cb);
        drawTransparent(false); brows();
        return;
    }

    auto drawCatcher=[&]{
        if(shotState.backdrop.groundMode==2){
            bindMesh(catcherPass);
            vkCmdDraw(cb,3,1,0,0);
        }
    };
    bindMesh(pipeline);
    record_environment(cb);
    if(!shotState.backdrop.splatDepthOcclusion){
        draw_splats(cb,splatColor);
        drawCatcher();
        draw_splats(cb,splatCore);
        // Reset D32 only on covered samples before rasterizing character geometry.
        // The original material shader supplies the exact cutout and decal coverage.
        VkViewport viewport{0,0,float(splatParams.width),float(splatParams.height),1,1};
        vkCmdSetViewport(cb,0,1,&viewport);
        if(characterLoaded && shotState.character.outlineEnabled && shotState.character.outlineWidthPixels>0){
            vkCmdBindPipeline(cb,VK_PIPELINE_BIND_POINT_GRAPHICS,resetOutlineDepth);
            vkCmdBindDescriptorSets(cb,VK_PIPELINE_BIND_POINT_GRAPHICS,outlinePipelineLayout,0,1,&frameSets[frameIndex],0,nullptr);
            draw(characterMeshSpan);
        }
        drawSolids(resetCharacterDepth,resetCutoutDepth);
        bindMesh(resetCharacterDepth);
        draw(characterBlendSpan);
        viewport.minDepth=0;
        vkCmdSetViewport(cb,0,1,&viewport);
    }
    record_character_outline(cb);
    drawSolids(pipeline,cutoutPipeline);
    drawTransparent(true); brows();
    if(shotState.backdrop.splatDepthOcclusion){
        draw_splats(cb,splatColor);
        drawCatcher();
        draw_splats(cb,splatCore);
    }
}

void RenderPipeline::record_fullscreen(VkCommandBuffer cb, VkPipeline pass, VkDescriptorSet set, VkDeviceAddress address) {
    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pass);
    vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, postPipelineLayout, 0, 1, &set, 0, nullptr);
    vkCmdPushConstants(cb, postPipelineLayout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(address), &address);
    vkCmdDraw(cb, 3, 1, 0, 0);
}

void RenderPipeline::record_grade(VkCommandBuffer cb, const GradedImage& target, VkExtent2D extent,
                  VkDescriptorSet set, VkDeviceAddress address, VkPipeline effect) {
    VkImageMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    barrier.srcStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
    barrier.srcAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
    barrier.dstStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    barrier.dstAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
    barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    barrier.newLayout = VK_IMAGE_LAYOUT_ATTACHMENT_OPTIMAL;
    barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = target.image;
    barrier.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
    VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dep.imageMemoryBarrierCount = 1;
    dep.pImageMemoryBarriers = &barrier;
    vkCmdPipelineBarrier2(cb, &dep);
    VkRenderingAttachmentInfo attachment{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
    attachment.imageView = target.view;
    attachment.imageLayout = barrier.newLayout;
    attachment.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    VkRenderingInfo info{VK_STRUCTURE_TYPE_RENDERING_INFO};
    info.renderArea.extent = extent;
    info.layerCount = info.colorAttachmentCount = 1;
    info.pColorAttachments = &attachment;
    vkCmdBeginRendering(cb, &info);
    // Inherit the full-size scene viewport and scissor.
    VkViewport viewport{0,0,float(extent.width),float(extent.height),0,1};
    VkRect2D scissor{{0,0},extent};
    vkCmdSetViewport(cb,0,1,&viewport);
    vkCmdSetScissor(cb,0,1,&scissor);
    record_fullscreen(cb,effect,set,address);
    vkCmdEndRendering(cb);
    std::swap(barrier.srcStageMask, barrier.dstStageMask);
    std::swap(barrier.srcAccessMask, barrier.dstAccessMask);
    barrier.oldLayout = VK_IMAGE_LAYOUT_ATTACHMENT_OPTIMAL;
    barrier.newLayout = VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL;
    vkCmdPipelineBarrier2(cb, &dep);
}

void RenderPipeline::record_photo(VkCommandBuffer cb,const ExportResources& resources,VkExtent2D extent,
                  const OpticalTargets& optics,const std::array<VkDescriptorSet,9>& sets,
                  VkDescriptorSet gradeSet,VkDeviceAddress dataAddress) {
    prepare_splats(cb,extent,gradeSet==exportPostSet);
    record_shadow_map(cb);
    record_hair_depth(cb,optics,extent);
    bool merge=shotState.backdrop.mode==studio::BackgroundMode::GaussianSplat3D && splatScene.count;
    VkImage sceneDepth=merge?optics.hardDepth.image:resources.depth;
    VkImageView sceneDepthView=merge?optics.hardDepth.view:resources.depthView;

    std::array<VkImageMemoryBarrier2, 2> attachmentBarriers{};
    attachmentBarriers[0].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
    attachmentBarriers[0].dstStageMask =
        VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    attachmentBarriers[0].dstAccessMask =
        VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
    attachmentBarriers[0].oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    attachmentBarriers[0].newLayout = VK_IMAGE_LAYOUT_ATTACHMENT_OPTIMAL;
    attachmentBarriers[0].image = resources.hdrImage;
    attachmentBarriers[0].subresourceRange.aspectMask =
        VK_IMAGE_ASPECT_COLOR_BIT;
    attachmentBarriers[0].subresourceRange.levelCount = 1;
    attachmentBarriers[0].subresourceRange.layerCount = 1;

    attachmentBarriers[1].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
    attachmentBarriers[1].dstStageMask =
        VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT;
    attachmentBarriers[1].dstAccessMask =
        VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    attachmentBarriers[1].oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    attachmentBarriers[1].newLayout = VK_IMAGE_LAYOUT_ATTACHMENT_OPTIMAL;
    attachmentBarriers[1].image = sceneDepth;
    attachmentBarriers[1].subresourceRange.aspectMask =
        VK_IMAGE_ASPECT_DEPTH_BIT;
    attachmentBarriers[1].subresourceRange.levelCount = 1;
    attachmentBarriers[1].subresourceRange.layerCount = 1;

    VkDependencyInfo attachmentDependency{};
    attachmentDependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    attachmentDependency.imageMemoryBarrierCount =
        static_cast<std::uint32_t>(attachmentBarriers.size());
    attachmentDependency.pImageMemoryBarriers = attachmentBarriers.data();
    attachmentBarriers[1].dstStageMask |= VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    attachmentBarriers[1].dstAccessMask |= VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
    for(auto& barrier:attachmentBarriers) {
        barrier.srcStageMask=VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT|VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT|
                             VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT|VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
        barrier.srcAccessMask=VK_ACCESS_2_SHADER_SAMPLED_READ_BIT|VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT|
                              VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT|VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
    }
    vkCmdPipelineBarrier2(cb, &attachmentDependency);
    if(sampleCount!=VK_SAMPLE_COUNT_1_BIT) {
        attachmentBarriers[0].image=optics.msColor.image;
        attachmentBarriers[1].image=optics.msDepth.image;
        vkCmdPipelineBarrier2(cb,&attachmentDependency);
    }

    VkRenderingAttachmentInfo colorAttachment{};
    colorAttachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    colorAttachment.imageView = resources.hdrView;
    colorAttachment.imageLayout = VK_IMAGE_LAYOUT_ATTACHMENT_OPTIMAL;
    colorAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    colorAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    colorAttachment.clearValue.color = {{0.012f, 0.014f, 0.022f, 1.0f}};

    VkRenderingAttachmentInfo depthAttachment{};
    depthAttachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    depthAttachment.imageView = sceneDepthView;
    depthAttachment.imageLayout = VK_IMAGE_LAYOUT_ATTACHMENT_OPTIMAL;
    depthAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    depthAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    depthAttachment.clearValue.depthStencil = {1.0f, 0};

    if(sampleCount!=VK_SAMPLE_COUNT_1_BIT) {
        depthAttachment.storeOp=VK_ATTACHMENT_STORE_OP_DONT_CARE;
        colorAttachment.imageView=optics.msColor.view;
        depthAttachment.resolveMode=depthResolve;
        depthAttachment.resolveImageView=depthAttachment.imageView;
        depthAttachment.resolveImageLayout=depthAttachment.imageLayout;
        depthAttachment.imageView=optics.msDepth.view;
    }
    VkRenderingInfo sceneRendering{};
    sceneRendering.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    sceneRendering.renderArea.extent = extent;
    sceneRendering.layerCount = 1;
    sceneRendering.colorAttachmentCount = 1;
    sceneRendering.pColorAttachments = &colorAttachment;
    sceneRendering.pDepthAttachment = &depthAttachment;
    vkCmdBeginRendering(cb, &sceneRendering);

    VkViewport viewport{
        0.0f,
        0.0f,
        static_cast<float>(extent.width),
        static_cast<float>(extent.height),
        0.0f,
        1.0f,
    };
    VkRect2D scissor{{0, 0}, extent};
    vkCmdSetViewport(cb, 0, 1, &viewport);
    vkCmdSetScissor(cb, 0, 1, &scissor);
    record_scene(cb,gradeSet==exportPostSet?exportShadowSet:shadowSet);
    vkCmdEndRendering(cb);

    if(sampleCount!=VK_SAMPLE_COUNT_1_BIT){
        VkImageMemoryBarrier2 ready{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        ready.srcStageMask=VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
        ready.srcAccessMask=VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
        ready.dstStageMask=VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
        ready.dstAccessMask=VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
        ready.oldLayout=VK_IMAGE_LAYOUT_ATTACHMENT_OPTIMAL;
        ready.newLayout=VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL;
        ready.image=optics.msColor.image;
        ready.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
        VkDependencyInfo dependency{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
        dependency.imageMemoryBarrierCount=1; dependency.pImageMemoryBarriers=&ready;
        vkCmdPipelineBarrier2(cb,&dependency);
        colorAttachment.imageView=resources.hdrView;
        colorAttachment.loadOp=VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        sceneRendering.pDepthAttachment=nullptr;
        vkCmdBeginRendering(cb,&sceneRendering);
        record_fullscreen(cb,resolvePipeline,gradeSet==exportPostSet?exportResolve:previewResolve,dataAddress);
        vkCmdEndRendering(cb);
    }
    std::array<VkImageMemoryBarrier2, 3> postBarriers{};
    postBarriers[0].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
    postBarriers[0].srcStageMask =
        VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    postBarriers[0].srcAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
    postBarriers[0].dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
    postBarriers[0].dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
    postBarriers[0].oldLayout = VK_IMAGE_LAYOUT_ATTACHMENT_OPTIMAL;
    postBarriers[0].newLayout = VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL;
    postBarriers[0].image = resources.hdrImage;
    postBarriers[0].subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    postBarriers[0].subresourceRange.levelCount = 1;
    postBarriers[0].subresourceRange.layerCount = 1;

    postBarriers[1].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
    postBarriers[1].srcStageMask =
        VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT |
        VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    postBarriers[1].srcAccessMask =
        VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    postBarriers[1].srcStageMask |= VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    postBarriers[1].srcAccessMask |= VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
    postBarriers[1].dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
    postBarriers[1].dstStageMask |= VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT|VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT;
    postBarriers[1].dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT|VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
    postBarriers[1].oldLayout = VK_IMAGE_LAYOUT_ATTACHMENT_OPTIMAL;
    postBarriers[1].newLayout = VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL;
    postBarriers[1].image = sceneDepth;
    postBarriers[1].subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
    postBarriers[1].subresourceRange.levelCount = 1;
    postBarriers[1].subresourceRange.layerCount = 1;

    postBarriers[2].sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
    postBarriers[2].dstStageMask =
        VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    postBarriers[2].dstAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
    postBarriers[2].oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    postBarriers[2].newLayout = VK_IMAGE_LAYOUT_ATTACHMENT_OPTIMAL;
    postBarriers[2].srcStageMask=VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    postBarriers[2].image = resources.ldrImage;
    postBarriers[2].subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    postBarriers[2].subresourceRange.levelCount = 1;
    postBarriers[2].subresourceRange.layerCount = 1;

    VkDependencyInfo postDependency{};
    postDependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    postDependency.imageMemoryBarrierCount =
        static_cast<std::uint32_t>(postBarriers.size());
    postDependency.pImageMemoryBarriers = postBarriers.data();
    vkCmdPipelineBarrier2(cb, &postDependency);

    if(merge) {
        auto transition=[&](VkImage image,VkImageAspectFlags aspect,VkImageLayout from,VkImageLayout to) {
            VkImageMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
            barrier.srcStageMask=barrier.dstStageMask=VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT;
            barrier.srcAccessMask=barrier.dstAccessMask=VK_ACCESS_2_MEMORY_READ_BIT|VK_ACCESS_2_MEMORY_WRITE_BIT;
            barrier.oldLayout=from; barrier.newLayout=to; barrier.image=image;
            barrier.srcQueueFamilyIndex=barrier.dstQueueFamilyIndex=VK_QUEUE_FAMILY_IGNORED;
            barrier.subresourceRange={aspect,0,1,0,1};
            VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
            dep.imageMemoryBarrierCount=1; dep.pImageMemoryBarriers=&barrier;
            vkCmdPipelineBarrier2(cb,&dep);
        };
        transition(optics.accum.image,VK_IMAGE_ASPECT_COLOR_BIT,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_ATTACHMENT_OPTIMAL);
        VkRenderingAttachmentInfo att{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        att.imageView=optics.accum.view; att.imageLayout=VK_IMAGE_LAYOUT_ATTACHMENT_OPTIMAL;
        att.loadOp=VK_ATTACHMENT_LOAD_OP_CLEAR; att.storeOp=VK_ATTACHMENT_STORE_OP_STORE;
        VkRenderingAttachmentInfo mask{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        mask.imageView=sceneDepthView; mask.imageLayout=VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL;
        mask.loadOp=VK_ATTACHMENT_LOAD_OP_LOAD; mask.storeOp=VK_ATTACHMENT_STORE_OP_NONE;
        sceneRendering.pColorAttachments=&att; sceneRendering.pDepthAttachment=&mask;
        // Test a constant far depth: exact cores and geometry reject fragments before blending.
        viewport.minDepth=.99999f; viewport.maxDepth=.99999f;
        vkCmdSetViewport(cb,0,1,&viewport);
        vkCmdBeginRendering(cb,&sceneRendering);
        draw_splats(cb,accumPass);
        vkCmdEndRendering(cb);
        viewport.minDepth=0;viewport.maxDepth=1;
        vkCmdSetViewport(cb,0,1,&viewport);
        transition(optics.accum.image,VK_IMAGE_ASPECT_COLOR_BIT,VK_IMAGE_LAYOUT_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL);
        transition(resources.depth,VK_IMAGE_ASPECT_DEPTH_BIT,VK_IMAGE_LAYOUT_UNDEFINED,VK_IMAGE_LAYOUT_ATTACHMENT_OPTIMAL);
        att.imageView=resources.depthView; att.loadOp=VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        sceneRendering.colorAttachmentCount=0; sceneRendering.pColorAttachments=nullptr; sceneRendering.pDepthAttachment=&att;
        vkCmdBeginRendering(cb,&sceneRendering);
        record_fullscreen(cb,mergePass,gradeSet==exportPostSet?exportMerge:previewMerge,dataAddress);
        vkCmdEndRendering(cb);
        transition(resources.depth,VK_IMAGE_ASPECT_DEPTH_BIT,VK_IMAGE_LAYOUT_ATTACHMENT_OPTIMAL,VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL);
    }
    const auto& aoSets=gradeSet==exportPostSet?exportAo:previewAo;
    record_grade(cb,optics.aoRaw,optics.half,aoSets[0],dataAddress,gtaoPass);
    record_grade(cb,optics.aoFiltered,optics.half,aoSets[1],dataAddress,aoBlurPass);
    record_grade(cb,optics.aoColor,extent,aoSets[2],dataAddress,aoCompositePass);
    for(int i=0;i<9;++i)
        record_grade(cb,optics.bloom[i],optics.size[i],sets[i],dataAddress,i==0?bloomPrefilter:(i<5?bloomDown:bloomUp));
    record_grade(cb,resources.grade,extent,gradeSet,dataAddress,postPipeline);

}

void RenderPipeline::record_export_commands(
    VkCommandBuffer cb,
    const ExportResources& resources,
    VkExtent2D extent
) {
    const VkDeviceAddress dataAddress =
        shaderDataBuffers[frameIndex].deviceAddress;
    record_photo(cb,resources,extent,resources.optics,exportBloomSets,exportPostSet,dataAddress);
    VkViewport viewport{0,0,float(extent.width),float(extent.height),0,1};
    VkRect2D scissor{{0,0},extent};
    VkRenderingAttachmentInfo ldrAttachment{};
    ldrAttachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    ldrAttachment.imageView = resources.ldrView;
    ldrAttachment.imageLayout = VK_IMAGE_LAYOUT_ATTACHMENT_OPTIMAL;
    ldrAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    ldrAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    ldrAttachment.clearValue.color = {{0.0f, 0.0f, 0.0f, 1.0f}};

    VkRenderingInfo postRendering{};
    postRendering.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    postRendering.renderArea.extent = extent;
    postRendering.layerCount = 1;
    postRendering.colorAttachmentCount = 1;
    postRendering.pColorAttachments = &ldrAttachment;
    vkCmdBeginRendering(cb, &postRendering);
    vkCmdSetViewport(cb, 0, 1, &viewport);
    vkCmdSetScissor(cb, 0, 1, &scissor);
    record_fullscreen(cb, aaPipeline, exportAaSet, dataAddress);
    vkCmdEndRendering(cb);

    VkImageMemoryBarrier2 toTransfer{};
    toTransfer.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
    toTransfer.srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    toTransfer.srcAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
    toTransfer.dstStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
    toTransfer.dstAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT;
    toTransfer.oldLayout = VK_IMAGE_LAYOUT_ATTACHMENT_OPTIMAL;
    toTransfer.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    toTransfer.image = resources.ldrImage;
    toTransfer.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    toTransfer.subresourceRange.levelCount = 1;
    toTransfer.subresourceRange.layerCount = 1;
    VkDependencyInfo transferDependency{};
    transferDependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    transferDependency.imageMemoryBarrierCount = 1;
    transferDependency.pImageMemoryBarriers = &toTransfer;
    vkCmdPipelineBarrier2(cb, &transferDependency);

    VkBufferImageCopy copy{};
    copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    copy.imageSubresource.layerCount = 1;
    copy.imageExtent = {extent.width, extent.height, 1};
    vkCmdCopyImageToBuffer(
        cb,
        resources.ldrImage,
        VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        resources.readback,
        1,
        &copy
    );

    VkMemoryBarrier2 hostBarrier{};
    hostBarrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
    hostBarrier.srcStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
    hostBarrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    hostBarrier.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
    hostBarrier.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
    VkDependencyInfo hostDependency{};
    hostDependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    hostDependency.memoryBarrierCount = 1;
    hostDependency.pMemoryBarriers = &hostBarrier;
    vkCmdPipelineBarrier2(cb, &hostDependency);
}

bool RenderPipeline::prepare_export(ExportResources& resources, std::string& error,bool supersample) {
    studio::sanitize(shotState);
    const std::uint64_t pixelCount =
        static_cast<std::uint64_t>(shotState.output.width) *
        shotState.output.height;
    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(physicalDevice, &properties);
    if (shotState.output.width > properties.limits.maxImageDimension2D ||
        shotState.output.height > properties.limits.maxImageDimension2D) {
        error = "Requested dimensions exceed this GPU's 2D image limit.";
        return false;
    }
    if (pixelCount > 32ull * 1024ull * 1024ull) {
        error = "Export is limited to 32 megapixels in this demo.";
        return false;
    }
    const auto requestedSplat=shotState.backdrop.splatFile;
    const bool needsSplat=shotState.backdrop.mode==studio::BackgroundMode::GaussianSplat3D;
    sync_optics();
    float scale=supersample?shotState.output.exportSupersample:1.f;
    VmaBudget budgets[VK_MAX_MEMORY_HEAPS]{};
    vmaGetHeapBudgets(allocator,budgets);
    VkPhysicalDeviceMemoryProperties memory{};
    vkGetPhysicalDeviceMemoryProperties(physicalDevice,&memory);
    VkDeviceSize available=0;
    for(unsigned i=0;i<memory.memoryHeapCount;++i)
        if(memory.memoryHeaps[i].flags&VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)
            available=std::max(available,budgets[i].budget-std::min(budgets[i].budget,budgets[i].usage));
    VkExtent2D extent{};
    for(;;){
        extent={uint32_t(std::lround(shotState.output.width*scale)),uint32_t(std::lround(shotState.output.height*scale))};
        const uint64_t pixels=uint64_t(extent.width)*extent.height;
        const uint64_t bytes=pixels*(64+12*uint64_t(sampleCount));
        if(extent.width<=properties.limits.maxImageDimension2D && extent.height<=properties.limits.maxImageDimension2D &&
           bytes<=available-available/8) break;
        if(scale==1){error="Insufficient GPU memory for the requested export."; return false;}
        scale-=.5f;
    }
    resources.extent=extent;
    if(supersample) std::cout<<"PNG internal "<<extent.width<<"x"<<extent.height<<" MSAA="<<sampleCount<<" SSAA="<<scale<<"\n";
    if(needsSplat && (splatScene.file!=requestedSplat || !splatScene.count)){error=editorStatus;return false;}

    create_optics(resources.optics,extent);
    create_graded_image(resources.grade, extent);
    create_export_image(
        extent,
        hdrColorFormat,
        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
        VK_IMAGE_ASPECT_COLOR_BIT,
        resources.hdrImage,
        resources.hdrAllocation,
        resources.hdrView
    );
    create_export_image(
        extent,
        depthFormat,
        VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT |
            VK_IMAGE_USAGE_SAMPLED_BIT,
        VK_IMAGE_ASPECT_DEPTH_BIT,
        resources.depth,
        resources.depthAllocation,
        resources.depthView
    );
    create_export_image(
        extent,
        swapchainFormat,
        VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
        VK_IMAGE_ASPECT_COLOR_BIT,
        resources.ldrImage,
        resources.ldrAllocation,
        resources.ldrView
    );

    const VkDeviceSize readbackSize =
        static_cast<VkDeviceSize>(extent.width) * extent.height * 4u;
    VkBufferCreateInfo bufferCI{};
    bufferCI.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bufferCI.size = readbackSize;
    bufferCI.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    VmaAllocationCreateInfo allocationCI{};
    allocationCI.flags =
        VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT |
        VMA_ALLOCATION_CREATE_MAPPED_BIT;
    allocationCI.usage = VMA_MEMORY_USAGE_AUTO;
    chk(vmaCreateBuffer(
        allocator,
        &bufferCI,
        &allocationCI,
        &resources.readback,
        &resources.readbackAllocation,
        &resources.readbackInfo
    ));

    update_post_set(exportMerge,resources.optics.accum.view,resources.optics.hardDepth.view);
    bind_anime(resources.optics,resources.hdrView,resources.depthView,true);
    bind_bloom(resources.optics,exportBloomSets,resources.optics.aoColor.view);
    update_post_set(exportPostSet, resources.optics.aoColor.view, resources.depthView,resources.optics.bloom.back().view);
    update_post_set(exportAaSet, resources.grade.view, resources.depthView);
    return true;
}

bool RenderPipeline::render_export_frame(ExportResources& resources,std::vector<uint8_t>& rgba,std::string& error) {
    VkExtent2D extent=resources.extent;
    size_t readbackSize=size_t(extent.width)*extent.height*4;
    // The buffer for this frame can still belong to a previous preview. Wait
    // before overwriting it, then submit export behind all older queue work.
    chk(vkWaitForFences(
        device,
        1,
        &fences[frameIndex],
        VK_TRUE,
        UINT64_MAX
    ));
    update_shader_data(false,extent);
    immediate_submit([&](VkCommandBuffer cb) {
        record_export_commands(cb, resources, extent);
    });

    chk(vmaInvalidateAllocation(
        allocator,
        resources.readbackAllocation,
        0,
        VK_WHOLE_SIZE
    ));
    rgba.resize(readbackSize);
    std::memcpy(
        rgba.data(),
        resources.readbackInfo.pMappedData,
        rgba.size()
    );

    if (swapchainFormat == VK_FORMAT_B8G8R8A8_SRGB ||
        swapchainFormat == VK_FORMAT_B8G8R8A8_UNORM) {
        for (std::size_t index = 0; index < rgba.size(); index += 4) {
            std::swap(rgba[index], rgba[index + 2]);
        }
    } else if (swapchainFormat != VK_FORMAT_R8G8B8A8_SRGB &&
               swapchainFormat != VK_FORMAT_R8G8B8A8_UNORM) {
        error = "The current swapchain format cannot be encoded as RGBA PNG.";
        return false;
    }

    if(swapchainFormat==VK_FORMAT_R8G8B8A8_UNORM || swapchainFormat==VK_FORMAT_B8G8R8A8_UNORM){
        // UNORM render targets store linear shader output; PNG and the CPU filter expect sRGB bytes.
        std::array<uint8_t,256> encode{};
        for(size_t i=0;i<encode.size();++i){
            float x=float(i)/255.f;
            encode[i]=uint8_t(std::lround(255.f*(x<=.0031308f?12.92f*x:1.055f*std::pow(x,1.f/2.4f)-.055f)));
        }
        for(size_t i=0;i<rgba.size();i+=4)
            for(int c=0;c<3;++c) rgba[i+c]=encode[rgba[i+c]];
    }
    return true;
}

bool RenderPipeline::export_photo_to(const std::filesystem::path& targetPath,std::string& error) {
    if (targetPath.has_parent_path()) {
        std::error_code fsError;
        std::filesystem::create_directories(targetPath.parent_path(), fsError);
        if (fsError) {
            error = "Could not create export directory: " + fsError.message();
            return false;
        }
    }

    ExportResources resources{};
    std::vector<uint8_t> rgba;
    bool written=false;
    try {
        if(prepare_export(resources,error,true) && render_export_frame(resources,rgba,error)){
            if(resources.extent.width!=shotState.output.width || resources.extent.height!=shotState.output.height)
                rgba=studio::downsamplePhoto(rgba,resources.extent.width,resources.extent.height,shotState.output.width,shotState.output.height);
            written=studio::writeRgbaPng(targetPath,shotState.output.width,shotState.output.height,rgba,error);
        }
    } catch(const std::exception& e) {error=e.what();}
    destroy_export_resources(resources);
    return written;
}

bool RenderPipeline::export_photo(std::filesystem::path& exportedPath, std::string& error) {
    exportedPath = next_export_path(error);
    if (exportedPath.empty()) {
        return false;
    }
    return export_photo_to(exportedPath, error);
}

bool RenderPipeline::capture_ui_to(
    const std::filesystem::path& targetPath,
    int logicalW,
    int logicalH,
    float dpiScale,
    int uiFrames,
    const std::function<void(int)>& beginFrame,
    std::string& error
) {
    if (logicalW < 320 || logicalH < 240 || dpiScale <= 0.0f || uiFrames < 1) {
        error = "Invalid capture parameters.";
        return false;
    }
    const std::uint32_t capW = std::max(1u, static_cast<std::uint32_t>(std::lround(static_cast<double>(logicalW) * dpiScale)));
    const std::uint32_t capH = std::max(1u, static_cast<std::uint32_t>(std::lround(static_cast<double>(logicalH) * dpiScale)));
    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(physicalDevice, &properties);
    if (capW > properties.limits.maxImageDimension2D || capH > properties.limits.maxImageDimension2D) {
        error = "Requested UI capture dimensions exceed GPU maxImageDimension2D.";
        return false;
    }

    if (targetPath.has_parent_path()) {
        std::error_code fsError;
        std::filesystem::create_directories(targetPath.parent_path(), fsError);
        if (fsError) {
            error = "Could not create capture directory: " + fsError.message();
            return false;
        }
    }

    const VkExtent2D captureExtent{capW, capH};
    VkImage captureImage = VK_NULL_HANDLE;
    VmaAllocation captureAllocation = VK_NULL_HANDLE;
    VkImageView captureView = VK_NULL_HANDLE;
    VkBuffer readback = VK_NULL_HANDLE;
    VmaAllocation readbackAllocation = VK_NULL_HANDLE;
    VmaAllocationInfo readbackInfo{};

    const VkExtent2D savedSwapchainExtent = swapchainExtent;
    const glm::ivec2 savedWindowSize = windowSize;
    const VkExtent2D savedPreviewExtent = previewExtent;

    auto cleanupCapture = [&]() {
        swapchainExtent = savedSwapchainExtent;
        windowSize = savedWindowSize;
        if (savedPreviewExtent.width > 0 && savedPreviewExtent.height > 0 &&
            (previewExtent.width != savedPreviewExtent.width ||
             previewExtent.height != savedPreviewExtent.height)) {
            sync_optics();
        } else {
            previewExtent = savedPreviewExtent;
        }
        if (readback) {
            vmaDestroyBuffer(allocator, readback, readbackAllocation);
            readback = VK_NULL_HANDLE;
            readbackAllocation = VK_NULL_HANDLE;
        }
        if (captureView) {
            vkDestroyImageView(device, captureView, nullptr);
            captureView = VK_NULL_HANDLE;
        }
        if (captureImage) {
            vmaDestroyImage(allocator, captureImage, captureAllocation);
            captureImage = VK_NULL_HANDLE;
            captureAllocation = VK_NULL_HANDLE;
        }
    };

    bool written = false;
    try {
        create_export_image(
            captureExtent,
            swapchainFormat,
            VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
            VK_IMAGE_ASPECT_COLOR_BIT,
            captureImage,
            captureAllocation,
            captureView
        );

        const VkDeviceSize readbackSize =
            static_cast<VkDeviceSize>(capW) * capH * 4u;
        VkBufferCreateInfo bufferCI{};
        bufferCI.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        bufferCI.size = readbackSize;
        bufferCI.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        VmaAllocationCreateInfo allocationCI{};
        allocationCI.flags =
            VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT |
            VMA_ALLOCATION_CREATE_MAPPED_BIT;
        allocationCI.usage = VMA_MEMORY_USAGE_AUTO;
        chk(vmaCreateBuffer(
            allocator,
            &bufferCI,
            &allocationCI,
            &readback,
            &readbackAllocation,
            &readbackInfo
        ));

        chk(vkDeviceWaitIdle(device));
        swapchainExtent = captureExtent;
        windowSize = {logicalW, logicalH};
        histogramTime = 0;

        for (int frame = 0; frame < uiFrames; ++frame) {
            beginFrame(frame);
            sync_optics();
            update_shader_data(true, previewExtent);

            const bool isFinalFrame = (frame + 1 == uiFrames);
            immediate_submit([&](VkCommandBuffer cb) {
                const VkDeviceAddress dataAddress =
                    shaderDataBuffers[frameIndex].deviceAddress;
                ExportResources target{};
                target.hdrImage = hdrColorImage;
                target.hdrView = hdrColorImageView;
                target.depth = depthImage;
                target.depthView = depthImageView;
                target.ldrImage = captureImage;
                target.grade = previewGrade;
                record_photo(cb, target, previewExtent, previewOptics, previewBloomSets, postSet, dataAddress);
                record_histogram(cb);
                hdrColorInitialized = depthInitialized = true;

                VkRenderingAttachmentInfo colorAttachment{};
                colorAttachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
                colorAttachment.imageView = captureView;
                colorAttachment.imageLayout = VK_IMAGE_LAYOUT_ATTACHMENT_OPTIMAL;
                colorAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
                colorAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
                colorAttachment.clearValue.color = {{
                    studio::tokens::Paper3Linear.x,
                    studio::tokens::Paper3Linear.y,
                    studio::tokens::Paper3Linear.z,
                    1.0f,
                }};

                VkRenderingInfo postRenderingInfo{};
                postRenderingInfo.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
                postRenderingInfo.renderArea.extent = captureExtent;
                postRenderingInfo.layerCount = 1;
                postRenderingInfo.colorAttachmentCount = 1;
                postRenderingInfo.pColorAttachments = &colorAttachment;

                vkCmdBeginRendering(cb, &postRenderingInfo);
                const PhotoViewport photoViewport = calculate_photo_viewport();
                vkCmdSetViewport(cb, 0, 1, &photoViewport.viewport);
                vkCmdSetScissor(cb, 0, 1, &photoViewport.scissor);
                record_fullscreen(cb, aaPipeline, previewAaSet, dataAddress);
                composite_editor(cb);
                vkCmdEndRendering(cb);

                if (isFinalFrame) {
                    VkImageMemoryBarrier2 toTransfer{};
                    toTransfer.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
                    toTransfer.srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
                    toTransfer.srcAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
                    toTransfer.dstStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
                    toTransfer.dstAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT;
                    toTransfer.oldLayout = VK_IMAGE_LAYOUT_ATTACHMENT_OPTIMAL;
                    toTransfer.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
                    toTransfer.image = captureImage;
                    toTransfer.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
                    toTransfer.subresourceRange.levelCount = 1;
                    toTransfer.subresourceRange.layerCount = 1;
                    VkDependencyInfo transferDependency{};
                    transferDependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
                    transferDependency.imageMemoryBarrierCount = 1;
                    transferDependency.pImageMemoryBarriers = &toTransfer;
                    vkCmdPipelineBarrier2(cb, &transferDependency);

                    VkBufferImageCopy copy{};
                    copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
                    copy.imageSubresource.layerCount = 1;
                    copy.imageExtent = {capW, capH, 1};
                    vkCmdCopyImageToBuffer(
                        cb,
                        captureImage,
                        VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                        readback,
                        1,
                        &copy
                    );

                    VkMemoryBarrier2 hostBarrier{};
                    hostBarrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
                    hostBarrier.srcStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
                    hostBarrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
                    hostBarrier.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
                    hostBarrier.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
                    VkDependencyInfo hostDependency{};
                    hostDependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
                    hostDependency.memoryBarrierCount = 1;
                    hostDependency.pMemoryBarriers = &hostBarrier;
                    vkCmdPipelineBarrier2(cb, &hostDependency);
                }
            });
            collect_histogram();
        }

        chk(vmaInvalidateAllocation(allocator, readbackAllocation, 0, VK_WHOLE_SIZE));
        std::vector<std::uint8_t> rgba(static_cast<std::size_t>(capW) * capH * 4u);
        std::memcpy(rgba.data(), readbackInfo.pMappedData, rgba.size());

        if (swapchainFormat == VK_FORMAT_B8G8R8A8_SRGB ||
            swapchainFormat == VK_FORMAT_B8G8R8A8_UNORM) {
            for (std::size_t idx = 0; idx < rgba.size(); idx += 4) {
                std::swap(rgba[idx], rgba[idx + 2]);
            }
        } else if (swapchainFormat != VK_FORMAT_R8G8B8A8_SRGB &&
                   swapchainFormat != VK_FORMAT_R8G8B8A8_UNORM) {
            error = "The current swapchain format cannot be encoded as RGBA PNG.";
            cleanupCapture();
            return false;
        }

        if (swapchainFormat == VK_FORMAT_R8G8B8A8_UNORM ||
            swapchainFormat == VK_FORMAT_B8G8R8A8_UNORM) {
            std::array<std::uint8_t, 256> encode{};
            for (std::size_t i = 0; i < encode.size(); ++i) {
                const float x = static_cast<float>(i) / 255.0f;
                encode[i] = static_cast<std::uint8_t>(std::lround(
                    255.0f * (x <= 0.0031308f ? 12.92f * x : 1.055f * std::pow(x, 1.0f / 2.4f) - 0.055f)
                ));
            }
            for (std::size_t i = 0; i < rgba.size(); i += 4) {
                for (int c = 0; c < 3; ++c) {
                    rgba[i + c] = encode[rgba[i + c]];
                }
            }
        }

        written = studio::writeRgbaPng(targetPath, capW, capH, rgba, error);
    } catch (const std::exception& e) {
        error = e.what();
    }

    cleanupCapture();
    return written;
}

void RenderPipeline::record_command_buffer(VkCommandBuffer cb) {
    // 一帧分成两个 pass：场景写 HDR，后处理读取 HDR 并写入 swapchain。
    chk(vkResetCommandBuffer(cb, 0));

    VkCommandBufferBeginInfo beginInfo{};
    beginInfo.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    beginInfo.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;

    chk(vkBeginCommandBuffer(cb, &beginInfo));

    VkDeviceAddress dataAddress =
        shaderDataBuffers[frameIndex].deviceAddress;
    ExportResources target{};
    target.hdrImage=hdrColorImage; target.hdrView=hdrColorImageView;
    target.depth=depthImage; target.depthView=depthImageView;
    target.ldrImage=swapchainImages[imageIndex]; target.grade=previewGrade;
    record_photo(cb,target,previewExtent,previewOptics,previewBloomSets,postSet,dataAddress);
    record_histogram(cb);
    hdrColorInitialized=depthInitialized=true;
    VkRenderingAttachmentInfo swapchainAttachment{};
    swapchainAttachment.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
    swapchainAttachment.imageView = swapchainImageViews[imageIndex];
    swapchainAttachment.imageLayout = VK_IMAGE_LAYOUT_ATTACHMENT_OPTIMAL;
    swapchainAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    swapchainAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    swapchainAttachment.clearValue.color = {{
        studio::tokens::Paper3Linear.x,
        studio::tokens::Paper3Linear.y,
        studio::tokens::Paper3Linear.z,
        1.0f,
    }};

    VkRenderingInfo postRenderingInfo{};
    postRenderingInfo.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
    postRenderingInfo.renderArea.extent = swapchainExtent;
    postRenderingInfo.layerCount = 1;
    postRenderingInfo.colorAttachmentCount = 1;
    postRenderingInfo.pColorAttachments = &swapchainAttachment;

    vkCmdBeginRendering(cb, &postRenderingInfo);
    // The final image is fitted into the editor window without changing its
    // photographic aspect. The scene texture was rendered with this same camera
    // aspect, so fitting it here restores its intended pixel geometry.
    const PhotoViewport photoViewport = calculate_photo_viewport();
    vkCmdSetViewport(cb, 0, 1, &photoViewport.viewport);
    vkCmdSetScissor(cb, 0, 1, &photoViewport.scissor);
    record_fullscreen(cb, aaPipeline, previewAaSet, dataAddress);

    // Editor primitives are composited last and therefore never become part of
    // the HDR scene. The dedicated export path will omit this call entirely.
    composite_editor(cb);
    vkCmdEndRendering(cb);

    // 渲染完必须把 swapchain image 转成 PRESENT_SRC，presentation engine 才能显示。
    VkImageMemoryBarrier2 presentBarrier{};
    presentBarrier.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
    presentBarrier.srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    presentBarrier.srcAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
    presentBarrier.dstStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    presentBarrier.oldLayout = VK_IMAGE_LAYOUT_ATTACHMENT_OPTIMAL;
    presentBarrier.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    presentBarrier.image = swapchainImages[imageIndex];
    presentBarrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    presentBarrier.subresourceRange.levelCount = 1;
    presentBarrier.subresourceRange.layerCount = 1;

    VkDependencyInfo presentDep{};
    presentDep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    presentDep.imageMemoryBarrierCount = 1;
    presentDep.pImageMemoryBarriers = &presentBarrier;

    vkCmdPipelineBarrier2(cb, &presentDep);

    chk(vkEndCommandBuffer(cb));
}

// Read a stratified grid only after its frame fence signals.
void RenderPipeline::record_histogram(VkCommandBuffer cb) {
    if(!showHistogram || (histogramTime!=0 && SDL_GetTicks()-histogramTime<250)) return;
    histogramTime=SDL_GetTicks();
    constexpr unsigned columns=32, rows=24;
    auto& buffer=histogramBuffers[frameIndex];
    if(!buffer.buffer) buffer=make_splat_buffer(columns*rows*4,VK_BUFFER_USAGE_TRANSFER_DST_BIT,
        VMA_ALLOCATION_CREATE_MAPPED_BIT|VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT);
    VkImageMemoryBarrier2 image{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    image.srcStageMask=VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
    image.srcAccessMask=VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
    image.dstStageMask=VK_PIPELINE_STAGE_2_TRANSFER_BIT;
    image.dstAccessMask=VK_ACCESS_2_TRANSFER_READ_BIT;
    image.oldLayout=VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL; image.newLayout=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    image.image=previewGrade.image; image.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
    VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dep.imageMemoryBarrierCount=1;dep.pImageMemoryBarriers=&image;
    vkCmdPipelineBarrier2(cb,&dep);
    std::array<VkBufferImageCopy,columns*rows> regions{};
    for(unsigned i=0;i<regions.size();++i) {
        auto& r=regions[i];r.bufferOffset=i*4;r.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};
        r.imageOffset={int((2*(i%columns)+1)*previewExtent.width/(2*columns)),
                       int((2*(i/columns)+1)*previewExtent.height/(2*rows)),0};
        r.imageExtent={1,1,1};
    }
    vkCmdCopyImageToBuffer(cb,image.image,image.newLayout,buffer.buffer,uint32_t(regions.size()),regions.data());
    image.srcStageMask=VK_PIPELINE_STAGE_2_TRANSFER_BIT;image.srcAccessMask=VK_ACCESS_2_TRANSFER_READ_BIT;
    image.dstStageMask=VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;image.dstAccessMask=VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
    std::swap(image.oldLayout,image.newLayout);
    vkCmdPipelineBarrier2(cb,&dep);
    histogramPending[frameIndex]=true;
}

void RenderPipeline::collect_histogram() {
    if(!histogramPending[frameIndex]) return;
    auto& buffer=histogramBuffers[frameIndex];
    chk(vmaInvalidateAllocation(allocator,buffer.allocation,0,VK_WHOLE_SIZE));
    auto pixels=static_cast<const uint8_t*>(buffer.allocationInfo.pMappedData);
    histogramBins.fill(0);
    bool bgra=swapchainFormat==VK_FORMAT_B8G8R8A8_SRGB || swapchainFormat==VK_FORMAT_B8G8R8A8_UNORM;
    for(int i=0;i<32*24;++i,pixels+=4) {
        float y=.2126f*pixels[bgra?2:0]+.7152f*pixels[1]+.0722f*pixels[bgra?0:2];
        ++histogramBins[std::clamp(int(y/4),0,63)];
    }
    histogramPending[frameIndex]=false;
}

void RenderPipeline::draw_frame() {
    sync_optics();
    // 等待当前 frameIndex 的上一轮 GPU 工作完成，CPU 才能安全复用这套资源。
    chk(vkWaitForFences(device, 1, &fences[frameIndex], VK_TRUE, UINT64_MAX));
    collect_histogram();
    VkResult acquire=vkAcquireNextImageKHR(
        // acquire 拿到本帧要渲染的 swapchain image，并用 semaphore 通知 GPU 等图像可用。
        device,
        swapchain,
        UINT64_MAX,
        imageAcquiredSemaphores[frameIndex],
        VK_NULL_HANDLE,
        &imageIndex
    );
    chkSwapchain(acquire);
    if(acquire==VK_ERROR_OUT_OF_DATE_KHR) return;
    chk(vkResetFences(device,1,&fences[frameIndex]));

    update_shader_data();

    VkCommandBuffer cb = commandBuffers[frameIndex];
    record_command_buffer(cb);

    VkPipelineStageFlags waitStage =
        VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;

    // 提交时等待 imageAcquired，执行完信号 renderComplete；fence 给 CPU 下一轮等待。
    VkSubmitInfo submitInfo{};
    submitInfo.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    submitInfo.waitSemaphoreCount = 1;
    submitInfo.pWaitSemaphores = &imageAcquiredSemaphores[frameIndex];
    submitInfo.pWaitDstStageMask = &waitStage;
    submitInfo.commandBufferCount = 1;
    submitInfo.pCommandBuffers = &cb;
    submitInfo.signalSemaphoreCount = 1;
    submitInfo.pSignalSemaphores = &renderCompleteSemaphores[imageIndex];

    chk(vkQueueSubmit(queue, 1, &submitInfo, fences[frameIndex]));

    VkPresentInfoKHR presentInfo{};
    // present 等待 renderComplete，确保屏幕只显示已经画完的图像。
    presentInfo.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    presentInfo.waitSemaphoreCount = 1;
    presentInfo.pWaitSemaphores = &renderCompleteSemaphores[imageIndex];
    presentInfo.swapchainCount = 1;
    presentInfo.pSwapchains = &swapchain;
    presentInfo.pImageIndices = &imageIndex;

    chkSwapchain(vkQueuePresentKHR(queue, &presentInfo));

    frameIndex = (frameIndex + 1) % maxFramesInFlight;
}

void RenderPipeline::destroy_swapchain_resources() {
    // 这些资源依赖 swapchain 尺寸或 swapchain image 数量，窗口变化时必须先销毁再重建。
    for (auto view : swapchainImageViews) {
        vkDestroyImageView(device, view, nullptr);
    }
    swapchainImageViews.clear();
    swapchainImages.clear();

    for (auto sem : renderCompleteSemaphores) {
        vkDestroySemaphore(device, sem, nullptr);
    }
    renderCompleteSemaphores.clear();
    release_preview_targets();
}

void RenderPipeline::release_preview_targets(){
    destroy_optics(previewOptics);
    destroy_graded_image(previewGrade);
    if (hdrColorImageView) {
        vkDestroyImageView(device, hdrColorImageView, nullptr);
        hdrColorImageView = VK_NULL_HANDLE;
    }
    if (hdrColorImage) {
        vmaDestroyImage(allocator, hdrColorImage, hdrColorAllocation);
        hdrColorImage = VK_NULL_HANDLE;
        hdrColorAllocation = VK_NULL_HANDLE;
    }
    hdrColorInitialized = false;

    if (depthImageView) {
        vkDestroyImageView(device, depthImageView, nullptr);
        depthImageView = VK_NULL_HANDLE;
    }
    if (depthImage) {
        vmaDestroyImage(allocator, depthImage, depthImageAllocation);
        depthImage = VK_NULL_HANDLE;
        depthImageAllocation = VK_NULL_HANDLE;
    }
    depthInitialized = false;
}


void RenderPipeline::destroy_renderer() {
    destroy_probe();
    for(auto& b:histogramBuffers) if(b.buffer) vmaDestroyBuffer(allocator,b.buffer,b.allocation);
    release_splats(splatScene);
    for(auto pass:splatCompute)vkDestroyPipeline(device,pass,nullptr);
    vkDestroyPipelineLayout(device,splatLayout,nullptr);
    vkDestroyDescriptorSetLayout(device,splatSetLayout,nullptr);
    destroy_optics(previewOptics);
    destroy_graded_image(previewGrade);
    for(auto pass:{pipeline,resolvePipeline,cutoutPipeline,resetCutoutDepth,hairPass,browPass,gtaoPass,aoBlurPass,aoCompositePass,mergePass,accumPass,splatColor,splatCore,catcherPass,resetCharacterDepth,resetOutlineDepth,splatDecals,alphaBlendPipeline,postPipeline,aaPipeline,outlinePipeline,shadowPipeline,bloomPrefilter,bloomDown,bloomUp})
        vkDestroyPipeline(device,pass,nullptr);
    for(auto layout:{pipelineLayout,postPipelineLayout,shadowPipelineLayout,outlinePipelineLayout})
        vkDestroyPipelineLayout(device,layout,nullptr);
    for(auto shader:{vertexShaderModule,fragmentShaderModule,postVertexShaderModule,postFragmentShaderModule,outlineVertexShaderModule,outlineFragmentShaderModule,shadowVertexShaderModule})
        vkDestroyShaderModule(device,shader,nullptr);
    vkDestroyDescriptorPool(device,postDescriptorPool,nullptr);
    vkDestroyDescriptorPool(device,shadowDescriptorPool,nullptr);
    vkDestroyDescriptorSetLayout(device,postSetLayout,nullptr);
    vkDestroyDescriptorSetLayout(device,shadowSetLayout,nullptr);
    vkDestroySampler(device,hdrColorSampler,nullptr); vkDestroySampler(device,shadowSampler,nullptr);
    for(auto view:{depthImageView,hdrColorImageView,shadowImageView}) vkDestroyImageView(device,view,nullptr);
    vmaDestroyImage(allocator,depthImage,depthImageAllocation);
    vmaDestroyImage(allocator,hdrColorImage,hdrColorAllocation);
    vmaDestroyImage(allocator,shadowImage,shadowImageAllocation);
}
