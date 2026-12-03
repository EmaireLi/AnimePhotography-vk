#pragma once

#include "app/render_pipeline.h"
#include "app/studio_tokens.h"
#include "studio/camera_motion.h"

#include <windows.h>
#include <shellapi.h>
#include <imgui.h>
#include <imgui_impl_sdl3.h>
#include <imgui_impl_vulkan.h>

#include <optional>
#include <string>
#include <vector>

class StudioUI : protected RenderPipeline {
protected:
    struct ClipJob {
        studio::ShotState anchor{}, state{};
        ExportResources resources{};
        std::vector<uint8_t> pixels;
        std::filesystem::path output, staging;
        HANDLE process = nullptr, pipe = nullptr;
        unsigned frame = 0, count = 0;
        bool sequence = false;
    };
    std::unique_ptr<ClipJob> clip;
    int clipPreset = 0, clipFps = 30, clipResolution = 0;
    unsigned clipShortEdge = 0;
    float clipSeconds = 3.0f;
    bool trackClipFocus = true, clipRequested = false, cancelClip = false, clipFailed = false;
    std::filesystem::path clipPath, lastClip;
    bool start_clip(const std::filesystem::path&);
    void step_clip();
    void finish_clip(bool publish);

    bool editorInitialized = false;
    bool editorVulkanInitialized = false;
    bool editorVisible = true;
    bool exportRequested = false;
    bool focusRequested = false;
    glm::vec2 focusClickPixels{0.0f};

    struct FilmFrame {
        std::filesystem::path path;
        int width = 0, height = 0;
        Texture thumbnail{};
        VkDescriptorSet descriptor{};
    };
    std::vector<FilmFrame> filmFrames;
    bool refreshFilm = true, filmOpen = true;
    Uint64 shutterTime = 0;

    std::vector<studio::ShotState> undoStack, redoStack;
    std::optional<studio::ShotState> dragStart;
    bool historyApplied = false;

    int selectedBone = 4, selectedLight = 0, gizmoMode = 0, gizmoTarget = 1, dragAxis = -1;
    int prevGizmoTarget = 1;
    bool pendingOpenJointSection = false;
    float ringAngle = 0.0f;
    bool bonePoints = false, splitDragging = false, pendingClick = false;
    bool peakingEnabled = false, splitEnabled = false;

    std::string importError;
    void import_file(const std::filesystem::path&);
    void import_button(const char* extension, float width = 0.0f);
    void draw_gizmo(ImVec2 lo, ImVec2 hi);

    bool showLightGuides = false;
    int compositionGrid = 0;
    glm::vec2 focusMarkerUv{};
    float focusMarkerMeters = 0.0f;
    Uint64 focusMarkerUntil = 0;

    std::vector<std::uint32_t> imguiFragSpirv;
    ImFont* fontSans = nullptr;
    ImFont* fontMono = nullptr;
    float dpiScale = 1.0f;
    float uiScale = 1.0f;
    bool themeApplied = false;
    bool reducedMotion = false;

    bool captureUiActive = false;
    int captureLogicalW = 1280;
    int captureLogicalH = 720;
    float captureDpiScale = 1.0f;
    int pendingTabSelect = -1;
    bool pendingFocusInspector = false;
    bool pendingOpenRailTargetPopup = false;
    char shotName[128] = "";
    bool shotNameInvalid = false;
    bool inlineErrorTriggered = false;

    std::string activeShotName;
    std::optional<studio::ShotState> activeShotBaseline;

    float current_dpi_scale() const;
    void refresh_dpi_scale();
    void update_ui_scale();
    void load_studio_fonts();
    studio::layout::WorkspaceRects current_workspace_rects() const;
    StageRect stage_safe_rect_pixels() const override;
    bool run_ui_capture(std::string& error);

    static void imgui_check_vk_result(VkResult result);
    void release_film_bindings();
    void bind_film();
    void refresh_film();
    void draw_film();
    void init_editor_vulkan_backend();
    void init_editor();
    void shutdown_editor();
    void apply_look_preset(int preset);
    void apply_light_preset(int preset);
    void apply_history(bool redo);
    void track_edit(const studio::ShotState& before, bool active);
    void mark_active_shot(const std::filesystem::path& path);
    bool load_editor_shot(const std::filesystem::path& path, std::string& reason);

    void draw_shot_library(const char* label, const std::filesystem::path& directory);
    void draw_shot_switcher_dropdown(float switcherWidth = 0.0f);
    void select_asset(const char* label, const char* folder, const char* extension, std::string& selected);

    void draw_top_bar(const studio::layout::WorkspaceRects& rects);
    void draw_left_rail(const studio::layout::WorkspaceRects& rects);
    void draw_inspector(const studio::layout::WorkspaceRects& rects);
    void draw_tab_character();
    void draw_tab_camera();
    void draw_tab_lighting();
    void draw_tab_environment();
    void draw_tab_color();
    void draw_tab_export();
    void draw_modals();

    void draw_editor_panel();
    void begin_editor_frame();
    void draw_viewfinder();
    bool resolve_focus_from_depth(std::string& message);
    void handle_events(bool& quit);
    void recreate_swapchain();
    void cleanup();
    void composite_editor(VkCommandBuffer) override;
};
