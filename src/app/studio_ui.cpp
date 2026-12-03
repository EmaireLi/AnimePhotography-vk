#include "app/studio_ui.h"
#include "app/studio_icons.h"
#include "app/studio_presets.h"
#include "app/studio_widgets.h"

#include <imgui_internal.h>

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>

namespace {

constexpr float kGizmoShaftScale = 57.0f;
constexpr float kGizmoRingScale = 42.0f;
constexpr float kGizmoArrowLen = 9.0f;
constexpr float kGizmoArrowHalfW = 4.0f;
constexpr float kGizmoHitRadius = 8.0f;
constexpr float kGizmoBoneHitRadius = 7.0f;
constexpr float kGizmoSegmentHitRadius = 6.0f;
constexpr float kGizmoRingNearest = 7.0f;
constexpr float kGizmoCenterRingRadius = 7.0f;
constexpr float kGizmoStroke = 2.0f;
constexpr float kBoneRadiusSelected = 5.5f;
constexpr float kBoneRadiusDefault = 3.8f;
constexpr float kBoneRingPadding = 1.5f;
constexpr float kSplitHitHalfWidth = 8.0f;
constexpr float kSplitLineWidth = 2.0f;
constexpr float kCenterCrossHalf = 14.0f;
constexpr float kFocusReticleHalf = 12.0f;
constexpr float kFocusReticleRounding = 2.0f;
constexpr float kFocusReticleStroke = 2.0f;
constexpr float kFocusTextOffsetX = 15.0f;
constexpr float kFocusTextOffsetY = -10.0f;
constexpr float kLightGuideMinInsetX = 10.0f;
constexpr float kLightGuideMaxInsetX = 38.0f;
constexpr float kLightGuideInsetY = 12.0f;
constexpr float kLightGuideVectorLen = 26.0f;
constexpr float kLightGuideRadius = 5.0f;
constexpr float kLightGuideStroke = 2.0f;
constexpr float kLightGuideLineStroke = 1.5f;
constexpr float kLightGuideTextOffsetX = 9.0f;
constexpr float kViewfinderMinSize = 64.0f;
constexpr float kHistogramMinRange = 0.0f;
constexpr int kHistogramBinCount = 64;
constexpr std::size_t kFilmMaxEntries = 12;

struct ImportDialogResult {
    std::string path, error;
};

void SDLCALL receiveImport(void*, const char* const* files, int) {
    if (files && !files[0]) return;
    auto result = std::make_unique<ImportDialogResult>();
    if (files) {
        result->path = files[0];
    } else {
        result->error = SDL_GetError();
    }
    SDL_Event event{};
    event.type = SDL_EVENT_USER;
    event.user.code = 0x251;
    event.user.data1 = result.get();
    if (SDL_PushEvent(&event)) {
        result.release();
    }
}

std::vector<std::filesystem::path> listShotFiles(const std::filesystem::path& directory) {
    std::vector<std::filesystem::path> shots;
    std::error_code error;
    for (std::filesystem::directory_iterator it(directory, error), end; it != end && !error; it.increment(error)) {
        if (it->is_regular_file(error) && it->path().extension() == ".json") {
            shots.push_back(it->path());
        }
    }
    std::sort(shots.begin(), shots.end());
    return shots;
}

std::vector<std::string> listFolderAssets(const char* folder, const char* extension) {
    std::vector<std::string> names;
    std::error_code ec;
    for (auto& item : std::filesystem::directory_iterator(folder, ec)) {
        if (item.is_regular_file(ec) && item.path().extension() == extension) {
            auto utf8 = item.path().filename().u8string();
            names.emplace_back(utf8.begin(), utf8.end());
        }
    }
    std::sort(names.begin(), names.end());
    return names;
}

std::string pathToUtf8String(const std::filesystem::path& p) {
    const auto u8 = p.u8string();
    return std::string(u8.begin(), u8.end());
}

std::filesystem::path pathFromUtf8(std::string_view sv) {
    return std::filesystem::path(
        std::u8string_view(reinterpret_cast<const char8_t*>(sv.data()), sv.size())
    );
}

float measureTopButtonWidth(const char* label, bool hasIcon, float uiScale) {
    const ImGuiStyle& style = ImGui::GetStyle();
    const ImVec2 textSz = ImGui::CalcTextSize(label);
    const float iconW = hasIcon ? (studio::tokens::IconSizeSm * uiScale + studio::tokens::Space2Xs * uiScale) : 0.0f;
    return textSz.x + iconW + style.FramePadding.x * 2.0f;
}

} // namespace

void StudioUI::imgui_check_vk_result(VkResult result) {
    chk(result);
}

void StudioUI::release_film_bindings() {
    for (auto& frame : filmFrames) {
        if (frame.descriptor) {
            ImGui_ImplVulkan_RemoveTexture(frame.descriptor);
            frame.descriptor = {};
        }
    }
}

void StudioUI::bind_film() {
    for (auto& frame : filmFrames) {
        frame.descriptor = ImGui_ImplVulkan_AddTexture(frame.thumbnail.view, VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL);
    }
}

void StudioUI::refresh_film() {
    chk(vkDeviceWaitIdle(device));
    release_film_bindings();
    for (auto& frame : filmFrames) {
        release_texture(frame.thumbnail);
    }
    filmFrames.clear();
    std::error_code ec;
    using Entry = std::pair<std::filesystem::file_time_type, std::filesystem::path>;
    std::vector<Entry> files;
    for (auto& entry : std::filesystem::directory_iterator("exports", ec)) {
        if (entry.path().extension() == ".png" && entry.is_regular_file(ec)) {
            files.emplace_back(entry.last_write_time(ec), entry.path());
        }
    }
    std::sort(files.rbegin(), files.rend());
    for (auto& [time, path] : files) {
        static_cast<void>(time);
        if (filmFrames.size() == kFilmMaxEntries) break;
        int w = 0, h = 0, c = 0;
        FILE* file = nullptr;
        if (_wfopen_s(&file, path.c_str(), L"rb") || !file) continue;
        auto* pixels = stbi_load_from_file(file, &w, &h, &c, 4);
        fclose(file);
        if (!pixels) continue;
        const int tw = std::min(160, w);
        const int th = std::clamp(int(double(h) * tw / std::max(w, 1)), 1, 512);
        std::vector<unsigned char> rgba(static_cast<std::size_t>(tw) * th * 4u);
        for (int y = 0; y < th; ++y) {
            for (int x = 0; x < tw; ++x) {
                const int src = (int(double(y + 0.5) * h / th) * w + int(double(x + 0.5) * w / tw)) * 4;
                std::memcpy(&rgba[(static_cast<std::size_t>(y) * tw + x) * 4u], pixels + src, 4);
            }
        }
        stbi_image_free(pixels);
        auto& frame = filmFrames.emplace_back();
        frame.path = path;
        frame.width = w;
        frame.height = h;
        create_rgba_texture(frame.thumbnail, tw, th, VK_FORMAT_R8G8B8A8_SRGB, rgba.data(), rgba.size());
    }
    bind_film();
    refreshFilm = false;
}

void StudioUI::draw_film() {
    const auto rects = current_workspace_rects();
    if (rects.filmstripRect.w < 140.0f * uiScale || rects.filmstripRect.h <= 1.0f) {
        return;
    }

    ImGui::SetNextWindowPos({rects.filmstripRect.x, rects.filmstripRect.y}, ImGuiCond_Always);
    ImGui::SetNextWindowSize({rects.filmstripRect.w, rects.filmstripRect.h}, ImGuiCond_Always);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, studio::tokens::Paper);
    ImGui::PushStyleColor(ImGuiCol_Border, studio::tokens::Rule);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1.0f, 1.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, studio::tokens::RadiusDock);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(
        ImGuiStyleVar_WindowPadding,
        filmOpen
            ? ImVec2(studio::tokens::SpaceXs * uiScale, studio::tokens::SpaceXs * uiScale)
            : ImVec2(studio::tokens::SpaceSm * uiScale, studio::tokens::Space2Xs * uiScale)
    );

    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoDecoration |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoScrollWithMouse;

    if (!ImGui::Begin("##filmstrip", nullptr, flags)) {
        ImGui::End();
        ImGui::PopStyleVar(4);
        ImGui::PopStyleColor(2);
        return;
    }

    ImDrawList* winDraw = ImGui::GetWindowDrawList();
    winDraw->AddLine(
        {rects.filmstripRect.x, rects.filmstripRect.y},
        {rects.filmstripRect.right(), rects.filmstripRect.y},
        studio::tokens::toU32(studio::tokens::Rule),
        studio::tokens::BorderHairline
    );

    if (!filmOpen) {
        const float rowH = rects.filmstripRect.h - studio::tokens::SpaceXs * uiScale;
        const float btnH = std::min(rowH, studio::tokens::TopBarControlHeight * uiScale);
        const float btnStartY = ImGui::GetCursorPosY();
        if (studio::widgets::SecondaryButton(
                "展开胶卷",
                ImVec2(0.0f, btnH),
                false,
                true,
                studio::icons::IconKind::ChevronUp
            )) {
            filmOpen = true;
        }
        const float expandEndX = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x;
        const float countStartX = expandEndX + studio::tokens::SpaceXs * uiScale;
        char countBuf[24];
        std::snprintf(countBuf, sizeof(countBuf), "%zu", filmFrames.size());

        ImGui::PushFont(fontSans, studio::tokens::FontSizeSm);
        const float openParenW = ImGui::CalcTextSize("(").x;
        const float closeLabelW = ImGui::CalcTextSize(" 张)").x;
        const float textY = btnStartY + std::max(0.0f, (btnH - ImGui::GetTextLineHeight()) * 0.5f);
        ImGui::PopFont();
        ImGui::PushFont(fontMono, studio::tokens::FontSizeSm);
        const float numW = ImGui::CalcTextSize(countBuf).x;
        ImGui::PopFont();
        const float countW = openParenW + numW + closeLabelW;

        float countEndX = expandEndX;
        if ((countStartX + countW) <= (rects.filmstripRect.w - studio::tokens::SpaceSm * uiScale)) {
            ImGui::PushStyleColor(ImGuiCol_Text, studio::tokens::Muted);
            ImGui::PushFont(fontSans, studio::tokens::FontSizeSm);
            ImGui::SetCursorPos(ImVec2(countStartX, textY));
            ImGui::TextUnformatted("(");
            ImGui::PopFont();

            ImGui::PushFont(fontMono, studio::tokens::FontSizeSm);
            ImGui::SameLine(0.0f, 0.0f);
            ImGui::TextUnformatted(countBuf);
            ImGui::PopFont();

            ImGui::PushFont(fontSans, studio::tokens::FontSizeSm);
            ImGui::SameLine(0.0f, 0.0f);
            ImGui::TextUnformatted(" 张)");
            ImGui::PopFont();
            ImGui::PopStyleColor();
            countEndX = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x;
        }

        const float openDirW = measureTopButtonWidth("exports/", true, uiScale);
        const float rightX = rects.filmstripRect.w - studio::tokens::SpaceSm * uiScale - openDirW;
        if (rightX > countEndX + studio::tokens::SpaceSm * uiScale) {
            ImGui::SetCursorPos(ImVec2(rightX, btnStartY));
            if (studio::widgets::SecondaryButton(
                    "exports/",
                    ImVec2(openDirW, btnH),
                    false,
                    true,
                    studio::icons::IconKind::Folder
                )) {
                std::error_code ec;
                std::filesystem::create_directories("exports", ec);
                const auto absExports = std::filesystem::absolute("exports", ec);
                ShellExecuteW(nullptr, L"open", absExports.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            }
        }
        ImGui::End();
        ImGui::PopStyleVar(4);
        ImGui::PopStyleColor(2);
        return;
    }

    // Open state (92px): Left 28px vertical collapse rail + horizontal thumbnails or empty well.
    const float innerH = std::max(1.0f, rects.filmstripRect.h - studio::tokens::SpaceXs * 2.0f * uiScale);
    const float collapseW = studio::tokens::FilmCollapseWidth * uiScale;
    if (studio::widgets::IconButtonCompact(
            "##collapseFilm",
            studio::icons::IconKind::ChevronDown,
            ImVec2(collapseW, innerH),
            false,
            false,
            "收起胶卷"
        )) {
        filmOpen = false;
    }

    ImGui::SameLine(0.0f, studio::tokens::SpaceXs * uiScale);

    if (filmFrames.empty()) {
        if (studio::widgets::BeginWell("##filmEmptyWell", innerH)) {
            const float availW = ImGui::GetContentRegionAvail().x;
            const float availH = ImGui::GetContentRegionAvail().y;
            const char* fullBtnLabel = "立即拍摄 (F12)";
            const char* compactBtnLabel = "拍摄";
            const float fullBtnW = measureTopButtonWidth(fullBtnLabel, false, uiScale);
            const float compactBtnW = measureTopButtonWidth(compactBtnLabel, false, uiScale);
            const float btnH = std::min(availH, studio::tokens::TopBarControlHeight * uiScale);
            const float iconSz = studio::tokens::IconSizeMd * uiScale;
            const char* title = "暂无导出成片";
            const char* hint = "按 F12 或点击右上角「导出 PNG」拍摄首张";
            const float titleW = ImGui::CalcTextSize(title).x;
            const float hintW = ImGui::CalcTextSize(hint).x;
            const bool showTitle = availW >= (iconSz + studio::tokens::SpaceXs * uiScale + titleW + studio::tokens::SpaceSm * uiScale + fullBtnW);
            const bool showHint = showTitle && (availW > (iconSz + titleW + hintW + fullBtnW + studio::tokens::SpaceLg * 3.0f * uiScale));
            const char* btnLabel = (availW >= fullBtnW) ? fullBtnLabel : (availW >= compactBtnW ? compactBtnLabel : nullptr);
            const float activeBtnW = (availW >= fullBtnW) ? fullBtnW : compactBtnW;

            float rowW = 0.0f;
            if (showTitle) {
                rowW += iconSz + studio::tokens::SpaceXs * uiScale + titleW;
                if (showHint) {
                    rowW += studio::tokens::SpaceSm * uiScale + hintW;
                }
                if (btnLabel) {
                    rowW += studio::tokens::SpaceSm * uiScale + activeBtnW;
                }
            } else if (btnLabel) {
                rowW = activeBtnW;
            }

            if (rowW > 0.0f) {
                const float baseX = ImGui::GetCursorPosX();
                const float baseY = ImGui::GetCursorPosY();
                float cursorX = baseX + std::max(0.0f, (availW - rowW) * 0.5f);
                const float centerY = baseY + std::max(0.0f, (availH - btnH) * 0.5f);
                const float textY = centerY + std::max(0.0f, (btnH - ImGui::GetTextLineHeight()) * 0.5f);

                if (showTitle) {
                    ImGui::SetCursorPos(ImVec2(cursorX, centerY));
                    const ImVec2 iconPos = ImGui::GetCursorScreenPos();
                    ImGui::Dummy(ImVec2(iconSz, btnH));
                    studio::icons::IconFilmstrip(
                        ImGui::GetWindowDrawList(),
                        ImVec2(iconPos.x + iconSz * 0.5f, iconPos.y + btnH * 0.5f),
                        iconSz,
                        studio::tokens::toU32(studio::tokens::Muted),
                        uiScale
                    );
                    cursorX += iconSz + studio::tokens::SpaceXs * uiScale;

                    ImGui::SetCursorPos(ImVec2(cursorX, textY));
                    ImGui::PushStyleColor(ImGuiCol_Text, studio::tokens::Ink2);
                    ImGui::TextUnformatted(title);
                    ImGui::PopStyleColor();
                    cursorX += titleW;

                    if (showHint) {
                        cursorX += studio::tokens::SpaceSm * uiScale;
                        ImGui::SetCursorPos(ImVec2(cursorX, textY));
                        ImGui::PushStyleColor(ImGuiCol_Text, studio::tokens::Muted);
                        ImGui::TextUnformatted(hint);
                        ImGui::PopStyleColor();
                        cursorX += hintW;
                    }

                    if (btnLabel) {
                        cursorX += studio::tokens::SpaceSm * uiScale;
                    }
                }

                if (btnLabel) {
                    ImGui::SetCursorPos(ImVec2(cursorX, centerY));
                    if (studio::widgets::SecondaryButton(btnLabel, ImVec2(activeBtnW, btnH))) {
                        exportRequested = true;
                        editorStatus = "正在渲染成片…";
                    }
                }
            }
        }
        studio::widgets::EndWell();
    } else {
        ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, studio::tokens::FilmScrollbarSize * uiScale);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        if (ImGui::BeginChild(
                "##filmScroll",
                ImVec2(0.0f, innerH),
                ImGuiChildFlags_NavFlattened,
                ImGuiWindowFlags_HorizontalScrollbar
            )) {
            const float availScrollH = ImGui::GetContentRegionAvail().y;
            const float thumbH = std::min(studio::tokens::FilmThumbHeight * uiScale, std::max(1.0f, availScrollH));
            const float startY = ImGui::GetCursorPosY() + std::max(0.0f, (availScrollH - thumbH) * 0.5f);
            const float rounding = studio::tokens::RadiusInner * uiScale;
            ImDrawList* draw = ImGui::GetWindowDrawList();
            for (std::size_t idx = 0; idx < filmFrames.size(); ++idx) {
                const auto& frame = filmFrames[idx];
                if (idx > 0) ImGui::SameLine(0.0f, studio::tokens::SpaceXs * uiScale);
                ImGui::SetCursorPosY(startY);
                const float aspect = frame.height > 0
                    ? static_cast<float>(frame.width) / static_cast<float>(frame.height)
                    : 1.0f;
                const float thumbW = std::clamp(
                    thumbH * aspect,
                    studio::tokens::FilmThumbMinWidth * uiScale,
                    studio::tokens::FilmThumbMaxWidth * uiScale
                );
                const std::string label = pathToUtf8String(frame.path.filename());
                ImGui::PushID(static_cast<int>(idx));
                const ImVec2 pos = ImGui::GetCursorScreenPos();
                const ImVec2 sz(thumbW, thumbH);
                if (ImGui::InvisibleButton("##thumb", sz, ImGuiButtonFlags_EnableNav)) {
                    const std::wstring selection = L"/select,\"" + std::filesystem::absolute(frame.path).wstring() + L"\"";
                    ShellExecuteW(nullptr, L"open", L"explorer.exe", selection.c_str(), nullptr, SW_SHOWNORMAL);
                }
                const bool hovered = ImGui::IsItemHovered();
                const bool focused = ImGui::IsItemFocused();
                draw->AddImageRounded(
                    reinterpret_cast<ImTextureID>(frame.descriptor),
                    pos,
                    ImVec2(pos.x + thumbW, pos.y + thumbH),
                    ImVec2(0.0f, 0.0f),
                    ImVec2(1.0f, 1.0f),
                    studio::tokens::toU32(studio::tokens::Ink),
                    rounding
                );
                const ImVec4 borderCol = (hovered || focused) ? studio::tokens::Accent : studio::tokens::Rule;
                const float borderThick = (hovered || focused)
                    ? studio::tokens::IconStrokeBase * uiScale
                    : studio::tokens::BorderHairline;
                draw->AddRect(pos, ImVec2(pos.x + thumbW, pos.y + thumbH), studio::tokens::toU32(borderCol), rounding, 0, borderThick);
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
                    ImGui::SetItemTooltip("%s\n%d × %d px\n点击在资源管理器中定位", label.c_str(), frame.width, frame.height);
                }
                ImGui::PopID();
            }
        }
        ImGui::EndChild();
        ImGui::PopStyleVar(2);
    }

    ImGui::End();
    ImGui::PopStyleVar(4);
    ImGui::PopStyleColor(2);
}

void StudioUI::init_editor_vulkan_backend() {
    if (imguiFragSpirv.empty()) {
        imguiFragSpirv = read_spirv_file("imgui_srgb_fragment.spv");
    }

    ImGui_ImplVulkan_InitInfo initInfo{};
    initInfo.ApiVersion = VK_API_VERSION_1_3;
    initInfo.Instance = instance;
    initInfo.PhysicalDevice = physicalDevice;
    initInfo.Device = device;
    initInfo.QueueFamily = queueFamily;
    initInfo.Queue = queue;
    initInfo.DescriptorPoolSize = 64;
    initInfo.MinImageCount = 2;
    initInfo.ImageCount = static_cast<std::uint32_t>(swapchainImages.size());
    initInfo.UseDynamicRendering = true;
    initInfo.PipelineInfoMain.MSAASamples = VK_SAMPLE_COUNT_1_BIT;
    initInfo.PipelineInfoMain.PipelineRenderingCreateInfo.sType =
        VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    initInfo.PipelineInfoMain.PipelineRenderingCreateInfo.colorAttachmentCount = 1;
    initInfo.PipelineInfoMain.PipelineRenderingCreateInfo.pColorAttachmentFormats =
        &swapchainFormat;
    initInfo.CheckVkResultFn = imgui_check_vk_result;
    initInfo.MinAllocationSize = 1024 * 1024;
    initInfo.CustomShaderFragCreateInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    initInfo.CustomShaderFragCreateInfo.codeSize = imguiFragSpirv.size() * sizeof(std::uint32_t);
    initInfo.CustomShaderFragCreateInfo.pCode = imguiFragSpirv.data();

    if (!ImGui_ImplVulkan_Init(&initInfo)) {
        std::cerr << "Could not initialize Dear ImGui Vulkan backend\n";
        std::exit(-1);
    }
    editorVulkanInitialized = true;
    bind_film();
}

float StudioUI::current_dpi_scale() const {
    if (cliOptions.dpiScaleOverride > 0.0f) {
        return cliOptions.dpiScaleOverride;
    }
    const float scale = window ? SDL_GetWindowDisplayScale(window) : 1.0f;
    return scale > 0.0f ? scale : 1.0f;
}

void StudioUI::refresh_dpi_scale() {
    dpiScale = captureUiActive ? captureDpiScale : current_dpi_scale();
}

void StudioUI::update_ui_scale() {
    const ImGuiIO& io = ImGui::GetIO();
    const float fbScale = io.DisplayFramebufferScale.x > 0.0f ? io.DisplayFramebufferScale.x : 1.0f;
    const float targetScale = std::max(dpiScale / fbScale, 0.25f);
    if (!themeApplied || std::abs(targetScale - uiScale) > 1e-4f) {
        uiScale = targetScale;
        studio::tokens::apply_studio_theme(uiScale);
        themeApplied = true;
    }
}

void StudioUI::load_studio_fonts() {
    ImGuiIO& io = ImGui::GetIO();
    fontSans = nullptr;
    fontMono = nullptr;

    for (const char* p : {"C:/Windows/Fonts/SegUIVar.ttf", "C:/Windows/Fonts/seguisb.ttf", "C:/Windows/Fonts/segoeui.ttf"}) {
        if (std::filesystem::exists(p)) {
            ImFontConfig cfg{};
            cfg.OversampleH = 2;
            cfg.OversampleV = 1;
            fontSans = io.Fonts->AddFontFromFileTTF(p, studio::tokens::FontSizeMd, &cfg);
            if (fontSans) break;
        }
    }

    for (const char* p : {"C:/Windows/Fonts/msyh.ttc", "C:/Windows/Fonts/NotoSansSC-VF.ttf", "C:/Windows/Fonts/simhei.ttf"}) {
        if (std::filesystem::exists(p)) {
            ImFontConfig cfg{};
            cfg.MergeMode = (fontSans != nullptr);
            cfg.OversampleH = 2;
            cfg.OversampleV = 1;
            cfg.GlyphOffset = {0.0f, 0.5f};
            ImFont* added = io.Fonts->AddFontFromFileTTF(p, studio::tokens::FontSizeMd, &cfg);
            if (!fontSans) fontSans = added;
            if (added) break;
        }
    }

    for (const char* p : {"C:/Windows/Fonts/YuGothM.ttc", "C:/Windows/Fonts/YuGothR.ttc"}) {
        if (std::filesystem::exists(p) && fontSans != nullptr) {
            ImFontConfig cfg{};
            cfg.MergeMode = true;
            cfg.OversampleH = 2;
            cfg.OversampleV = 1;
            cfg.GlyphOffset = {0.0f, 0.5f};
            if (io.Fonts->AddFontFromFileTTF(p, studio::tokens::FontSizeMd, &cfg)) break;
        }
    }

    if (!fontSans) fontSans = io.Fonts->AddFontDefaultVector();
    io.FontDefault = fontSans;

    for (const char* p : {"C:/Windows/Fonts/CascadiaMono.ttf", "C:/Windows/Fonts/consola.ttf"}) {
        if (std::filesystem::exists(p)) {
            ImFontConfig cfg{};
            cfg.OversampleH = 2;
            cfg.OversampleV = 1;
            fontMono = io.Fonts->AddFontFromFileTTF(p, studio::tokens::FontSizeMd, &cfg);
            if (fontMono) break;
        }
    }
    if (!fontMono) fontMono = fontSans;
    studio::widgets::SetFonts(fontSans, fontMono);
}

studio::layout::WorkspaceRects StudioUI::current_workspace_rects() const {
    float logicalW = static_cast<float>(std::max(windowSize.x, 1));
    float logicalH = static_cast<float>(std::max(windowSize.y, 1));
    float scale = uiScale;
    if (captureUiActive) {
        logicalW = static_cast<float>(std::max(captureLogicalW, 1));
        logicalH = static_cast<float>(std::max(captureLogicalH, 1));
        scale = 1.0f;
    } else if (editorInitialized && ImGui::GetCurrentContext() != nullptr) {
        const ImGuiIO& io = ImGui::GetIO();
        if (io.DisplaySize.x > 0.0f && io.DisplaySize.y > 0.0f) {
            logicalW = io.DisplaySize.x;
            logicalH = io.DisplaySize.y;
        }
    } else {
        const float rawFb = static_cast<float>(std::max(swapchainExtent.width, 1u)) / logicalW;
        const float fbScale = rawFb > 0.0f ? rawFb : 1.0f;
        scale = std::max(current_dpi_scale() / fbScale, 0.25f);
    }
    return studio::layout::compute_workspace_rects(logicalW, logicalH, editorVisible, filmOpen, scale);
}

RenderPipeline::StageRect StudioUI::stage_safe_rect_pixels() const {
    const auto rects = current_workspace_rects();
    float logicalW = static_cast<float>(std::max(windowSize.x, 1));
    float logicalH = static_cast<float>(std::max(windowSize.y, 1));
    if (captureUiActive) {
        logicalW = static_cast<float>(std::max(captureLogicalW, 1));
        logicalH = static_cast<float>(std::max(captureLogicalH, 1));
    } else if (editorInitialized && ImGui::GetCurrentContext() != nullptr) {
        const ImGuiIO& io = ImGui::GetIO();
        if (io.DisplaySize.x > 0.0f && io.DisplaySize.y > 0.0f) {
            logicalW = io.DisplaySize.x;
            logicalH = io.DisplaySize.y;
        }
    }
    const float extW = static_cast<float>(std::max(swapchainExtent.width, 1u));
    const float extH = static_cast<float>(std::max(swapchainExtent.height, 1u));
    const float sx = extW / logicalW;
    const float sy = extH / logicalH;
    const float x = std::clamp(rects.photoStageRect.x * sx, 0.0f, std::max(extW - 1.0f, 0.0f));
    const float y = std::clamp(rects.photoStageRect.y * sy, 0.0f, std::max(extH - 1.0f, 0.0f));
    const float w = std::clamp(rects.photoStageRect.w * sx, 1.0f, std::max(extW - x, 1.0f));
    const float h = std::clamp(rects.photoStageRect.h * sy, 1.0f, std::max(extH - y, 1.0f));
    return {x, y, w, h};
}

void StudioUI::init_editor() {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_IsSRGB;
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;

    load_studio_fonts();

    BOOL clientAnim = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &clientAnim, 0);
    reducedMotion = cliOptions.reducedMotion || (clientAnim == FALSE);

    dpiScale = current_dpi_scale();
    themeApplied = false;
    update_ui_scale();

    if (!cliOptions.shotPath.empty() && !activeShotBaseline) {
        mark_active_shot(cliOptions.shotPath);
    }

    if (!ImGui_ImplSDL3_InitForVulkan(window)) {
        std::cerr << "Could not initialize Dear ImGui SDL3 backend\n";
        std::exit(-1);
    }
    init_editor_vulkan_backend();
    editorInitialized = true;
}

void StudioUI::shutdown_editor() {
    if (!editorInitialized) {
        return;
    }
    if (editorVulkanInitialized) {
        release_film_bindings();
        ImGui_ImplVulkan_Shutdown();
        editorVulkanInitialized = false;
    }
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();
    editorInitialized = false;
}

void StudioUI::apply_look_preset(int preset) {
    studio::presets::applyLookPreset(shotState, preset);
}

void StudioUI::apply_light_preset(int preset) {
    studio::presets::applyLightPreset(shotState, preset);
}

void StudioUI::apply_history(bool redo) {
    auto& source = redo ? redoStack : undoStack;
    auto& target = redo ? undoStack : redoStack;
    if (source.empty()) return;
    target.push_back(shotState);
    shotState = std::move(source.back());
    source.pop_back();
    pendingAnimationSteps = 0;
    animationRemainder = 0.0;
    dragStart.reset();
    historyApplied = true;
}

void StudioUI::track_edit(const studio::ShotState& before, bool active) {
    if (historyApplied) {
        historyApplied = false;
        return;
    }
    if (before != shotState && !dragStart) {
        dragStart = before;
    }
    if (!active && dragStart) {
        if (undoStack.size() == 64) {
            undoStack.erase(undoStack.begin());
        }
        undoStack.push_back(std::move(*dragStart));
        dragStart.reset();
        redoStack.clear();
    }
}

void StudioUI::mark_active_shot(const std::filesystem::path& path) {
    activeShotName = pathToUtf8String(path.stem());
    activeShotBaseline = shotState;
}

bool StudioUI::load_editor_shot(const std::filesystem::path& path, std::string& reason) {
    if (!studio::loadShot(path, shotState, reason)) return false;
    animationRemainder = 0.0;
    pendingAnimationSteps = 0;
    mark_active_shot(path);
    return true;
}

void StudioUI::draw_shot_library(const char* label, const std::filesystem::path& directory) {
    const auto shots = listShotFiles(directory);
    const bool baselineClean = !activeShotName.empty() &&
        activeShotBaseline &&
        studio::presets::shotsMatchForPreset(*activeShotBaseline, shotState);
    const char* preview = "选择方案…";
    if (baselineClean) {
        for (const auto& path : shots) {
            if (pathToUtf8String(path.stem()) == activeShotName) {
                preview = activeShotName.c_str();
                break;
            }
        }
    }
    if (!studio::widgets::BeginLabeledCombo(label, preview)) return;
    if (shots.empty()) {
        ImGui::TextDisabled("暂无方案");
    }
    for (const auto& path : shots) {
        const std::string name = pathToUtf8String(path.stem());
        const bool isCurrent = baselineClean && (name == activeShotName);
        if (ImGui::Selectable(name.c_str(), isCurrent)) {
            std::string reason;
            editorStatus = load_editor_shot(path, reason) ? "已载入：" + name : reason;
        }
        if (isCurrent) {
            ImGui::SetItemDefaultFocus();
        }
    }
    studio::widgets::EndLabeledCombo();
}

void StudioUI::draw_shot_switcher_dropdown(float switcherWidth) {
    const auto builtIn = listShotFiles("assets/shots");
    const auto saved = listShotFiles("shots");
    const bool hasNamedShot = !activeShotName.empty();
    const bool cleanMatch = hasNamedShot
        ? (activeShotBaseline && studio::presets::shotsMatchForPreset(*activeShotBaseline, shotState))
        : studio::presets::shotsMatchForPreset(shotState, studio::ShotState{});
    const std::string preview = hasNamedShot
        ? (cleanMatch ? activeShotName : std::string("未命名方案 *"))
        : (cleanMatch ? std::string("默认方案") : std::string("未命名方案 *"));

    const float itemW = switcherWidth > 0.0f ? switcherWidth : studio::tokens::TopShotSwitcherWidth * uiScale;
    ImGui::SetNextItemWidth(itemW);
    ImGui::PushStyleColor(ImGuiCol_Border, studio::tokens::FieldBorder);
    const bool open = ImGui::BeginCombo("##topShotSwitcher", preview.c_str());
    const bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip);
    ImGui::PopStyleColor();
    if (hovered) {
        if (!cleanMatch && hasNamedShot) {
            ImGui::SetItemTooltip("基于 %s（已修改）", activeShotName.c_str());
        } else {
            ImGui::SetItemTooltip("切换或加载摄影方案");
        }
    }
    if (!open) return;

    auto renderGroup = [&](const char* heading, const std::vector<std::filesystem::path>& list) {
        ImGui::PushFont(fontSans, studio::tokens::FontSizeXs);
        ImGui::PushStyleColor(ImGuiCol_Text, studio::tokens::Muted);
        ImGui::TextUnformatted(heading);
        ImGui::PopStyleColor();
        ImGui::PopFont();
        if (list.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, studio::tokens::Muted);
            ImGui::TextUnformatted("  暂无方案");
            ImGui::PopStyleColor();
            return;
        }
        for (const auto& path : list) {
            const std::string name = pathToUtf8String(path.stem());
            const bool isCurrent = hasNamedShot && cleanMatch && (name == activeShotName);
            if (ImGui::Selectable(name.c_str(), isCurrent)) {
                std::string reason;
                editorStatus = load_editor_shot(path, reason) ? "已载入：" + name : reason;
            }
            if (isCurrent) {
                ImGui::SetItemDefaultFocus();
            }
        }
    };

    renderGroup("内置方案", builtIn);
    studio::widgets::HorizontalDivider();
    renderGroup("已存方案", saved);
    ImGui::EndCombo();
}

void StudioUI::import_button(const char* extension, float width) {
    static const SDL_DialogFileFilter filters[] = {
        {"VRM", "vrm"},
        {"PLY", "ply"},
        {"HDR", "hdr"},
        {"LUT", "cube"},
        {"Shot", "json"},
    };
    ImGui::PushID(extension);
    const std::string caption = std::string("导入 .") + extension + "…";
    if (studio::widgets::SecondaryButton(caption.c_str(), ImVec2(width, studio::tokens::ControlHeight * uiScale))) {
        for (const auto& f : filters) {
            if (std::string_view(f.pattern) == extension) {
                SDL_ShowOpenFileDialog(receiveImport, nullptr, window, &f, 1, nullptr, false);
            }
        }
    }
    ImGui::PopID();
}

void StudioUI::import_file(const std::filesystem::path& path) {
    namespace fs = std::filesystem;
    auto candidate = shotState;
    fs::path cached;
    try {
        auto ext = path.extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) {
            return static_cast<char>(std::tolower(c));
        });
        const char* folder = ext == ".vrm" ? "assets/character" :
                             ext == ".ply" ? "assets/splats" :
                             ext == ".hdr" ? "assets/hdri" :
                             ext == ".cube" ? "assets/luts" :
                             ext == ".json" ? "shots" : nullptr;
        if (!folder) throw std::runtime_error("不支持的文件类型");
        fs::create_directories(folder);
        fs::path target = fs::path(folder) / path.filename();
        target.replace_extension(ext);
        std::error_code ec;
        if (!fs::equivalent(path, target, ec)) {
            for (unsigned suffix = 1; fs::exists(target); ++suffix) {
                target = fs::path(folder) / (path.stem().wstring() + L"_" + std::to_wstring(suffix) + fs::path(ext).wstring());
            }
            fs::copy_file(path, target);
            cached = target;
        }
        const std::string name = pathToUtf8String(target.filename());
        if (ext == ".json") {
            std::string reason;
            if (!studio::loadShot(target, candidate, reason)) throw std::runtime_error(reason);
        } else if (ext == ".vrm") {
            candidate.character.characterAsset = name;
        } else if (ext == ".ply") {
            candidate.backdrop.mode = studio::BackgroundMode::GaussianSplat3D;
            candidate.backdrop.splatFile = name;
        } else if (ext == ".hdr") {
            candidate.backdrop.mode = studio::BackgroundMode::HdriEnvironment;
            candidate.backdrop.hdriFile = name;
        } else {
            candidate.postProcess.lutName = name;
        }
        if (apply_import(std::move(candidate))) {
            update_post_descriptor();
        }
        if (ext == ".json") {
            mark_active_shot(target);
        }
        pendingAnimationSteps = 0;
        animationRemainder = 0.0;
        editorStatus = "已导入：" + name;
    } catch (const std::exception& error) {
        importError = error.what();
        if (!cached.empty()) {
            std::error_code ec;
            fs::remove(cached, ec);
        }
        attemptedHdri.clear();
        failedLut.clear();
        editorStatus = importError;
    }
}

void StudioUI::select_asset(const char* label, const char* folder, const char* extension, std::string& selected) {
    if (!studio::widgets::BeginLabeledCombo(label, selected.c_str())) return;
    const auto names = listFolderAssets(folder, extension);
    if (names.empty()) {
        ImGui::TextDisabled("暂无可用资产");
    }
    for (const auto& name : names) {
        if (ImGui::Selectable(name.c_str(), name == selected)) {
            selected = name;
        }
    }
    studio::widgets::EndLabeledCombo();
}

void StudioUI::draw_top_bar(const studio::layout::WorkspaceRects& rects) {
    ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos({rects.topBarRect.x, rects.topBarRect.y}, ImGuiCond_Always);
    ImGui::SetNextWindowSize({rects.topBarRect.w, rects.topBarRect.h}, ImGuiCond_Always);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, studio::tokens::Paper);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, studio::tokens::RadiusDock);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(
        ImGuiStyleVar_WindowPadding,
        ImVec2(studio::tokens::SpaceSm * uiScale, (rects.topBarHeight - studio::tokens::TopBarControlHeight * uiScale) * 0.5f)
    );

    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoDecoration |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoScrollWithMouse;

    if (!ImGui::Begin("##topBar", nullptr, flags)) {
        ImGui::End();
        ImGui::PopStyleVar(3);
        ImGui::PopStyleColor();
        return;
    }

    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddLine(
        {rects.topBarRect.x, rects.topBarRect.bottom() - studio::tokens::BorderHairline},
        {rects.topBarRect.right(), rects.topBarRect.bottom() - studio::tokens::BorderHairline},
        studio::tokens::toU32(studio::tokens::Rule),
        studio::tokens::BorderHairline
    );

    const float ctrlH = studio::tokens::TopBarControlHeight * uiScale;
    const float framePadY = std::max(0.0f, (ctrlH - studio::tokens::FontSizeMd * uiScale) * 0.5f);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(studio::tokens::SpaceXs * uiScale, framePadY));

    const float barW = rects.topBarRect.w;
    const bool narrowBar = barW < studio::tokens::TopBarNarrowBreakpoint * uiScale;
    const bool compactBar = barW < studio::tokens::TopBarCompactBreakpoint * uiScale;
    const float gap = studio::tokens::SpaceXs * uiScale;
    const float gapSm = studio::tokens::SpaceSm * uiScale;
    const float gap2Xs = studio::tokens::Space2Xs * uiScale;
    const float rightLimit = barW - gapSm;

    const char* exportLabel = clip ? "导出中..." : (narrowBar ? "导出" : "导出 PNG (F12)");
    const float filmW = measureTopButtonWidth("胶卷", true, uiScale);
    const float vfW = measureTopButtonWidth("取景", true, uiScale);
    const float exportW = measureTopButtonWidth(exportLabel, true, uiScale);

    // 1. Studio Wordmark
    const float markSz = studio::tokens::IconSizeMd * uiScale;
    const ImVec2 markPos = ImGui::GetCursorScreenPos();
    ImGui::Dummy(ImVec2(markSz, ctrlH));
    studio::icons::IconAperture(
        draw,
        ImVec2(markPos.x + markSz * 0.5f, markPos.y + ctrlH * 0.5f),
        markSz,
        studio::tokens::toU32(studio::tokens::Accent),
        uiScale
    );
    if (!compactBar) {
        ImGui::SameLine(0.0f, gap2Xs);
        ImGui::AlignTextToFramePadding();
        ImGui::PushStyleColor(ImGuiCol_Text, studio::tokens::Ink);
        ImGui::TextUnformatted("二次元摄影棚");
        ImGui::PopStyleColor();
    }

    // 2. Vertical Rule + Shot Preset Switcher (shrunk dynamically on <640px)
    ImGui::SameLine(0.0f, narrowBar ? gap : gapSm);
    studio::widgets::VerticalDivider(ctrlH);
    ImGui::SameLine(0.0f, narrowBar ? gap : gapSm);

    const float switcherStartX = ImGui::GetCursorPosX();
    const float maxSwitcherW = studio::tokens::TopShotSwitcherWidth * uiScale;
    const float minSwitcherW = studio::tokens::TopShotSwitcherMinWidth * uiScale;
    float switcherW = maxSwitcherW;
    if (narrowBar) {
        const float reserveRight = exportW + gap;
        switcherW = std::clamp(
            rightLimit - switcherStartX - reserveRight,
            minSwitcherW,
            maxSwitcherW
        );
    }
    draw_shot_switcher_dropdown(switcherW);

    // 3. History (Undo / Redo)
    const ImVec2 histSize(ctrlH + studio::tokens::Space3Xs * uiScale, ctrlH);
    const float histGroupW = histSize.x * 2.0f + gap2Xs;
    const float curAfterSwitcher = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x;
    const bool showHistory = (curAfterSwitcher + gap + histGroupW + gap + exportW) <= rightLimit;
    if (showHistory) {
        ImGui::SameLine(0.0f, gap);
        if (studio::widgets::IconButtonCompact(
                "##undoBtn",
                studio::icons::IconKind::Undo,
                histSize,
                false,
                undoStack.empty(),
                "撤销 (Ctrl+Z)",
                "无撤销记录"
            )) {
            apply_history(false);
        }
        ImGui::SameLine(0.0f, gap2Xs);
        if (studio::widgets::IconButtonCompact(
                "##redoBtn",
                studio::icons::IconKind::Redo,
                histSize,
                false,
                redoStack.empty(),
                "重做 (Ctrl+Y)",
                "无重做记录"
            )) {
            apply_history(true);
        }
    }

    // 4. Transport Toggle (Space)
    const bool frozen = shotState.character.frozen;
    const char* transportLabel = frozen ? "已定格" : "实时";
    const float transportW = measureTopButtonWidth(transportLabel, true, uiScale);
    const float curAfterHist = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x;
    const bool showTransport = !compactBar && (curAfterHist + gap + transportW + gap + exportW) <= rightLimit;
    if (showTransport) {
        ImGui::SameLine(0.0f, gap);
        if (studio::widgets::SecondaryButton(
                transportLabel,
                ImVec2(transportW, ctrlH),
                frozen,
                true,
                frozen ? studio::icons::IconKind::Play : studio::icons::IconKind::Pause
            )) {
            shotState.character.frozen = !shotState.character.frozen;
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
            ImGui::SetItemTooltip(frozen ? "恢复实时预览 (Space)" : "定格物理与动画 (Space)");
        }
    }

    // 5. Right-aligned Cluster: Telemetry (FPS | ms | MSAA) + Chrome toggles + Primary CTA
    const float fps = io.Framerate;
    const float ms = 1000.0f / std::max(fps, 0.01f);
    char fpsBuf[24], msBuf[24], msaaBuf[24];
    std::snprintf(fpsBuf, sizeof(fpsBuf), "%.0f FPS", fps);
    std::snprintf(msBuf, sizeof(msBuf), "%.1f ms", ms);
    std::snprintf(msaaBuf, sizeof(msaaBuf), "MSAA %ux", static_cast<unsigned>(sampleCount));

    ImGui::PushFont(fontMono, studio::tokens::FontSizeSm);
    const float fpsW = ImGui::CalcTextSize(fpsBuf).x;
    const float msW = ImGui::CalcTextSize(msBuf).x;
    const float msaaW = ImGui::CalcTextSize(msaaBuf).x;
    ImGui::PopFont();

    const float divPad = gap;
    const float telemetryW = fpsW + msW + msaaW + (studio::tokens::BorderHairline + divPad * 2.0f) * 2.0f;

    const float leftCursorX = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x;
    const float availRightW = rightLimit - leftCursorX - gap;
    const float fullChromeW = filmW + gap + vfW + gap + exportW;
    const bool showChromeToggles = availRightW >= fullChromeW;
    const float actionsW = showChromeToggles ? fullChromeW : exportW;
    const float fullRightW = telemetryW + divPad * 2.0f + studio::tokens::BorderHairline + actionsW;
    const bool showTelemetry = !narrowBar && (availRightW >= fullRightW);
    const float targetStartX = std::max(
        leftCursorX + gap,
        rightLimit - (showTelemetry ? fullRightW : actionsW)
    );

    ImGui::SameLine();
    ImGui::SetCursorPosX(targetStartX);

    if (showTelemetry) {
        const ImVec2 telStart = ImGui::GetCursorScreenPos();
        ImGui::PushFont(fontMono, studio::tokens::FontSizeSm);
        ImGui::AlignTextToFramePadding();
        ImGui::PushStyleColor(ImGuiCol_Text, studio::tokens::Cool);
        ImGui::TextUnformatted(fpsBuf);
        ImGui::PopStyleColor();
        ImGui::SameLine(0.0f, divPad);
        studio::widgets::VerticalDivider(ctrlH);
        ImGui::SameLine(0.0f, divPad);
        ImGui::AlignTextToFramePadding();
        ImGui::PushStyleColor(ImGuiCol_Text, studio::tokens::Ink2);
        ImGui::TextUnformatted(msBuf);
        ImGui::PopStyleColor();
        ImGui::SameLine(0.0f, divPad);
        studio::widgets::VerticalDivider(ctrlH);
        ImGui::SameLine(0.0f, divPad);
        ImGui::AlignTextToFramePadding();
        ImGui::PushStyleColor(ImGuiCol_Text, studio::tokens::Cool);
        ImGui::TextUnformatted(msaaBuf);
        ImGui::PopStyleColor();
        ImGui::PopFont();

        const ImVec2 telEnd = ImVec2(telStart.x + telemetryW, telStart.y + ctrlH);
        if (ImGui::IsMouseHoveringRect(telStart, telEnd) && ImGui::BeginTooltip()) {
            ImGui::TextUnformatted(gpuName.c_str());
            ImGui::PushFont(fontSans, studio::tokens::FontSizeSm);
            ImGui::PushStyleColor(ImGuiCol_Text, studio::tokens::Muted);
            ImGui::TextUnformatted("渲染门 ");
            ImGui::PopStyleColor();
            ImGui::PopFont();
            ImGui::SameLine(0.0f, studio::tokens::Space2Xs * uiScale);
            ImGui::PushFont(fontMono, studio::tokens::FontSizeSm);
            ImGui::PushStyleColor(ImGuiCol_Text, studio::tokens::Cool);
            ImGui::Text("%u × %u px", previewExtent.width, previewExtent.height);
            ImGui::PopStyleColor();
            ImGui::PopFont();
            ImGui::EndTooltip();
        }

        ImGui::SameLine(0.0f, divPad);
        studio::widgets::VerticalDivider(ctrlH);
        ImGui::SameLine(0.0f, divPad);
    }

    if (showChromeToggles) {
        if (studio::widgets::SecondaryButton(
                "胶卷",
                ImVec2(filmW, ctrlH),
                filmOpen,
                true,
                studio::icons::IconKind::Filmstrip,
                false,
                nullptr,
                studio::widgets::ActiveTone::Neutral
            )) {
            filmOpen = !filmOpen;
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
            ImGui::SetItemTooltip(filmOpen ? "收起底部胶卷栏" : "展开底部胶卷栏");
        }

        ImGui::SameLine(0.0f, gap);
        if (studio::widgets::SecondaryButton("取景", ImVec2(vfW, ctrlH), false, true, studio::icons::IconKind::Viewfinder)) {
            editorVisible = false;
            pendingClick = false;
            dragAxis = -1;
            splitDragging = false;
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
            ImGui::SetItemTooltip("纯净取景 (Tab)");
        }

        ImGui::SameLine(0.0f, gap);
    }
    if (studio::widgets::PrimaryButton(
            exportLabel,
            ImVec2(exportW, ctrlH),
            true,
            studio::icons::IconKind::Aperture,
            clip != nullptr,
            "正在导出动态短片…"
        )) {
        exportRequested = true;
        editorStatus = "正在渲染成片…";
    }

    ImGui::PopStyleVar(); // FramePadding
    ImGui::End();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor();
}

void StudioUI::draw_left_rail(const studio::layout::WorkspaceRects& rects) {
    ImGui::SetNextWindowPos({rects.leftRailRect.x, rects.leftRailRect.y}, ImGuiCond_Always);
    ImGui::SetNextWindowSize({rects.leftRailRect.w, rects.leftRailRect.h}, ImGuiCond_Always);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, studio::tokens::Paper);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(1.0f, 1.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, studio::tokens::RadiusDock);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    const float padX = std::max(0.0f, (rects.leftRailWidth - studio::tokens::RailButtonSize * uiScale) * 0.5f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(padX, studio::tokens::SpaceXs * uiScale));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, studio::tokens::SpaceXs * uiScale));

    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoDecoration |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoScrollWithMouse;

    if (!ImGui::Begin("##leftRail", nullptr, flags)) {
        ImGui::End();
        ImGui::PopStyleVar(5);
        ImGui::PopStyleColor();
        return;
    }

    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddLine(
        {rects.leftRailRect.right() - studio::tokens::BorderHairline, rects.leftRailRect.y},
        {rects.leftRailRect.right() - studio::tokens::BorderHairline, rects.leftRailRect.bottom()},
        studio::tokens::toU32(studio::tokens::Rule),
        studio::tokens::BorderHairline
    );

    if (studio::widgets::RailIconButton("##railQ", studio::icons::IconKind::FocusReticle, gizmoMode == 0, "取景与点击对焦 (Q)")) {
        gizmoMode = 0;
    }
    if (studio::widgets::RailIconButton("##railW", studio::icons::IconKind::MoveAxes, gizmoMode == 1, "移动操作杆 (W)")) {
        gizmoMode = 1;
    }
    if (studio::widgets::RailIconButton("##railE", studio::icons::IconKind::RotateOrbit, gizmoMode == 2, "旋转操作杆 (E)")) {
        gizmoMode = 2;
    }

    // Target selector pill (40x28px) -> anchored 116px popover
    static constexpr const char* targetNames[] = {"灯光", "角色", "实景", "关节"};
    const float targetPadX = std::max(0.0f, (rects.leftRailWidth - studio::tokens::RailTargetWidth * uiScale) * 0.5f);
    ImGui::SetCursorPosX(targetPadX);
    const ImVec2 targetPos = ImGui::GetCursorScreenPos();
    if (studio::widgets::RailTargetButton(
            "##railTarget",
            targetNames[std::clamp(gizmoTarget, 0, 3)],
            "选择操作目标"
        ) || pendingOpenRailTargetPopup) {
        pendingOpenRailTargetPopup = false;
        ImGui::OpenPopup("##railTargetPopup");
    }

    ImGui::SetNextWindowPos(
        ImVec2(rects.leftRailRect.right() + studio::tokens::Space2Xs * uiScale, targetPos.y),
        ImGuiCond_Always
    );
    ImGui::SetNextWindowSize(ImVec2(studio::tokens::RailPopoverWidth * uiScale, 0.0f), ImGuiCond_Always);
    if (ImGui::BeginPopup("##railTargetPopup")) {
        for (int i = 0; i < 4; ++i) {
            if (ImGui::Selectable(targetNames[i], gizmoTarget == i)) {
                gizmoTarget = i;
            }
        }
        ImGui::EndPopup();
    }

    studio::widgets::HorizontalDivider();

    if (studio::widgets::RailIconButton("##railB", studio::icons::IconKind::Bone, bonePoints, "显示骨骼控制点 (B)", studio::widgets::ActiveTone::Cool)) {
        bonePoints = !bonePoints;
    }
    if (studio::widgets::RailIconButton("##railP", studio::icons::IconKind::Peaking, peakingEnabled, "峰值对焦辅助 (P)", studio::widgets::ActiveTone::Cool)) {
        peakingEnabled = !peakingEnabled;
    }
    if (studio::widgets::RailIconButton("##railAB", studio::icons::IconKind::SplitAB, splitEnabled, "调色前后 A/B 分屏", studio::widgets::ActiveTone::Cool)) {
        splitEnabled = !splitEnabled;
    }

    const ImVec2 gridPos = ImGui::GetCursorScreenPos();
    if (studio::widgets::RailIconButton("##railGrid", studio::icons::IconKind::Grid, compositionGrid != 0, "构图辅助线", studio::widgets::ActiveTone::Cool)) {
        ImGui::OpenPopup("##railGridPopup");
    }
    ImGui::SetNextWindowPos(
        ImVec2(rects.leftRailRect.right() + studio::tokens::Space2Xs * uiScale, gridPos.y),
        ImGuiCond_Always
    );
    ImGui::SetNextWindowSize(ImVec2(studio::tokens::RailPopoverWidth * uiScale, 0.0f), ImGuiCond_Always);
    if (ImGui::BeginPopup("##railGridPopup")) {
        static constexpr const char* gridNames[] = {"关闭", "三分线", "黄金分割", "中心十字"};
        for (int i = 0; i < 4; ++i) {
            if (ImGui::Selectable(gridNames[i], compositionGrid == i)) {
                compositionGrid = i;
            }
        }
        ImGui::EndPopup();
    }

    if (studio::widgets::RailIconButton("##railLight", studio::icons::IconKind::LightGuide, showLightGuides, "显示布光位置指引", studio::widgets::ActiveTone::Cool)) {
        showLightGuides = !showLightGuides;
    }

    ImGui::End();
    ImGui::PopStyleVar(5);
    ImGui::PopStyleColor();
}

void StudioUI::draw_tab_character() {
    auto& character = shotState.character;

    const float availW = ImGui::GetContentRegionAvail().x;
    import_button("vrm", availW);
    select_asset("角色模型", "assets/character", ".vrm", character.characterAsset);

    static constexpr const char* poses[] = {"站立", "放松", "招手", "侧身", "动态"};
    int pose = static_cast<int>(character.poseIndex);
    if (studio::widgets::LabeledCombo("姿势", &pose, poses, IM_ARRAYSIZE(poses))) {
        resetPhysics();
        character.poseIndex = static_cast<std::uint32_t>(pose);
    }
    studio::widgets::LabeledDragFloat3("角色位置", &character.position.x, 0.01f, 0.0f, 0.0f, "%.2f m");
    studio::widgets::LabeledSliderFloat("角色朝向", &character.yawDegrees, -180.0f, 180.0f, "%.1f deg");
    studio::widgets::LabeledSliderFloat("角色缩放", &character.scale, 0.50f, 2.00f, "%.2f×");

    static constexpr const char* gestures[] = {"自然微曲", "比耶", "轻握拳", "张手", "轻点"};
    studio::widgets::LabeledCombo("左手势", &character.leftHandGesture, gestures, IM_ARRAYSIZE(gestures));
    studio::widgets::LabeledCombo("右手势", &character.rightHandGesture, gestures, IM_ARRAYSIZE(gestures));

    const bool openJointNow = std::exchange(pendingOpenJointSection, false);
    if (studio::widgets::CollapsibleSection("关节微调", false, openJointNow)) {
        studio::widgets::LabeledCombo(
            "关节",
            &selectedBone,
            studio::presets::PoseBoneLabels.data(),
            static_cast<int>(studio::presets::PoseBoneLabels.size())
        );
        if (studio::widgets::LabeledDragFloat3("关节角度", &character.boneOffsets[selectedBone].x, 0.5f, -120.0f, 120.0f, "%.1f deg")) {
            resetPhysics();
        }
        const float gap = studio::tokens::Space2Xs * uiScale;
        const float btnW = std::floor((ImGui::GetContentRegionAvail().x - gap * 2.0f) / 3.0f);
        if (studio::widgets::SecondaryButton("镜像姿势", ImVec2(btnW, 0.0f))) {
            studio::mirrorPose(character);
            resetPhysics();
        }
        ImGui::SameLine(0.0f, gap);
        if (studio::widgets::SecondaryButton("重置关节", ImVec2(btnW, 0.0f))) {
            character.boneOffsets[selectedBone] = {};
            resetPhysics();
        }
        ImGui::SameLine(0.0f, gap);
        if (studio::widgets::SecondaryButton("清空微调", ImVec2(btnW, 0.0f))) {
            character.boneOffsets = {};
            resetPhysics();
        }
    }

    if (studio::widgets::CollapsibleSection("番剧着色", true)) {
        studio::widgets::LabeledSliderFloat("刘海柔影", &character.hairShadowStrength, 0.0f, 1.0f, "%.2f");
        studio::widgets::LabeledSliderFloat("刘海投影距离", &character.hairShadowOffset, 0.2f, 2.5f, "%.2f m");
        studio::widgets::LabeledSliderFloat("透刘海眉毛", &character.eyebrowThroughHair, 0.0f, 0.65f, "%.2f", 0, "归零", 0.0f);
        studio::widgets::LabeledSliderFloat("皮肤透光", &character.skinSssStrength, 0.0f, 1.0f, "%.2f");
        studio::widgets::LabeledSliderFloat("动态眼神光", &character.eyeSpecularIntensity, 0.0f, 1.0f, "%.2f");
        studio::widgets::LabeledSliderFloat("卡通阴影", &character.toonShadowStrength, 0.0f, 1.0f, "%.2f");
        studio::widgets::LabeledSliderFloat("明暗过渡", &character.toonTransitionSoftness, 0.0f, 0.35f, "%.2f");
        studio::widgets::LabeledCheckbox("轮廓描边", &character.outlineEnabled);
        if (character.outlineEnabled) {
            studio::widgets::LabeledSliderFloat("描边宽度", &character.outlineWidthPixels, 0.25f, 5.0f, "%.2f px");
            studio::widgets::ColorEdit3Linear("描边颜色", &character.outlineColor);
        }
    }

    studio::widgets::SectionHeader("表情与视线");
    static constexpr const char* expressions[] = {
        "自然", "喜悦", "生气", "忧伤", "温柔笑", "俏皮", "眨眼", "惊讶", "噘嘴"
    };
    int expression = static_cast<int>(character.expressionIndex);
    if (studio::widgets::LabeledCombo("快捷表情", &expression, expressions, IM_ARRAYSIZE(expressions))) {
        character.expressionIndex = static_cast<std::uint32_t>(expression);
        auto& w = character.expressionWeights;
        w.fill(0.0f);
        if (expression >= 1 && expression <= 4) w[expression - 1] = 1.0f;
        if (expression == 5) { w[0] = 0.35f; w[3] = 0.65f; }
        if (expression == 6) { w[5] = 1.0f; w[3] = 0.4f; }
        if (expression == 7) { w[4] = 0.85f; w[11] = 0.3f; }
        if (expression == 8) { w[1] = 0.4f; w[9] = 0.45f; }
    }
    if (studio::widgets::CollapsibleSection("自由表情混合", false)) {
        static constexpr const char* labels[] = {"喜悦", "生气", "忧伤", "微笑", "惊讶", "左眼", "右眼", "A", "I", "U", "E", "O"};
        for (int i = 0; i < 12; ++i) {
            studio::widgets::LabeledSliderFloat(labels[i], &character.expressionWeights[i], 0.0f, 1.0f, "%.2f");
        }
        if (studio::widgets::SecondaryButton("重置表情", ImVec2(-FLT_MIN, 0.0f))) {
            character.expressionWeights.fill(0.0f);
            character.expressionIndex = 0;
        }
    }
    studio::widgets::LabeledCheckbox("看向镜头", &character.lookAtCamera);
    if (!character.lookAtCamera) {
        ImGui::BeginDisabled(true);
    }
    studio::widgets::LabeledSliderFloat("视线强度", &character.lookAtWeight, 0.0f, 1.0f, "%.2f");
    if (!character.lookAtCamera) {
        ImGui::EndDisabled();
    }

    studio::widgets::SectionHeader("动态与风场");
    studio::widgets::LabeledCheckbox("呼吸微动", &character.breathingEnabled);
    studio::widgets::LabeledCheckbox("自然眨眼", &character.autoBlinkEnabled);
    if (studio::widgets::LabeledCheckbox("弹簧骨模拟", &character.springBoneEnabled)) {
        resetPhysics();
    }
    studio::widgets::LabeledSliderFloat("风力", &character.windStrength, 0.0f, 5.0f, "%.2f");
    studio::widgets::LabeledSliderFloat("风向", &character.windAzimuthDegrees, -180.0f, 180.0f, "%.1f deg");
    studio::widgets::LabeledSliderFloat("阵风扰动", &character.windTurbulence, 0.0f, 1.0f, "%.2f");
    if (studio::widgets::LabeledSliderFloat("阵风相位", &character.windPhaseSeconds, 0.0f, 30.0f, "%.1f s")) {
        resetPhysics();
    }
    {
        const float gap = studio::tokens::SpaceXs * uiScale;
        const float btnW = std::floor((ImGui::GetContentRegionAvail().x - gap) * 0.5f);
        if (studio::widgets::SecondaryButton(character.frozen ? "继续" : "定格", ImVec2(btnW, 0.0f), character.frozen)) {
            character.frozen = !character.frozen;
        }
        ImGui::SameLine(0.0f, gap);
        if (studio::widgets::SecondaryButton("重置物理", ImVec2(btnW, 0.0f))) {
            resetPhysics();
        }
    }

    studio::widgets::SectionHeader("角色资产信息");
    if (studio::widgets::BeginWell("##charInfoWell")) {
        if (characterLoaded) {
            if (ImGui::BeginTable("##charMetaTable", 4, ImGuiTableFlags_SizingStretchSame)) {
                ImGui::TableNextRow();
                auto metaCell = [&](int col, const char* key, const std::string& val, ImVec4 valCol) {
                    ImGui::TableSetColumnIndex(col);
                    ImGui::PushFont(fontSans, studio::tokens::FontSizeXs);
                    ImGui::PushStyleColor(ImGuiCol_Text, studio::tokens::Muted);
                    ImGui::TextUnformatted(key);
                    ImGui::PopStyleColor();
                    ImGui::PopFont();
                    ImGui::PushFont(fontMono, studio::tokens::FontSizeSm);
                    ImGui::PushStyleColor(ImGuiCol_Text, valCol);
                    ImGui::TextUnformatted(val.c_str());
                    ImGui::PopStyleColor();
                    ImGui::PopFont();
                };
                metaCell(0, "格式", characterAsset.vrm1 ? "VRM 1.0" : "VRM 0.x", studio::tokens::Ink);
                metaCell(1, "顶点", std::to_string(characterAsset.vertices.size()), studio::tokens::Cool);
                metaCell(2, "材质", std::to_string(characterAsset.materials.size()), studio::tokens::Cool);
                metaCell(3, "关节", std::to_string(characterAsset.joints.size()), studio::tokens::Cool);
                ImGui::EndTable();
            }
        } else {
            const float iconSz = studio::tokens::IconSizeSm * uiScale;
            const ImVec2 p = ImGui::GetCursorScreenPos();
            ImGui::Dummy(ImVec2(iconSz, iconSz));
            studio::icons::IconWarn(
                ImGui::GetWindowDrawList(),
                ImVec2(p.x + iconSz * 0.5f, p.y + iconSz * 0.5f),
                iconSz,
                studio::tokens::toU32(studio::tokens::Warn),
                uiScale
            );
            ImGui::SameLine(0.0f, studio::tokens::SpaceXs * uiScale);
            ImGui::PushStyleColor(ImGuiCol_Text, studio::tokens::Ink2);
            ImGui::TextWrapped("未加载角色模型 — 请将 VRM 0.x/1.0 拖入窗口或放入 assets/character/");
            ImGui::PopStyleColor();
        }
    }
    studio::widgets::EndWell();
}

void StudioUI::draw_tab_camera() {
    auto& camera = shotState.camera;

    studio::widgets::SectionHeader("快速取景", false);
    const float gap = studio::tokens::SpaceXs * uiScale;
    const float cellW = std::floor((ImGui::GetContentRegionAvail().x - gap) * 0.5f);
    for (std::size_t i = 0; i < studio::presets::FramingPresets.size(); ++i) {
        if (i % 2 == 1) ImGui::SameLine(0.0f, gap);
        const auto& f = studio::presets::FramingPresets[i];
        if (studio::widgets::SecondaryButton(f.label, ImVec2(cellW, 0.0f))) {
            const float gate = studio::croppedSensorGateMm(studio::outputAspect(shotState.output)).second;
            camera.focalLengthMm = f.lensMm;
            camera.target = {0.0f, f.centerY, 0.0f};
            camera.position = camera.target + glm::vec3(0.0f, 0.0f, f.heightMeters * f.lensMm / gate);
            const glm::vec4 eyePlane = studio::makeViewMatrix(camera) * glm::vec4(0.0f, 1.61f, 0.09f, 1.0f);
            camera.focusDistanceMeters = -eyePlane.z;
        }
    }

    int lensPreset = studio::presets::lensPresetIndex(camera.focalLengthMm);
    if (studio::widgets::LabeledCombo(
            "镜头预设",
            &lensPreset,
            studio::presets::LensPresetNames.data(),
            static_cast<int>(studio::presets::LensPresetNames.size())
        )) {
        if (lensPreset >= 0 && lensPreset < static_cast<int>(studio::presets::LensPresetValues.size())) {
            camera.focalLengthMm = studio::presets::LensPresetValues[static_cast<std::size_t>(lensPreset)];
        }
    }

    studio::widgets::SectionHeader("光学与对焦");
    studio::widgets::LabeledSliderFloat("焦距", &camera.focalLengthMm, 18.0f, 135.0f, "%.0f mm", ImGuiSliderFlags_Logarithmic);
    studio::widgets::LabeledSliderFloat("光圈", &camera.apertureFNumber, 1.2f, 16.0f, "f/%.1f", ImGuiSliderFlags_Logarithmic);
    studio::widgets::LabeledDragFloat("对焦距离", &camera.focusDistanceMeters, 0.02f, 0.05f, 100.0f, "%.2f m");
    studio::widgets::LabeledCheckbox("锁定对焦", &camera.focusLocked);

    studio::widgets::SectionHeader("机位与构图");
    static constexpr const char* gridNames[] = {"关闭", "三分线", "黄金分割", "中心十字"};
    studio::widgets::LabeledCombo("构图辅助", &compositionGrid, gridNames, IM_ARRAYSIZE(gridNames));
    studio::widgets::LabeledSliderFloat("镜头倾斜", &camera.rollDegrees, -45.0f, 45.0f, "%.1f deg", 0, "归零", 0.0f);
    studio::widgets::LabeledDragFloat3("机位", &camera.position.x, 0.02f, -50.0f, 50.0f, "%.2f m");
    studio::widgets::LabeledDragFloat3("目标点", &camera.target.x, 0.02f, -20.0f, 20.0f, "%.2f m");
}

void StudioUI::draw_tab_lighting() {
    studio::widgets::SectionHeader("预设方案", false);
    int lightPreset = studio::presets::lightPresetIndex(shotState.lights);
    if (studio::widgets::LabeledCombo(
            "布光预设",
            &lightPreset,
            studio::presets::LightPresetNames.data(),
            static_cast<int>(studio::presets::LightPresetNames.size())
        )) {
        if (lightPreset >= 0 && lightPreset < 4) {
            apply_light_preset(lightPreset);
        }
    }

    studio::widgets::SectionHeader("灯位选择");
    static constexpr const char* lightNames[] = {"主光", "补光", "轮廓光"};
    const bool lightEnabled[3] = {
        shotState.lights[0].enabled,
        shotState.lights[1].enabled,
        shotState.lights[2].enabled,
    };
    const float lightIntensities[3] = {
        shotState.lights[0].intensity,
        shotState.lights[1].intensity,
        shotState.lights[2].intensity,
    };
    selectedLight = studio::widgets::LightStatusStrip(lightNames, lightEnabled, lightIntensities, selectedLight);
    studio::widgets::LabeledCheckbox("显示灯位", &showLightGuides);

    studio::widgets::SectionHeader("当前灯光参数");
    studio::LightState& light = shotState.lights[static_cast<std::size_t>(selectedLight)];
    studio::widgets::LabeledCheckbox("启用", &light.enabled);
    studio::widgets::ColorEdit3Linear("灯光颜色", &light.color);
    studio::widgets::LabeledSliderFloat("光照强度", &light.intensity, 0.0f, 20.0f, "%.2f", ImGuiSliderFlags_Logarithmic);

    const glm::vec3 offset = light.position - light.target;
    float distance = glm::length(offset);
    float azimuth = glm::degrees(std::atan2(offset.x, offset.z));
    float elevation = glm::degrees(std::atan2(offset.y, std::hypot(offset.x, offset.z)));
    bool moved = studio::widgets::LabeledSliderFloat("方位角", &azimuth, -180.0f, 180.0f, "%.1f deg");
    moved |= studio::widgets::LabeledSliderFloat("仰角", &elevation, -89.0f, 89.0f, "%.1f deg");
    moved |= studio::widgets::LabeledSliderFloat("距离", &distance, 0.10f, 16.0f, "%.2f m");
    moved |= studio::widgets::LabeledSliderFloat("目标高度", &light.target.y, 0.0f, 4.0f, "%.2f m");
    if (moved) {
        const float a = glm::radians(azimuth);
        const float e = glm::radians(elevation);
        light.position = light.target + distance * glm::vec3(std::sin(a) * std::cos(e), std::sin(e), std::cos(a) * std::cos(e));
    }

    if (studio::widgets::CollapsibleSection("坐标微调", false)) {
        studio::widgets::LabeledDragFloat3("灯光坐标", &light.position.x, 0.01f, 0.0f, 0.0f, "%.2f m");
        studio::widgets::LabeledDragFloat3("照射目标", &light.target.x, 0.01f, 0.0f, 0.0f, "%.2f m");
    }

    if (selectedLight == 0) {
        studio::widgets::LabeledCheckbox("投影", &light.castsShadow);
        studio::widgets::LabeledSliderFloat("光源宽度", &light.widthMeters, 0.10f, 5.0f, "%.2f m");
        studio::widgets::LabeledSliderFloat("光源高度", &light.heightMeters, 0.10f, 5.0f, "%.2f m");
    }
}

void StudioUI::draw_tab_environment() {
    auto& environment = shotState.backdrop;
    int mode = static_cast<int>(environment.mode);

    studio::widgets::SectionHeader("环境模式", false);
    static constexpr const char* modeNames[] = {"无影墙", "全景外景", "3DGS 实景"};
    if (studio::widgets::LabeledCombo("环境模式", &mode, modeNames, IM_ARRAYSIZE(modeNames))) {
        environment.mode = static_cast<studio::BackgroundMode>(mode);
    }
    {
        const float gap = studio::tokens::SpaceXs * uiScale;
        const float btnW = std::floor((ImGui::GetContentRegionAvail().x - gap) * 0.5f);
        import_button("ply", btnW);
        ImGui::SameLine(0.0f, gap);
        import_button("hdr", btnW);
    }

    if (mode == 2) {
        studio::widgets::SectionHeader("3DGS 实景");
        select_asset("PLY 实景", "assets/splats", ".ply", environment.splatFile);
        if (studio::widgets::BeginWell("##splatStatsWell")) {
            if (ImGui::BeginTable("##splatMetaTable", 3, ImGuiTableFlags_SizingStretchSame)) {
                ImGui::TableNextRow();
                auto cell = [&](int col, const char* key, unsigned val, ImVec4 valCol) {
                    ImGui::TableSetColumnIndex(col);
                    ImGui::PushFont(fontSans, studio::tokens::FontSizeXs);
                    ImGui::PushStyleColor(ImGuiCol_Text, studio::tokens::Muted);
                    ImGui::TextUnformatted(key);
                    ImGui::PopStyleColor();
                    ImGui::PopFont();
                    ImGui::PushFont(fontMono, studio::tokens::FontSizeSm);
                    ImGui::PushStyleColor(ImGuiCol_Text, valCol);
                    ImGui::Text("%u", val);
                    ImGui::PopStyleColor();
                    ImGui::PopFont();
                };
                cell(0, "总高斯", splatScene.count, studio::tokens::Ink);
                cell(1, "可见", visibleSplats, studio::tokens::Cool);
                cell(2, "剔除", splatScene.count - visibleSplats, studio::tokens::Muted);
                ImGui::EndTable();
            }
        }
        studio::widgets::EndWell();

        studio::widgets::LabeledDragFloat3("实景位置", &environment.splatPosition.x, 0.01f, 0.0f, 0.0f, "%.2f m");
        studio::widgets::LabeledDragFloat3("实景旋转", &environment.splatRotationDegrees.x, 0.5f, 0.0f, 0.0f, "%.1f deg");
        if (studio::widgets::SecondaryButton("翻转 COLMAP 倒置 (Y-Down)", ImVec2(-FLT_MIN, 0.0f))) {
            environment.splatRotationDegrees.x = std::remainder(environment.splatRotationDegrees.x + 180.0f, 360.0f);
        }
        studio::widgets::LabeledDragFloat("实景缩放", &environment.splatScale, 0.01f, 0.05f, 50.0f, "%.2f×");
        studio::widgets::LabeledSliderFloat("实景曝光", &environment.splatExposureEv, -6.0f, 6.0f, "%+.2f EV");
        studio::widgets::LabeledSliderFloat("高斯不透明度", &environment.splatOpacityScale, 0.1f, 2.0f, "%.2f");
        studio::widgets::LabeledSliderFloat("高斯尺寸倍率", &environment.splatScaleBias, 0.25f, 2.5f, "%.2f×");
        studio::widgets::LabeledCheckbox("深度前后景遮挡", &environment.splatDepthOcclusion);
    }

    if (mode != 0) {
        studio::widgets::SectionHeader("HDRI 与探针");
        if (studio::widgets::BeginLabeledCombo("HDRI", environment.hdriFile.c_str())) {
            discoverEnvironments();
            for (const auto& file : hdriFiles) {
                if (ImGui::Selectable(file.c_str(), file == environment.hdriFile)) {
                    environment.hdriFile = file;
                    attemptedHdri.clear();
                }
            }
            studio::widgets::EndLabeledCombo();
        }
        studio::widgets::LabeledSliderFloat("全景旋转", &environment.hdriRotationDegrees, -180.0f, 180.0f, "%.1f deg");
        studio::widgets::LabeledSliderFloat("背景曝光", &environment.hdriExposureEv, -8.0f, 8.0f, "%+.2f EV");
        studio::widgets::LabeledSliderFloat("环境光强度", &environment.iblIntensity, 0.0f, 2.0f, "%.2f");
        studio::widgets::LabeledSliderFloat("环境探针强度", &environment.probeStrength, 0.0f, 2.0f, "%.2f");
        studio::widgets::LabeledSliderFloat("阴影环境染色", &environment.probeShadowTint, 0.0f, 1.0f, "%.2f");
        if (studio::widgets::SecondaryButton("刷新环境探针", ImVec2(-FLT_MIN, 0.0f))) {
            probeDirty = true;
        }
        if (studio::widgets::BeginWell("##probeWell")) {
            const float swatchSz = studio::tokens::ControlHeight * uiScale;
            ImGui::ColorButton(
                "探针主色",
                studio::tokens::toImVec4(studio::tokens::linearToSrgb(probeMean)),
                ImGuiColorEditFlags_NoTooltip,
                ImVec2(swatchSz, swatchSz)
            );
            ImGui::SameLine(0.0f, studio::tokens::SpaceSm * uiScale);
            if (ImGui::BeginTable("##probeMetaTable", 3, ImGuiTableFlags_SizingStretchSame)) {
                ImGui::TableNextRow();
                auto cell = [&](int col, const char* key, const char* val, ImVec4 valCol) {
                    ImGui::TableSetColumnIndex(col);
                    ImGui::PushFont(fontSans, studio::tokens::FontSizeXs);
                    ImGui::PushStyleColor(ImGuiCol_Text, studio::tokens::Muted);
                    ImGui::TextUnformatted(key);
                    ImGui::PopStyleColor();
                    ImGui::PopFont();
                    ImGui::PushFont(fontMono, studio::tokens::FontSizeSm);
                    ImGui::PushStyleColor(ImGuiCol_Text, valCol);
                    ImGui::TextUnformatted(val);
                    ImGui::PopStyleColor();
                    ImGui::PopFont();
                };
                char lumBuf[16], msBuf[16];
                std::snprintf(lumBuf, sizeof(lumBuf), "%.3f", glm::dot(probeMean, glm::vec3(0.2126f, 0.7152f, 0.0722f)));
                std::snprintf(msBuf, sizeof(msBuf), "%.1f ms", probeMs);
                cell(0, "来源", mode == 2 ? "3DGS" : "HDRI", studio::tokens::Ink);
                cell(1, "平均亮度", lumBuf, studio::tokens::Cool);
                cell(2, "重烘", msBuf, studio::tokens::Cool);
                ImGui::EndTable();
            }
        }
        studio::widgets::EndWell();

        static constexpr const char* groundNames[] = {"隐藏", "圆台", "阴影承接"};
        studio::widgets::LabeledCombo("地面", &environment.groundMode, groundNames, IM_ARRAYSIZE(groundNames));
    }

    studio::widgets::SectionHeader("背景与光影");
    int themeIdx = studio::presets::backdropThemeIndex(environment);
    if (studio::widgets::LabeledCombo(
            "背景主题",
            &themeIdx,
            studio::presets::BackdropThemeNames.data(),
            static_cast<int>(studio::presets::BackdropThemeNames.size())
        )) {
        if (themeIdx >= 0 && themeIdx < static_cast<int>(studio::presets::BackdropThemes.size())) {
            studio::presets::applyBackdropTheme(environment, themeIdx);
        }
    }
    studio::widgets::ColorEdit3Linear("背景色", &environment.color);
    studio::widgets::ColorEdit3Linear("地台色", &environment.pedestalColor);
    studio::widgets::LabeledSliderFloat("渐变", &environment.gradation, 0.0f, 3.0f, "%.2f");

    static constexpr const char* goboNames[] = {"无", "窗框", "百叶窗", "树影"};
    studio::widgets::LabeledCombo("主光遮片", &environment.goboMode, goboNames, IM_ARRAYSIZE(goboNames));
    if (environment.goboMode != 0) {
        studio::widgets::LabeledSliderFloat("图案缩放", &environment.goboScale, 0.25f, 6.0f, "%.2f");
        studio::widgets::LabeledSliderFloat("图案柔和度", &environment.goboSoftness, 0.0f, 1.0f, "%.2f");
    }

    studio::widgets::LabeledCheckbox("背景灯点", &environment.practicalsEnabled);
    if (environment.practicalsEnabled) {
        studio::widgets::LabeledSliderFloat("灯点色温", &environment.practicalKelvin, 2000.0f, 10000.0f, "%.0f K");
        studio::widgets::LabeledSliderFloat("灯点亮度", &environment.practicalIntensity, 0.0f, 24.0f, "%.2f");
    }
}

void StudioUI::draw_tab_color() {
    auto& optics = shotState.postProcess;

    studio::widgets::SectionHeader("曝光分布", false);
    showHistogram = true;
    if (studio::widgets::BeginWell("##histWell")) {
        ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 0.0f);
        ImGui::PushStyleColor(ImGuiCol_FrameBg, studio::tokens::Transparent);
        ImGui::PlotHistogram(
            "##hist",
            histogramBins.data(),
            kHistogramBinCount,
            0,
            nullptr,
            kHistogramMinRange,
            FLT_MAX,
            ImVec2(-FLT_MIN, studio::tokens::HistogramHeight * uiScale)
        );
        ImGui::PopStyleColor();
        ImGui::PopStyleVar();
    }
    studio::widgets::EndWell();
    studio::widgets::LabeledCheckbox("调色前后 A/B", &splitEnabled);

    studio::widgets::SectionHeader("色彩分级");
    int lookPreset = studio::presets::lookPresetIndex(shotState.colorGrade, optics);
    if (studio::widgets::LabeledCombo(
            "风格",
            &lookPreset,
            studio::presets::LookPresetNames.data(),
            static_cast<int>(studio::presets::LookPresetNames.size())
        )) {
        if (lookPreset >= 0 && lookPreset < 4) {
            apply_look_preset(lookPreset);
        }
    }
    import_button("cube", ImGui::GetContentRegionAvail().x);
    select_asset("胶片 LUT", "assets/luts", ".cube", optics.lutName);
    studio::widgets::LabeledSliderFloat("查表强度", &optics.lutIntensity, 0.0f, 1.0f, "%.2f");
    studio::widgets::LabeledSliderFloat("曝光", &shotState.colorGrade.exposureEv, -4.0f, 4.0f, "%+.2f EV");
    studio::widgets::LabeledSliderFloat("色温", &shotState.colorGrade.temperatureKelvin, 2000.0f, 12000.0f, "%.0f K");
    studio::widgets::LabeledSliderFloat("色调", &shotState.colorGrade.tint, -1.0f, 1.0f, "%+.2f");
    studio::widgets::LabeledSliderFloat("对比度", &shotState.colorGrade.contrast, 0.5f, 1.5f, "%.2f");
    studio::widgets::LabeledSliderFloat("饱和度", &shotState.colorGrade.saturation, 0.0f, 2.0f, "%.2f");
    studio::widgets::LabeledCheckbox("暗角", &optics.vignetteEnabled);
    if (optics.vignetteEnabled) {
        studio::widgets::LabeledSliderFloat("暗角强度", &optics.vignetteIntensity, 0.0f, 1.0f, "%.2f");
    }

    if (studio::widgets::CollapsibleSection("景深与辉光", true)) {
        studio::widgets::LabeledCheckbox("景深", &optics.depthOfFieldEnabled, "由相机页对焦距离、光圈与焦距共同控制");
        studio::widgets::LabeledCheckbox("辉光", &optics.bloomEnabled);
        if (optics.bloomEnabled) {
            studio::widgets::LabeledSliderFloat("辉光阈值", &optics.bloomThreshold, 0.0f, 4.0f, "%.2f");
            studio::widgets::LabeledSliderFloat("辉光强度", &optics.bloomIntensity, 0.0f, 1.0f, "%.2f");
        }
        static constexpr const char* bokehNames[] = {"圆形", "六边形", "心形"};
        studio::widgets::LabeledCombo("光圈形状", &optics.bokehShape, bokehNames, IM_ARRAYSIZE(bokehNames));
        studio::widgets::LabeledSliderFloat("胶片颗粒", &optics.filmGrainIntensity, 0.0f, 0.5f, "%.2f");
        studio::widgets::LabeledSliderFloat("边缘色散", &optics.chromaticAberration, 0.0f, 1.0f, "%.2f");
    }

    studio::widgets::SectionHeader("抗锯齿与接触遮蔽");
    static constexpr const char* aaNames[] = {"关闭", "2×", "4×", "8×"};
    int samples = optics.msaaSamples == 8 ? 3 : optics.msaaSamples == 4 ? 2 : (optics.msaaSamples == 2 ? 1 : 0);
    if (studio::widgets::LabeledCombo("抗锯齿", &samples, aaNames, IM_ARRAYSIZE(aaNames))) {
        optics.msaaSamples = 1 << samples;
    }
    studio::widgets::LabeledCheckbox("边缘后处理抗锯齿", &optics.edgeAA);
    studio::widgets::LabeledCheckbox("接触遮蔽 GTAO", &optics.aoEnabled);
    if (optics.aoEnabled) {
        studio::widgets::LabeledSliderFloat("遮蔽强度", &optics.aoIntensity, 0.0f, 1.0f, "%.2f");
        studio::widgets::LabeledSliderFloat("遮蔽半径", &optics.aoRadiusMeters, 0.05f, 1.0f, "%.2f m");
    }
}

void StudioUI::draw_tab_export() {
    studio::widgets::SectionHeader("静帧画幅与输出", false);
    int outputPreset = studio::presets::outputPresetIndex(shotState.output);
    if (studio::widgets::LabeledCombo(
            "画幅预设",
            &outputPreset,
            studio::presets::OutputFormatNames.data(),
            static_cast<int>(studio::presets::OutputFormatNames.size())
        )) {
        if (outputPreset >= 0 && outputPreset < static_cast<int>(studio::presets::OutputFormats.size())) {
            studio::presets::applyOutputPreset(shotState.output, outputPreset);
        }
    }

    static constexpr const char* ssNames[] = {"1×", "1.5×", "2×"};
    int ss = static_cast<int>((shotState.output.exportSupersample - 1.0f) * 2.0f);
    if (studio::widgets::LabeledCombo("PNG 导出超采样", &ss, ssNames, IM_ARRAYSIZE(ssNames))) {
        shotState.output.exportSupersample = 1.0f + static_cast<float>(ss) * 0.5f;
    }

    int outputWidth = static_cast<int>(shotState.output.width);
    int outputHeight = static_cast<int>(shotState.output.height);
    if (studio::widgets::LabeledInputInt("宽度", &outputWidth, 0, 0, "px")) {
        shotState.output.width = static_cast<std::uint32_t>(std::max(outputWidth, 1));
    }
    if (studio::widgets::LabeledInputInt("高度", &outputHeight, 0, 0, "px")) {
        shotState.output.height = static_cast<std::uint32_t>(std::max(outputHeight, 1));
    }

    if (studio::widgets::BeginWell("##aspectWell")) {
        ImGui::PushStyleColor(ImGuiCol_Text, studio::tokens::Muted);
        ImGui::TextUnformatted("画幅比例");
        ImGui::PopStyleColor();
        ImGui::SameLine();
        char aspectBuf[24];
        std::snprintf(aspectBuf, sizeof(aspectBuf), "%.3f", studio::outputAspect(shotState.output));
        ImGui::PushFont(fontMono, studio::tokens::FontSizeSm);
        const float valW = ImGui::CalcTextSize(aspectBuf).x;
        ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - valW));
        ImGui::PushStyleColor(ImGuiCol_Text, studio::tokens::Cool);
        ImGui::TextUnformatted(aspectBuf);
        ImGui::PopStyleColor();
        ImGui::PopFont();
    }
    studio::widgets::EndWell();

    if (studio::widgets::SecondaryButton(
            "导出静帧 PNG (F12)",
            ImVec2(-FLT_MIN, 0.0f),
            false,
            true,
            studio::icons::IconKind::Aperture,
            clip != nullptr,
            "正在导出动态短片…"
        )) {
        exportRequested = true;
        editorStatus = "正在渲染成片…";
    }

    if (studio::widgets::CollapsibleSection("动态短片导出", true)) {
        static constexpr const char* motions[] = {"静止吹风", "缓慢推进", "弧线摇移", "轻柔抬镜", "360° 环绕"};
        studio::widgets::LabeledCombo("运镜", &clipPreset, motions, IM_ARRAYSIZE(motions));
        studio::widgets::LabeledSliderFloat("时长", &clipSeconds, 2.0f, 6.0f, "%.1f s");
        int fps = clipFps == 24 ? 0 : clipFps == 30 ? 1 : 2;
        static constexpr const char* rates[] = {"24", "30", "60"};
        if (studio::widgets::LabeledCombo("帧率", &fps, rates, IM_ARRAYSIZE(rates))) {
            clipFps = fps == 0 ? 24 : fps == 1 ? 30 : 60;
        }
        static constexpr const char* sizes[] = {"沿用输出尺寸", "720p", "1080p"};
        studio::widgets::LabeledCombo("短片分辨率", &clipResolution, sizes, IM_ARRAYSIZE(sizes));
        studio::widgets::LabeledCheckbox("随运镜保持焦点", &trackClipFocus);

        if (lastClip.empty()) {
            if (studio::widgets::SecondaryButton("导出 MP4 短片", ImVec2(-FLT_MIN, 0.0f), false, false, studio::icons::IconKind::Aperture, clip != nullptr, "正在导出动态短片…")) {
                clipRequested = true;
            }
        } else {
            const float gap = studio::tokens::SpaceXs * uiScale;
            const float btnW = std::floor((ImGui::GetContentRegionAvail().x - gap) * 0.5f);
            if (studio::widgets::SecondaryButton("导出 MP4 短片", ImVec2(btnW, 0.0f), false, false, studio::icons::IconKind::Aperture, clip != nullptr, "正在导出动态短片…")) {
                clipRequested = true;
            }
            ImGui::SameLine(0.0f, gap);
            if (studio::widgets::SecondaryButton("打开短片目录", ImVec2(btnW, 0.0f), false, true, studio::icons::IconKind::Folder)) {
                ShellExecuteW(nullptr, L"open", lastClip.parent_path().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            }
        }
    }

    studio::widgets::SectionHeader("方案管理");
    import_button("json", ImGui::GetContentRegionAvail().x);
    draw_shot_library("内置方案", "assets/shots");
    draw_shot_library("已存方案", "shots");

    const std::string validHelper = shotName[0] != '\0'
        ? (std::string("保存至 shots/") + shotName + ".json")
        : "保存至 shots/<名称>.json";
    const char* helperText = shotNameInvalid
        ? "文件名无效：不能为空且不能包含 / \\ : * ? \" < > |"
        : validHelper.c_str();
    if (studio::widgets::LabeledInputText("方案名称", shotName, sizeof(shotName), "输入方案文件名…", shotNameInvalid, helperText)) {
        if (studio::presets::isValidShotName(shotName)) {
            shotNameInvalid = false;
            inlineErrorTriggered = false;
        }
    }

    {
        const float gap = studio::tokens::Space2Xs * uiScale;
        const float btnW = std::floor((ImGui::GetContentRegionAvail().x - gap * 2.0f) / 3.0f);
        if (studio::widgets::SecondaryButton("保存命名", ImVec2(btnW, 0.0f))) {
            const std::string name(shotName);
            if (!studio::presets::isValidShotName(name)) {
                shotNameInvalid = true;
                inlineErrorTriggered = true;
                editorStatus = "文件名无效：含路径分隔符或保留字符。";
            } else {
                shotNameInvalid = false;
                inlineErrorTriggered = false;
                std::error_code ec;
                std::filesystem::create_directories("shots", ec);
                auto path = std::filesystem::path("shots") / pathFromUtf8(name);
                if (path.extension() != ".json") path += ".json";
                std::string reason;
                if (ec) {
                    editorStatus = ec.message();
                } else if (studio::saveShot(shotState, path, reason)) {
                    mark_active_shot(path);
                    editorStatus = "已保存：" + name;
                } else {
                    editorStatus = reason;
                }
            }
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
            ImGui::SetItemTooltip("保存命名方案至 shots/ 目录");
        }
        ImGui::SameLine(0.0f, gap);
        if (studio::widgets::SecondaryButton("保存默认", ImVec2(btnW, 0.0f))) {
            std::string error;
            if (studio::saveShot(shotState, "shot.json", error)) {
                mark_active_shot("shot.json");
                editorStatus = "已保存 shot.json";
            } else {
                editorStatus = error;
            }
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
            ImGui::SetItemTooltip("保存 shot.json");
        }
        ImGui::SameLine(0.0f, gap);
        if (studio::widgets::SecondaryButton("读取默认", ImVec2(btnW, 0.0f))) {
            std::string error;
            editorStatus = load_editor_shot("shot.json", error) ? "已读取 shot.json" : error;
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
            ImGui::SetItemTooltip("读取 shot.json");
        }
    }
    if (inlineErrorTriggered && captureUiActive) {
        ImGui::SetScrollHereY(1.0f);
    }
}

void StudioUI::draw_inspector(const studio::layout::WorkspaceRects& rects) {
    if (rects.inspectorRect.w <= 1.0f || rects.inspectorRect.h <= 1.0f) {
        return;
    }
    ImGui::SetNextWindowPos({rects.inspectorRect.x, rects.inspectorRect.y}, ImGuiCond_Always);
    ImGui::SetNextWindowSize({rects.inspectorRect.w, rects.inspectorRect.h}, ImGuiCond_Always);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, studio::tokens::Paper2);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, studio::tokens::RadiusDock);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));

    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoDecoration |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoScrollWithMouse;

    if (!ImGui::Begin("##inspector", nullptr, flags)) {
        ImGui::End();
        ImGui::PopStyleVar(3);
        ImGui::PopStyleColor();
        return;
    }

    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddLine(
        {rects.inspectorRect.x, rects.inspectorRect.y},
        {rects.inspectorRect.x, rects.inspectorRect.bottom()},
        studio::tokens::toU32(studio::tokens::Rule),
        studio::tokens::BorderHairline
    );

    auto tabFlags = [&](int idx) -> ImGuiTabItemFlags {
        return pendingTabSelect == idx ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None;
    };

    const float padSm = studio::tokens::SpaceSm * uiScale;
    const float tabTopPad = studio::tokens::SpaceXs * uiScale;
    ImGui::SetCursorPos(ImVec2(padSm, tabTopPad));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(studio::tokens::Space2Xs * uiScale, 0.0f));

    int activeTab = -1;
    if (ImGui::BeginTabBar("##inspectorTabs", ImGuiTabBarFlags_None)) {
        struct TabDef {
            const char* label;
            const char* tooltip;
        };
        static constexpr TabDef tabs[6] = {
            {"角色", "角色与表演"},
            {"相机", "相机与构图"},
            {"布光", "三点布光"},
            {"环境", "环境与实景"},
            {"调色", "调色与光学"},
            {"导出", "导出与方案"},
        };
        for (int i = 0; i < 6; ++i) {
            const bool selected = ImGui::BeginTabItem(tabs[i].label, nullptr, tabFlags(i));
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip)) {
                ImGui::SetItemTooltip("%s", tabs[i].tooltip);
            }
            if (selected) {
                activeTab = i;
                ImGui::EndTabItem();
            }
        }
        ImGui::EndTabBar();
        pendingTabSelect = -1;
    }
    ImGui::PopStyleVar(); // ItemSpacing

    const float statusH = studio::tokens::StatusBarHeight * uiScale;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(padSm, padSm));
    if (ImGui::BeginChild("##tabBody", ImVec2(0.0f, -statusH), ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_NavFlattened)) {
        if (pendingFocusInspector) {
            ImGui::SetWindowFocus();
            pendingFocusInspector = false;
        }
        ImGuiWindow* bodyWin = ImGui::GetCurrentWindow();
        if (bodyWin->ScrollbarY) {
            const float extraRight = studio::tokens::Space2Xs * uiScale;
            bodyWin->WorkRect.Max.x -= extraRight;
            bodyWin->ContentRegionRect.Max.x -= extraRight;
        }
        static constexpr const char* tabHeadings[6] = {
            "角色与表演", "相机与构图", "三点布光", "环境与实景", "调色与光学", "导出与方案"
        };
        if (activeTab >= 0 && activeTab < 6) {
            ImGui::PushFont(fontSans, studio::tokens::FontSizeLg);
            ImGui::PushStyleColor(ImGuiCol_Text, studio::tokens::Ink);
            ImGui::TextUnformatted(tabHeadings[activeTab]);
            ImGui::PopStyleColor();
            ImGui::PopFont();
            studio::widgets::HorizontalDivider();
            ImGui::Dummy(ImVec2(0.0f, studio::tokens::Space2Xs * uiScale));

            switch (activeTab) {
            case 0: draw_tab_character(); break;
            case 1: draw_tab_camera(); break;
            case 2: draw_tab_lighting(); break;
            case 3: draw_tab_environment(); break;
            case 4: draw_tab_color(); break;
            case 5: draw_tab_export(); break;
            default: break;
            }
            ImGui::Dummy(ImVec2(0.0f, studio::tokens::SpaceXs * uiScale));
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(); // WindowPadding

    studio::widgets::StatusBar(editorStatus);

    ImGui::End();
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor();
}

void StudioUI::draw_modals() {
    const ImGuiViewport* vp = ImGui::GetMainViewport();
    const ImVec2 center = vp ? vp->GetCenter() : ImVec2(0.0f, 0.0f);

    if (clip) {
        ImGui::OpenPopup("##clipProgressModal");
        ImGui::SetNextWindowPos(center, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSize(ImVec2(studio::tokens::ClipModalWidth * uiScale, 0.0f), ImGuiCond_Always);
        ImGui::PushStyleColor(ImGuiCol_PopupBg, studio::tokens::Paper2);
        ImGui::PushStyleColor(ImGuiCol_Border, studio::tokens::Rule2);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(studio::tokens::SpaceMd * uiScale, studio::tokens::SpaceMd * uiScale));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, studio::tokens::RadiusPanel * uiScale);
        if (ImGui::BeginPopupModal(
                "##clipProgressModal",
                nullptr,
                ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoTitleBar
            )) {
            ImGui::PushFont(fontSans, studio::tokens::FontSizeLg);
            ImGui::PushStyleColor(ImGuiCol_Text, studio::tokens::Ink);
            ImGui::TextUnformatted("正在导出动态短片");
            ImGui::PopStyleColor();
            ImGui::PopFont();

            studio::widgets::HorizontalDivider();
            ImGui::Dummy(ImVec2(0.0f, studio::tokens::Space2Xs * uiScale));

            const unsigned total = std::max(clip->count, 1u);
            const float progress = std::clamp(static_cast<float>(clip->frame) / static_cast<float>(total), 0.0f, 1.0f);
            char numBuf[32], pctBuf[16];
            std::snprintf(numBuf, sizeof(numBuf), "%u / %u", clip->frame, clip->count);
            std::snprintf(pctBuf, sizeof(pctBuf), "%.0f%%", progress * 100.0f);

            const float rowY = ImGui::GetCursorPosY();
            const float mdH = ImGui::GetTextLineHeight();
            ImGui::PushFont(fontMono, studio::tokens::FontSizeXl);
            const float xlH = ImGui::GetTextLineHeight();
            const float pctW = ImGui::CalcTextSize(pctBuf).x;
            ImGui::PopFont();
            const float baseOff = std::max(0.0f, (xlH - mdH) * 0.65f);

            ImGui::SetCursorPosY(rowY + baseOff);
            ImGui::PushStyleColor(ImGuiCol_Text, studio::tokens::Ink2);
            ImGui::TextUnformatted("第");
            ImGui::PopStyleColor();

            ImGui::SameLine(0.0f, studio::tokens::Space2Xs * uiScale);
            ImGui::SetCursorPosY(rowY);
            ImGui::PushFont(fontMono, studio::tokens::FontSizeXl);
            ImGui::PushStyleColor(ImGuiCol_Text, studio::tokens::Ink);
            ImGui::TextUnformatted(numBuf);
            ImGui::PopStyleColor();
            ImGui::PopFont();

            ImGui::SameLine(0.0f, studio::tokens::Space2Xs * uiScale);
            ImGui::SetCursorPosY(rowY + baseOff);
            ImGui::PushStyleColor(ImGuiCol_Text, studio::tokens::Ink2);
            ImGui::TextUnformatted("帧");
            ImGui::PopStyleColor();

            ImGui::SameLine();
            ImGui::SetCursorPosY(rowY);
            ImGui::PushFont(fontMono, studio::tokens::FontSizeXl);
            ImGui::SetCursorPosX(std::max(ImGui::GetCursorPosX(), ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - pctW));
            ImGui::PushStyleColor(ImGuiCol_Text, studio::tokens::Cool);
            ImGui::TextUnformatted(pctBuf);
            ImGui::PopStyleColor();
            ImGui::PopFont();

            ImGui::Dummy(ImVec2(0.0f, studio::tokens::SpaceXs * uiScale));
            studio::widgets::ProgressBarAccent(progress);
            ImGui::Dummy(ImVec2(0.0f, studio::tokens::SpaceXs * uiScale));

            const std::string outStr = pathToUtf8String(clip->output.filename());
            ImGui::PushFont(fontSans, studio::tokens::FontSizeXs);
            ImGui::PushStyleColor(ImGuiCol_Text, studio::tokens::Muted);
            ImGui::TextUnformatted(outStr.empty() ? "exports/clip.mp4" : outStr.c_str());
            ImGui::PopStyleColor();
            ImGui::PopFont();

            ImGui::Dummy(ImVec2(0.0f, studio::tokens::SpaceMd * uiScale));
            if (studio::widgets::SecondaryButton("取消 (Esc)", ImVec2(-FLT_MIN, 0.0f))) {
                cancelClip = true;
            }
            ImGui::EndPopup();
        }
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor(2);
    } else if (!importError.empty()) {
        ImGui::OpenPopup("##importErrorModal");
        ImGui::SetNextWindowPos(center, ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::SetNextWindowSizeConstraints(
            ImVec2(studio::tokens::ErrorModalMinWidth * uiScale, 0.0f),
            ImVec2(studio::tokens::ErrorModalWidth * uiScale, FLT_MAX)
        );
        ImGui::PushStyleColor(ImGuiCol_PopupBg, studio::tokens::Paper2);
        ImGui::PushStyleColor(ImGuiCol_Border, studio::tokens::Rule2);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(studio::tokens::SpaceMd * uiScale, studio::tokens::SpaceMd * uiScale));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, studio::tokens::RadiusPanel * uiScale);
        if (ImGui::BeginPopupModal(
                "##importErrorModal",
                nullptr,
                ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_AlwaysAutoResize
            )) {
            const float iconSz = studio::tokens::IconSizeLg * uiScale;
            const ImVec2 iconPos = ImGui::GetCursorScreenPos();
            ImGui::Dummy(ImVec2(iconSz, studio::tokens::FontSizeLg * uiScale));
            studio::icons::IconError(
                ImGui::GetWindowDrawList(),
                ImVec2(iconPos.x + iconSz * 0.5f, iconPos.y + studio::tokens::FontSizeLg * 0.5f * uiScale),
                iconSz,
                studio::tokens::toU32(studio::tokens::Error),
                uiScale
            );
            ImGui::SameLine(0.0f, studio::tokens::SpaceXs * uiScale);
            ImGui::PushFont(fontSans, studio::tokens::FontSizeLg);
            ImGui::PushStyleColor(ImGuiCol_Text, studio::tokens::Ink);
            ImGui::TextUnformatted("导入失败");
            ImGui::PopStyleColor();
            ImGui::PopFont();

            studio::widgets::HorizontalDivider();
            ImGui::Dummy(ImVec2(0.0f, studio::tokens::SpaceXs * uiScale));

            ImGui::PushStyleColor(ImGuiCol_Text, studio::tokens::Ink2);
            ImGui::TextWrapped("%s", importError.c_str());
            ImGui::PopStyleColor();

            ImGui::Dummy(ImVec2(0.0f, studio::tokens::SpaceXs * uiScale));
            ImGui::PushFont(fontSans, studio::tokens::FontSizeXs);
            ImGui::PushStyleColor(ImGuiCol_Text, studio::tokens::Muted);
            ImGui::TextWrapped("请检查文件路径或格式（支持 .vrm / .ply / .hdr / .cube / .json）。");
            ImGui::PopStyleColor();
            ImGui::PopFont();

            ImGui::Dummy(ImVec2(0.0f, studio::tokens::SpaceMd * uiScale));
            if (studio::widgets::PrimaryButton("确定 (Esc)", ImVec2(-FLT_MIN, 0.0f))) {
                importError.clear();
                ImGui::CloseCurrentPopup();
            }
            ImGui::EndPopup();
        }
        ImGui::PopStyleVar(2);
        ImGui::PopStyleColor(2);
    }
}

void StudioUI::draw_editor_panel() {
    const auto rects = current_workspace_rects();
    draw_top_bar(rects);
    draw_left_rail(rects);
    draw_inspector(rects);
}

void StudioUI::begin_editor_frame() {
    if (refreshFilm) {
        refresh_film();
        if (shutterTime) shutterTime = SDL_GetTicks();
    }
    ImGui_ImplVulkan_NewFrame();
    ImGui_ImplSDL3_NewFrame();
    ImGuiIO& io = ImGui::GetIO();
    if (captureUiActive) {
        io.DisplaySize = {static_cast<float>(captureLogicalW), static_cast<float>(captureLogicalH)};
        io.DisplayFramebufferScale = {captureDpiScale, captureDpiScale};
    }
    update_ui_scale();
    studio::widgets::SetFonts(fontSans, fontMono);

    if (gizmoTarget == 3 && prevGizmoTarget != 3) {
        pendingOpenJointSection = true;
    }
    prevGizmoTarget = gizmoTarget;

    ImGui::NewFrame();
    showHistogram = false;

    if (editorVisible) {
        draw_editor_panel();
        draw_viewfinder();
        draw_film();
    } else {
        draw_viewfinder();
    }
    draw_modals();

    needBoneWorld = editorVisible && (bonePoints || gizmoTarget == 3);
    previewPeaking = editorVisible && peakingEnabled;
    previewSplit = !clip && splitEnabled;
    ImGui::Render();
}

void StudioUI::draw_gizmo(ImVec2 lo, ImVec2 hi) {
    const glm::vec2 origin(lo.x, lo.y), size(hi.x - lo.x, hi.y - lo.y);
    const auto matrix = studio::makeProjectionMatrix(shotState.camera, studio::outputAspect(shotState.output)) *
                        studio::makeViewMatrix(shotState.camera);
    auto project = [&](glm::vec3 p) {
        const auto h = matrix * glm::vec4(p, 1.0f);
        if (!(h.w > 0.001f)) return glm::vec2(-100000.0f);
        return origin + size * (glm::vec2(h) / h.w + 1.0f) * 0.5f;
    };
    auto im = [](glm::vec2 p) { return ImVec2(p.x, p.y); };
    auto* draw = ImGui::GetBackgroundDrawList();
    draw->PushClipRect(lo, hi, true);
    auto& io = ImGui::GetIO();
    const glm::vec2 mouse(io.MousePos.x, io.MousePos.y);
    const glm::vec2 delta(io.MouseDelta.x, io.MouseDelta.y);
    const bool modalOpen = (clip != nullptr) || !importError.empty();
    bool click = !modalOpen && std::exchange(pendingClick, false) &&
        glm::all(glm::greaterThanEqual(mouse, origin)) && glm::all(glm::lessThan(mouse, origin + size));
    if (!ImGui::IsMouseDown(0) || modalOpen) {
        dragAxis = -1;
        splitDragging = false;
    }

    if (splitEnabled) {
        const float line = lo.x + size.x * splitFraction;
        if (click && std::abs(mouse.x - line) < kSplitHitHalfWidth * uiScale) {
            splitDragging = true;
            click = false;
        }
        if (splitDragging) {
            splitFraction = std::clamp((mouse.x - lo.x) / std::max(size.x, 1.0f), 0.0f, 1.0f);
        }
        draw->AddLine({line, lo.y}, {line, hi.y}, studio::tokens::toU32(studio::tokens::SplitLine), kSplitLineWidth * uiScale);
    }

    if (bonePoints && characterLoaded) {
        for (std::size_t i = 0; i < boneWorld.size(); ++i) {
            if (!std::isfinite(boneWorld[i][3].x)) continue;
            const auto at = project(glm::vec3(boneWorld[i][3]));
            const bool isSelected = (static_cast<int>(i) == selectedBone);
            const ImU32 boneCol = studio::tokens::toU32(
                isSelected ? studio::tokens::BonePointSelected : studio::tokens::BonePoint
            );
            const float radius = (isSelected ? kBoneRadiusSelected : kBoneRadiusDefault) * uiScale;
            draw->AddCircleFilled(im(at), radius + kBoneRingPadding * uiScale, studio::tokens::toU32(studio::tokens::Paper3));
            draw->AddCircleFilled(im(at), radius, boneCol);
            if (click && glm::distance(at, mouse) < kGizmoBoneHitRadius * uiScale) {
                selectedBone = static_cast<int>(i);
                gizmoTarget = 3;
                gizmoMode = 2;
                click = false;
            }
        }
    }

    if (gizmoMode == 0 && click) {
        focusRequested = true;
    }

    auto& c = shotState.character;
    auto& env = shotState.backdrop;
    auto& position = gizmoTarget == 0 ? shotState.lights[selectedLight].position :
                     gizmoTarget == 1 ? c.position : env.splatPosition;
    glm::vec3 pivot = gizmoTarget == 3 ? glm::vec3(boneWorld[selectedBone][3]) : position;
    if (gizmoTarget == 1) pivot.y += c.scale * 0.92f;
    const glm::vec2 center = project(pivot);
    const ImU32 colors[] = {
        studio::tokens::toU32(studio::tokens::GizmoX),
        studio::tokens::toU32(studio::tokens::GizmoY),
        studio::tokens::toU32(studio::tokens::GizmoZ),
    };
    const float scale = std::max(0.001f, (matrix * glm::vec4(pivot, 1.0f)).w) * 2.0f /
        (size.y * std::abs(studio::makeProjectionMatrix(shotState.camera, studio::outputAspect(shotState.output))[1][1]));
    auto distanceToSegment = [&](glm::vec2 a, glm::vec2 b) {
        const glm::vec2 d = b - a;
        const float t = std::clamp(glm::dot(mouse - a, d) / std::max(0.001f, glm::dot(d, d)), 0.0f, 1.0f);
        return glm::distance(mouse, a + d * t);
    };

    if (gizmoMode == 1 && gizmoTarget != 3) {
        if (click && glm::distance(mouse, center) < kGizmoHitRadius * uiScale) {
            dragAxis = 3;
            click = false;
        }
        draw->AddCircle(
            im(center),
            kGizmoCenterRingRadius * uiScale,
            studio::tokens::toU32(studio::tokens::GizmoCenterRing),
            16,
            kGizmoStroke * uiScale
        );
        const float shaftPx = kGizmoShaftScale * uiScale;
        for (int i = 0; i < 3; ++i) {
            glm::vec3 axis(0.0f);
            axis[i] = 1.0f;
            const auto end = project(pivot + axis * scale * shaftPx);
            const auto shaft = end - center;
            if (glm::length(shaft) < 2.0f * uiScale) continue;
            const auto unit = glm::normalize(shaft);
            const auto normal = glm::vec2(-unit.y, unit.x);
            draw->AddLine(im(center), im(end), colors[i], kGizmoStroke * uiScale);
            draw->AddTriangleFilled(
                im(end),
                im(end - (kGizmoArrowLen * uiScale) * unit + (kGizmoArrowHalfW * uiScale) * normal),
                im(end - (kGizmoArrowLen * uiScale) * unit - (kGizmoArrowHalfW * uiScale) * normal),
                colors[i]
            );
            if (click && distanceToSegment(center, end) < kGizmoSegmentHitRadius * uiScale) {
                dragAxis = i;
                click = false;
            } else if (dragAxis == i) {
                position += axis * (glm::dot(delta, shaft) / glm::dot(shaft, shaft) * scale * shaftPx);
            }
        }
        if (dragAxis == 3) {
            const auto axes = glm::transpose(glm::mat3(studio::makeViewMatrix(shotState.camera)));
            position += scale * (axes[0] * delta.x - axes[1] * delta.y);
        }
    }

    if (gizmoMode == 2 && gizmoTarget != 0 && std::isfinite(pivot.x)) {
        float nearest = kGizmoRingNearest * uiScale;
        float hitAngle = 0.0f;
        int hit = -1;
        const float ringPx = kGizmoRingScale * uiScale;
        auto pointOnRing = [&](int axis, float angle) {
            glm::vec3 ring(0.0f);
            ring[(axis + 1) % 3] = std::cos(angle);
            ring[(axis + 2) % 3] = std::sin(angle);
            if (gizmoTarget == 3) ring = glm::normalize(glm::mat3(boneWorld[selectedBone]) * ring);
            return project(pivot + ring * (scale * ringPx));
        };
        for (int i = 0; i < 3; ++i) {
            if (gizmoTarget == 1 && i != 1) continue;
            auto prev = pointOnRing(i, 0.0f);
            for (int k = 1; k <= 64; ++k) {
                const float angle = static_cast<float>(k) * 6.2831853f / 64.0f;
                const auto p = pointOnRing(i, angle);
                draw->AddLine(im(prev), im(p), colors[i], kGizmoStroke * uiScale);
                const float dist = distanceToSegment(prev, p);
                if (dist < nearest) {
                    nearest = dist;
                    hit = i;
                    hitAngle = angle - 0.0491f;
                }
                prev = p;
            }
        }
        if (click && hit >= 0) {
            dragAxis = hit;
            ringAngle = hitAngle;
        } else if (dragAxis >= 0 && dragAxis < 3) {
            const auto tangent = (pointOnRing(dragAxis, ringAngle + 0.025f) - pointOnRing(dragAxis, ringAngle - 0.025f)) / 0.05f;
            const float step = std::clamp(glm::dot(delta, tangent) / std::max(36.0f, glm::dot(tangent, tangent)), -0.5f, 0.5f);
            ringAngle += step;
            const float angle = glm::degrees(step);
            if (gizmoTarget == 1) c.yawDegrees = std::remainder(c.yawDegrees + angle, 360.0f);
            if (gizmoTarget == 2) env.splatRotationDegrees[dragAxis] += angle;
            if (gizmoTarget == 3 && angle != 0.0f) {
                auto& offsetVal = c.boneOffsets[selectedBone][dragAxis];
                offsetVal = std::clamp(offsetVal + angle, -120.0f, 120.0f);
                resetPhysics();
            }
        }
    }

    draw->PopClipRect();
}

void StudioUI::draw_viewfinder() {
    const auto vp = calculate_photo_viewport().viewport;
    const auto& io = ImGui::GetIO();
    const float sx = io.DisplaySize.x / static_cast<float>(std::max(swapchainExtent.width, 1u));
    const float sy = io.DisplaySize.y / static_cast<float>(std::max(swapchainExtent.height, 1u));
    const ImVec2 lo(vp.x * sx, vp.y * sy);
    const ImVec2 hi((vp.x + vp.width) * sx, (vp.y + vp.height) * sy);
    if (hi.x - lo.x < kViewfinderMinSize * uiScale || hi.y - lo.y < kViewfinderMinSize * uiScale) {
        pendingClick = false;
        return;
    }

    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    if (editorVisible) {
        draw_gizmo(lo, hi);
    } else if (splitEnabled) {
        draw->PushClipRect(lo, hi, true);
        const float line = lo.x + (hi.x - lo.x) * splitFraction;
        draw->AddLine({line, lo.y}, {line, hi.y}, studio::tokens::toU32(studio::tokens::SplitLine), kSplitLineWidth * uiScale);
        draw->PopClipRect();
    }

    draw->PushClipRect(lo, hi, true);
    const ImU32 gridInk = studio::tokens::toU32(studio::tokens::ViewfinderGrid);
    const ImU32 gridShadow = studio::tokens::toU32(studio::tokens::ViewfinderGridShadow);
    const float lineW = studio::tokens::BorderHairline;
    const float haloW = lineW + studio::tokens::Space3Xs * uiScale;
    if (compositionGrid == 1 || compositionGrid == 2) {
        const float split = compositionGrid == 1 ? 1.0f / 3.0f : 0.381966f;
        for (float fraction : {split, 1.0f - split}) {
            const float x = std::round(lo.x + (hi.x - lo.x) * fraction);
            const float y = std::round(lo.y + (hi.y - lo.y) * fraction);
            draw->AddLine({x, lo.y}, {x, hi.y}, gridShadow, haloW);
            draw->AddLine({lo.x, y}, {hi.x, y}, gridShadow, haloW);
            draw->AddLine({x, lo.y}, {x, hi.y}, gridInk, lineW);
            draw->AddLine({lo.x, y}, {hi.x, y}, gridInk, lineW);
        }
    } else if (compositionGrid == 3) {
        const float x = std::round((lo.x + hi.x) * 0.5f);
        const float y = std::round((lo.y + hi.y) * 0.5f);
        const float arm = kCenterCrossHalf * uiScale;
        draw->AddLine({x - arm, y}, {x + arm, y}, gridShadow, haloW);
        draw->AddLine({x, y - arm}, {x, y + arm}, gridShadow, haloW);
        draw->AddLine({x - arm, y}, {x + arm, y}, gridInk, lineW);
        draw->AddLine({x, y - arm}, {x, y + arm}, gridInk, lineW);
    }

    if (SDL_GetTicks() < focusMarkerUntil) {
        const float x = lo.x + focusMarkerUv.x * (hi.x - lo.x);
        const float y = lo.y + focusMarkerUv.y * (hi.y - lo.y);
        const float half = kFocusReticleHalf * uiScale;
        draw->AddRect(
            {x - half, y - half},
            {x + half, y + half},
            studio::tokens::toU32(studio::tokens::FocusReticle),
            kFocusReticleRounding * uiScale,
            0,
            kFocusReticleStroke * uiScale
        );
        char distance[32];
        std::snprintf(distance, sizeof(distance), "%.2f m", focusMarkerMeters);
        ImGui::PushFont(fontMono, studio::tokens::FontSizeSm);
        draw->AddText(
            {x + kFocusTextOffsetX * uiScale, y + kFocusTextOffsetY * uiScale},
            studio::tokens::toU32(studio::tokens::Ink),
            distance
        );
        ImGui::PopFont();
    }

    const auto elapsed = SDL_GetTicks() - shutterTime;
    if (shutterTime && elapsed < static_cast<Uint64>(studio::tokens::ShutterFlashSeconds * 1000.0f)) {
        const float tNorm = static_cast<float>(elapsed) / (studio::tokens::ShutterFlashSeconds * 1000.0f);
        draw->AddRectFilled(lo, hi, studio::tokens::toU32(studio::tokens::shutterFlashColor(tNorm)));
    }

    if (!editorVisible || !showLightGuides) {
        draw->PopClipRect();
        return;
    }

    const auto matrix = studio::makeProjectionMatrix(shotState.camera, studio::outputAspect(shotState.output)) *
                        studio::makeViewMatrix(shotState.camera);
    auto project = [&](glm::vec3 p) {
        const glm::vec4 h = matrix * glm::vec4(p, 1.0f);
        const glm::vec2 ndc = glm::vec2(h) / std::max(h.w, 0.001f);
        return glm::vec2(lo.x, lo.y) + (ndc + 1.0f) * 0.5f * glm::vec2(hi.x - lo.x, hi.y - lo.y);
    };
    static constexpr const char* names[] = {"主光", "补光", "轮廓光"};
    const float guideLen = kLightGuideVectorLen * uiScale;
    const ImU32 haloCol = studio::tokens::toU32(studio::tokens::withAlpha(studio::tokens::Paper3, 0.90f));
    const ImU32 pillBgCol = studio::tokens::toU32(studio::tokens::LightGuidePillBg);
    const ImU32 pillBorderCol = studio::tokens::toU32(studio::tokens::LightGuidePillBorder);
    const ImU32 pillInkCol = studio::tokens::toU32(studio::tokens::Ink);
    ImGui::PushFont(fontSans, studio::tokens::FontSizeXs);
    for (unsigned i = 0; i < shotState.lights.size(); ++i) {
        const auto& light = shotState.lights[i];
        if (!light.enabled) continue;
        const auto p = glm::clamp(
            project(light.position),
            glm::vec2(lo.x + kLightGuideMinInsetX * uiScale, lo.y + kLightGuideInsetY * uiScale),
            glm::vec2(hi.x - kLightGuideMaxInsetX * uiScale, hi.y - kLightGuideInsetY * uiScale)
        );
        const auto direction = project(light.target) - p;
        const auto end = p + direction * (guideLen / std::max(glm::length(direction), guideLen));
        const ImU32 color = studio::tokens::toU32(studio::tokens::toImVec4(studio::tokens::linearToSrgb(light.color), 0.95f));
        const float outlinePad = studio::tokens::LightGuideOutlinePad * uiScale;

        draw->AddLine({p.x, p.y}, {end.x, end.y}, haloCol, kLightGuideLineStroke * uiScale + outlinePad);
        draw->AddCircle({p.x, p.y}, kLightGuideRadius * uiScale, haloCol, 16, kLightGuideStroke * uiScale + outlinePad);
        draw->AddLine({p.x, p.y}, {end.x, end.y}, color, kLightGuideLineStroke * uiScale);
        draw->AddCircle({p.x, p.y}, kLightGuideRadius * uiScale, color, 16, kLightGuideStroke * uiScale);

        const ImVec2 textSz = ImGui::CalcTextSize(names[i]);
        const float dotR = studio::tokens::LightGuideDotRadius * uiScale;
        const float dotGap = studio::tokens::LightGuideDotGap * uiScale;
        const float padX = studio::tokens::LightGuidePillPadX * uiScale;
        const float padY = studio::tokens::LightGuidePillPadY * uiScale;
        const float pillW = padX * 2.0f + dotR * 2.0f + dotGap + textSz.x;
        const float pillH = std::max(textSz.y, dotR * 2.0f) + padY * 2.0f;
        const float margin = studio::tokens::Space2Xs * uiScale;
        const float maxPillX = std::max(lo.x + margin, hi.x - margin - pillW);
        const float maxPillY = std::max(lo.y + margin, hi.y - margin - pillH);
        const float pillX = std::clamp(p.x + kLightGuideTextOffsetX * uiScale, lo.x + margin, maxPillX);
        const float pillY = std::clamp(p.y - pillH * 0.5f, lo.y + margin, maxPillY);
        const ImVec2 pillMin(pillX, pillY);
        const ImVec2 pillMax(pillX + pillW, pillY + pillH);
        const float pillRound = pillH * 0.5f;

        draw->AddRectFilled(pillMin, pillMax, pillBgCol, pillRound);
        draw->AddRect(pillMin, pillMax, pillBorderCol, pillRound, 0, studio::tokens::BorderHairline);
        draw->AddCircleFilled(ImVec2(pillMin.x + padX + dotR, (pillMin.y + pillMax.y) * 0.5f), dotR, color);
        draw->AddText(
            ImVec2(pillMin.x + padX + dotR * 2.0f + dotGap, pillMin.y + (pillH - textSz.y) * 0.5f),
            pillInkCol,
            names[i]
        );
    }
    ImGui::PopFont();
    draw->PopClipRect();
}

bool StudioUI::resolve_focus_from_depth(std::string& message) {
    if (!depthInitialized) {
        message = "首帧渲染后即可点击对焦。";
        return false;
    }
    if (depthFormat != VK_FORMAT_D32_SFLOAT) {
        message = "当前显卡需要 D32 深度缓冲才能点击对焦。";
        return false;
    }

    const float scaleX = static_cast<float>(swapchainExtent.width) / static_cast<float>(std::max(windowSize.x, 1));
    const float scaleY = static_cast<float>(swapchainExtent.height) / static_cast<float>(std::max(windowSize.y, 1));
    const glm::vec2 framebufferClick{focusClickPixels.x * scaleX, focusClickPixels.y * scaleY};
    const PhotoViewport photo = calculate_photo_viewport();
    const float right = photo.viewport.x + photo.viewport.width;
    const float bottom = photo.viewport.y + photo.viewport.height;
    if (framebufferClick.x < photo.viewport.x || framebufferClick.x >= right ||
        framebufferClick.y < photo.viewport.y || framebufferClick.y >= bottom) {
        message = "请点击取景框内的对焦点。";
        return false;
    }

    const float u = (framebufferClick.x - photo.viewport.x) / photo.viewport.width;
    const float v = (framebufferClick.y - photo.viewport.y) / photo.viewport.height;
    const std::int32_t pixelX = std::clamp(
        static_cast<std::int32_t>(u * previewExtent.width),
        0,
        static_cast<std::int32_t>(previewExtent.width) - 1
    );
    const std::int32_t pixelY = std::clamp(
        static_cast<std::int32_t>(v * previewExtent.height),
        0,
        static_cast<std::int32_t>(previewExtent.height) - 1
    );

    VkBuffer readback = VK_NULL_HANDLE;
    VmaAllocation readbackAllocation = VK_NULL_HANDLE;
    VmaAllocationInfo readbackInfo{};
    VkBufferCreateInfo bufferCI{};
    bufferCI.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    const int x0 = std::max(0, pixelX - 3), y0 = std::max(0, pixelY - 3);
    const int width = std::min(static_cast<int>(previewExtent.width), pixelX + 4) - x0;
    const int height = std::min(static_cast<int>(previewExtent.height), pixelY + 4) - y0;
    bufferCI.size = 49 * sizeof(float);
    bufferCI.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    VmaAllocationCreateInfo allocationCI{};
    allocationCI.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
    allocationCI.usage = VMA_MEMORY_USAGE_AUTO;
    chk(vmaCreateBuffer(allocator, &bufferCI, &allocationCI, &readback, &readbackAllocation, &readbackInfo));

    immediate_submit([&](VkCommandBuffer cb) {
        VkImageMemoryBarrier2 toTransfer{};
        toTransfer.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
        toTransfer.srcStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
        toTransfer.srcAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
        toTransfer.dstStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
        toTransfer.dstAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT;
        toTransfer.oldLayout = VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL;
        toTransfer.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        toTransfer.image = depthImage;
        toTransfer.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        toTransfer.subresourceRange.levelCount = 1;
        toTransfer.subresourceRange.layerCount = 1;
        VkDependencyInfo toTransferDependency{};
        toTransferDependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
        toTransferDependency.imageMemoryBarrierCount = 1;
        toTransferDependency.pImageMemoryBarriers = &toTransfer;
        vkCmdPipelineBarrier2(cb, &toTransferDependency);

        VkBufferImageCopy copy{};
        copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        copy.imageSubresource.layerCount = 1;
        copy.imageOffset = {x0, y0, 0};
        copy.imageExtent = {static_cast<uint32_t>(width), static_cast<uint32_t>(height), 1};
        vkCmdCopyImageToBuffer(cb, depthImage, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readback, 1, &copy);

        VkImageMemoryBarrier2 toSample{};
        toSample.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2;
        toSample.srcStageMask = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
        toSample.srcAccessMask = VK_ACCESS_2_TRANSFER_READ_BIT;
        toSample.dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
        toSample.dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
        toSample.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
        toSample.newLayout = VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL;
        toSample.image = depthImage;
        toSample.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
        toSample.subresourceRange.levelCount = 1;
        toSample.subresourceRange.layerCount = 1;
        VkDependencyInfo toSampleDependency{};
        toSampleDependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
        toSampleDependency.imageMemoryBarrierCount = 1;
        toSampleDependency.pImageMemoryBarriers = &toSample;
        vkCmdPipelineBarrier2(cb, &toSampleDependency);
    });

    chk(vmaInvalidateAllocation(allocator, readbackAllocation, 0, VK_WHOLE_SIZE));
    const float* depths = static_cast<const float*>(readbackInfo.pMappedData);
    float deviceDepth = depths[(pixelY - y0) * width + pixelX - x0];
    auto valid = [](float z) { return z >= 0.0f && z < 0.99999f; };
    if (!valid(deviceDepth)) {
        std::vector<float> nearby;
        std::copy_if(depths, depths + width * height, std::back_inserter(nearby), valid);
        std::sort(nearby.begin(), nearby.end());
        if (!nearby.empty()) {
            deviceDepth = 0.5f * (nearby[(nearby.size() - 1) / 2] + nearby[nearby.size() / 2]);
        }
    }
    vmaDestroyBuffer(allocator, readback, readbackAllocation);

    const float nearPlane = shotState.camera.nearPlaneMeters;
    const float farPlane = shotState.camera.farPlaneMeters;
    const float focusDistance = !valid(deviceDepth)
        ? 50.0f
        : (nearPlane * farPlane) / std::max(farPlane - deviceDepth * (farPlane - nearPlane), 0.00001f);
    focusMarkerUv = {u, v};
    focusMarkerUntil = SDL_GetTicks() + 1500;
    focusMarkerMeters = focusDistance;
    shotState.camera.focusDistanceMeters = focusDistance;
    shotState.camera.focusLocked = true;
    std::ostringstream status;
    status << "对焦距离 " << std::fixed << std::setprecision(2) << focusDistance << " m";
    message = valid(deviceDepth) ? status.str() : "已对焦至远景 · 50 m";
    return true;
}

void StudioUI::handle_events(bool& quit) {
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        if (editorInitialized) {
            ImGui_ImplSDL3_ProcessEvent(&event);
        }
        if (clip &&
            event.type != SDL_EVENT_QUIT &&
            event.type != SDL_EVENT_WINDOW_RESIZED &&
            event.type != SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED &&
            event.type != SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED &&
            event.type != SDL_EVENT_USER) {
            if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE) {
                cancelClip = true;
            }
            continue;
        }
        if (event.type == SDL_EVENT_DROP_FILE && event.drop.data) {
            import_file(pathFromUtf8(event.drop.data));
        }
        if (event.type == SDL_EVENT_USER && event.user.code == 0x251) {
            std::unique_ptr<ImportDialogResult> result(static_cast<ImportDialogResult*>(event.user.data1));
            if (clip) continue;
            if (result->error.empty()) {
                import_file(pathFromUtf8(result->path));
            } else {
                importError = result->error;
            }
        }
        if (event.type == SDL_EVENT_QUIT) {
            quit = true;
        }

        if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat &&
            (event.key.mod & SDL_KMOD_CTRL) && !ImGui::GetIO().WantTextInput) {
            if (event.key.key == SDLK_Z) apply_history(false);
            if (event.key.key == SDLK_Y) apply_history(true);
        }
        if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat &&
            event.key.key == SDLK_SPACE && !ImGui::GetIO().WantTextInput) {
            shotState.character.frozen = !shotState.character.frozen;
        }
        if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat && event.key.key == SDLK_TAB) {
            editorVisible = !editorVisible;
            pendingClick = false;
            dragAxis = -1;
            splitDragging = false;
        }
        if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_ESCAPE) {
            if (!importError.empty()) {
                importError.clear();
            } else if (editorInitialized &&
                       (ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel) ||
                        ImGui::GetIO().WantTextInput)) {
                // Let ImGui dismiss open popup/combo or exit text input.
            } else {
                quit = true;
            }
        }
        if (event.type == SDL_EVENT_KEY_DOWN && event.key.key == SDLK_F12) {
            exportRequested = true;
            editorStatus = "正在渲染成片…";
        }

        const bool captureMouse = editorVisible && ImGui::GetIO().WantCaptureMouse;
        const bool captureKeyboard = editorVisible && ImGui::GetIO().WantCaptureKeyboard;

        if (editorVisible && event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat &&
            !ImGui::GetIO().WantTextInput && !(event.key.mod & SDL_KMOD_CTRL)) {
            switch (event.key.key) {
            case SDLK_Q: gizmoMode = 0; break;
            case SDLK_W: gizmoMode = 1; break;
            case SDLK_E: gizmoMode = 2; break;
            case SDLK_B: bonePoints = !bonePoints; break;
            case SDLK_P: peakingEnabled = !peakingEnabled; break;
            default: break;
            }
        }
        if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN &&
            event.button.button == SDL_BUTTON_LEFT &&
            !captureMouse) {
            focusClickPixels = {event.button.x, event.button.y};
            if (editorVisible) pendingClick = true;
            else focusRequested = true;
        }

        if (event.type == SDL_EVENT_MOUSE_MOTION && !captureMouse) {
            glm::vec3 forward = shotState.camera.target - shotState.camera.position;
            const float distance = glm::length(forward);
            if (distance > 0.001f && (event.motion.state & SDL_BUTTON_RMASK)) {
                forward /= distance;
                const glm::quat yaw = glm::angleAxis(-event.motion.xrel * 0.004f, glm::normalize(shotState.camera.up));
                glm::vec3 offset = yaw * (shotState.camera.position - shotState.camera.target);
                const glm::vec3 yawForward = glm::normalize(-offset);
                const glm::vec3 right = glm::normalize(glm::cross(yawForward, shotState.camera.up));
                const glm::quat pitch = glm::angleAxis(-event.motion.yrel * 0.004f, right);
                const glm::vec3 candidate = pitch * offset;
                const glm::vec3 candidateForward = glm::normalize(-candidate);
                if (std::abs(glm::dot(candidateForward, glm::normalize(shotState.camera.up))) < 0.985f) {
                    offset = candidate;
                }
                shotState.camera.position = shotState.camera.target + offset;
                if (!shotState.camera.focusLocked) {
                    shotState.camera.focusDistanceMeters = distance;
                }
            } else if (distance > 0.001f && (event.motion.state & SDL_BUTTON_MMASK)) {
                const glm::mat3 cameraAxes = glm::transpose(glm::mat3(studio::makeViewMatrix(shotState.camera)));
                const glm::vec3 right = cameraAxes[0];
                const glm::vec3 cameraUp = cameraAxes[1];
                const glm::vec3 translation =
                    (-event.motion.xrel * right + event.motion.yrel * cameraUp) * distance * 0.0015f;
                shotState.camera.position += translation;
                shotState.camera.target += translation;
            }
        }

        if (event.type == SDL_EVENT_MOUSE_WHEEL && !captureMouse) {
            glm::vec3 forward = shotState.camera.target - shotState.camera.position;
            const float distance = glm::length(forward);
            if (distance > 0.001f) {
                forward /= distance;
                const float step = std::min(event.wheel.y * 0.35f, distance - 0.1f);
                shotState.camera.position += forward * step;
                if (!shotState.camera.focusLocked) {
                    shotState.camera.focusDistanceMeters = studio::distanceToFocusPoint(shotState.camera, shotState.camera.target);
                }
            }
        }

        if (event.type == SDL_EVENT_KEY_DOWN && !captureKeyboard) {
            if (event.key.key == SDLK_PLUS || event.key.key == SDLK_KP_PLUS) {
                shaderData.selected = shaderData.selected < 2 ? shaderData.selected + 1 : 0;
            }
            if (event.key.key == SDLK_MINUS || event.key.key == SDLK_KP_MINUS) {
                shaderData.selected = shaderData.selected > 0 ? shaderData.selected - 1 : 2;
            }
        }

        if (event.type == SDL_EVENT_WINDOW_RESIZED ||
            event.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) {
            updateSwapchain = true;
        }
        if (event.type == SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED) {
            updateSwapchain = true;
            refresh_dpi_scale();
        }
    }
}

void StudioUI::recreate_swapchain() {
    chk(SDL_GetWindowSize(window, &windowSize.x, &windowSize.y));
    int pixelW = 0;
    int pixelH = 0;
    chk(SDL_GetWindowSizeInPixels(window, &pixelW, &pixelH));
    if (windowSize.x == 0 || windowSize.y == 0 || pixelW == 0 || pixelH == 0) {
        return;
    }

    chk(vkDeviceWaitIdle(device));
    refresh_dpi_scale();

    if (editorVulkanInitialized) {
        release_film_bindings();
        ImGui_ImplVulkan_Shutdown();
        editorVulkanInitialized = false;
    }

    const auto oldSwapchain = swapchain;
    destroy_swapchain_resources();
    create_swapchain(oldSwapchain);
    vkDestroySwapchainKHR(device, oldSwapchain, nullptr);
    create_depth_resources();
    create_hdr_color_resources();
    update_post_descriptor();
    create_sync_objects_for_swapchain_images();
    if (editorInitialized) {
        init_editor_vulkan_backend();
    }
}

void StudioUI::cleanup() {
    if (device) {
        chk(vkDeviceWaitIdle(device));
    }

    shutdown_editor();
    for (auto& frame : filmFrames) {
        release_texture(frame.thumbnail);
    }
    destroy_renderer();
    destroy_assets();
    destroy_context();
}

void StudioUI::composite_editor(VkCommandBuffer cb) {
    ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), cb);
}

bool StudioUI::run_ui_capture(std::string& error) {
    captureLogicalW = cliOptions.windowWidth > 0 ? cliOptions.windowWidth : 1280;
    captureLogicalH = cliOptions.windowHeight > 0 ? cliOptions.windowHeight : 720;
    captureDpiScale = cliOptions.dpiScaleOverride > 0.0f ? cliOptions.dpiScaleOverride : 1.0f;
    captureUiActive = true;
    dpiScale = captureDpiScale;
    themeApplied = false;
    reducedMotion = cliOptions.reducedMotion || reducedMotion;

    int targetTab = cliOptions.uiTab;
    switch (cliOptions.uiState) {
    case UiCaptureState::Default:
        editorVisible = true;
        filmOpen = true;
        refreshFilm = true;
        break;
    case UiCaptureState::Viewfinder:
        editorVisible = false;
        break;
    case UiCaptureState::FilmEmpty:
        editorVisible = true;
        filmOpen = true;
        refreshFilm = false;
        chk(vkDeviceWaitIdle(device));
        release_film_bindings();
        for (auto& frame : filmFrames) {
            release_texture(frame.thumbnail);
        }
        filmFrames.clear();
        break;
    case UiCaptureState::FilmOpen:
        editorVisible = true;
        filmOpen = true;
        refresh_film();
        if (filmFrames.empty()) {
            struct SynthThumb {
                const char* name;
                int w;
                int h;
                std::uint8_t r0, g0, b0;
                std::uint8_t r1, g1, b1;
            };
            const SynthThumb synths[] = {
                {"exports/synth_01.png", 1280, 720, 42, 68, 108, 224, 152, 92},
                {"exports/synth_02.png", 1080, 1350, 78, 52, 96, 136, 194, 240},
            };
            for (const auto& s : synths) {
                const int tw = 128;
                const int th = std::max(1, tw * s.h / s.w);
                std::vector<std::uint8_t> rgba(static_cast<std::size_t>(tw) * th * 4u);
                for (int y = 0; y < th; ++y) {
                    const float ty = static_cast<float>(y) / static_cast<float>(std::max(th - 1, 1));
                    for (int x = 0; x < tw; ++x) {
                        const float tx = static_cast<float>(x) / static_cast<float>(std::max(tw - 1, 1));
                        const std::size_t idx = (static_cast<std::size_t>(y) * tw + x) * 4u;
                        rgba[idx + 0] = static_cast<std::uint8_t>(s.r0 + (s.r1 - s.r0) * tx);
                        rgba[idx + 1] = static_cast<std::uint8_t>(s.g0 + (s.g1 - s.g0) * ty);
                        rgba[idx + 2] = static_cast<std::uint8_t>(s.b0 + (s.b1 - s.b0) * (1.0f - tx));
                        rgba[idx + 3] = 255;
                    }
                }
                auto& frame = filmFrames.emplace_back();
                frame.path = s.name;
                frame.width = s.w;
                frame.height = s.h;
                create_rgba_texture(frame.thumbnail, tw, th, VK_FORMAT_R8G8B8A8_SRGB, rgba.data(), rgba.size());
            }
            bind_film();
        }
        refreshFilm = false;
        break;
    case UiCaptureState::FilmCollapsed:
        editorVisible = true;
        filmOpen = false;
        refreshFilm = false;
        break;
    case UiCaptureState::RailPopover:
        editorVisible = true;
        filmOpen = true;
        refreshFilm = true;
        break;
    case UiCaptureState::Gizmo:
        editorVisible = true;
        gizmoMode = 1;
        gizmoTarget = 1;
        showLightGuides = true;
        compositionGrid = 1;
        break;
    case UiCaptureState::Bones:
        editorVisible = true;
        bonePoints = true;
        gizmoTarget = 3;
        gizmoMode = 2;
        needBoneWorld = true;
        break;
    case UiCaptureState::AbSplit:
        editorVisible = true;
        splitEnabled = true;
        splitFraction = 0.5f;
        if (targetTab < 0) targetTab = 4;
        break;
    case UiCaptureState::ModalClip:
        editorVisible = true;
        clip = std::make_unique<ClipJob>();
        clip->frame = 27;
        clip->count = 90;
        clip->output = "exports/clip_0001.mp4";
        break;
    case UiCaptureState::ModalError:
        editorVisible = true;
        importError = "无法解析所选文件：文件格式损坏或不受支持。";
        break;
    case UiCaptureState::InlineError:
        editorVisible = true;
        if (targetTab < 0) targetTab = 5;
        std::snprintf(shotName, sizeof(shotName), "bad/name*");
        shotNameInvalid = true;
        inlineErrorTriggered = true;
        editorStatus = "文件名无效：含路径分隔符或保留字符。";
        break;
    case UiCaptureState::FocusNav:
        editorVisible = true;
        ImGui::GetIO().ConfigNavCursorVisibleAlways = true;
        break;
    }

    pendingTabSelect = targetTab;

    const bool ok = capture_ui_to(
        cliOptions.captureUiPath,
        captureLogicalW,
        captureLogicalH,
        captureDpiScale,
        cliOptions.uiFrames,
        [&](int frame) {
            if (cliOptions.uiState == UiCaptureState::RailPopover && frame == 2) {
                pendingOpenRailTargetPopup = true;
            } else if (cliOptions.uiState == UiCaptureState::FocusNav) {
                ImGuiIO& io = ImGui::GetIO();
                io.ConfigNavCursorVisibleAlways = true;
                if (frame == 1) {
                    pendingFocusInspector = true;
                } else if (frame == 2) {
                    io.AddKeyEvent(ImGuiKey_DownArrow, true);
                } else if (frame == 3) {
                    io.AddKeyEvent(ImGuiKey_DownArrow, false);
                }
            }
            begin_editor_frame();
        },
        error
    );

    captureUiActive = false;
    return ok;
}
