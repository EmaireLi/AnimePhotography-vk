#include "app/studio_ui.h"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace fs=std::filesystem;
namespace {
// Swap the entire shot, including spring tails, only while recording the offscreen frame.
struct ClipStateScope {
    studio::ShotState &live,&movie;
    unsigned& pending;
    unsigned saved;
    ClipStateScope(studio::ShotState& a,studio::ShotState& b,unsigned& steps)
        :live(a),movie(b),pending(steps),saved(steps) {std::swap(live,movie);pending=0;}
    ~ClipStateScope(){std::swap(live,movie);pending=saved;}
};

void open_encoder(const std::wstring& exe,const fs::path& output,studio::OutputState size,int fps,
                  HANDLE& process,HANDLE& writer) {
    SECURITY_ATTRIBUTES security{sizeof(SECURITY_ATTRIBUTES),nullptr,TRUE};
    HANDLE reader{};
    if(!CreatePipe(&reader,&writer,&security,0)) throw std::runtime_error("Cannot create FFmpeg input pipe");
    if(!SetHandleInformation(writer,HANDLE_FLAG_INHERIT,0)) {
        CloseHandle(reader);throw std::runtime_error("Cannot configure FFmpeg input pipe");
    }
    STARTUPINFOW startup{sizeof(startup)};
    startup.dwFlags=STARTF_USESTDHANDLES;startup.hStdInput=reader;
    startup.hStdError=GetStdHandle(STD_ERROR_HANDLE);startup.hStdOutput=startup.hStdError;
    std::wostringstream args;
    args<<L'"'<<exe<<L"\" -hide_banner -loglevel error -nostdin -f rawvideo -pixel_format rgba -video_size "
        <<size.width<<L'x'<<size.height<<L" -framerate "<<fps
        <<L" -i pipe:0 -an -c:v libx264 -pix_fmt yuv420p -crf 17 -movflags +faststart \""<<output.wstring()<<L'"';
    auto cmd=args.str();
    PROCESS_INFORMATION child{};
    bool ok=CreateProcessW(exe.c_str(),cmd.data(),nullptr,nullptr,TRUE,CREATE_NO_WINDOW,nullptr,nullptr,&startup,&child);
    CloseHandle(reader);
    if(!ok) throw std::runtime_error("Cannot start FFmpeg");
    CloseHandle(child.hThread);process=child.hProcess;
}

void write_pixels(HANDLE pipe,const std::vector<uint8_t>& pixels) {
    size_t offset=0;
    while(offset<pixels.size()) {
        DWORD written=0;
        if(!WriteFile(pipe,pixels.data()+offset,DWORD(std::min<size_t>(pixels.size()-offset,1u<<20)),&written,nullptr) || !written)
            throw std::runtime_error("FFmpeg stopped accepting RGBA frames");
        offset+=written;
    }
}
}

bool StudioUI::start_clip(const fs::path& target) {
    clip=std::make_unique<ClipJob>();clipFailed=false;cancelClip=false;
    try {
        clip->anchor=shotState;clip->state=shotState;
        clip->state.output=studio::clipSize(shotState.output,clipShortEdge);
        auto& c=clip->state.character;
        c.frozen=false;
        // Existing frozen tails seed the simulation; a missing snapshot triggers the normal deterministic warm-up.
        if(clipPreset==0) c.autoBlinkEnabled=false;
        clip->count=unsigned(std::lround(clipSeconds*clipFps));
        clip->output=fs::absolute(target);
        fs::create_directories(clip->output.parent_path());
        auto staging=clip->output.parent_path()/(L".clip-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(SDL_GetTicksNS()));
        if(!fs::create_directory(staging)) throw std::runtime_error("Cannot reserve temporary clip directory");
        clip->staging=staging;
        {
            ClipStateScope scope(shotState,clip->state,pendingAnimationSteps);
            std::string error;
            if(!prepare_export(clip->resources,error)) throw std::runtime_error(error);
        }
        wchar_t exe[32768];
        DWORD length=SearchPathW(nullptr,L"ffmpeg.exe",nullptr,DWORD(std::size(exe)),exe,nullptr);
        if(length && length<std::size(exe)) open_encoder(exe,staging/L"video.mp4",clip->state.output,clipFps,clip->process,clip->pipe);
        else {
            clip->sequence=true;clip->output.replace_extension();
            if(fs::exists(clip->output)) throw std::runtime_error("PNG sequence output already exists");
        }
        return true;
    } catch(const std::exception& e) {
        finish_clip(false);clipFailed=true;editorStatus=e.what();return false;
    }
}

void StudioUI::step_clip() {
    if(cancelClip){finish_clip(false);return;}
    try {
        auto& job=*clip;
        float t=float(job.frame)/(clipPreset==4?job.count:job.count-1);
        job.state.camera=studio::motionCamera(job.anchor.camera,studio::CameraMotion(clipPreset),t,trackClipFocus);
        if(clipPreset==0 && job.anchor.character.autoBlinkEnabled) {
            float seconds=(float(job.frame)/clipFps)-clipSeconds*.48f;
            float blink=std::exp(-seconds*seconds/.0023f);
            for(int eye:{5,6}) job.state.character.expressionWeights[eye]=
                std::max(job.anchor.character.expressionWeights[eye],blink);
        }
        std::string error;
        {
            ClipStateScope scope(shotState,job.state,pendingAnimationSteps);
            pendingAnimationSteps=job.frame?job.frame*60/clipFps-(job.frame-1)*60/clipFps:0;
            if(!render_export_frame(job.resources,job.pixels,error)) throw std::runtime_error(error);
        }
        if(job.sequence) {
            std::ostringstream name;name<<"frame_"<<std::setfill('0')<<std::setw(4)<<job.frame<<".png";
            if(!studio::writeRgbaPng(job.staging/name.str(),job.state.output.width,job.state.output.height,job.pixels,error))
                throw std::runtime_error(error);
        } else write_pixels(job.pipe,job.pixels);
        if(++job.frame==job.count) finish_clip(true);
    } catch(const std::exception& e) {
        if(clip) finish_clip(false);
        clipFailed=true;editorStatus=e.what();
    }
}

void StudioUI::finish_clip(bool publish) {
    auto job=std::move(clip);
    if(job->pipe) CloseHandle(job->pipe);
    DWORD code=0;
    if(job->process) {
        WaitForSingleObject(job->process,INFINITE);
        GetExitCodeProcess(job->process,&code);CloseHandle(job->process);
    }
    destroy_export_resources(job->resources);
    std::error_code ec;
    if(publish && !code) {
        auto source=job->sequence?job->staging:job->staging/L"video.mp4";
        if(MoveFileExW(source.c_str(),job->output.c_str(),job->sequence?0:MOVEFILE_REPLACE_EXISTING)) {
            lastClip=job->output;
            auto u8=lastClip.u8string();
            editorStatus=(job->sequence?"未找到 FFmpeg，已保存 PNG 序列：":"短片已保存：")+std::string(u8.begin(),u8.end());
        } else {clipFailed=true;editorStatus="无法写入短片目标路径";}
    } else if(publish) {clipFailed=true;editorStatus="FFmpeg 编码失败 ("+std::to_string(code)+")";}
    else editorStatus="已取消短片导出";
    if(!job->staging.empty()) fs::remove_all(job->staging,ec);
    cancelClip=false;
}
