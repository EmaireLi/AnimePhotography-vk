#include "app/render_pipeline.h"
#include "studio/gaussian_splat.h"
#include <iostream>

namespace {
constexpr uint32_t blockSize = 128;
constexpr VkShaderStageFlags splatStages = VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_VERTEX_BIT;
void barrier(VkCommandBuffer cb, VkPipelineStageFlags2 from, VkAccessFlags2 writes, VkPipelineStageFlags2 to,
             VkAccessFlags2 reads) {
    VkMemoryBarrier2 memory{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    memory.srcStageMask = from;
    memory.srcAccessMask = writes;
    memory.dstStageMask = to;
    memory.dstAccessMask = reads;
    VkDependencyInfo info{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    info.memoryBarrierCount = 1;
    info.pMemoryBarriers = &memory;
    vkCmdPipelineBarrier2(cb, &info);
}
} // namespace
StudioAssets::ShaderDataBuffer StudioAssets::make_splat_buffer(VkDeviceSize bytes, VkBufferUsageFlags usage,
                                                               VmaAllocationCreateFlags flags) {
    ShaderDataBuffer result{};
    VkBufferCreateInfo ci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    ci.size = bytes;
    ci.usage = usage | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    VmaAllocationCreateInfo alloc{};
    alloc.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
    alloc.flags = flags;
    chk(vmaCreateBuffer(allocator, &ci, &alloc, &result.buffer, &result.allocation, &result.allocationInfo));
    return result;
}
void StudioAssets::release_splats(SplatScene &scene) {
    auto release = [&](ShaderDataBuffer &b) {
        if (b.buffer)
            vmaDestroyBuffer(allocator, b.buffer, b.allocation);
    };
    vkDestroyDescriptorPool(device, scene.pool, nullptr);
    release(scene.source); release(scene.captureCamera);
    for (auto &f : scene.frames) {
        release(f.scratch);
        release(f.indirect);
    }
    scene = {};
}
void StudioAssets::sync_splats() {
    auto &env = shotState.backdrop;
    if (env.mode != studio::BackgroundMode::GaussianSplat3D) {
        lastEnvironmentMode = env.mode;
        return;
    }
    if (splatScene.count && env.splatFile == splatScene.file) {
        lastEnvironmentMode = env.mode;
        return;
    }
    SplatScene staged{};
    try {
        auto name = std::filesystem::path(std::u8string(env.splatFile.begin(), env.splatFile.end()));
        if (name != name.filename() || name.extension() != ".ply")
            throw std::runtime_error("Expected a .ply filename");
        auto data = studio::loadGaussianSplats(std::filesystem::path("assets/splats") / name);
        staged.file = env.splatFile;
        staged.count = uint32_t(data.size());
        const size_t bytes = data.size() * sizeof(data.front());
        VkPhysicalDeviceProperties props{};
        vkGetPhysicalDeviceProperties(physicalDevice, &props);
        if (bytes > props.limits.maxStorageBufferRange)
            throw std::runtime_error("PLY exceeds device storage buffer limit");
        staged.source = make_splat_buffer(bytes, 0,
                                          VMA_ALLOCATION_CREATE_MAPPED_BIT |
                                              VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT);
        std::memcpy(staged.source.allocationInfo.pMappedData, data.data(), bytes);
        chk(vmaFlushAllocation(allocator, staged.source.allocation, 0, bytes));
        const size_t groups = (data.size() + blockSize - 1) / blockSize;
        VkDescriptorPoolSize poolSize{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 7 * 2 * (maxFramesInFlight+1)};
        VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        pool.maxSets = 2 * (maxFramesInFlight+1);
        pool.poolSizeCount = 1;
        pool.pPoolSizes = &poolSize;
        chk(vkCreateDescriptorPool(device, &pool, nullptr, &staged.pool));
        const auto alignment = props.limits.minStorageBufferOffsetAlignment;
        auto align = [&](VkDeviceSize size) { return (size + alignment - 1) / alignment * alignment; };
        const auto projectedSize = align(48ull * data.size()), keysSize = align(8ull * data.size());
        const auto binsOffset = projectedSize + 2 * keysSize;
        staged.captureCamera=make_splat_buffer(sizeof(ShaderData),0,VMA_ALLOCATION_CREATE_MAPPED_BIT|VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT);
        unsigned frame = 0;
        for (auto &f : staged.frames) {
            f.scratch = make_splat_buffer(binsOffset + (groups + 1) * 16 * sizeof(uint32_t),
                                          VK_BUFFER_USAGE_TRANSFER_SRC_BIT, 0);
            f.indirect = make_splat_buffer(
                sizeof(VkDrawIndirectCommand),
                VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT,
                VMA_ALLOCATION_CREATE_MAPPED_BIT | VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT);
            VkDescriptorSetLayout layouts[] = {splatSetLayout, splatSetLayout};
            VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
            allocate.descriptorPool = staged.pool;
            allocate.descriptorSetCount = 2;
            allocate.pSetLayouts = layouts;
            chk(vkAllocateDescriptorSets(device, &allocate, f.sets));
            VkDescriptorBufferInfo buffers[] = {{frame==maxFramesInFlight?staged.captureCamera.buffer:shaderDataBuffers[frame].buffer, 0, sizeof(ShaderData)},
                                                {staged.source.buffer, 0, bytes},
                                                {f.scratch.buffer, 0, projectedSize},
                                                {f.scratch.buffer, projectedSize, keysSize},
                                                {f.scratch.buffer, projectedSize + keysSize, keysSize},
                                                {f.scratch.buffer, binsOffset, VK_WHOLE_SIZE},
                                                {f.indirect.buffer, 0, sizeof(VkDrawIndirectCommand)}};
            ++frame;
            for (auto set : f.sets) {
                std::array<VkWriteDescriptorSet, 7> writes{};
                for (unsigned i = 0; i < writes.size(); ++i) {
                    auto &write = writes[i];
                    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
                    write.dstSet = set;
                    write.dstBinding = i;
                    write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
                    write.descriptorCount = 1;
                    write.pBufferInfo = &buffers[i];
                }
                vkUpdateDescriptorSets(device, uint32_t(writes.size()), writes.data(), 0, nullptr);
                std::swap(buffers[3], buffers[4]);
            }
        }
        chk(vkDeviceWaitIdle(device));
        std::swap(splatScene, staged);
        visibleSplats = 0;
        lastEnvironmentMode = env.mode;
    } catch (const std::exception &e) {
        editorStatus = "3DGS " + env.splatFile + ": " + e.what();
        std::cerr << editorStatus << "\n";

        if (splatScene.count)
            env.splatFile = splatScene.file;
        env.mode = lastEnvironmentMode;
    }
    release_splats(staged);
}
void RenderPipeline::init_splat_compute() {
    VkPushConstantRange range{splatStages, 0, sizeof(SplatParams)};
    VkPipelineLayoutCreateInfo layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    std::array<VkDescriptorSetLayoutBinding, 7> bindings{};
    for (unsigned i = 0; i < bindings.size(); ++i)
        bindings[i] = {i, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, splatStages, nullptr};
    VkDescriptorSetLayoutCreateInfo setLayout{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    setLayout.bindingCount = uint32_t(bindings.size());
    setLayout.pBindings = bindings.data();
    chk(vkCreateDescriptorSetLayout(device, &setLayout, nullptr, &splatSetLayout));
    layout.setLayoutCount = 1;
    layout.pSetLayouts = &splatSetLayout;
    layout.pushConstantRangeCount = 1;
    layout.pPushConstantRanges = &range;
    chk(vkCreatePipelineLayout(device, &layout, nullptr, &splatLayout));
    size_t i = 0;
    for (auto name : {"project", "histogram", "prefix", "scatter"}) {
        auto module = create_shader_module_from_spirv(std::string(name) + ".spv");
        VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        ci.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
        ci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
        ci.stage.module = module;
        ci.stage.pName = "main";
        ci.layout = splatLayout;
        chk(vkCreateComputePipelines(device, {}, 1, &ci, nullptr, &splatCompute[i++]));
        if (!splatCompute[i - 1])
            throw std::runtime_error(std::string("Driver returned empty compute pipeline: ") + name);
        vkDestroyShaderModule(device, module, nullptr);
    }
}
void RenderPipeline::prepare_splats(VkCommandBuffer cb, VkExtent2D extent, bool force,bool capture) {
    if (shotState.backdrop.mode != studio::BackgroundMode::GaussianSplat3D || !splatScene.count)
        return;
    auto &f = splatScene.frames[capture?maxFramesInFlight:frameIndex];
    uint32_t n = splatScene.count, groups = (n + blockSize - 1) / blockSize;
    splatParams = {n, groups, 0, extent.width, extent.height};
    if (!capture && f.lastExtent.width) {
        chk(vmaInvalidateAllocation(allocator, f.indirect.allocation, 0, VK_WHOLE_SIZE));
        visibleSplats =
            static_cast<const VkDrawIndirectCommand *>(f.indirect.allocationInfo.pMappedData)->instanceCount;
    }
    if (!force && extent.width == f.lastExtent.width && extent.height == f.lastExtent.height &&
        shaderData.view == f.lastView && shaderData.projection == f.lastProjection &&
        shaderData.splatModel == f.lastModel && shaderData.splatTuning == f.lastTuning)
        return;
    f.lastExtent = extent;
    // An export may share a preview extent yet have a different logical Gaussian cap.
    if(force) f.lastExtent.height=0;
    f.lastView = shaderData.view;
    f.lastProjection = shaderData.projection;
    f.lastModel = shaderData.splatModel;
    f.lastTuning = shaderData.splatTuning;
    VkDrawIndirectCommand draw{6, 0, 0, 0};
    vkCmdUpdateBuffer(cb, f.indirect.buffer, 0, sizeof(draw), &draw);
    constexpr auto compute = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
    constexpr auto rw = VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT;
    barrier(cb, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, compute, rw);
    auto dispatch = [&](size_t i, uint32_t blocks) {
        vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, splatCompute[i]);
        vkCmdPushConstants(cb, splatLayout, splatStages, 0, sizeof(splatParams), &splatParams);
        vkCmdDispatch(cb, blocks, 1, 1);
        barrier(cb, compute, VK_ACCESS_2_SHADER_WRITE_BIT, compute, rw);
    };
    vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, splatLayout, 0, 1, &f.sets[0], 0, nullptr);
    dispatch(0, groups);
    for (uint32_t shift = 0; shift < 32; shift += 4) {
        splatParams.shift = shift;
        vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_COMPUTE, splatLayout, 0, 1,
                                &f.sets[(shift / 4) % 2], 0, nullptr);
        dispatch(1, groups);
        dispatch(2, 1);
        dispatch(3, groups);
    }
    barrier(cb, compute | VK_PIPELINE_STAGE_2_TRANSFER_BIT,
            VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT,
            VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT | VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT |
                VK_PIPELINE_STAGE_2_HOST_BIT,
            VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT | VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_HOST_READ_BIT);
}
void RenderPipeline::verify_splat_order() {
    auto &f = splatScene.frames[(frameIndex + maxFramesInFlight - 1) % maxFramesInFlight];
    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties(physicalDevice, &props);
    VkDeviceSize alignment = props.limits.minStorageBufferOffsetAlignment;
    VkDeviceSize offset = (48ull * splatScene.count + alignment - 1) / alignment * alignment;
    VkDeviceSize bytes = 8ull * splatScene.count;
    auto check =
        make_splat_buffer(bytes, VK_BUFFER_USAGE_TRANSFER_DST_BIT,
                          VMA_ALLOCATION_CREATE_MAPPED_BIT | VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT);
    immediate_submit([&](VkCommandBuffer cb) {
        barrier(cb, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT,
                VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
        VkBufferCopy copy{offset, 0, bytes};
        vkCmdCopyBuffer(cb, f.scratch.buffer, check.buffer, 1, &copy);
        barrier(cb, VK_PIPELINE_STAGE_2_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_HOST_READ_BIT);
    });
    chk(vmaInvalidateAllocation(allocator, check.allocation, 0, VK_WHOLE_SIZE));
    auto *pairs = static_cast<const glm::uvec2 *>(check.allocationInfo.pMappedData);
    std::vector<bool> seen(splatScene.count, false);
    bool valid = true;
    for (uint32_t i = 0; i < splatScene.count; ++i) {
        auto [key, id] = std::pair{pairs[i].x, pairs[i].y};
        if (id >= splatScene.count || seen[id] || ((key != UINT32_MAX) != (i < visibleSplats)) ||
            (i && (key < pairs[i - 1].x || (key == pairs[i - 1].x && id <= pairs[i - 1].y)))) {
            valid = false;
            break;
        }
        seen[id] = true;
    }
    vmaDestroyBuffer(allocator, check.buffer, check.allocation);
    if (!valid)
        throw std::runtime_error("GPU radix ordering, stability or visibility mismatch");
}
void RenderPipeline::draw_splats(VkCommandBuffer cb, VkPipeline pass,bool capture) {
    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, pass);
    vkCmdPushConstants(cb, splatLayout, splatStages, 0, sizeof(splatParams), &splatParams);
    vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, splatLayout, 0, 1,
                            &splatScene.frames[capture?maxFramesInFlight:frameIndex].sets[0], 0, nullptr);
    vkCmdDrawIndirect(cb, splatScene.frames[capture?maxFramesInFlight:frameIndex].indirect.buffer, 0, 1, sizeof(VkDrawIndirectCommand));
}
