#pragma once

#include <imgui.h>
#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace studio::tokens {

// ---------------------------------------------------------------------------
// 1. Console Color Tokens (OKLCH -> sRGB [0,1] and Linear FP32)
// ---------------------------------------------------------------------------

// Surfaces (cool-graphite hue 250 deg, C = 0.007 - 0.010)
inline constexpr ImVec4 Paper3{0.0250f, 0.0329f, 0.0426f, 1.0f};
inline constexpr ImVec4 Paper{0.0503f, 0.0617f, 0.0738f, 1.0f};
inline constexpr ImVec4 Paper2{0.0833f, 0.0968f, 0.1112f, 1.0f};
inline constexpr ImVec4 Paper2Hi{0.1226f, 0.1383f, 0.1551f, 1.0f};
inline constexpr ImVec4 Scrim{0.0250f, 0.0329f, 0.0426f, 0.72f};

inline constexpr glm::vec4 Paper3Linear{0.00194f, 0.00254f, 0.00330f, 1.0f};
inline constexpr glm::vec4 PaperLinear{0.00396f, 0.00507f, 0.00643f, 1.0f};
inline constexpr glm::vec4 Paper2Linear{0.00762f, 0.00953f, 0.01185f, 1.0f};
inline constexpr glm::vec4 Paper2HiLinear{0.01389f, 0.01703f, 0.02080f, 1.0f};

// Typography / Foreground
inline constexpr ImVec4 Ink{0.9253f, 0.9361f, 0.9478f, 1.0f};
inline constexpr ImVec4 Ink2{0.7665f, 0.7833f, 0.8014f, 1.0f};
inline constexpr ImVec4 Muted{0.6154f, 0.6356f, 0.6573f, 1.0f};
inline constexpr float DisabledAlpha = 0.55f;

inline constexpr glm::vec4 InkLinear{0.83835f, 0.86078f, 0.88543f, 1.0f};
inline constexpr glm::vec4 Ink2Linear{0.54860f, 0.57590f, 0.60624f, 1.0f};
inline constexpr glm::vec4 MutedLinear{0.33676f, 0.36163f, 0.38961f, 1.0f};

// Hairlines & Borders
inline constexpr ImVec4 Rule{0.1748f, 0.1913f, 0.2090f, 1.0f};
inline constexpr ImVec4 Rule2{0.2834f, 0.3047f, 0.3276f, 1.0f};
inline constexpr ImVec4 FieldBorder{0.4365f, 0.4594f, 0.4840f, 1.0f};
inline constexpr ImVec4 FieldBorderHover{0.5287f, 0.5523f, 0.5778f, 1.0f};

inline constexpr glm::vec4 RuleLinear{0.02580f, 0.03047f, 0.03597f, 1.0f};
inline constexpr glm::vec4 Rule2Linear{0.06528f, 0.07559f, 0.08764f, 1.0f};
inline constexpr glm::vec4 FieldBorderLinear{0.15989f, 0.17834f, 0.19950f, 1.0f};
inline constexpr glm::vec4 FieldBorderHoverLinear{0.24157f, 0.26573f, 0.29323f, 1.0f};

// Semantic Accents — Amber (human / operator intent)
inline constexpr ImVec4 Accent{0.9668f, 0.7211f, 0.2406f, 1.0f};
inline constexpr ImVec4 AccentHover{0.9904f, 0.7737f, 0.3852f, 1.0f};
inline constexpr ImVec4 AccentActive{0.8877f, 0.6456f, 0.1271f, 1.0f};
inline constexpr ImVec4 AccentInk{0.0943f, 0.0625f, 0.0204f, 1.0f};
inline constexpr ImVec4 AccentSoft{0.2207f, 0.1577f, 0.0394f, 1.0f};

inline constexpr glm::vec4 AccentLinear{0.92623f, 0.47865f, 0.04719f, 1.0f};
inline constexpr glm::vec4 AccentHoverLinear{0.97838f, 0.56017f, 0.12271f, 1.0f};
inline constexpr glm::vec4 AccentActiveLinear{0.76336f, 0.37441f, 0.01475f, 1.0f};
inline constexpr glm::vec4 AccentInkLinear{0.00916f, 0.00515f, 0.00158f, 1.0f};
inline constexpr glm::vec4 AccentSoftLinear{0.03993f, 0.02143f, 0.00305f, 1.0f};

// Semantic Telemetry — Cool Blue (optical / hardware instrumentation)
inline constexpr ImVec4 Cool{0.4316f, 0.7365f, 0.9866f, 1.0f};
inline constexpr ImVec4 CoolSoft{0.0770f, 0.1789f, 0.2608f, 1.0f};
inline constexpr float CoolSoftSelectionAlpha = 0.85f;

inline constexpr glm::vec4 CoolLinear{0.15611f, 0.50174f, 0.96974f, 1.0f};
inline constexpr glm::vec4 CoolSoftLinear{0.00681f, 0.02691f, 0.05531f, 1.0f};

// Focus & Status
inline constexpr ImVec4 FocusRing{0.9668f, 0.7211f, 0.2406f, 1.0f};
inline constexpr ImVec4 Ok{0.3793f, 0.7970f, 0.4881f, 1.0f};
inline constexpr ImVec4 OkSoft{0.0857f, 0.1433f, 0.0972f, 1.0f};
inline constexpr ImVec4 Warn{0.9668f, 0.7211f, 0.2406f, 1.0f};
inline constexpr ImVec4 WarnSoft{0.2207f, 0.1577f, 0.0394f, 1.0f};
inline constexpr ImVec4 Error{0.9646f, 0.4264f, 0.4024f, 1.0f};
inline constexpr ImVec4 ErrorSoft{0.1853f, 0.1006f, 0.0937f, 1.0f};

// Transparent helpers
inline constexpr ImVec4 Transparent{0.0f, 0.0f, 0.0f, 0.0f};

// Viewfinder & Viewport Overlay Tokens
inline constexpr ImVec4 ViewfinderGrid{0.9253f, 0.9361f, 0.9478f, 0.55f};
inline constexpr ImVec4 ViewfinderGridShadow{0.0250f, 0.0329f, 0.0426f, 0.45f};
inline constexpr ImVec4 SplitLine{0.9253f, 0.9361f, 0.9478f, 0.88f};
inline constexpr ImVec4 GizmoX{0.9470f, 0.4395f, 0.4401f, 1.0f};
inline constexpr ImVec4 GizmoY{0.4822f, 0.8424f, 0.4990f, 1.0f};
inline constexpr ImVec4 GizmoZ{0.3829f, 0.6839f, 0.9829f, 1.0f};
inline constexpr ImVec4 GizmoCenterRing{0.9253f, 0.9361f, 0.9478f, 1.0f};
inline constexpr ImVec4 BonePoint{0.9959f, 0.6652f, 0.8209f, 0.88f};
inline constexpr ImVec4 BonePointSelected = Accent;
inline constexpr ImVec4 FocusReticle = Ok;
inline constexpr ImVec4 LightGuidePillBg{0.0250f, 0.0329f, 0.0426f, 0.82f};
inline constexpr ImVec4 LightGuidePillBorder{0.2834f, 0.3047f, 0.3276f, 0.80f};

// ---------------------------------------------------------------------------
// 2. Spacing, Radii, Borders, Typography Scale, Control Sizing, & Motion
// ---------------------------------------------------------------------------

// Spacing (100% DPI base)
inline constexpr float Space3Xs = 2.0f;
inline constexpr float Space2Xs = 4.0f;
inline constexpr float SpaceXs = 8.0f;
inline constexpr float SpaceSm = 12.0f;
inline constexpr float SpaceMd = 16.0f;
inline constexpr float SpaceLg = 24.0f;
inline constexpr float SpaceXl = 40.0f;

// Radii
inline constexpr float RadiusControl = 6.0f;
inline constexpr float RadiusPanel = 10.0f;
inline constexpr float RadiusInner = 4.0f;
inline constexpr float RadiusPill = 999.0f;
inline constexpr float RadiusDock = 0.0f;

// Borders (constant 1.0f hairline width)
inline constexpr float BorderHairline = 1.0f;
inline constexpr float FocusRingWidth = 2.0f;
inline constexpr float IconStrokeBase = 1.5f;

// Typography Scale (1.2 app scale)
inline constexpr float FontSizeXs = 12.0f;
inline constexpr float FontSizeSm = 13.5f;
inline constexpr float FontSizeMd = 15.0f;
inline constexpr float FontSizeLg = 18.0f;
inline constexpr float FontSizeXl = 21.5f;

// Control & Chrome Sizing (100% DPI base)
inline constexpr float ControlHeight = 32.0f;
inline constexpr float CollapsibleHeight = 28.0f;
inline constexpr float TopBarControlHeight = 28.0f;
inline constexpr float TopShotSwitcherWidth = 200.0f;
inline constexpr float TopShotSwitcherMinWidth = 88.0f;
inline constexpr float TopBarNarrowBreakpoint = 640.0f;
inline constexpr float TopBarCompactBreakpoint = 460.0f;
inline constexpr float SliderTrackHeight = 6.0f;
inline constexpr float SliderGrabRadius = 6.5f;
inline constexpr float SliderReadoutMinW = 68.0f;
inline constexpr float SliderTrackMinW = 44.0f;
inline constexpr float SliderResetBtnWidth = 28.0f;
inline constexpr float CheckboxSize = 18.0f;
inline constexpr float RailButtonSize = 36.0f;
inline constexpr float RailHitTargetSize = 44.0f;
inline constexpr float RailTargetWidth = 40.0f;
inline constexpr float RailTargetHeight = 28.0f;
inline constexpr float RailPopoverWidth = 116.0f;
inline constexpr float TopBarHeight = 42.0f;
inline constexpr float LeftRailWidth = 48.0f;
inline constexpr float InspectorMinWidth = 320.0f;
inline constexpr float InspectorMaxWidth = 368.0f;
inline constexpr float StatusBarHeight = 32.0f;
inline constexpr float FilmstripOpenHeight = 92.0f;
inline constexpr float FilmstripClosedHeight = 30.0f;
inline constexpr float FilmCollapseWidth = 28.0f;
inline constexpr float FilmThumbHeight = 58.0f;
inline constexpr float FilmThumbMinWidth = 36.0f;
inline constexpr float FilmThumbMaxWidth = 136.0f;
inline constexpr float FilmScrollbarSize = 10.0f;
inline constexpr float HistogramHeight = 58.0f;
inline constexpr float WellPadding = 10.0f;
inline constexpr float ClipModalWidth = 360.0f;
inline constexpr float ErrorModalWidth = 400.0f;
inline constexpr float ErrorModalMinWidth = 320.0f;
inline constexpr float ProgressBarHeight = 6.0f;
inline constexpr float IconSizeSm = 14.0f;
inline constexpr float IconSizeMd = 16.0f;
inline constexpr float IconSizeLg = 18.0f;
inline constexpr float LabelColumnRatio = 0.42f;
inline constexpr float StageInnerPadding = 8.0f;
inline constexpr float LightGuideOutlinePad = 1.5f;
inline constexpr float LightGuidePillPadX = 6.0f;
inline constexpr float LightGuidePillPadY = 2.5f;
inline constexpr float LightGuideDotRadius = 3.0f;
inline constexpr float LightGuideDotGap = 4.0f;

// Motion Timings (seconds)
inline constexpr float DurMicro = 0.120f;
inline constexpr float DurShort = 0.220f;
inline constexpr float DurLong = 0.420f;
inline constexpr float TooltipHoverDelay = 0.850f;
inline constexpr float ShutterFlashSeconds = 0.150f;

// ---------------------------------------------------------------------------
// 3. Color & Conversion Helpers
// ---------------------------------------------------------------------------

inline constexpr ImVec4 withAlpha(ImVec4 c, float alpha) {
    c.w = alpha;
    return c;
}

inline constexpr ImVec4 shutterFlashColor(float tNormalized) {
    const float t = std::clamp(tNormalized, 0.0f, 1.0f);
    return withAlpha(Ink, 0.36f * (1.0f - t));
}

inline ImU32 toU32(ImVec4 c) {
    return ImGui::ColorConvertFloat4ToU32(c);
}

inline ImVec4 toImVec4(glm::vec3 c, float alpha = 1.0f) {
    return ImVec4{c.r, c.g, c.b, alpha};
}

inline float linearToSrgbChannel(float x) {
    x = std::clamp(x, 0.0f, 1.0f);
    return x <= 0.0031308f ? 12.92f * x : 1.055f * std::pow(x, 1.0f / 2.4f) - 0.055f;
}

inline float srgbToLinearChannel(float x) {
    x = std::clamp(x, 0.0f, 1.0f);
    return x <= 0.04045f ? x / 12.92f : std::pow((x + 0.055f) / 1.055f, 2.4f);
}

inline glm::vec3 linearToSrgb(glm::vec3 c) {
    return {
        linearToSrgbChannel(c.r),
        linearToSrgbChannel(c.g),
        linearToSrgbChannel(c.b),
    };
}

inline glm::vec3 srgbToLinear(glm::vec3 c) {
    return {
        srgbToLinearChannel(c.r),
        srgbToLinearChannel(c.g),
        srgbToLinearChannel(c.b),
    };
}

// ---------------------------------------------------------------------------
// 4. Dear ImGui Theme Application (All 61 Slots Explicitly Initialized)
// ---------------------------------------------------------------------------

static_assert(ImGuiCol_COUNT == 61, "ImGuiCol_COUNT changed; update apply_studio_theme()");

inline void apply_studio_theme(float uiScale = 1.0f) {
    const float scale = std::max(uiScale, 0.25f);
    ImGuiStyle& style = ImGui::GetStyle();
    style = ImGuiStyle{};

    ImVec4* colors = style.Colors;
    colors[ImGuiCol_Text]                      = Ink;
    colors[ImGuiCol_TextDisabled]              = Muted;
    colors[ImGuiCol_WindowBg]                  = Paper2;
    colors[ImGuiCol_ChildBg]                   = Transparent;
    colors[ImGuiCol_PopupBg]                   = Paper2;
    colors[ImGuiCol_Border]                    = Rule;
    colors[ImGuiCol_BorderShadow]              = Transparent;
    colors[ImGuiCol_FrameBg]                   = Paper3;
    colors[ImGuiCol_FrameBgHovered]            = Paper;
    colors[ImGuiCol_FrameBgActive]             = Paper2Hi;
    colors[ImGuiCol_TitleBg]                   = Paper;
    colors[ImGuiCol_TitleBgActive]             = Paper;
    colors[ImGuiCol_TitleBgCollapsed]          = Paper;
    colors[ImGuiCol_MenuBarBg]                 = Paper;
    colors[ImGuiCol_ScrollbarBg]               = Paper;
    colors[ImGuiCol_ScrollbarGrab]             = Rule2;
    colors[ImGuiCol_ScrollbarGrabHovered]      = FieldBorder;
    colors[ImGuiCol_ScrollbarGrabActive]       = Muted;
    colors[ImGuiCol_CheckMark]                 = AccentInk;
    colors[ImGuiCol_CheckboxSelectedBg]        = Accent;
    colors[ImGuiCol_SliderGrab]                = Accent;
    colors[ImGuiCol_SliderGrabActive]          = AccentHover;
    colors[ImGuiCol_Button]                    = Paper2;
    colors[ImGuiCol_ButtonHovered]             = Paper2Hi;
    colors[ImGuiCol_ButtonActive]              = Paper3;
    colors[ImGuiCol_Header]                    = Paper2Hi;
    colors[ImGuiCol_HeaderHovered]             = Paper2Hi;
    colors[ImGuiCol_HeaderActive]              = AccentSoft;
    colors[ImGuiCol_Separator]                 = Rule;
    colors[ImGuiCol_SeparatorHovered]          = Rule2;
    colors[ImGuiCol_SeparatorActive]           = Accent;
    colors[ImGuiCol_ResizeGrip]                = Transparent;
    colors[ImGuiCol_ResizeGripHovered]         = Rule2;
    colors[ImGuiCol_ResizeGripActive]          = Accent;
    colors[ImGuiCol_InputTextCursor]           = Accent;
    colors[ImGuiCol_TabHovered]                = Paper2Hi;
    colors[ImGuiCol_Tab]                       = Paper;
    colors[ImGuiCol_TabSelected]               = Paper2;
    colors[ImGuiCol_TabSelectedOverline]       = Accent;
    colors[ImGuiCol_TabDimmed]                 = Paper;
    colors[ImGuiCol_TabDimmedSelected]         = Paper2;
    colors[ImGuiCol_TabDimmedSelectedOverline] = Rule2;
    colors[ImGuiCol_PlotLines]                 = Cool;
    colors[ImGuiCol_PlotLinesHovered]          = Accent;
    colors[ImGuiCol_PlotHistogram]             = Cool;
    colors[ImGuiCol_PlotHistogramHovered]      = Accent;
    colors[ImGuiCol_TableHeaderBg]             = Paper;
    colors[ImGuiCol_TableBorderStrong]         = Rule;
    colors[ImGuiCol_TableBorderLight]          = Rule;
    colors[ImGuiCol_TableRowBg]                = Paper2;
    colors[ImGuiCol_TableRowBgAlt]             = Paper;
    colors[ImGuiCol_TextLink]                  = Cool;
    colors[ImGuiCol_TextSelectedBg]            = withAlpha(CoolSoft, CoolSoftSelectionAlpha);
    colors[ImGuiCol_TreeLines]                 = Rule2;
    colors[ImGuiCol_DragDropTarget]            = Accent;
    colors[ImGuiCol_DragDropTargetBg]          = withAlpha(AccentSoft, 0.35f);
    colors[ImGuiCol_UnsavedMarker]             = Accent;
    colors[ImGuiCol_NavCursor]                 = FocusRing;
    colors[ImGuiCol_NavWindowingHighlight]     = FocusRing;
    colors[ImGuiCol_NavWindowingDimBg]         = Scrim;
    colors[ImGuiCol_ModalWindowDimBg]          = Scrim;

    style.Alpha = 1.0f;
    style.DisabledAlpha = DisabledAlpha;
    style.WindowPadding = {SpaceSm, SpaceSm};
    style.WindowRounding = RadiusPanel;
    style.WindowMinSize = {120.0f, 30.0f};
    style.ChildRounding = RadiusControl;
    style.PopupRounding = RadiusPanel;
    style.FramePadding = {SpaceXs, 8.5f};
    style.FrameRounding = RadiusControl;
    style.ItemSpacing = {SpaceXs, SpaceXs};
    style.ItemInnerSpacing = {Space2Xs, Space2Xs};
    style.CellPadding = {Space2Xs, Space2Xs};
    style.IndentSpacing = SpaceMd;
    style.ScrollbarSize = 8.0f;
    style.ScrollbarRounding = RadiusControl;
    style.GrabMinSize = 12.0f;
    style.GrabRounding = RadiusControl;
    style.ColorMarkerSize = 0.0f;
    style.ImageRounding = RadiusInner;
    style.TabRounding = RadiusControl;
    style.TabBorderSize = 0.0f;
    style.TabBarBorderSize = BorderHairline;
    style.TabBarOverlineSize = 2.0f;
    style.MenuItemRounding = RadiusInner;
    style.HoverDelayNormal = TooltipHoverDelay;
    style.HoverFlagsForTooltipMouse = ImGuiHoveredFlags_Stationary | ImGuiHoveredFlags_DelayNormal | ImGuiHoveredFlags_AllowWhenDisabled;
    style.HoverFlagsForTooltipNav = ImGuiHoveredFlags_DelayNone | ImGuiHoveredFlags_AllowWhenDisabled;

    style.FontSizeBase = FontSizeMd;
    style.FontScaleMain = 1.0f;
    style.FontScaleDpi = scale;

    style.ScaleAllSizes(scale);

    // Constant 1.0f border widths across all DPI scales per UI_SPEC § 1.4.
    style.WindowBorderSize = BorderHairline;
    style.ChildBorderSize = BorderHairline;
    style.PopupBorderSize = BorderHairline;
    style.FrameBorderSize = BorderHairline;
    style.SeparatorSize = BorderHairline;
    style.TabBarBorderSize = BorderHairline;
}

} // namespace studio::tokens

namespace studio {
using tokens::apply_studio_theme;
} // namespace studio

namespace studio::layout {

struct Rect {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;

    constexpr float right() const { return x + w; }
    constexpr float bottom() const { return y + h; }
};

struct WorkspaceRects {
    Rect topBarRect{};
    Rect leftRailRect{};
    Rect inspectorRect{};
    Rect filmstripRect{};
    Rect stageRect{};
    Rect photoStageRect{};
    float topBarHeight = 0.0f;
    float leftRailWidth = 0.0f;
    float inspectorWidth = 0.0f;
    float filmstripHeight = 0.0f;
    float stageInnerPadding = 0.0f;
};

inline WorkspaceRects compute_workspace_rects(
    float W,
    float H,
    bool editorVisible,
    bool filmOpen,
    float uiScale = 1.0f
) {
    const float safeW = std::max(W, 1.0f);
    const float safeH = std::max(H, 1.0f);
    const float scale = std::max(uiScale, 0.25f);

    WorkspaceRects out{};
    if (!editorVisible) {
        out.stageRect = {0.0f, 0.0f, safeW, safeH};
        out.photoStageRect = out.stageRect;
        return out;
    }

    out.topBarHeight = tokens::TopBarHeight * scale;
    out.leftRailWidth = tokens::LeftRailWidth * scale;
    out.inspectorWidth = std::clamp(
        std::floor(safeW * 0.30f),
        tokens::InspectorMinWidth * scale,
        tokens::InspectorMaxWidth * scale
    );
    out.inspectorWidth = std::min(out.inspectorWidth, std::max(0.0f, safeW - out.leftRailWidth));
    out.filmstripHeight = (filmOpen ? tokens::FilmstripOpenHeight : tokens::FilmstripClosedHeight) * scale;
    out.stageInnerPadding = tokens::StageInnerPadding * scale;

    const float bodyH = std::max(safeH - out.topBarHeight, 1.0f);
    out.topBarRect = {0.0f, 0.0f, safeW, out.topBarHeight};
    out.leftRailRect = {0.0f, out.topBarHeight, out.leftRailWidth, bodyH};
    out.inspectorRect = {
        std::max(out.leftRailWidth, safeW - out.inspectorWidth),
        out.topBarHeight,
        std::min(out.inspectorWidth, std::max(0.0f, safeW - out.leftRailWidth)),
        bodyH,
    };

    const float rawStageW = safeW - out.leftRailWidth - out.inspectorWidth;
    const float rawStageH = safeH - out.topBarHeight - out.filmstripHeight;
    const float stageW = std::max(rawStageW, 1.0f);
    const float stageH = std::max(rawStageH, 1.0f);

    out.filmstripRect = {
        out.leftRailWidth,
        std::max(out.topBarHeight, safeH - out.filmstripHeight),
        std::max(rawStageW, 0.0f),
        out.filmstripHeight,
    };
    out.stageRect = {
        out.leftRailWidth,
        out.topBarHeight,
        stageW,
        stageH,
    };

    const float padThreshold = 200.0f * scale;
    if (out.stageRect.w >= padThreshold && out.stageRect.h >= padThreshold) {
        const float pad = out.stageInnerPadding;
        out.photoStageRect = {
            out.stageRect.x + pad,
            out.stageRect.y + pad,
            std::max(out.stageRect.w - 2.0f * pad, 1.0f),
            std::max(out.stageRect.h - 2.0f * pad, 1.0f),
        };
    } else {
        out.photoStageRect = out.stageRect;
    }

    return out;
}

} // namespace studio::layout
