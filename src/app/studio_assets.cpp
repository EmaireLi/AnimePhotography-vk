#define TINYOBJLOADER_IMPLEMENTATION
#include "app/studio_assets.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>
#include <iomanip>
void StudioAssets::resetPhysics() {
    shotState.character.snapshot={};
    pendingAnimationSteps=0;
    animationRemainder=0;
}

void StudioAssets::destroy_graded_image(GradedImage& target) {
    if (target.view) vkDestroyImageView(device, target.view, nullptr);
    if (target.image) vmaDestroyImage(allocator, target.image, target.allocation);
    target = {};
}

void StudioAssets::load_mesh() {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;

    const std::string characterError="角色资源不可用";
    if (characterLoaded) {
        std::vector<std::uint32_t> vertexMaterials(
            characterAsset.vertices.size(),
            0
        );
        for (const studio::CharacterPrimitive& primitive :
             characterAsset.primitives) {
            const std::size_t end = static_cast<std::size_t>(
                primitive.firstIndex + primitive.indexCount
            );
            for (std::size_t i = primitive.firstIndex;
                 i < end && i < characterAsset.indices.size();
                 ++i) {
                const std::uint32_t vertexIndex = characterAsset.indices[i];
                if (vertexIndex < vertexMaterials.size()) {
                    vertexMaterials[vertexIndex] = primitive.materialIndex;
                }
            }
        }

        vertices.reserve(characterAsset.vertices.size());
        for (std::size_t i = 0; i < characterAsset.vertices.size(); ++i) {
            const studio::CharacterVertex& source = characterAsset.vertices[i];
            Vertex vertex{};
            vertex.pos = source.position;
            vertex.normal = source.normal;
            // glTF and Vulkan texture coordinates share a top-left image
            // convention after stb_image decoding; no OBJ-style V flip.
            vertex.uv = source.uv;vertex.tangent=source.tangent;
            vertex.objectIndex = 0;
            vertex.materialIndex = vertexMaterials[i];
            vertex.joints = source.joints;
            vertex.weights = source.weights;
            vertex.morphRow = source.morphRow;
            vertex.outlineNormalScale = source.outlineNormalScale;
            vertices.push_back(vertex);
        }
        for(auto& bounds:shaderData.irisUvBounds) bounds={1e6f,1e6f,-1e6f,-1e6f};
        for(auto& v:vertices) if(characterAsset.materials[v.materialIndex].flags & studio::CharacterMaterialFlag_EyeIris) {
            auto& b=shaderData.irisUvBounds[v.pos.x<0?0:1];
            b={std::min(b.x,v.uv.x),std::min(b.y,v.uv.y),std::max(b.z,v.uv.x),std::max(b.w,v.uv.y)};
        }
        indices = characterAsset.indices;

        std::uint32_t opaqueIndexCount = 0;
        std::uint32_t blendFirstIndex = 0;
        std::uint32_t blendIndexCount = 0;
        bool seenTransparent = false;
        for (const studio::CharacterPrimitive& primitive : characterAsset.primitives) {
            const bool isTransparent =
                primitive.materialIndex < characterAsset.materials.size() &&
                characterAsset.materials[primitive.materialIndex].transparent;
            if (!isTransparent) {
                opaqueIndexCount += primitive.indexCount;
            } else {
                if (!seenTransparent) {
                    blendFirstIndex = primitive.firstIndex;
                    seenTransparent = true;
                }
                blendIndexCount += primitive.indexCount;
            }
        }
        characterOpaqueSpan = {0u, opaqueIndexCount};
        characterBlendSpan = {blendFirstIndex, blendIndexCount};

        editorStatus = characterAsset.vrm1 ? "VRM 1.0" : "VRM 0.x";
        std::cout << "Character loaded: " << vertices.size() << " vertices, "
                  << characterAsset.materials.size() << " materials, "
                  << characterAsset.joints.size() << " joints\n";
    } else {
        // Keep a visible stand-in when the user has not downloaded the one
        // approved CC0 character yet. The runtime error remains explicit.
        tinyobj::attrib_t attrib;
        std::vector<tinyobj::shape_t> shapes;
        std::vector<tinyobj::material_t> materials;
        std::string warn;
        std::string err;
        chk(tinyobj::LoadObj(
            &attrib,
            &shapes,
            &materials,
            &warn,
            &err,
            "assets/suzanne.obj"
        ));
        if (!warn.empty()) {
            std::cerr << warn << "\n";
        }
        if (!err.empty()) {
            std::cerr << err << "\n";
        }
        for (auto& idx : shapes[0].mesh.indices) {
            Vertex vertex{};
            vertex.pos = {
                attrib.vertices[idx.vertex_index * 3 + 0],
               -attrib.vertices[idx.vertex_index * 3 + 1],
                attrib.vertices[idx.vertex_index * 3 + 2],
            };
            vertex.normal = {
                attrib.normals[idx.normal_index * 3 + 0],
               -attrib.normals[idx.normal_index * 3 + 1],
                attrib.normals[idx.normal_index * 3 + 2],
            };
            vertex.uv = {
                attrib.texcoords[idx.texcoord_index * 2 + 0],
                1.0f - attrib.texcoords[idx.texcoord_index * 2 + 1],
            };
            vertex.objectIndex = 0;
            vertices.push_back(vertex);
            indices.push_back(static_cast<uint32_t>(indices.size()));
        }
        editorStatus = "Character placeholder: " + characterError;
        std::cerr << editorStatus << '\n';
        characterOpaqueSpan = {0u, static_cast<std::uint32_t>(indices.size())};
        characterBlendSpan = {0u, 0u};
    }

    characterMeshSpan = {
        0,
        static_cast<std::uint32_t>(indices.size()),
    };

    const studio::StudioGeometry studioGeometry = studio::makeStudioGeometry();
    const std::uint32_t studioVertexBase =
        static_cast<std::uint32_t>(vertices.size());
    const std::uint32_t studioIndexBase =
        static_cast<std::uint32_t>(indices.size());
    vertices.reserve(vertices.size() + studioGeometry.vertices.size());
    indices.reserve(indices.size() + studioGeometry.indices.size());
    for (const studio::GeometryVertex& source : studioGeometry.vertices) {
        Vertex vertex{};
        vertex.pos = source.position;
        vertex.normal = source.normal;
        vertex.uv = source.uv;
        vertex.objectIndex = source.objectIndex;
        vertices.push_back(vertex);
    }
    for (const std::uint32_t sourceIndex : studioGeometry.indices) {
        indices.push_back(studioVertexBase + sourceIndex);
    }
    const auto offsetSpan = [studioIndexBase](studio::MeshSpan span) {
        span.firstIndex += studioIndexBase;
        return span;
    };
    cycloramaMeshSpan = offsetSpan(studioGeometry.cyclorama);
    practicalMeshSpan = offsetSpan(studioGeometry.practicals);
    platformMeshSpan = offsetSpan(studioGeometry.platform);

    skySpan={unsigned(indices.size()),3};
    for(auto corner : {glm::vec2(-1,-1),glm::vec2(3,-1),glm::vec2(-1,3)}) {
        Vertex v{}; v.objectIndex=4; v.pos=glm::vec3(corner,1);
        indices.push_back(unsigned(vertices.size())); vertices.push_back(v);
    }
    indexCount = indices.size();
    vertexBytes = sizeof(Vertex) * vertices.size();
    indexBytes = sizeof(uint32_t) * indices.size();

    VkBufferCreateInfo bufferCI{};
    bufferCI.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    VkDeviceSize morphOffset=(vertexBytes+indexBytes+15)&~VkDeviceSize(15);
    auto morphBytes=characterAsset.faceMorphDeltas.size()*sizeof(characterAsset.faceMorphDeltas[0]);
    bufferCI.size=morphOffset+morphBytes;
    bufferCI.usage =
        VK_BUFFER_USAGE_VERTEX_BUFFER_BIT |
        VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT;

    // demo 直接用 host-visible buffer，少一层 staging，方便学习 vertex/index 绑定关系。
    VmaAllocationCreateInfo allocCI{};
    allocCI.flags =
        VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
        VMA_ALLOCATION_CREATE_HOST_ACCESS_ALLOW_TRANSFER_INSTEAD_BIT |
        VMA_ALLOCATION_CREATE_MAPPED_BIT;
    allocCI.usage = VMA_MEMORY_USAGE_AUTO;

    VmaAllocationInfo allocInfo{};
    chk(vmaCreateBuffer(
        allocator,
        &bufferCI,
        &allocCI,
        &meshBuffer,
        &meshAllocation,
        &allocInfo
    ));

    materialTable=make_splat_buffer(std::max<size_t>(1,characterAsset.materials.size())*sizeof(GpuMaterial),0,
        VMA_ALLOCATION_CREATE_MAPPED_BIT|VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT);
    auto table=static_cast<GpuMaterial*>(materialTable.allocationInfo.pMappedData);
    table[0]={};
    for(size_t i=0;i<characterAsset.materials.size();++i){
        auto& gpu=table[i];
            const studio::CharacterMaterial& material = characterAsset.materials[i];
            const glm::vec3 baseLinear = glm::vec3(material.baseColor);
            gpu.BaseColor = glm::vec4(baseLinear, material.baseColor.a);
            gpu.ShadeColor = glm::vec4(material.shadeColor, 1.0f);
            gpu.Material = {
                material.mainImageIndex >= 0
                    ? static_cast<float>(4 + material.mainImageIndex)
                    : 0.0f,
                material.mtoon ? 1.0f : 0.0f,
                material.shadeShift,
                material.shadeToony,
            };
            gpu.Render = {
                material.alphaCutoff,
                material.outlineWidth,
                static_cast<float>(material.blendMode),
                static_cast<float>(material.flags),
            };
            gpu.ExtraTex = {
                material.shadeImageIndex >= 0
                    ? static_cast<float>(4 + material.shadeImageIndex)
                    : 0.0f,
                material.sphereAddImageIndex >= 0
                    ? static_cast<float>(4 + material.sphereAddImageIndex)
                    : 0.0f,
                material.emissionImageIndex >= 0
                    ? static_cast<float>(4 + material.emissionImageIndex)
                    : 0.0f,
                static_cast<float>(material.outlineWidthMode),
            };
            gpu.Emission = glm::vec4(material.emissionColor, 0.0f);
            gpu.OutlineColor = glm::vec4(material.outlineColor, material.outlineLightingMix);

        gpu.Matcap=glm::vec4(material.matcapFactor,material.rimLightingMix);
        gpu.Rim=glm::vec4(material.rimColor,material.rimPower);
        gpu.Normal={material.normalImageIndex<0?0.f:float(4+material.normalImageIndex),material.normalScale,material.rimLift,characterAsset.vrm1?1.f:0.f};
    }
    chk(vmaFlushAllocation(allocator,materialTable.allocation,0,VK_WHOLE_SIZE));
    for(auto& palette:palettes)
        palette=make_splat_buffer(std::max<size_t>(1,characterAsset.joints.size())*sizeof(glm::mat4),0,
            VMA_ALLOCATION_CREATE_MAPPED_BIT|VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT);
    if(morphBytes) {
        VkBufferDeviceAddressInfo addr{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO};
        addr.buffer=meshBuffer;
        shaderData.morphAddress=vkGetBufferDeviceAddress(device,&addr)+morphOffset;
        std::memcpy(static_cast<char*>(allocInfo.pMappedData)+morphOffset,characterAsset.faceMorphDeltas.data(),morphBytes);
    }
    std::memcpy(allocInfo.pMappedData, vertices.data(), vertexBytes);
    std::memcpy(
        static_cast<char*>(allocInfo.pMappedData) + vertexBytes,
        indices.data(),
        indexBytes
    );
    chk(vmaFlushAllocation(allocator,meshAllocation,0,VK_WHOLE_SIZE));
}

void StudioAssets::bind_character_tables(){
    for(unsigned i=0;i<maxFramesInFlight;++i){
        VkDescriptorBufferInfo buffers[]={{palettes[i].buffer,0,VK_WHOLE_SIZE},{materialTable.buffer,0,VK_WHOLE_SIZE}};
        VkWriteDescriptorSet writes[2]{};
        for(unsigned j=0;j<2;++j){
            auto& w=writes[j];w.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;w.dstSet=frameSets[i];w.dstBinding=j+1;
            w.descriptorType=VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;w.descriptorCount=1;w.pBufferInfo=&buffers[j];
        }
        vkUpdateDescriptorSets(device,2,writes,0,nullptr);
    }
}
void StudioAssets::create_shader_data_buffers() {
    VkDescriptorSetLayoutBinding binding{0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1,
        VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo layout{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    const VkDescriptorSetLayoutBinding bindings[]={binding,{1,binding.descriptorType,1,binding.stageFlags,nullptr},{2,binding.descriptorType,1,binding.stageFlags,nullptr}};
    layout.bindingCount = 3;
    layout.pBindings = bindings;
    chk(vkCreateDescriptorSetLayout(device, &layout, nullptr, &frameSetLayout));
    VkDescriptorPoolSize size{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 3*maxFramesInFlight};
    VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    pool.maxSets = maxFramesInFlight;
    pool.poolSizeCount = 1;
    pool.pPoolSizes = &size;
    chk(vkCreateDescriptorPool(device, &pool, nullptr, &framePool));
    // 双缓冲的 ShaderData：CPU 可以写当前 frameIndex 的数据，不踩 GPU 上一帧还在读的那份。
    for (uint32_t i = 0; i < maxFramesInFlight; ++i) {
        VkBufferCreateInfo bufferCI{};
        bufferCI.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        bufferCI.size = sizeof(ShaderData);
        bufferCI.usage = VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;

        VmaAllocationCreateInfo allocCI{};
        allocCI.flags =
            VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
            VMA_ALLOCATION_CREATE_MAPPED_BIT;
        allocCI.usage = VMA_MEMORY_USAGE_AUTO;

        chk(vmaCreateBuffer(
            allocator,
            &bufferCI,
            &allocCI,
            &shaderDataBuffers[i].buffer,
            &shaderDataBuffers[i].allocation,
            &shaderDataBuffers[i].allocationInfo
        ));

        VkDescriptorSetAllocateInfo allocate{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        allocate.descriptorPool = framePool;
        allocate.descriptorSetCount = 1;
        allocate.pSetLayouts = &frameSetLayout;
        chk(vkAllocateDescriptorSets(device, &allocate, &frameSets[i]));
        VkDescriptorBufferInfo info{shaderDataBuffers[i].buffer, 0, sizeof(ShaderData)};
        VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        write.dstSet = frameSets[i];
        write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        write.descriptorCount = 1;
        write.pBufferInfo = &info;
        vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
        VkBufferDeviceAddressInfo addressInfo{};
        addressInfo.sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO;
        addressInfo.buffer = shaderDataBuffers[i].buffer;

        shaderDataBuffers[i].deviceAddress =
            vkGetBufferDeviceAddress(device, &addressInfo);
    }
    bind_character_tables();
}

void StudioAssets::create_texture_image(uint32_t i, ktxTexture* ktxTex) {
    // KTX 文件已经带有 mip 信息；Vulkan image 要按 mipLevels 创建完整子资源。
    textures[i].width = ktxTex->baseWidth;
    textures[i].height = ktxTex->baseHeight;
    textures[i].mipLevels = ktxTex->numLevels;

    VkImageCreateInfo imageCI{};
    imageCI.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    imageCI.imageType = VK_IMAGE_TYPE_2D;
    imageCI.format = VK_FORMAT_R8G8B8A8_UNORM;
    imageCI.extent = {textures[i].width, textures[i].height, 1};
    imageCI.mipLevels = textures[i].mipLevels;
    imageCI.arrayLayers = 1;
    imageCI.samples = VK_SAMPLE_COUNT_1_BIT;
    imageCI.tiling = VK_IMAGE_TILING_OPTIMAL;
    imageCI.usage =
        VK_IMAGE_USAGE_TRANSFER_DST_BIT |
        VK_IMAGE_USAGE_SAMPLED_BIT;

    // 纹理最终由 fragment shader 采样，所以用 GPU 友好的 optimal tiling。
    VmaAllocationCreateInfo allocCI{};
    allocCI.usage = VMA_MEMORY_USAGE_AUTO;

    chk(vmaCreateImage(
        allocator,
        &imageCI,
        &allocCI,
        &textures[i].image,
        &textures[i].allocation,
        nullptr
    ));

    VkImageViewCreateInfo viewCI{};
    viewCI.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    viewCI.image = textures[i].image;
    viewCI.viewType = VK_IMAGE_VIEW_TYPE_2D;
    viewCI.format = VK_FORMAT_R8G8B8A8_UNORM;
    viewCI.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    viewCI.subresourceRange.levelCount = textures[i].mipLevels;
    viewCI.subresourceRange.layerCount = 1;

    chk(vkCreateImageView(device, &viewCI, nullptr, &textures[i].view));
}

void StudioAssets::upload_texture(uint32_t i, ktxTexture* ktxTex) {
    // CPU 不能直接写 optimal tiled image，先写 staging buffer，再复制到 GPU image。
    const ktx_uint8_t* textureData = ktxTexture_GetData(ktxTex);
    ktx_size_t textureSize = ktxTexture_GetDataSize(ktxTex);

    VkBuffer stagingBuffer = VK_NULL_HANDLE;
    VmaAllocation stagingAllocation = VK_NULL_HANDLE;
    VmaAllocationInfo stagingInfo{};

    VkBufferCreateInfo bufferCI{};
    bufferCI.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bufferCI.size = textureSize;
    bufferCI.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;

    VmaAllocationCreateInfo allocCI{};
    allocCI.flags =
        VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
        VMA_ALLOCATION_CREATE_MAPPED_BIT;
    allocCI.usage = VMA_MEMORY_USAGE_AUTO;

    chk(vmaCreateBuffer(
        allocator,
        &bufferCI,
        &allocCI,
        &stagingBuffer,
        &stagingAllocation,
        &stagingInfo
    ));
    std::memcpy(stagingInfo.pMappedData, textureData, textureSize);

    immediate_submit([&](VkCommandBuffer cb) {
        // 第一次使用 image 前，从 UNDEFINED 转成 TRANSFER_DST，允许 copy 写入。
        VkImageMemoryBarrier2 toTransfer{};
        toTransfer.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
        toTransfer.dstStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
        toTransfer.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        toTransfer.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        toTransfer.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        toTransfer.image = textures[i].image;
        toTransfer.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        toTransfer.subresourceRange.levelCount = textures[i].mipLevels;
        toTransfer.subresourceRange.layerCount = 1;

        VkDependencyInfo toTransferDep{};
        toTransferDep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
        toTransferDep.imageMemoryBarrierCount = 1;
        toTransferDep.pImageMemoryBarriers = &toTransfer;
        vkCmdPipelineBarrier2(cb, &toTransferDep);

        VkBufferImageCopy copy{};
        copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        copy.imageSubresource.mipLevel = 0;
        copy.imageSubresource.layerCount = 1;
        copy.imageExtent = {textures[i].width, textures[i].height, 1};
        vkCmdCopyBufferToImage(
            cb,
            stagingBuffer,
            textures[i].image,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            1,
            &copy
        );

        // 上传完成后转成 shader read-only，fragment shader 才能安全采样。
        VkImageMemoryBarrier2 toShader{};
        toShader.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
        toShader.srcStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
        toShader.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        toShader.dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
        toShader.dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
        toShader.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        toShader.newLayout = VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL;
        toShader.image = textures[i].image;
        toShader.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        toShader.subresourceRange.levelCount = textures[i].mipLevels;
        toShader.subresourceRange.layerCount = 1;

        VkDependencyInfo toShaderDep{};
        toShaderDep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
        toShaderDep.imageMemoryBarrierCount = 1;
        toShaderDep.pImageMemoryBarriers = &toShader;
        vkCmdPipelineBarrier2(cb, &toShaderDep);
    });

    vmaDestroyBuffer(allocator, stagingBuffer, stagingAllocation);
}

void StudioAssets::create_texture_sampler(Texture& target, uint32_t mipLevels) {
    // sampler 描述“怎么采样”：过滤、寻址、mipmap、各向异性。
    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties(physicalDevice, &props);

    VkSamplerCreateInfo samplerCI{};
    samplerCI.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    samplerCI.magFilter = VK_FILTER_LINEAR;
    samplerCI.minFilter = VK_FILTER_LINEAR;
    samplerCI.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
    samplerCI.addressModeU = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    samplerCI.addressModeV = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    samplerCI.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
    samplerCI.anisotropyEnable = VK_TRUE;
    samplerCI.maxAnisotropy = std::min(16.0f, props.limits.maxSamplerAnisotropy);
    samplerCI.minLod = 0.0f;
    samplerCI.maxLod = static_cast<float>(mipLevels);

    chk(vkCreateSampler(device, &samplerCI, nullptr, &target.sampler));
}

void StudioAssets::create_rgba_texture(
    Texture& texture,
    unsigned width, unsigned height, VkFormat format, const void* pixels, size_t bytes
) {
    texture.width = width;
    texture.height = height;
    texture.mipLevels = static_cast<uint32_t>(std::floor(
        std::log2(static_cast<double>(std::max(texture.width, texture.height)))
    )) + 1u;

    VkImageCreateInfo imageCI{};
    imageCI.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    imageCI.imageType = VK_IMAGE_TYPE_2D;
    imageCI.format = format;
    imageCI.extent = {texture.width, texture.height, 1};
    imageCI.mipLevels = texture.mipLevels;
    imageCI.arrayLayers = 1;
    imageCI.samples = VK_SAMPLE_COUNT_1_BIT;
    imageCI.tiling = VK_IMAGE_TILING_OPTIMAL;
    imageCI.usage =
        VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
        VK_IMAGE_USAGE_TRANSFER_DST_BIT |
        VK_IMAGE_USAGE_SAMPLED_BIT;

    VmaAllocationCreateInfo imageAllocationCI{};
    imageAllocationCI.usage = VMA_MEMORY_USAGE_AUTO;
    chk(vmaCreateImage(
        allocator,
        &imageCI,
        &imageAllocationCI,
        &texture.image,
        &texture.allocation,
        nullptr
    ));

    VkImageViewCreateInfo viewCI{};
    viewCI.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    viewCI.image = texture.image;
    viewCI.viewType = VK_IMAGE_VIEW_TYPE_2D;
    viewCI.format = imageCI.format;
    viewCI.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    viewCI.subresourceRange.levelCount = texture.mipLevels;
    viewCI.subresourceRange.layerCount = 1;
    chk(vkCreateImageView(device, &viewCI, nullptr, &texture.view));

    VkBuffer staging = VK_NULL_HANDLE;
    VmaAllocation stagingAllocation = VK_NULL_HANDLE;
    VmaAllocationInfo stagingInfo{};
    VkBufferCreateInfo bufferCI{};
    bufferCI.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bufferCI.size = bytes;
    bufferCI.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    VmaAllocationCreateInfo bufferAllocationCI{};
    bufferAllocationCI.flags =
        VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT |
        VMA_ALLOCATION_CREATE_MAPPED_BIT;
    bufferAllocationCI.usage = VMA_MEMORY_USAGE_AUTO;
    chk(vmaCreateBuffer(
        allocator,
        &bufferCI,
        &bufferAllocationCI,
        &staging,
        &stagingAllocation,
        &stagingInfo
    ));
    std::memcpy(stagingInfo.pMappedData, pixels, bytes);

    chk(vmaFlushAllocation(allocator,stagingAllocation,0,VK_WHOLE_SIZE));
    immediate_submit([&](VkCommandBuffer cb) {
        VkImageMemoryBarrier2 toTransfer{};
        toTransfer.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
        toTransfer.dstStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
        toTransfer.dstAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        toTransfer.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        toTransfer.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        toTransfer.image = texture.image;
        toTransfer.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        toTransfer.subresourceRange.levelCount = texture.mipLevels;
        toTransfer.subresourceRange.layerCount = 1;
        VkDependencyInfo transferDependency{};
        transferDependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
        transferDependency.imageMemoryBarrierCount = 1;
        transferDependency.pImageMemoryBarriers = &toTransfer;
        vkCmdPipelineBarrier2(cb, &transferDependency);

        VkBufferImageCopy copy{};
        copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        copy.imageSubresource.layerCount = 1;
        copy.imageExtent = {texture.width, texture.height, 1};
        vkCmdCopyBufferToImage(
            cb,
            staging,
            texture.image,
            VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            1,
            &copy
        );

        int32_t mipWidth = static_cast<int32_t>(texture.width);
        int32_t mipHeight = static_cast<int32_t>(texture.height);
        for (uint32_t level = 1; level < texture.mipLevels; ++level) {
            VkImageMemoryBarrier2 toSrc{};
            toSrc.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
            toSrc.srcStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
            toSrc.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
            toSrc.dstStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
            toSrc.dstAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT;
            toSrc.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            toSrc.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            toSrc.image = texture.image;
            toSrc.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            toSrc.subresourceRange.baseMipLevel = level - 1u;
            toSrc.subresourceRange.levelCount = 1u;
            toSrc.subresourceRange.layerCount = 1u;
            VkDependencyInfo srcDep{};
            srcDep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
            srcDep.imageMemoryBarrierCount = 1;
            srcDep.pImageMemoryBarriers = &toSrc;
            vkCmdPipelineBarrier2(cb, &srcDep);

            const int32_t nextWidth = mipWidth > 1 ? mipWidth / 2 : 1;
            const int32_t nextHeight = mipHeight > 1 ? mipHeight / 2 : 1;
            VkImageBlit blit{};
            blit.srcOffsets[0] = {0, 0, 0};
            blit.srcOffsets[1] = {mipWidth, mipHeight, 1};
            blit.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            blit.srcSubresource.mipLevel = level - 1u;
            blit.srcSubresource.layerCount = 1u;
            blit.dstOffsets[0] = {0, 0, 0};
            blit.dstOffsets[1] = {nextWidth, nextHeight, 1};
            blit.dstSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            blit.dstSubresource.mipLevel = level;
            blit.dstSubresource.layerCount = 1u;
            vkCmdBlitImage(
                cb,
                texture.image,
                VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                texture.image,
                VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                1,
                &blit,
                VK_FILTER_LINEAR
            );

            VkImageMemoryBarrier2 prevToShader{};
            prevToShader.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
            prevToShader.srcStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
            prevToShader.srcAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT;
            prevToShader.dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
            prevToShader.dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
            prevToShader.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
            prevToShader.newLayout = VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL;
            prevToShader.image = texture.image;
            prevToShader.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
            prevToShader.subresourceRange.baseMipLevel = level - 1u;
            prevToShader.subresourceRange.levelCount = 1u;
            prevToShader.subresourceRange.layerCount = 1u;
            VkDependencyInfo prevDep{};
            prevDep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
            prevDep.imageMemoryBarrierCount = 1;
            prevDep.pImageMemoryBarriers = &prevToShader;
            vkCmdPipelineBarrier2(cb, &prevDep);

            mipWidth = nextWidth;
            mipHeight = nextHeight;
        }

        VkImageMemoryBarrier2 toShader{};
        toShader.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
        toShader.srcStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
        toShader.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
        toShader.dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
        toShader.dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
        toShader.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        toShader.newLayout = VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL;
        toShader.image = texture.image;
        toShader.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        toShader.subresourceRange.baseMipLevel = texture.mipLevels - 1u;
        toShader.subresourceRange.levelCount = 1u;
        toShader.subresourceRange.layerCount = 1u;
        VkDependencyInfo shaderDependency{};
        shaderDependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
        shaderDependency.imageMemoryBarrierCount = 1;
        shaderDependency.pImageMemoryBarriers = &toShader;
        vkCmdPipelineBarrier2(cb, &shaderDependency);
    });
    vmaDestroyBuffer(allocator, staging, stagingAllocation);
    create_texture_sampler(texture, texture.mipLevels);
}

void StudioAssets::discoverEnvironments() {
    hdriFiles.clear();
    std::error_code ec;
    for(const auto& entry:std::filesystem::directory_iterator("assets/hdri",ec))
        if(entry.is_regular_file() && entry.path().extension()==".hdr") {
            auto utf8=entry.path().filename().u8string(); hdriFiles.emplace_back(utf8.begin(),utf8.end());
        }
    std::sort(hdriFiles.begin(),hdriFiles.end());
}

bool StudioAssets::useEnvironment(const std::string& name) {
    if(name==activeHdri && !name.empty()) return true;
    if(name==attemptedHdri && !name.empty()) return false;
    attemptedHdri=name;
    const auto filename=std::filesystem::u8path(name);
    const auto path=std::filesystem::path("assets/hdri")/filename;
    if(filename.filename()!=filename || name.empty()) return false;
    int w,h,components;
    FILE* raw=nullptr;
    _wfopen_s(&raw,path.c_str(),L"rb");
    std::unique_ptr<FILE,decltype(&fclose)> file(raw,fclose);
    if (!file || !stbi_is_hdr_from_file(file.get())) {
        editorStatus="无法读取 HDR 全景："+name;
        return false;
    }
    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(physicalDevice,&properties);
    if(!stbi_info_from_file(file.get(),&w,&h,&components) || w<=0 || h<=0 ||
       unsigned(std::max(w,h))>properties.limits.maxImageDimension2D) {
        editorStatus="Unsupported panorama dimensions: "+name;
        return false;
    }
    float* pixels=stbi_loadf_from_file(file.get(),&w,&h,&components,4);
    if(!pixels) { editorStatus="Invalid HDR panorama: "+name; return false; }
    unsigned slot=unsigned(textures.size()-1);
    chk(vkDeviceWaitIdle(device));
    Texture replacement{};
    std::vector<uint32_t> half(size_t(w)*h*2);
    for(size_t i=0;i<half.size();++i)
        half[i]=glm::packHalf2x16(glm::clamp(glm::vec2(pixels[2*i],pixels[2*i+1]),0.f,65504.f));
    stbi_image_free(pixels);
    try {
        create_rgba_texture(replacement,w,h,VK_FORMAT_R16G16B16A16_SFLOAT,half.data(),half.size()*sizeof(uint32_t));
    } catch(const std::exception& error) {
        release_texture(replacement); editorStatus=error.what(); return false;
    }
    std::swap(replacement,textures[slot]);
    const auto& t=textures[slot];
    VkDescriptorImageInfo info{t.sampler,t.view,VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    write.dstSet=textureSet; write.dstArrayElement=slot;
    write.descriptorCount=1; write.descriptorType=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo=&info;
    vkUpdateDescriptorSets(device,1,&write,0,nullptr);
    release_texture(replacement);
    activeHdri=name;
    return true;
}

void StudioAssets::load_textures() {
    discoverEnvironments();
    // The first three descriptors retain the learning project's fallback
    // textures. Character images follow them in the same runtime array.
    textureDescriptors.clear();
    textures.clear();
    textures.resize(3 + (characterLoaded ? characterAsset.images.size() : 0));

    for (uint32_t i = 0; i < 3; ++i) {
        ktxTexture* ktxTex = nullptr;
        std::string filename =
            "assets/suzanne" + std::to_string(i) + ".ktx";

        KTX_error_code ret = ktxTexture_CreateFromNamedFile(
            filename.c_str(),
            KTX_TEXTURE_CREATE_LOAD_IMAGE_DATA_BIT,
            &ktxTex
        );
        assert(ret == KTX_SUCCESS);

        create_texture_image(i, ktxTex);
        upload_texture(i, ktxTex);
        create_texture_sampler(textures[i], ktxTex->numLevels);

        ktxTexture_Destroy(ktxTex);
    }
    if (characterLoaded) {
        for (std::size_t imageIndex = 0;
             imageIndex < characterAsset.images.size();
             ++imageIndex) {
            const auto& image=characterAsset.images[imageIndex];
            create_rgba_texture(
                textures[3 + imageIndex],
                image.width,image.height,image.linear?VK_FORMAT_R8G8B8A8_UNORM:VK_FORMAT_R8G8B8A8_SRGB,image.rgba.data(),image.rgba.size()
            );
        }
    }
    for (const Texture& texture : textures) {
        VkDescriptorImageInfo info{};
        info.sampler = texture.sampler;
        info.imageView = texture.view;
        info.imageLayout = VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL;
        textureDescriptors.push_back(info);
    }
    textures.emplace_back();
    textureDescriptors.push_back(textureDescriptors.front());
}

void StudioAssets::create_texture_descriptors() {
    // descriptor set 是 CPU 告诉 shader：textures[] 这个数组里实际有哪些 image/sampler。
    VkDescriptorBindingFlags bindingFlags =
        VK_DESCRIPTOR_BINDING_VARIABLE_DESCRIPTOR_COUNT_BIT;

    VkDescriptorSetLayoutBindingFlagsCreateInfo flagsInfo{};
    flagsInfo.sType =
        VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO;
    flagsInfo.bindingCount = 1;
    flagsInfo.pBindingFlags = &bindingFlags;

    VkDescriptorSetLayoutBinding binding{};
    binding.binding = 0;
    binding.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    VkPhysicalDeviceProperties props{};
    vkGetPhysicalDeviceProperties(physicalDevice,&props);
    const auto& limits=props.limits;
    binding.descriptorCount=std::min({limits.maxPerStageDescriptorSamplers,limits.maxDescriptorSetSamplers,
        limits.maxPerStageDescriptorSampledImages,limits.maxDescriptorSetSampledImages,limits.maxPerStageResources-3})-3;
    if(textures.size()>binding.descriptorCount) throw std::runtime_error("角色贴图数量超出当前 GPU 上限");
    binding.stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT;

    VkDescriptorSetLayoutCreateInfo layoutCI{};
    layoutCI.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    layoutCI.pNext = &flagsInfo;
    layoutCI.bindingCount = 1;
    layoutCI.pBindings = &binding;

    chk(vkCreateDescriptorSetLayout(
        device,
        &layoutCI,
        nullptr,
        &textureSetLayout
    ));

    VkDescriptorPoolSize poolSize{};
    poolSize.type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    poolSize.descriptorCount = static_cast<uint32_t>(textures.size());

    VkDescriptorPoolCreateInfo poolCI{};
    poolCI.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    poolCI.maxSets = 1;
    poolCI.poolSizeCount = 1;
    poolCI.pPoolSizes = &poolSize;

    chk(vkCreateDescriptorPool(device, &poolCI, nullptr, &descriptorPool));

    uint32_t variableCount = static_cast<uint32_t>(textures.size());
    // 变量 descriptor count 对应 shader 里的运行时数组 textures[]。
    VkDescriptorSetVariableDescriptorCountAllocateInfo countInfo{};
    countInfo.sType =
        VK_STRUCTURE_TYPE_DESCRIPTOR_SET_VARIABLE_DESCRIPTOR_COUNT_ALLOCATE_INFO;
    countInfo.descriptorSetCount = 1;
    countInfo.pDescriptorCounts = &variableCount;

    VkDescriptorSetAllocateInfo allocInfo{};
    allocInfo.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    allocInfo.pNext = &countInfo;
    allocInfo.descriptorPool = descriptorPool;
    allocInfo.descriptorSetCount = 1;
    allocInfo.pSetLayouts = &textureSetLayout;

    chk(vkAllocateDescriptorSets(device, &allocInfo, &textureSet));

    VkWriteDescriptorSet write{};
    write.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
    write.dstSet = textureSet;
    write.dstBinding = 0;
    write.descriptorCount = static_cast<uint32_t>(textureDescriptors.size());
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.pImageInfo = textureDescriptors.data();

    vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
}

bool StudioAssets::load_lut(const std::string& name) {
    if(lutImage.view && (activeLut==name || failedLut==name)) return false;
    studio::ColorLut candidate;
    std::string error;
    bool valid=!name.empty() && studio::loadCube(std::filesystem::path("assets/luts")/std::filesystem::u8path(name),candidate,error);
    if(!valid) {
        failedLut=name;
        if(!name.empty()) editorStatus=error;
        if(lutImage.view) return false;
        candidate.size=2;
        for(int b=0;b<2;++b) for(int g=0;g<2;++g) for(int r=0;r<2;++r)
            candidate.colors.emplace_back(r,g,b,1);
    }
    GradedImage replacement{};
    VkBuffer staging{}; VmaAllocation memory{};
    try {
    VkImageCreateInfo image{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    image.imageType=VK_IMAGE_TYPE_3D; image.format=VK_FORMAT_R32G32B32A32_SFLOAT;
    image.extent={candidate.size,candidate.size,candidate.size};
    image.mipLevels=image.arrayLayers=1; image.samples=VK_SAMPLE_COUNT_1_BIT;
    image.usage=VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    VmaAllocationCreateInfo alloc{}; alloc.usage=VMA_MEMORY_USAGE_AUTO;
    chk(vmaCreateImage(allocator,&image,&alloc,&replacement.image,&replacement.allocation,nullptr));
    VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    view.image=replacement.image; view.viewType=VK_IMAGE_VIEW_TYPE_3D; view.format=image.format;
    view.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,1,0,1};
    chk(vkCreateImageView(device,&view,nullptr,&replacement.view));
    VmaAllocationInfo mapped{};
    VkBufferCreateInfo buffer{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    buffer.size=candidate.colors.size()*sizeof(glm::vec4); buffer.usage=VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
    alloc.flags=VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT|VMA_ALLOCATION_CREATE_MAPPED_BIT;
    chk(vmaCreateBuffer(allocator,&buffer,&alloc,&staging,&memory,&mapped));
    std::memcpy(mapped.pMappedData,candidate.colors.data(),buffer.size);
    chk(vmaFlushAllocation(allocator,memory,0,VK_WHOLE_SIZE));
    immediate_submit([&](VkCommandBuffer cb){
        VkImageMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
        barrier.image=replacement.image; barrier.subresourceRange=view.subresourceRange;
        barrier.dstStageMask=VK_PIPELINE_STAGE_2_COPY_BIT; barrier.dstAccessMask=VK_ACCESS_2_TRANSFER_WRITE_BIT;
        barrier.newLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
        VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO}; dep.imageMemoryBarrierCount=1; dep.pImageMemoryBarriers=&barrier;
        vkCmdPipelineBarrier2(cb,&dep);
        VkBufferImageCopy copy{};copy.imageExtent=image.extent;copy.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,1};
        vkCmdCopyBufferToImage(cb,staging,replacement.image,barrier.newLayout,1,&copy);
        barrier.oldLayout=barrier.newLayout;barrier.newLayout=VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL;
        barrier.srcStageMask=barrier.dstStageMask; barrier.srcAccessMask=barrier.dstAccessMask;
        barrier.dstStageMask=VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;barrier.dstAccessMask=VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
        vkCmdPipelineBarrier2(cb,&dep);
    });
    chk(vkDeviceWaitIdle(device));
    } catch(const std::exception& failure) {
        vmaDestroyBuffer(allocator,staging,memory);
        destroy_graded_image(replacement);
        if(!lutImage.view) throw;
        failedLut=name; editorStatus="LUT 切换失败："+std::string(failure.what());
        return false;
    }
    vmaDestroyBuffer(allocator,staging,memory); destroy_graded_image(lutImage);
    lutImage=replacement; candidate.colors.clear(); lutInfo=std::move(candidate);
    activeLut=valid?name:""; if(valid) failedLut.clear();
    return true;
}

void StudioAssets::release_texture(Texture& tex) {
    if(tex.view) vkDestroyImageView(device,tex.view,nullptr);
    if(tex.sampler) vkDestroySampler(device,tex.sampler,nullptr);
    if(tex.image) vmaDestroyImage(allocator,tex.image,tex.allocation);
    tex={};
}


void StudioAssets::destroy_character_resources() {
    if(materialTable.buffer)vmaDestroyBuffer(allocator,materialTable.buffer,materialTable.allocation);
    for(auto& p:palettes) if(p.buffer)vmaDestroyBuffer(allocator,p.buffer,p.allocation);
    vkDestroyDescriptorPool(device,descriptorPool,nullptr);
    vkDestroyDescriptorSetLayout(device,textureSetLayout,nullptr);
    for(auto& texture:textures) release_texture(texture);
    vmaDestroyBuffer(allocator,meshBuffer,meshAllocation);
}

void StudioAssets::destroy_assets() {
    destroy_character_resources();
    destroy_graded_image(lutImage);
    for(auto& buffer:shaderDataBuffers) vmaDestroyBuffer(allocator,buffer.buffer,buffer.allocation);
    vkDestroyDescriptorPool(device,framePool,nullptr);
    vkDestroyDescriptorSetLayout(device,frameSetLayout,nullptr);
}

void StudioAssets::sync_character() {
    auto current=characterAsset.sourcePath.filename().u8string();
    std::string currentName(current.begin(),current.end());
    auto& requested=shotState.character.characterAsset;
    if(requested==currentName) return;

    // Stage a complete replacement against the same device; the live bindings stay valid until commit.
    StudioAssets staged;
    staged.device=device; staged.physicalDevice=physicalDevice; staged.allocator=allocator;
    staged.queue=queue; staged.commandPool=commandPool;
    std::string error;
    try {
        if(!studio::loadCharacterAsset(std::filesystem::path("assets/character")/std::filesystem::u8path(requested),staged.characterAsset,error))
            throw std::runtime_error(error);
        staged.characterLoaded=true;
        staged.load_mesh(); staged.load_textures(); staged.create_texture_descriptors();
        chk(vkDeviceWaitIdle(device));
    } catch(const std::exception& failure) {
        staged.destroy_character_resources();
        editorStatus="角色切换失败："+std::string(failure.what());
        requested=currentName;
        return;
    }
    swap_character_resources(staged);
    staged.destroy_character_resources();
    activeHdri.clear(); attemptedHdri.clear();
    pendingAnimationSteps=0; animationRemainder=0;
    if(shotState.character.snapshot.rig!=characterAsset.rigId) resetPhysics();
    editorStatus="已切换角色："+requested;
}

void StudioAssets::swap_character_resources(StudioAssets& staged) {
    std::swap(characterAsset,staged.characterAsset);
    std::swap(characterLoaded,staged.characterLoaded);
    std::swap(meshBuffer,staged.meshBuffer);
    std::swap(meshAllocation,staged.meshAllocation);
    std::swap(vertexBytes,staged.vertexBytes);
    std::swap(indexBytes,staged.indexBytes);
    std::swap(indexCount,staged.indexCount);
    std::swap(characterMeshSpan,staged.characterMeshSpan);
    std::swap(characterOpaqueSpan,staged.characterOpaqueSpan);
    std::swap(characterBlendSpan,staged.characterBlendSpan);
    std::swap(cycloramaMeshSpan,staged.cycloramaMeshSpan);
    std::swap(platformMeshSpan,staged.platformMeshSpan);
    std::swap(practicalMeshSpan,staged.practicalMeshSpan);
    std::swap(skySpan,staged.skySpan);
    std::swap(textures,staged.textures);
    std::swap(textureDescriptors,staged.textureDescriptors);
    std::swap(textureSet,staged.textureSet);
    std::swap(textureSetLayout,staged.textureSetLayout);
    std::swap(descriptorPool,staged.descriptorPool);
    std::swap(shaderData.irisUvBounds,staged.shaderData.irisUvBounds);
    std::swap(palettes,staged.palettes);
    std::swap(materialTable,staged.materialTable);
    if(framePool) bind_character_tables(); // Only the live renderer owns frame descriptors.
    std::swap(shaderData.morphAddress,staged.shaderData.morphAddress);
    std::swap(activeHdri,staged.activeHdri);
    attemptedHdri.clear();
}

// Prepare each changed resource without disturbing the bindings used by the live shot.
// The panorama is the last fallible operation when reusing the current character texture set.
bool StudioAssets::apply_import(studio::ShotState candidate) {
    StudioAssets staged;
    staged.device=device; staged.physicalDevice=physicalDevice; staged.allocator=allocator;
    staged.queue=queue; staged.commandPool=commandPool;
    staged.splatSetLayout=splatSetLayout;
    staged.shaderDataBuffers=shaderDataBuffers;
    staged.shotState=candidate;
    bool replaceCharacter=candidate.character.characterAsset!=shotState.character.characterAsset;
    bool replaceSplats=candidate.backdrop.mode==studio::BackgroundMode::GaussianSplat3D &&
                       splatScene.file!=candidate.backdrop.splatFile;
    bool replaceLut=candidate.postProcess.lutName!=activeLut;
    auto release=[&] {
        staged.destroy_character_resources();
        staged.release_splats(staged.splatScene);
        staged.destroy_graded_image(staged.lutImage);
    };
    try {
        if(replaceLut) {
            staged.load_lut(candidate.postProcess.lutName);
            if(staged.activeLut!=candidate.postProcess.lutName) throw std::runtime_error(staged.editorStatus);
        }
        if(replaceSplats) {
            staged.sync_splats();
            if(staged.splatScene.file!=candidate.backdrop.splatFile) throw std::runtime_error(staged.editorStatus);
        }
        if(replaceCharacter) {
            staged.sync_character();
            if(!staged.characterLoaded) throw std::runtime_error(staged.editorStatus);
        }
        chk(vkDeviceWaitIdle(device));
        auto& owner=replaceCharacter?staged:*this;
        if(candidate.backdrop.mode!=studio::BackgroundMode::StudioCyclorama &&
           !owner.useEnvironment(candidate.backdrop.hdriFile)) throw std::runtime_error(owner.editorStatus);
    } catch(...) {
        release();
        throw;
    }
    if(replaceCharacter) swap_character_resources(staged);
    if(replaceSplats) {std::swap(splatScene,staged.splatScene);visibleSplats=0;}
    if(replaceLut) {
        std::swap(lutImage,staged.lutImage);std::swap(lutInfo,staged.lutInfo);
        activeLut.swap(staged.activeLut);failedLut.clear();
    }
    lastEnvironmentMode=candidate.backdrop.mode;
    shotState=std::move(candidate);
    release();
    return replaceLut;
}
