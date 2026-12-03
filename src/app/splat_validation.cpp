#include "app/studio_app.h"
#include <cmath>
#include <iostream>
#include <fstream>
#include <algorithm>

void StudioApp::validate_splat_preview() {
    if (!validationLayersEnabled)
        throw std::runtime_error("Validation layer unavailable");
    auto render = [&] {
        begin_editor_frame();
        if(peakingEnabled) showHistogram=true;
        draw_frame();
    };
    auto focus = [&](float u, float v) {
        auto photo = calculate_photo_viewport().viewport;
        focusClickPixels = {(photo.x + u * photo.width) * windowSize.x / swapchainExtent.width,
                            (photo.y + v * photo.height) * windowSize.y / swapchainExtent.height};
        std::string error;
        if (!resolve_focus_from_depth(error))
            throw std::runtime_error(error);
        return focusMarkerMeters;
    };
    for (int scene = 0; scene < 2; ++scene) {
        std::string error;
        auto shot =
            scene ? "assets/shots/10_splat_evening_terrace.json" : "assets/shots/09_splat_sakura_path.json";
        if (!studio::loadShot(shot, shotState, error))
            throw std::runtime_error(error);
        for (int samples : {1, 4, 2}) {
            shotState.postProcess.msaaSamples = samples;
            shotState.backdrop.splatDepthOcclusion = samples != 4;
            for (int i = 0; i < 3; ++i)
                render();
            if (!visibleSplats || visibleSplats > splatScene.count || int(sampleCount) != samples)
                throw std::runtime_error("Incorrect sample or visible count");
            verify_splat_order();
            focus(.16f, .82f);
            std::cout << "3DGS preview " << splatScene.file << " MSAA=" << samples
                      << " visible=" << visibleSplats << " focus_m=" << focusMarkerMeters
                      << " depthResolve=" << depthResolve << "\n";
        }
        if (scene == 0) {
            // Rotate the stone path upright to put a known opaque surface in front
            // of the torso. Sample the identical D32 pixel in all three modes.
            auto backup = shotState;
            shotState.backdrop.mode = studio::BackgroundMode::HdriEnvironment;
            render();
            float character = focus(.5f, .5f);
            shotState = backup;
            shotState.backdrop.splatRotationDegrees.x = 90;
            shotState.backdrop.splatPosition.z = 1.4f;
            render();
            float front = focus(.5f, .5f);
            shotState.backdrop.splatDepthOcclusion = false;
            render();
            float protectedDepth = focus(.5f, .5f);
            std::cout << "D32 character=" << character << " foreground=" << front
                      << " background_only=" << protectedDepth << "\n";
            if (front >= character - .6f || std::abs(protectedDepth - character) > .03f)
                throw std::runtime_error("D32 foreground or character protection failed");
            shotState = backup;
            render();
        }
        auto saved = splatScene.source.buffer;
        shotState.backdrop.splatFile = "__missing_validation_scene.ply";
        render();
        if (splatScene.source.buffer != saved || shotState.backdrop.splatFile != splatScene.file)
            throw std::runtime_error("Failed scene replacement lost active scene");
        auto path = std::filesystem::temp_directory_path() /
                    ("studio_splat_verify_" + std::to_string(SDL_GetTicksNS()) + ".png");
        if (!export_photo_to(path, error))
            throw std::runtime_error(error);
        if(scene==1){
            auto repeat=path;
            repeat.replace_extension(".repeat.png");
            peakingEnabled=splitEnabled=bonePoints=true; gizmoMode=1;
            render();
            if(!export_photo_to(repeat,error))throw std::runtime_error(error);
            std::ifstream first(path,std::ios::binary),second(repeat,std::ios::binary);
            std::array<char,65536> a{},b{};
            do {
                first.read(a.data(),a.size());second.read(b.data(),b.size());
                if(first.gcount()!=second.gcount() || !std::equal(a.begin(),a.begin()+first.gcount(),b.begin()))
                    throw std::runtime_error("Consecutive exports differ");
            }while(first.gcount());
            first.close();second.close();
            std::filesystem::remove(repeat);
            std::cout<<"Consecutive same-session terrace exports byte-identical\n";
        }
        std::filesystem::remove(path);
    }
    // Drive external import through the same main-thread entry used by SDL.
    auto checkImport=[&](auto path) {
        importError.clear();
        import_file(path);
        if(!importError.empty()) throw std::runtime_error(importError);
    };
    checkImport(std::filesystem::absolute("assets/hdri/03_softbox_gallery.hdr"));
    if(shotState.backdrop.mode!=studio::BackgroundMode::HdriEnvironment) throw std::runtime_error("HDR import mode");
    checkImport(std::filesystem::absolute("assets/splats/01_sakura_shrine_path.ply"));
    if(shotState.backdrop.mode!=studio::BackgroundMode::GaussianSplat3D) throw std::runtime_error("PLY import mode");
    checkImport(std::filesystem::absolute("assets/character/AvatarSample_1.vrm"));
    checkImport(std::filesystem::absolute("assets/luts/01_fuji_daylight_fresh.cube"));
    auto corrupt=std::filesystem::temp_directory_path()/("bad_"+std::to_string(SDL_GetTicksNS())+".ply");
    std::ofstream(corrupt)<<"invalid";
    auto prior=shotState;
    auto source=splatScene.source.buffer;
    import_file(corrupt);
    std::filesystem::remove(corrupt);
    if(importError.empty() || prior!=shotState || source!=splatScene.source.buffer ||
        std::filesystem::exists(std::filesystem::path("assets/splats")/corrupt.filename()))
        throw std::runtime_error("Invalid import changed scene or retained failed asset");
    importError.clear();
    auto invalidShot=std::filesystem::temp_directory_path()/("multi_"+std::to_string(SDL_GetTicksNS())+".json");
    auto changed=prior;
    changed.backdrop.splatFile="02_cafe_terrace_evening.ply";
    changed.backdrop.hdriFile="missing_panorama.hdr";
    std::string reason;
    if(!studio::saveShot(changed,invalidShot,reason)) throw std::runtime_error(reason);
    import_file(invalidShot);
    std::filesystem::remove(invalidShot);
    if(importError.empty() || prior!=shotState || source!=splatScene.source.buffer ||
       std::filesystem::exists(std::filesystem::path("shots")/invalidShot.filename()))
        throw std::runtime_error("Partial shot import replaced a live resource");
    importError.clear();
    auto external=std::filesystem::temp_directory_path()/("import_"+std::to_string(SDL_GetTicksNS())+".vrm");
    std::filesystem::copy_file("assets/character/AvatarSample_1.vrm",external);
    checkImport(external);
    std::filesystem::remove(external);
    auto cached=std::filesystem::path("assets/character")/external.filename();
    if(characterAsset.sourcePath.filename()!=cached.filename()) throw std::runtime_error("External VRM import failed");
    checkImport(std::filesystem::absolute("assets/character/AvatarSample_1.vrm"));
    std::filesystem::remove(cached);
    // Known optical-axis distance with six individually sub-threshold samples.
    auto fixture=std::filesystem::path("assets/splats")/("thin_wall_"+std::to_string(SDL_GetTicksNS())+".ply");
    struct RemoveFixture {
        std::filesystem::path path;
        ~RemoveFixture() { std::error_code ec; std::filesystem::remove(path,ec); }
    } cleanup{fixture};
    {
        std::ofstream ply(fixture);
        ply<<"ply\nformat ascii 1.0\nelement vertex 6\n";
        for(auto field:{"x","y","z","opacity","scale_0","scale_1","scale_2","rot_0","rot_1","rot_2","rot_3","f_dc_0","f_dc_1","f_dc_2"})
            ply<<"property float "<<field<<"\n";
        ply<<"end_header\n";
        for(int i=0;i<6;++i) ply<<"0 1 "<<(-3.f+(i-2.5f)*.002f)<<" -1.0986123 -.5 -.5 -4 1 0 0 0 1 1 1\n";
    }
    shotState={};
    shotState.camera.position={0,1,4}; shotState.camera.target={0,1,0};
    shotState.character.position.x=3;
    shotState.backdrop.mode=studio::BackgroundMode::GaussianSplat3D;
    shotState.backdrop.groundMode=0; shotState.backdrop.splatFile=fixture.filename().string();
    render();
    float measured=focus(.5f,.5f);
    std::cout<<"Thin wall: six alpha=.25, expected=7 m, measured="<<measured<<" m\n";
    if(std::abs(measured-7.f)>.025f) throw std::runtime_error("Thin wall depth failed");
    // Read the projected major axis of the first oversized Gaussian straight from GPU scratch.
    // Its physical radius in final-image pixels must survive the internal resolution change.
    auto wallShot=shotState;
    shotState.output={640,480};
    shotState.camera.focalLengthMm=180;
    shotState.backdrop.splatScaleBias=4;
    for(float scale:{1.f,1.5f,2.f}){
        shotState.output.exportSupersample=scale;
        ExportResources resources{};
        std::string error;
        std::vector<uint8_t> rgba;
        if(!prepare_export(resources,error,true) || !render_export_frame(resources,rgba,error))
            throw std::runtime_error(error);
        auto extent=resources.extent;
        destroy_export_resources(resources);
        auto result=make_splat_buffer(sizeof(glm::vec4),VK_BUFFER_USAGE_TRANSFER_DST_BIT,
            VMA_ALLOCATION_CREATE_MAPPED_BIT|VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT);
        immediate_submit([&](VkCommandBuffer cb){
            VkMemoryBarrier2 ready{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2};
            ready.srcStageMask=VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
            ready.srcAccessMask=VK_ACCESS_2_SHADER_WRITE_BIT;
            ready.dstStageMask=VK_PIPELINE_STAGE_2_TRANSFER_BIT;
            ready.dstAccessMask=VK_ACCESS_2_TRANSFER_READ_BIT;
            VkDependencyInfo dep{VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
            dep.memoryBarrierCount=1;dep.pMemoryBarriers=&ready;
            vkCmdPipelineBarrier2(cb,&dep);
            VkBufferCopy copy{sizeof(glm::vec4),0,sizeof(glm::vec4)};
            vkCmdCopyBuffer(cb,splatScene.frames[frameIndex].scratch.buffer,result.buffer,1,&copy);
            ready.srcStageMask=VK_PIPELINE_STAGE_2_TRANSFER_BIT;ready.srcAccessMask=VK_ACCESS_2_TRANSFER_WRITE_BIT;
            ready.dstStageMask=VK_PIPELINE_STAGE_2_HOST_BIT;ready.dstAccessMask=VK_ACCESS_2_HOST_READ_BIT;
            vkCmdPipelineBarrier2(cb,&dep);
        });
        chk(vmaInvalidateAllocation(allocator,result.allocation,0,VK_WHOLE_SIZE));
        auto axes=*static_cast<const glm::vec4*>(result.allocationInfo.pMappedData);
        vmaDestroyBuffer(allocator,result.buffer,result.allocation);
        float radius=glm::length(glm::vec2(axes)*glm::vec2(extent.width,extent.height)*.5f);
        std::cout<<"Gaussian radius SSAA="<<scale<<" internal_px="<<radius<<" logical_px="<<radius/scale<<"\n";
        if(std::abs(radius/scale-128.f)>.01f) throw std::runtime_error("Gaussian SSAA radius mismatch");
    }
    shotState=wallShot;
    shotState.backdrop.splatScale=.05f; shotState.backdrop.splatScaleBias=.25f;
    shotState.backdrop.splatPosition={0,.95f,-2.85f};
    render();
    float beside=focus(.5f+2.3f/previewExtent.width,.5f);
    std::cout<<"Neighbour focus="<<beside<<" m\n";
    if(std::abs(beside-7.f)>.03f) throw std::runtime_error("Neighbour focus failed");
    if(focus(.00001f,.00001f)!=50.f) throw std::runtime_error("Sky fallback failed");

    // Compare high-frequency energy on the foreground portrait at the measured wall focus.
    shotState.character.position={};
    shotState.camera.position={0,1.48f,2.5f};shotState.camera.target={0,1.48f,0};
    shotState.camera.focalLengthMm=85; shotState.camera.apertureFNumber=1;
    shotState.output={640,800}; shotState.postProcess.filmGrainIntensity=0;
    auto contrast=[&](float distance) {
        shotState.camera.focusDistanceMeters=distance;
        auto path=std::filesystem::temp_directory_path()/("studio_focus_"+std::to_string(SDL_GetTicksNS())+".png");
        RemoveFixture remove{path};
        std::string error;
        if(!export_photo_to(path,error)) throw std::runtime_error(error);
        std::ifstream file(path,std::ios::binary);
        std::vector<unsigned char> bytes(std::istreambuf_iterator<char>(file),{});
        int w,h,n;
        std::unique_ptr<unsigned char,decltype(&stbi_image_free)> rgb(
            stbi_load_from_memory(bytes.data(),int(bytes.size()),&w,&h,&n,3),stbi_image_free);
        if(!rgb) throw std::runtime_error("Cannot decode focus test image");
        double energy=0;
        for(int y=h/5;y<h*4/5;++y) for(int x=w/3;x<2*w/3;++x) {
            int k=(y*w+x)*3;
            for(int c=0;c<3;++c) {
                int delta=int(rgb.get()[k+c])-rgb.get()[k+3+c];
                energy+=double(delta*delta);
            }
        }
        return energy;
    };
    double portrait=contrast(2.4f), distant=contrast(measured);
    std::cout<<"Foreground edge energy at background focus / portrait focus: "<<distant/portrait<<"\n";
    if(!(distant<portrait*.9)) throw std::runtime_error("Background focus did not soften foreground");

    // Record alongside the visible editor, then cancel through its normal Esc handler.
    render();
    auto editorShot=shotState;
    auto output=std::filesystem::temp_directory_path()/("cancel_clip_"+std::to_string(SDL_GetTicksNS())+".mp4");
    clipShortEdge=240;clipFps=24;clipSeconds=2;clipPreset=2;
    if(!start_clip(output)) throw std::runtime_error(editorStatus);
    auto staging=clip->staging;
    for(int i=0;i<3;++i) {step_clip();render();}
    SDL_Event escape{};escape.type=SDL_EVENT_KEY_DOWN;escape.key.key=SDLK_ESCAPE;
    SDL_PushEvent(&escape);
    bool quit=false;handle_events(quit);step_clip();
    if(clip || quit || std::filesystem::exists(staging) || std::filesystem::exists(output) || shotState!=editorShot)
        throw std::runtime_error("Editor clip cancellation failed to restore shot or remove partial output");
    std::cout<<"Interactive clip cancelled; original shot and export directory verified\n";

}
