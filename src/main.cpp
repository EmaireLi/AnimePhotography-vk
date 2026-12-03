#include "app/studio_app.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>
#include <iomanip>
#include <string>
#include <string_view>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>
#endif

namespace {

std::filesystem::path utf8ToPath(std::string_view sv) {
    return std::filesystem::path(
        std::u8string_view(reinterpret_cast<const char8_t*>(sv.data()), sv.size())
    );
}

} // namespace

bool StudioApp::parse_cli_options(int argc, char** argv, std::string& error) {
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if(arg=="--dump-probe" && i+1<argc) cliOptions.probePath=std::filesystem::absolute(utf8ToPath(argv[++i]));
        else if (arg == "--benchmark") cliOptions.benchmark=true;
        else if(arg=="--benchmark-tools"){cliOptions.benchmark=true;peakingEnabled=bonePoints=true;gizmoMode=1;}
        else if(arg=="--export-clip" || arg=="--clip-preset" || arg=="--clip-seconds" || arg=="--clip-fps" || arg=="--clip-short-edge") {
            if(++i>=argc) {error="Missing value for "+arg;return false;}
            std::string value=argv[i];
            if(arg=="--export-clip") {cliOptions.clipExport=true;clipPath=std::filesystem::absolute(utf8ToPath(value));}
            else if(arg=="--clip-preset") {
                auto it=std::find(studio::motionNames.begin(),studio::motionNames.end(),value);
                if(it==studio::motionNames.end()){error="Unknown camera motion: "+value;return false;}
                clipPreset=int(it-studio::motionNames.begin());
            } else if(arg=="--clip-seconds") {
                clipSeconds=std::stof(value);
                if(!(clipSeconds>=2 && clipSeconds<=6)){error="Clip duration must be 2-6 seconds";return false;}
            } else if(arg=="--clip-fps") {
                clipFps=std::stoi(value);
                if(clipFps!=24 && clipFps!=30 && clipFps!=60){error="Clip FPS must be 24, 30 or 60";return false;}
            } else {
                int edge=std::stoi(value);
                if(edge<2 || edge>8192){error="Invalid clip short edge";return false;}
                clipShortEdge=unsigned(edge);
            }
        }
        else if(arg=="--validate-v35"){cliOptions.validateV35=true;cliOptions.benchmark=true;}
        else if(arg=="--validate-aa"){cliOptions.validateAA=true;cliOptions.benchmark=true;}
        else if(arg=="--validate-splats")cliOptions.validateSplats=true;
        else if(arg=="--benchmark-motion"){cliOptions.benchmark=true;cliOptions.benchmarkMotion=true;}
        else if (arg == "--gpu") {
            if (i + 1 >= argc) {
                error = "Missing value after --gpu";
                return false;
            }
            cliOptions.gpuIndex = std::stoi(argv[++i]);
        } else if (arg == "--shot") {
            if (i + 1 >= argc) {
                error = "Missing value after --shot";
                return false;
            }
            cliOptions.shotPath = utf8ToPath(argv[++i]);
        } else if (arg == "--export") {
            if (i + 1 >= argc) {
                error = "Missing value after --export";
                return false;
            }
            cliOptions.exportPath = utf8ToPath(argv[++i]);
        } else if (arg == "--capture-ui") {
            if (i + 1 >= argc) {
                error = "Missing value after --capture-ui";
                return false;
            }
            cliOptions.captureUiPath = std::filesystem::absolute(utf8ToPath(argv[++i]));
        } else if (arg == "--window-size") {
            if (i + 1 >= argc) {
                error = "Missing value after --window-size";
                return false;
            }
            const std::string val = argv[++i];
            const auto sep = val.find_first_of("xX");
            if (sep == std::string::npos || sep == 0 || sep + 1 >= val.size() ||
                val.find_first_of("xX", sep + 1) != std::string::npos) {
                error = "Invalid --window-size format (expected <W>x<H>): " + val;
                return false;
            }
            try {
                std::size_t idxW = 0;
                std::size_t idxH = 0;
                const std::string ws = val.substr(0, sep);
                const std::string hs = val.substr(sep + 1);
                const int w = std::stoi(ws, &idxW);
                const int h = std::stoi(hs, &idxH);
                if (idxW != ws.size() || idxH != hs.size() || w < 320 || w > 8192 || h < 240 || h > 8192) {
                    error = "Window size out of range [320..8192]x[240..8192]: " + val;
                    return false;
                }
                cliOptions.windowWidth = w;
                cliOptions.windowHeight = h;
            } catch (const std::exception&) {
                error = "Invalid --window-size value: " + val;
                return false;
            }
        } else if (arg == "--dpi-scale" || arg == "--ui-scale") {
            if (i + 1 >= argc) {
                error = "Missing value after " + arg;
                return false;
            }
            const std::string val = argv[++i];
            try {
                std::size_t idx = 0;
                const float s = std::stof(val, &idx);
                if (idx != val.size() || !std::isfinite(s) || s < 0.5f || s > 4.0f) {
                    error = "DPI scale must be in [0.5, 4.0]: " + val;
                    return false;
                }
                cliOptions.dpiScaleOverride = s;
            } catch (const std::exception&) {
                error = "Invalid " + arg + " value: " + val;
                return false;
            }
        } else if (arg == "--ui-tab") {
            if (i + 1 >= argc) {
                error = "Missing value after --ui-tab";
                return false;
            }
            const std::string val = argv[++i];
            if (val == "0" || val == "character" || val == "角色") cliOptions.uiTab = 0;
            else if (val == "1" || val == "camera" || val == "相机") cliOptions.uiTab = 1;
            else if (val == "2" || val == "lighting" || val == "布光") cliOptions.uiTab = 2;
            else if (val == "3" || val == "environment" || val == "环境") cliOptions.uiTab = 3;
            else if (val == "4" || val == "color" || val == "调色") cliOptions.uiTab = 4;
            else if (val == "5" || val == "export" || val == "导出") cliOptions.uiTab = 5;
            else {
                error = "Unknown --ui-tab: " + val;
                return false;
            }
        } else if (arg == "--ui-state") {
            if (i + 1 >= argc) {
                error = "Missing value after --ui-state";
                return false;
            }
            const std::string val = argv[++i];
            if (val == "default") cliOptions.uiState = UiCaptureState::Default;
            else if (val == "viewfinder") cliOptions.uiState = UiCaptureState::Viewfinder;
            else if (val == "film-empty") cliOptions.uiState = UiCaptureState::FilmEmpty;
            else if (val == "film-open") cliOptions.uiState = UiCaptureState::FilmOpen;
            else if (val == "film-collapsed") cliOptions.uiState = UiCaptureState::FilmCollapsed;
            else if (val == "rail-popover") cliOptions.uiState = UiCaptureState::RailPopover;
            else if (val == "gizmo") cliOptions.uiState = UiCaptureState::Gizmo;
            else if (val == "bones") cliOptions.uiState = UiCaptureState::Bones;
            else if (val == "ab-split") cliOptions.uiState = UiCaptureState::AbSplit;
            else if (val == "modal-clip") cliOptions.uiState = UiCaptureState::ModalClip;
            else if (val == "modal-error") cliOptions.uiState = UiCaptureState::ModalError;
            else if (val == "inline-error") cliOptions.uiState = UiCaptureState::InlineError;
            else if (val == "focus-nav") cliOptions.uiState = UiCaptureState::FocusNav;
            else {
                error = "Unknown --ui-state: " + val;
                return false;
            }
        } else if (arg == "--ui-frames") {
            if (i + 1 >= argc) {
                error = "Missing value after --ui-frames";
                return false;
            }
            const std::string val = argv[++i];
            try {
                std::size_t idx = 0;
                const int n = std::stoi(val, &idx);
                if (idx != val.size() || n < 1) {
                    error = "--ui-frames must be >= 1: " + val;
                    return false;
                }
                cliOptions.uiFrames = n;
            } catch (const std::exception&) {
                error = "Invalid --ui-frames value: " + val;
                return false;
            }
        } else if (arg == "--reduced-motion") {
            cliOptions.reducedMotion = true;
        } else if (!arg.empty() && arg[0] >= '0' && arg[0] <= '9') {
            cliOptions.gpuIndex = std::stoi(arg);
        } else {
            error = "Unknown argument: " + arg;
            return false;
        }
    }
    return true;
}

void StudioApp::run_main_loop() {
    // Input updates ShotState first; the editor and renderer then observe the
    // same state in the current frame.
    bool quit = false;

    std::vector<double> frameTimes;
    unsigned frames=0;
    auto previousTime=SDL_GetTicksNS();
    while (!quit) {
        auto now=SDL_GetTicksNS();
        if (!shotState.character.frozen) animationRemainder+=std::min(.1,double(now-previousTime)*1e-9)*60.;
        previousTime=now;
        if(cliOptions.benchmarkMotion)shotState.camera.position.x+=.001f*std::cos(frames*.04f);
        pendingAnimationSteps=unsigned(animationRemainder);
        animationRemainder-=pendingAnimationSteps;
        if(clip) {pendingAnimationSteps=0;animationRemainder=0;}
        auto beforeEdit=shotState;
        handle_events(quit);

        if (updateSwapchain) {
            recreate_swapchain();
            updateSwapchain = false;
        }

        if (focusRequested) {
            resolve_focus_from_depth(editorStatus);
            focusRequested = false;
        }

        if (!quit) {
            begin_editor_frame();
            track_edit(beforeEdit,dragAxis>=0 || ImGui::IsAnyItemActive() || ImGui::IsMouseDown(1) || ImGui::IsMouseDown(2));
            if(clipRequested) {
                clipRequested=false;
                for(unsigned i=1;i<=99999;++i) {
                    std::ostringstream name;name<<"clip_"<<std::setw(4)<<std::setfill('0')<<i;
                    auto base=std::filesystem::path("exports")/name.str();
                    auto mp4=base;mp4+=".mp4";
                    if(!std::filesystem::exists(base) && !std::filesystem::exists(mp4)) {
                        clipShortEdge=clipResolution==1?720:clipResolution==2?1080:0;
                        start_clip(mp4);break;
                    }
                }
            }
            if(clip) step_clip();
            if (exportRequested) {
                std::filesystem::path exportedPath;
                std::string error;
                if (export_photo(exportedPath, error)) {
                    editorStatus = "成片已保存："+exportedPath.string();
                    shutterTime=SDL_GetTicks(); refreshFilm=true;
                } else {
                    editorStatus = error;
                }
                exportRequested = false;
            }
            draw_frame();
            if(cliOptions.benchmark && ++frames>40) {
                frameTimes.push_back(double(SDL_GetTicksNS()-now)*1e-6);
                if(frameTimes.size()==180) {
                    std::sort(frameTimes.begin(),frameTimes.end());
                    double total=0; for(double ms:frameTimes) total+=ms;
                    std::cout<<"Preview "<<swapchainExtent.width<<"x"<<swapchainExtent.height
                        <<" gate="<<previewExtent.width<<"x"<<previewExtent.height<<" mean_ms="<<total/frameTimes.size()<<" median_ms="<<frameTimes[90]
                        <<" p95_ms="<<frameTimes[170]<<" FPS="<<180000/total<<"\n";
                    quit=true;
                }
            }

        }
    }
}

int StudioApp::run(int argc, char** argv) {
    std::string cliError;
    if (!parse_cli_options(argc, argv, cliError)) {
        std::cerr << cliError << "\n";
        return 2;
    }
    if (!cliOptions.shotPath.empty()) {
        std::string shotError;
        if (!studio::loadShot(cliOptions.shotPath, shotState, shotError)) {
            std::cerr << shotError << "\n";
            return 1;
        }
        editorStatus = "Loaded " + cliOptions.shotPath.string();
    }

    // 初始化顺序很关键：先有 instance/device，再有 surface/swapchain，再创建资源和 pipeline。
    if(!cliOptions.exportPath.empty()) cliOptions.exportPath=std::filesystem::absolute(cliOptions.exportPath);
    init_platform();
    if(auto base=SDL_GetBasePath()) std::filesystem::current_path(utf8ToPath(base));
    create_instance();
    create_debug_messenger();
    pick_physical_device();
    find_queue_family();
    create_logical_device();
    create_allocator();

    create_window_and_surface();
    create_swapchain();
    create_depth_resources();
    sampleCount=supported_samples(shotState.postProcess.msaaSamples);
    create_hdr_color_resources();
    create_shadow_resources();

    std::string assetError;
    auto& name=shotState.character.characterAsset;
    characterLoaded=studio::loadCharacterAsset(std::filesystem::path("assets/character")/utf8ToPath(name),characterAsset,assetError);
    if(!characterLoaded && name!="AvatarSample_1.vrm") {
        std::cerr<<assetError<<" — 使用默认角色\n";
        name="AvatarSample_1.vrm";
        characterLoaded=studio::loadCharacterAsset(std::filesystem::path("assets/character")/name,characterAsset,assetError);
    }
    load_mesh();
    create_shader_data_buffers();
    create_sync_objects();
    create_command_buffers();

    load_textures();
    create_texture_descriptors();
    create_shadow_descriptors();
    load_lut(shotState.postProcess.lutName);
    create_post_descriptors();

    create_shader_module();
    create_graphics_pipeline();
    create_shadow_pipeline();
    create_outline_pipeline();
    create_post_pipeline();
    create_probe();
    const std::pair<const char*,VkPipeline> graphics[]={
        {"scene",pipeline},{"cutout",cutoutPipeline},{"hair",hairPass},{"brow",browPass},
        {"blend",alphaBlendPipeline},{"splat decal",splatDecals},{"catcher",catcherPass},
        {"shadow",shadowPipeline},{"outline",outlinePipeline},{"reset outline",resetOutlineDepth},
        {"reset mesh",resetCharacterDepth},{"reset cutout",resetCutoutDepth},{"splat color",splatColor},
        {"splat core",splatCore},{"accumulate",accumPass},{"merge",mergePass},{"grade",postPipeline},{"aa",aaPipeline},
        {"bloom",bloomPrefilter},{"down",bloomDown},{"up",bloomUp},{"resolve",resolvePipeline},
        {"gtao",gtaoPass},{"blur",aoBlurPass},{"composite",aoCompositePass},{"probe draw",probeDraw}};
    for (const auto& [passName, handle] : graphics) if (!handle) throw std::runtime_error(std::string("Empty graphics pipeline: ") + passName);

    int exitCode = 0;
    if(cliOptions.clipExport) {
        if(start_clip(clipPath)) while(clip) step_clip();
        std::cout<<editorStatus<<"\n";
        if(clipFailed) exitCode=1;
    } else if (!cliOptions.exportPath.empty()) {
        std::string exportError;
        if (!export_photo_to(cliOptions.exportPath, exportError)) {
            std::cerr << exportError << "\n";
            exitCode = 1;
        } else {
            if(!cliOptions.probePath.empty())dump_probe(cliOptions.probePath);
            std::cout << "Exported " << cliOptions.exportPath.string() << "\n";
        }
    } else if (!cliOptions.captureUiPath.empty()) {
        init_editor();
        std::string captureError;
        if (!run_ui_capture(captureError)) {
            std::cerr << captureError << "\n";
            exitCode = 1;
        } else {
            std::cout << "Captured UI " << cliOptions.captureUiPath.string() << "\n";
        }
    } else {
        init_editor();
        if(cliOptions.validateV35){
            if(!validationLayersEnabled)throw std::runtime_error("Vulkan validation required");
            for(const char* model:{"AvatarSample_1.vrm","AvatarStress_v1.vrm","AvatarSample_v1.vrm","AvatarSample_1.vrm"}){
                shotState.character.characterAsset=model;
                for(int i=0;i<4;++i){begin_editor_frame();draw_frame();}
                if(characterAsset.sourcePath.filename()!=model)throw std::runtime_error("Character swap failed");
                std::cout<<"Live VRM "<<model<<" joints="<<characterAsset.joints.size()<<" materials="<<characterAsset.materials.size()<<"\n";
            }
            chk(vkDeviceWaitIdle(device));
            auto start=SDL_GetTicksNS();auto prior=probeMs;
            for(int i=0;i<64;++i){begin_editor_frame();draw_frame();}
            chk(vkDeviceWaitIdle(device));
            if(prior!=probeMs)throw std::runtime_error("Unexpected probe rebuild on cache hit");
            std::cout<<"Cached "<<previewExtent.width<<"x"<<previewExtent.height<<" mean_ms="<<(SDL_GetTicksNS()-start)*1.e-6/64<<"\n";
            probeDirty=true;begin_editor_frame();draw_frame();
        }else if(cliOptions.validateAA){
            if(!validationLayersEnabled) throw std::runtime_error("Vulkan validation required");
            for(int requested:{1,2,4,8,1}){
                shotState.postProcess.msaaSamples=requested;
                for(int i=0;i<4;++i){begin_editor_frame();draw_frame();}
                chk(vkDeviceWaitIdle(device));
                auto start=SDL_GetTicksNS();
                constexpr int measured=32;
                for(int i=0;i<measured;++i){begin_editor_frame();draw_frame();}
                chk(vkDeviceWaitIdle(device));
                auto ms=double(SDL_GetTicksNS()-start)*1e-6/measured;
                if(sampleCount!=supported_samples(requested)) throw std::runtime_error("Sample switch failed");
                std::cout<<"Preview "<<previewExtent.width<<"x"<<previewExtent.height<<" requested="<<requested
                         <<" actual="<<sampleCount<<" mean_ms="<<ms<<" depthResolve="<<depthResolve<<"\n";
            }
        }else if(cliOptions.validateSplats)validate_splat_preview();else run_main_loop();
    }
    if(clip) finish_clip(false);
    cleanup();
    if(validationLayersEnabled) std::cout<<"Vulkan validation errors: "<<validationErrors.load()<<"\n";
    return validationErrors.load()?1:exitCode;
}


#ifdef _WIN32
namespace {

std::vector<std::string> win32Utf8Args() {
    std::vector<std::string> out;
    int wargc = 0;
    LPWSTR* wargv = CommandLineToArgvW(GetCommandLineW(), &wargc);
    if (!wargv) {
        return out;
    }
    out.reserve(static_cast<std::size_t>(wargc));
    for (int i = 0; i < wargc; ++i) {
        const int len = WideCharToMultiByte(CP_UTF8, 0, wargv[i], -1, nullptr, 0, nullptr, nullptr);
        if (len > 0) {
            std::string s(static_cast<std::size_t>(len - 1), '\0');
            WideCharToMultiByte(CP_UTF8, 0, wargv[i], -1, s.data(), len, nullptr, nullptr);
            out.push_back(std::move(s));
        } else {
            out.emplace_back();
        }
    }
    LocalFree(wargv);
    return out;
}

} // namespace
#endif

int main(int argc,char** argv) {
    StudioApp app;
    try {
#ifdef _WIN32
        std::vector<std::string> utf8Args = win32Utf8Args();
        std::vector<char*> utf8Ptrs;
        if (!utf8Args.empty()) {
            utf8Ptrs.reserve(utf8Args.size());
            for (auto& s : utf8Args) {
                utf8Ptrs.push_back(s.data());
            }
            return app.run(static_cast<int>(utf8Ptrs.size()), utf8Ptrs.data());
        }
#endif
        return app.run(argc,argv);
    }
    catch(const std::exception& error) { std::cerr<<error.what()<<"\n"; return 1; }
}
