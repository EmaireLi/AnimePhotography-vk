#include "app/render_pipeline.h"
#include "studio/png_writer.h"
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/packing.hpp>
#include <algorithm>
#include <cmath>
#include <iostream>

namespace {
void probeBarrier(VkCommandBuffer cb){
    VkMemoryBarrier2 memory{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
    memory.srcStageMask=memory.dstStageMask=VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    memory.srcAccessMask=memory.dstAccessMask=VK_ACCESS_2_MEMORY_READ_BIT|VK_ACCESS_2_MEMORY_WRITE_BIT;
    VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    dep.memoryBarrierCount=1;dep.pMemoryBarriers=&memory;
    vkCmdPipelineBarrier2(cb,&dep);
}
struct ProbeParams {float rotation,exposure;unsigned mip,source;};
}
void RenderPipeline::create_probe(){
    auto cube=[&](ProbeCube& target,unsigned levels){
        VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
        ci.imageType=VK_IMAGE_TYPE_2D;ci.flags=VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
        ci.extent={128,128,1};ci.arrayLayers=6;ci.mipLevels=levels;ci.samples=VK_SAMPLE_COUNT_1_BIT;
        ci.format=hdrColorFormat;ci.tiling=VK_IMAGE_TILING_OPTIMAL;
        ci.usage=VK_IMAGE_USAGE_STORAGE_BIT|VK_IMAGE_USAGE_SAMPLED_BIT|VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT|VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        VmaAllocationCreateInfo alloc{};alloc.usage=VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
        chk(vmaCreateImage(allocator,&ci,&alloc,&target.image.image,&target.image.allocation,nullptr));
        auto view=[&](VkImageViewType type,unsigned mip,unsigned count,unsigned layer,unsigned layers,VkImageView& out){
            VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
            vi.image=target.image.image;vi.viewType=type;vi.format=hdrColorFormat;
            vi.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,mip,count,layer,layers};
            chk(vkCreateImageView(device,&vi,nullptr,&out));
        };
        view(VK_IMAGE_VIEW_TYPE_CUBE,0,levels,0,6,target.image.view);
        for(unsigned i=0;i<levels;++i)view(VK_IMAGE_VIEW_TYPE_2D_ARRAY,i,1,0,6,target.mipViews[i]);
        if(levels==1)for(unsigned i=0;i<6;++i)view(VK_IMAGE_VIEW_TYPE_2D,0,1,i,1,target.faces[i]);
        immediate_submit([&](VkCommandBuffer cb){
            VkImageMemoryBarrier2 barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
            barrier.dstStageMask=VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
            barrier.dstAccessMask=VK_ACCESS_2_MEMORY_READ_BIT|VK_ACCESS_2_MEMORY_WRITE_BIT;
            barrier.oldLayout=VK_IMAGE_LAYOUT_UNDEFINED;barrier.newLayout=VK_IMAGE_LAYOUT_GENERAL;
            barrier.image=target.image.image;barrier.subresourceRange={VK_IMAGE_ASPECT_COLOR_BIT,0,levels,0,6};
            VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};dep.imageMemoryBarrierCount=1;dep.pImageMemoryBarriers=&barrier;
            vkCmdPipelineBarrier2(cb,&dep);
        });
    };
    cube(probeRaw,1);cube(probeGloss,5);
    VkSamplerCreateInfo sampler{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    sampler.minFilter=sampler.magFilter=VK_FILTER_LINEAR;sampler.mipmapMode=VK_SAMPLER_MIPMAP_MODE_LINEAR;
    sampler.addressModeV=sampler.addressModeW=VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;sampler.maxLod=4;
    chk(vkCreateSampler(device,&sampler,nullptr,&probeSampler));
    probeSums=make_splat_buffer((9+9*768)*16,0,VMA_ALLOCATION_CREATE_MAPPED_BIT|VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT);
    VkDescriptorType types[]={VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,VK_DESCRIPTOR_TYPE_STORAGE_BUFFER};
    VkDescriptorSetLayoutBinding bindings[5]{};
    for(unsigned i=0;i<5;++i)bindings[i]={i,types[i],1,VK_SHADER_STAGE_COMPUTE_BIT,nullptr};
    VkDescriptorSetLayoutCreateInfo layout{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    layout.bindingCount=5;layout.pBindings=bindings;chk(vkCreateDescriptorSetLayout(device,&layout,nullptr,&probeBindings));
    VkPushConstantRange range{VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(ProbeParams)};
    VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pl.setLayoutCount=1;pl.pSetLayouts=&probeBindings;pl.pushConstantRangeCount=1;pl.pPushConstantRanges=&range;
    chk(vkCreatePipelineLayout(device,&pl,nullptr,&probeLayout));
    auto pipeline=[&](const char* name,VkPipeline& result){
        auto module=create_shader_module_from_spirv(name);
        VkComputePipelineCreateInfo ci{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};ci.layout=probeLayout;
        ci.stage={VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};ci.stage.stage=VK_SHADER_STAGE_COMPUTE_BIT;
        ci.stage.module=module;ci.stage.pName="main";chk(vkCreateComputePipelines(device,{},1,&ci,nullptr,&result));
        vkDestroyShaderModule(device,module,nullptr);
    };
    pipeline("probeConvert.spv",probeConvert);pipeline("probeProject.spv",probeProject);
    pipeline("probeReduce.spv",probeReduce);pipeline("probeFilter.spv",probeFilter);
    VkDescriptorPoolSize sizes[]={{types[0],10},{types[1],10},{types[4],5}};
    VkDescriptorPoolCreateInfo pool{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};pool.maxSets=5;pool.poolSizeCount=3;pool.pPoolSizes=sizes;
    chk(vkCreateDescriptorPool(device,&pool,nullptr,&probePool));
    for(unsigned i=0;i<5;++i){
        VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        ai.descriptorPool=probePool;ai.descriptorSetCount=1;ai.pSetLayouts=&probeBindings;
        chk(vkAllocateDescriptorSets(device,&ai,&probeSets[i]));
        VkDescriptorImageInfo imgs[]={{probeSampler,textures.front().view,VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL},
            {{},probeRaw.mipViews[0],VK_IMAGE_LAYOUT_GENERAL},{probeSampler,probeRaw.image.view,VK_IMAGE_LAYOUT_GENERAL},
            {{},probeGloss.mipViews[i],VK_IMAGE_LAYOUT_GENERAL}};
        VkDescriptorBufferInfo buf{probeSums.buffer,0,VK_WHOLE_SIZE};
        VkWriteDescriptorSet writes[5]{};
        for(unsigned j=0;j<5;++j){
            auto& w=writes[j];w.sType=VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;w.dstSet=probeSets[i];w.dstBinding=j;
            w.descriptorCount=1;w.descriptorType=types[j];if(j<4)w.pImageInfo=&imgs[j];else w.pBufferInfo=&buf;
        }
        vkUpdateDescriptorSets(device,5,writes,0,nullptr);
    }
    VkDescriptorImageInfo gloss{probeSampler,probeGloss.image.view,VK_IMAGE_LAYOUT_GENERAL};
    for(auto set:{shadowSet,exportShadowSet}){
        VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};write.dstSet=set;write.dstBinding=2;
        write.descriptorCount=1;write.descriptorType=types[0];write.pImageInfo=&gloss;vkUpdateDescriptorSets(device,1,&write,0,nullptr);
    }
}
void RenderPipeline::update_probe(){
    const auto& env=shotState.backdrop;const auto& actor=shotState.character;
    auto center=actor.position+glm::vec3(0,.16f+actor.scale*(1.05f-std::min(characterAsset.boundsMin.y,0.f)),0);
    bool studio=env.mode==studio::BackgroundMode::StudioCyclorama;
    bool splats=env.mode==studio::BackgroundMode::GaussianSplat3D && splatScene.count;
    auto& panorama=shaderData.environment.x>=0?textures.back():textures.front();
    shaderData.probeControl={studio?0.f:env.probeStrength*env.iblIntensity,env.probeShadowTint,0,0};
    if(!probeDirty && probeReady && priorProbe.mode==env.mode &&
        priorProbe.hdriRotationDegrees==env.hdriRotationDegrees && priorProbe.hdriExposureEv==env.hdriExposureEv &&
        (!splats || (priorProbe.splatScale==env.splatScale && priorProbe.splatPosition==env.splatPosition &&
          priorProbe.splatRotationDegrees==env.splatRotationDegrees && priorProbe.splatScaleBias==env.splatScaleBias &&
          priorProbe.splatExposureEv==env.splatExposureEv && priorProbe.splatOpacityScale==env.splatOpacityScale)) && glm::distance(center,probeCenter)<=.05f &&
        probePanorama==panorama.image && probeSource==(splats?splatScene.source.buffer:VK_NULL_HANDLE))return;
    auto start=SDL_GetTicksNS();chk(vkDeviceWaitIdle(device));
    ProbeParams params{shaderData.environment.y,shaderData.environment.z,0,studio?2u:shaderData.environment.x>=0?1u:0u};
    VkDescriptorImageInfo img{probeSampler,panorama.view,VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};w.dstSet=probeSets[0];w.descriptorCount=1;
    w.descriptorType=VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;w.pImageInfo=&img;vkUpdateDescriptorSets(device,1,&w,0,nullptr);
    auto dispatch=[&](VkCommandBuffer cb,VkPipeline pass,unsigned x,unsigned y,unsigned z){
        vkCmdBindPipeline(cb,VK_PIPELINE_BIND_POINT_COMPUTE,pass);
        vkCmdBindDescriptorSets(cb,VK_PIPELINE_BIND_POINT_COMPUTE,probeLayout,0,1,&probeSets[params.mip],0,nullptr);
        vkCmdPushConstants(cb,probeLayout,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof(params),&params);
        vkCmdDispatch(cb,x,y,z);probeBarrier(cb);
    };
    immediate_submit([&](VkCommandBuffer cb){probeBarrier(cb);dispatch(cb,probeConvert,16,16,6);});
    if(splats){
        const glm::vec3 directions[]={{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
        const glm::vec3 ups[]={{0,-1,0},{0,-1,0},{0,0,1},{0,0,-1},{0,-1,0},{0,-1,0}};
        ShaderData camera=shaderData;camera.eyeGround=glm::vec4(center,0);
        camera.renderExtent={128,128,128,128};
        camera.projection=glm::perspectiveRH_ZO(glm::radians(90.f),1.f,.25f,200.f);
        for(unsigned face=0;face<6;++face){
            camera.view=glm::lookAtRH(center,center+directions[face],ups[face]);
            auto& buf=splatScene.captureCamera;
            std::memcpy(buf.allocationInfo.pMappedData,&camera,sizeof(camera));
            chk(vmaFlushAllocation(allocator,buf.allocation,0,VK_WHOLE_SIZE));
            immediate_submit([&](VkCommandBuffer cb){
                probeBarrier(cb);prepare_splats(cb,{128,128},true,true);
                VkRenderingAttachmentInfo color{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};color.imageView=probeRaw.faces[face];
                color.imageLayout=VK_IMAGE_LAYOUT_GENERAL;color.loadOp=VK_ATTACHMENT_LOAD_OP_LOAD;color.storeOp=VK_ATTACHMENT_STORE_OP_STORE;
                VkRenderingInfo info{VK_STRUCTURE_TYPE_RENDERING_INFO};info.renderArea.extent={128,128};info.layerCount=1;
                info.colorAttachmentCount=1;info.pColorAttachments=&color;
                vkCmdBeginRendering(cb,&info);VkViewport vp{0,0,128,128,0,1};
                vkCmdSetViewport(cb,0,1,&vp);vkCmdSetScissor(cb,0,1,&info.renderArea);
                draw_splats(cb,probeDraw,true);vkCmdEndRendering(cb);probeBarrier(cb);
            });
        }
    }
    immediate_submit([&](VkCommandBuffer cb){
        probeBarrier(cb);dispatch(cb,probeProject,4,6,9);dispatch(cb,probeReduce,9,1,1);
        for(params.mip=0;params.mip<5;++params.mip)dispatch(cb,probeFilter,16>>params.mip,16>>params.mip,6);
    });
    chk(vmaInvalidateAllocation(allocator,probeSums.allocation,0,VK_WHOLE_SIZE));
    std::memcpy(shaderData.probeSH,probeSums.allocationInfo.pMappedData,sizeof(shaderData.probeSH));
    probeMean=glm::vec3(shaderData.probeSH[0])*(.282094792f/3.14159265f);
    if(studio){
        const glm::vec3 target(.25f,.5f,1.f);
        float worst=0;
        for(int i=0;i<9;++i){
            glm::vec3 err=i?glm::abs(glm::vec3(shaderData.probeSH[i])):glm::abs(probeMean-target);
            worst+=std::max({err.x/target.x,err.y/target.y,err.z/target.z});
        }
        std::cout<<"Constant SH relative error bound="<<worst<<"\n";
        for(int x=-1;x<=1;++x)for(int y=-1;y<=1;++y)for(int z=-1;z<=1;++z){
            if(!(x||y||z))continue;
            auto n=glm::normalize(glm::vec3(x,y,z));
            float basis[]={.282094792f,.488602512f*n.y,.488602512f*n.z,.488602512f*n.x,1.09254843f*n.x*n.y,
                1.09254843f*n.y*n.z,.315391565f*(3*n.z*n.z-1),1.09254843f*n.x*n.z,.546274215f*(n.x*n.x-n.y*n.y)};
            glm::vec3 E{};
            for(int i=0;i<9;++i)E+=basis[i]*glm::vec3(shaderData.probeSH[i]);
            auto relative=glm::abs(E/(3.14159265f*target)-1.f);
            worst=std::max({worst,relative.x,relative.y,relative.z});
        }
        if(worst>=.01f)throw std::runtime_error("Constant radiance SH projection mismatch");
    }
    probeReady=true;probeDirty=false;probeCenter=center;priorProbe=env;
    probePanorama=panorama.image;probeSource=splats?splatScene.source.buffer:VK_NULL_HANDLE;
    probeMs=double(SDL_GetTicksNS()-start)*1e-6;
    std::cout<<"Probe source="<<(studio?"studio":splats?"3DGS":"HDRI")<<" bake_ms="<<probeMs
             <<" mean="<<probeMean.x<<","<<probeMean.y<<","<<probeMean.z<<"\n";
}
void RenderPipeline::destroy_probe(){
    for(auto pass:{probeDraw,probeConvert,probeProject,probeReduce,probeFilter})vkDestroyPipeline(device,pass,nullptr);
    vkDestroyPipelineLayout(device,probeLayout,nullptr);vkDestroyDescriptorPool(device,probePool,nullptr);
    vkDestroyDescriptorSetLayout(device,probeBindings,nullptr);vkDestroySampler(device,probeSampler,nullptr);
    vmaDestroyBuffer(allocator,probeSums.buffer,probeSums.allocation);
    for(auto* cube:{&probeRaw,&probeGloss}){
        for(auto view:cube->faces)vkDestroyImageView(device,view,nullptr);
        for(auto view:cube->mipViews)vkDestroyImageView(device,view,nullptr);
        destroy_graded_image(cube->image);
    }
}
void RenderPipeline::dump_probe(const std::filesystem::path& path){
    auto buf=make_splat_buffer(6*128*128*8,VK_BUFFER_USAGE_TRANSFER_DST_BIT,VMA_ALLOCATION_CREATE_MAPPED_BIT|VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT);
    immediate_submit([&](VkCommandBuffer cb){
        probeBarrier(cb);VkBufferImageCopy region{};region.imageSubresource={VK_IMAGE_ASPECT_COLOR_BIT,0,0,6};
        region.imageExtent={128,128,1};vkCmdCopyImageToBuffer(cb,probeRaw.image.image,VK_IMAGE_LAYOUT_GENERAL,buf.buffer,1,&region);probeBarrier(cb);
    });
    chk(vmaInvalidateAllocation(allocator,buf.allocation,0,VK_WHOLE_SIZE));
    auto* src=static_cast<const uint16_t*>(buf.allocationInfo.pMappedData);
    std::vector<uint8_t> pixels(6*128*128*4,255);
    for(int i=0;i<6;++i)for(int y=0;y<128;++y)for(int x=0;x<128;++x)for(int c=0;c<3;++c){
        float v=glm::unpackHalf1x16(src[((i*128+y)*128+x)*4+c]);v=std::max(0.f,v);v=v/(1+v);
        pixels[((i/3*128+y)*384+i%3*128+x)*4+c]=uint8_t(std::lround(255*(v<=.0031308f?12.92f*v:1.055f*std::pow(v,1/2.4f)-.055f)));
    }
    vmaDestroyBuffer(allocator,buf.buffer,buf.allocation);
    std::string error;if(!studio::writeRgbaPng(path,384,256,pixels,error))throw std::runtime_error(error);
}
