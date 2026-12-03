#pragma once

#include "app/studio_tokens.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>

namespace studio::icons {

enum class IconKind {
    Aperture,
    Undo,
    Redo,
    Play,
    Pause,
    Filmstrip,
    Viewfinder,
    FocusReticle,
    MoveAxes,
    RotateOrbit,
    Bone,
    Peaking,
    SplitAB,
    Grid,
    LightGuide,
    ChevronUp,
    ChevronDown,
    Error,
    Warn,
    Check,
    Folder,
};

namespace detail {

inline ImVec2 snap(ImVec2 p) {
    return {std::round(p.x), std::round(p.y)};
}

inline ImVec2 pt(ImVec2 center, float half, float nx, float ny) {
    return snap({center.x + nx * half, center.y + ny * half});
}

inline float strokeWidth(float uiScale) {
    return std::max(1.0f, tokens::IconStrokeBase * std::max(uiScale, 0.25f));
}

} // namespace detail

inline void IconAperture(ImDrawList* draw, ImVec2 center, float size, ImU32 color, float uiScale = 1.0f) {
    if (!draw) return;
    const float half = std::max(2.0f, std::round(size * 0.44f));
    const float w = detail::strokeWidth(uiScale);
    const ImVec2 c = detail::snap(center);
    draw->AddCircle(c, half, color, 20, w);
    constexpr float pi = 3.14159265f;
    const float innerR = std::max(1.5f, half * 0.36f);
    for (int i = 0; i < 6; ++i) {
        const float a0 = static_cast<float>(i) * (pi / 3.0f);
        const float a1 = a0 + pi * 0.52f;
        const ImVec2 p0 = detail::snap({c.x + std::cos(a0) * innerR, c.y + std::sin(a0) * innerR});
        const ImVec2 p1 = detail::snap({c.x + std::cos(a1) * half * 0.92f, c.y + std::sin(a1) * half * 0.92f});
        draw->AddLine(p0, p1, color, w);
    }
}

inline void IconUndo(ImDrawList* draw, ImVec2 center, float size, ImU32 color, float uiScale = 1.0f) {
    if (!draw) return;
    const float half = std::max(2.0f, std::round(size * 0.40f));
    const float w = detail::strokeWidth(uiScale);
    const ImVec2 c = detail::snap(center);
    const ImVec2 pts[4] = {
        detail::pt(c, half, -0.75f, -0.25f),
        detail::pt(c, half, 0.25f, -0.25f),
        detail::pt(c, half, 0.70f, 0.10f),
        detail::pt(c, half, 0.25f, 0.65f),
    };
    draw->AddPolyline(pts, 4, color, ImDrawFlags_None, w);
    draw->AddLine(pts[3], detail::pt(c, half, -0.35f, 0.65f), color, w);
    draw->AddLine(pts[0], detail::pt(c, half, -0.30f, -0.70f), color, w);
    draw->AddLine(pts[0], detail::pt(c, half, -0.30f, 0.20f), color, w);
}

inline void IconRedo(ImDrawList* draw, ImVec2 center, float size, ImU32 color, float uiScale = 1.0f) {
    if (!draw) return;
    const float half = std::max(2.0f, std::round(size * 0.40f));
    const float w = detail::strokeWidth(uiScale);
    const ImVec2 c = detail::snap(center);
    const ImVec2 pts[4] = {
        detail::pt(c, half, 0.75f, -0.25f),
        detail::pt(c, half, -0.25f, -0.25f),
        detail::pt(c, half, -0.70f, 0.10f),
        detail::pt(c, half, -0.25f, 0.65f),
    };
    draw->AddPolyline(pts, 4, color, ImDrawFlags_None, w);
    draw->AddLine(pts[3], detail::pt(c, half, 0.35f, 0.65f), color, w);
    draw->AddLine(pts[0], detail::pt(c, half, 0.30f, -0.70f), color, w);
    draw->AddLine(pts[0], detail::pt(c, half, 0.30f, 0.20f), color, w);
}

inline void IconPlay(ImDrawList* draw, ImVec2 center, float size, ImU32 color, float uiScale = 1.0f) {
    if (!draw) return;
    const float half = std::max(2.0f, std::round(size * 0.36f));
    const ImVec2 c = detail::snap(center);
    const ImVec2 p0 = detail::pt(c, half, -0.45f, -0.75f);
    const ImVec2 p1 = detail::pt(c, half, 0.75f, 0.0f);
    const ImVec2 p2 = detail::pt(c, half, -0.45f, 0.75f);
    draw->AddTriangleFilled(p0, p1, p2, color);
    static_cast<void>(uiScale);
}

inline void IconPause(ImDrawList* draw, ImVec2 center, float size, ImU32 color, float uiScale = 1.0f) {
    if (!draw) return;
    const float half = std::max(2.0f, std::round(size * 0.38f));
    const float w = std::max(2.0f, std::round(detail::strokeWidth(uiScale) * 1.35f));
    const ImVec2 c = detail::snap(center);
    const ImVec2 l0 = detail::pt(c, half, -0.38f, -0.68f);
    const ImVec2 l1 = detail::pt(c, half, -0.38f, 0.68f);
    const ImVec2 r0 = detail::pt(c, half, 0.38f, -0.68f);
    const ImVec2 r1 = detail::pt(c, half, 0.38f, 0.68f);
    draw->AddLine(l0, l1, color, w);
    draw->AddLine(r0, r1, color, w);
}

inline void IconFilmstrip(ImDrawList* draw, ImVec2 center, float size, ImU32 color, float uiScale = 1.0f) {
    if (!draw) return;
    const float half = std::max(2.0f, std::round(size * 0.42f));
    const float w = detail::strokeWidth(uiScale);
    const ImVec2 c = detail::snap(center);
    const ImVec2 tl = detail::pt(c, half, -0.82f, -0.65f);
    const ImVec2 br = detail::pt(c, half, 0.82f, 0.65f);
    draw->AddRect(tl, br, color, std::round(w), 0, w);
    draw->AddLine(detail::pt(c, half, -0.38f, -0.65f), detail::pt(c, half, -0.38f, 0.65f), color, w);
    draw->AddLine(detail::pt(c, half, 0.38f, -0.65f), detail::pt(c, half, 0.38f, 0.65f), color, w);
    draw->AddLine(detail::pt(c, half, -0.82f, 0.0f), detail::pt(c, half, -0.38f, 0.0f), color, w);
    draw->AddLine(detail::pt(c, half, 0.38f, 0.0f), detail::pt(c, half, 0.82f, 0.0f), color, w);
}

inline void IconViewfinder(ImDrawList* draw, ImVec2 center, float size, ImU32 color, float uiScale = 1.0f) {
    if (!draw) return;
    const float half = std::max(2.0f, std::round(size * 0.42f));
    const float w = detail::strokeWidth(uiScale);
    const ImVec2 c = detail::snap(center);
    const float arm = 0.42f;
    // Top-left
    draw->AddLine(detail::pt(c, half, -0.80f, -0.80f + arm), detail::pt(c, half, -0.80f, -0.80f), color, w);
    draw->AddLine(detail::pt(c, half, -0.80f, -0.80f), detail::pt(c, half, -0.80f + arm, -0.80f), color, w);
    // Top-right
    draw->AddLine(detail::pt(c, half, 0.80f - arm, -0.80f), detail::pt(c, half, 0.80f, -0.80f), color, w);
    draw->AddLine(detail::pt(c, half, 0.80f, -0.80f), detail::pt(c, half, 0.80f, -0.80f + arm), color, w);
    // Bottom-right
    draw->AddLine(detail::pt(c, half, 0.80f, 0.80f - arm), detail::pt(c, half, 0.80f, 0.80f), color, w);
    draw->AddLine(detail::pt(c, half, 0.80f, 0.80f), detail::pt(c, half, 0.80f - arm, 0.80f), color, w);
    // Bottom-left
    draw->AddLine(detail::pt(c, half, -0.80f + arm, 0.80f), detail::pt(c, half, -0.80f, 0.80f), color, w);
    draw->AddLine(detail::pt(c, half, -0.80f, 0.80f), detail::pt(c, half, -0.80f, 0.80f - arm), color, w);
}

inline void IconFocusReticle(ImDrawList* draw, ImVec2 center, float size, ImU32 color, float uiScale = 1.0f) {
    if (!draw) return;
    IconViewfinder(draw, center, size, color, uiScale);
    const float half = std::max(2.0f, std::round(size * 0.42f));
    const float w = detail::strokeWidth(uiScale);
    const ImVec2 c = detail::snap(center);
    draw->AddLine(detail::pt(c, half, -0.28f, 0.0f), detail::pt(c, half, 0.28f, 0.0f), color, w);
    draw->AddLine(detail::pt(c, half, 0.0f, -0.28f), detail::pt(c, half, 0.0f, 0.28f), color, w);
}

inline void IconMoveAxes(ImDrawList* draw, ImVec2 center, float size, ImU32 color, float uiScale = 1.0f) {
    if (!draw) return;
    const float half = std::max(2.0f, std::round(size * 0.42f));
    const float w = detail::strokeWidth(uiScale);
    const ImVec2 c = detail::snap(center);
    draw->AddLine(detail::pt(c, half, -0.75f, 0.0f), detail::pt(c, half, 0.75f, 0.0f), color, w);
    draw->AddLine(detail::pt(c, half, 0.0f, -0.75f), detail::pt(c, half, 0.0f, 0.75f), color, w);
    // Top arrow
    draw->AddLine(detail::pt(c, half, 0.0f, -0.75f), detail::pt(c, half, -0.25f, -0.45f), color, w);
    draw->AddLine(detail::pt(c, half, 0.0f, -0.75f), detail::pt(c, half, 0.25f, -0.45f), color, w);
    // Bottom arrow
    draw->AddLine(detail::pt(c, half, 0.0f, 0.75f), detail::pt(c, half, -0.25f, 0.45f), color, w);
    draw->AddLine(detail::pt(c, half, 0.0f, 0.75f), detail::pt(c, half, 0.25f, 0.45f), color, w);
    // Left arrow
    draw->AddLine(detail::pt(c, half, -0.75f, 0.0f), detail::pt(c, half, -0.45f, -0.25f), color, w);
    draw->AddLine(detail::pt(c, half, -0.75f, 0.0f), detail::pt(c, half, -0.45f, 0.25f), color, w);
    // Right arrow
    draw->AddLine(detail::pt(c, half, 0.75f, 0.0f), detail::pt(c, half, 0.45f, -0.25f), color, w);
    draw->AddLine(detail::pt(c, half, 0.75f, 0.0f), detail::pt(c, half, 0.45f, 0.25f), color, w);
}

inline void IconRotateOrbit(ImDrawList* draw, ImVec2 center, float size, ImU32 color, float uiScale = 1.0f) {
    if (!draw) return;
    const float half = std::max(2.0f, std::round(size * 0.40f));
    const float w = detail::strokeWidth(uiScale);
    const ImVec2 c = detail::snap(center);
    constexpr float pi = 3.14159265f;
    draw->PathClear();
    draw->PathArcTo(c, half * 0.80f, -0.65f * pi, 0.85f * pi, 18);
    draw->PathStroke(color, ImDrawFlags_None, w);
    const float endA = -0.65f * pi;
    const ImVec2 tip = detail::snap({c.x + std::cos(endA) * half * 0.80f, c.y + std::sin(endA) * half * 0.80f});
    draw->AddLine(tip, detail::snap({tip.x + half * 0.35f, tip.y - half * 0.05f}), color, w);
    draw->AddLine(tip, detail::snap({tip.x + half * 0.05f, tip.y + half * 0.35f}), color, w);
    draw->AddCircle(c, std::max(1.5f, half * 0.20f), color, 12, w);
}

inline void IconBone(ImDrawList* draw, ImVec2 center, float size, ImU32 color, float uiScale = 1.0f) {
    if (!draw) return;
    const float half = std::max(2.0f, std::round(size * 0.42f));
    const float w = detail::strokeWidth(uiScale);
    const ImVec2 c = detail::snap(center);
    const ImVec2 j0 = detail::pt(c, half, -0.52f, 0.52f);
    const ImVec2 j1 = detail::pt(c, half, 0.08f, -0.08f);
    const ImVec2 j2 = detail::pt(c, half, 0.58f, -0.58f);
    const float r = std::max(1.8f, std::round(half * 0.22f));
    draw->AddCircle(j0, r, color, 12, w);
    draw->AddCircle(j1, r, color, 12, w);
    draw->AddCircle(j2, r, color, 12, w);
    draw->AddLine(j0, j1, color, w);
    draw->AddLine(j1, j2, color, w);
}

inline void IconPeaking(ImDrawList* draw, ImVec2 center, float size, ImU32 color, float uiScale = 1.0f) {
    if (!draw) return;
    const float half = std::max(2.0f, std::round(size * 0.42f));
    const float w = detail::strokeWidth(uiScale);
    const ImVec2 c = detail::snap(center);
    const ImVec2 pts[5] = {
        detail::pt(c, half, -0.82f, 0.50f),
        detail::pt(c, half, -0.35f, 0.50f),
        detail::pt(c, half, 0.0f, -0.68f),
        detail::pt(c, half, 0.35f, 0.50f),
        detail::pt(c, half, 0.82f, 0.50f),
    };
    draw->AddPolyline(pts, 5, color, ImDrawFlags_None, w);
    draw->AddLine(detail::pt(c, half, -0.45f, -0.75f), detail::pt(c, half, -0.45f, -0.45f), color, w);
    draw->AddLine(detail::pt(c, half, 0.45f, -0.75f), detail::pt(c, half, 0.45f, -0.45f), color, w);
}

inline void IconSplitAB(ImDrawList* draw, ImVec2 center, float size, ImU32 color, float uiScale = 1.0f) {
    if (!draw) return;
    const float half = std::max(2.0f, std::round(size * 0.42f));
    const float w = detail::strokeWidth(uiScale);
    const ImVec2 c = detail::snap(center);
    const ImVec2 tl = detail::pt(c, half, -0.72f, -0.64f);
    const ImVec2 br = detail::pt(c, half, 0.72f, 0.64f);
    draw->AddRect(tl, br, color, std::round(w), 0, w);
    draw->AddRectFilled(tl, detail::pt(c, half, 0.0f, 0.64f), color);
    draw->AddLine(detail::pt(c, half, 0.0f, -0.86f), detail::pt(c, half, 0.0f, 0.86f), color, w);
}

inline void IconGrid(ImDrawList* draw, ImVec2 center, float size, ImU32 color, float uiScale = 1.0f) {
    if (!draw) return;
    const float half = std::max(2.0f, std::round(size * 0.42f));
    const float w = detail::strokeWidth(uiScale);
    const ImVec2 c = detail::snap(center);
    draw->AddRect(detail::pt(c, half, -0.75f, -0.75f), detail::pt(c, half, 0.75f, 0.75f), color, std::round(w), 0, w);
    draw->AddLine(detail::pt(c, half, -0.25f, -0.75f), detail::pt(c, half, -0.25f, 0.75f), color, w);
    draw->AddLine(detail::pt(c, half, 0.25f, -0.75f), detail::pt(c, half, 0.25f, 0.75f), color, w);
    draw->AddLine(detail::pt(c, half, -0.75f, -0.25f), detail::pt(c, half, 0.75f, -0.25f), color, w);
    draw->AddLine(detail::pt(c, half, -0.75f, 0.25f), detail::pt(c, half, 0.75f, 0.25f), color, w);
}

inline void IconLightGuide(ImDrawList* draw, ImVec2 center, float size, ImU32 color, float uiScale = 1.0f) {
    if (!draw) return;
    const float half = std::max(2.0f, std::round(size * 0.42f));
    const float w = detail::strokeWidth(uiScale);
    const ImVec2 c = detail::snap(center);
    const ImVec2 bulb = detail::pt(c, half, 0.0f, -0.10f);
    const float r = std::max(2.0f, std::round(half * 0.34f));
    draw->AddCircle(bulb, r, color, 16, w);
    constexpr float pi = 3.14159265f;
    for (int i = 0; i < 8; ++i) {
        const float a = static_cast<float>(i) * (pi * 0.25f);
        const ImVec2 p0 = detail::snap({bulb.x + std::cos(a) * (r + half * 0.18f), bulb.y + std::sin(a) * (r + half * 0.18f)});
        const ImVec2 p1 = detail::snap({bulb.x + std::cos(a) * (r + half * 0.44f), bulb.y + std::sin(a) * (r + half * 0.44f)});
        draw->AddLine(p0, p1, color, w);
    }
}

inline void IconChevronUp(ImDrawList* draw, ImVec2 center, float size, ImU32 color, float uiScale = 1.0f) {
    if (!draw) return;
    const float half = std::max(2.0f, std::round(size * 0.36f));
    const float w = detail::strokeWidth(uiScale);
    const ImVec2 c = detail::snap(center);
    const ImVec2 pts[3] = {
        detail::pt(c, half, -0.65f, 0.30f),
        detail::pt(c, half, 0.0f, -0.35f),
        detail::pt(c, half, 0.65f, 0.30f),
    };
    draw->AddPolyline(pts, 3, color, ImDrawFlags_None, w);
}

inline void IconChevronDown(ImDrawList* draw, ImVec2 center, float size, ImU32 color, float uiScale = 1.0f) {
    if (!draw) return;
    const float half = std::max(2.0f, std::round(size * 0.36f));
    const float w = detail::strokeWidth(uiScale);
    const ImVec2 c = detail::snap(center);
    const ImVec2 pts[3] = {
        detail::pt(c, half, -0.65f, -0.30f),
        detail::pt(c, half, 0.0f, 0.35f),
        detail::pt(c, half, 0.65f, -0.30f),
    };
    draw->AddPolyline(pts, 3, color, ImDrawFlags_None, w);
}

inline void IconChevronRight(ImDrawList* draw, ImVec2 center, float size, ImU32 color, float uiScale = 1.0f) {
    if (!draw) return;
    const float half = std::max(2.0f, std::round(size * 0.36f));
    const float w = detail::strokeWidth(uiScale);
    const ImVec2 c = detail::snap(center);
    const ImVec2 pts[3] = {
        detail::pt(c, half, -0.30f, -0.65f),
        detail::pt(c, half, 0.35f, 0.0f),
        detail::pt(c, half, -0.30f, 0.65f),
    };
    draw->AddPolyline(pts, 3, color, ImDrawFlags_None, w);
}

inline void IconError(ImDrawList* draw, ImVec2 center, float size, ImU32 color, float uiScale = 1.0f) {
    if (!draw) return;
    const float half = std::max(2.0f, std::round(size * 0.42f));
    const float w = detail::strokeWidth(uiScale);
    const ImVec2 c = detail::snap(center);
    draw->AddCircle(c, half, color, 20, w);
    draw->AddLine(detail::pt(c, half, -0.38f, -0.38f), detail::pt(c, half, 0.38f, 0.38f), color, w);
    draw->AddLine(detail::pt(c, half, 0.38f, -0.38f), detail::pt(c, half, -0.38f, 0.38f), color, w);
}

inline void IconWarn(ImDrawList* draw, ImVec2 center, float size, ImU32 color, float uiScale = 1.0f) {
    if (!draw) return;
    const float half = std::max(2.0f, std::round(size * 0.42f));
    const float w = detail::strokeWidth(uiScale);
    const ImVec2 c = detail::snap(center);
    draw->AddTriangle(
        detail::pt(c, half, 0.0f, -0.82f),
        detail::pt(c, half, 0.80f, 0.72f),
        detail::pt(c, half, -0.80f, 0.72f),
        color,
        w
    );
    draw->AddLine(detail::pt(c, half, 0.0f, -0.25f), detail::pt(c, half, 0.0f, 0.25f), color, w);
    draw->AddCircleFilled(detail::pt(c, half, 0.0f, 0.48f), std::max(1.0f, w * 0.55f), color);
}

inline void IconCheck(ImDrawList* draw, ImVec2 center, float size, ImU32 color, float uiScale = 1.0f) {
    if (!draw) return;
    const float half = std::max(2.0f, std::round(size * 0.40f));
    const float w = detail::strokeWidth(uiScale);
    const ImVec2 c = detail::snap(center);
    const ImVec2 pts[3] = {
        detail::pt(c, half, -0.68f, 0.05f),
        detail::pt(c, half, -0.18f, 0.55f),
        detail::pt(c, half, 0.70f, -0.48f),
    };
    draw->AddPolyline(pts, 3, color, ImDrawFlags_None, w);
}

inline void IconFolder(ImDrawList* draw, ImVec2 center, float size, ImU32 color, float uiScale = 1.0f) {
    if (!draw) return;
    const float half = std::max(2.0f, std::round(size * 0.42f));
    const float w = detail::strokeWidth(uiScale);
    const ImVec2 c = detail::snap(center);
    const ImVec2 pts[6] = {
        detail::pt(c, half, -0.80f, -0.60f),
        detail::pt(c, half, -0.15f, -0.60f),
        detail::pt(c, half, 0.05f, -0.35f),
        detail::pt(c, half, 0.80f, -0.35f),
        detail::pt(c, half, 0.80f, 0.62f),
        detail::pt(c, half, -0.80f, 0.62f),
    };
    draw->AddPolyline(pts, 6, color, ImDrawFlags_Closed, w);
}

inline void draw_icon(ImDrawList* draw, IconKind kind, ImVec2 center, float size, ImU32 color, float uiScale = 1.0f) {
    switch (kind) {
    case IconKind::Aperture:     IconAperture(draw, center, size, color, uiScale); break;
    case IconKind::Undo:         IconUndo(draw, center, size, color, uiScale); break;
    case IconKind::Redo:         IconRedo(draw, center, size, color, uiScale); break;
    case IconKind::Play:         IconPlay(draw, center, size, color, uiScale); break;
    case IconKind::Pause:        IconPause(draw, center, size, color, uiScale); break;
    case IconKind::Filmstrip:    IconFilmstrip(draw, center, size, color, uiScale); break;
    case IconKind::Viewfinder:   IconViewfinder(draw, center, size, color, uiScale); break;
    case IconKind::FocusReticle: IconFocusReticle(draw, center, size, color, uiScale); break;
    case IconKind::MoveAxes:     IconMoveAxes(draw, center, size, color, uiScale); break;
    case IconKind::RotateOrbit:  IconRotateOrbit(draw, center, size, color, uiScale); break;
    case IconKind::Bone:         IconBone(draw, center, size, color, uiScale); break;
    case IconKind::Peaking:      IconPeaking(draw, center, size, color, uiScale); break;
    case IconKind::SplitAB:      IconSplitAB(draw, center, size, color, uiScale); break;
    case IconKind::Grid:         IconGrid(draw, center, size, color, uiScale); break;
    case IconKind::LightGuide:   IconLightGuide(draw, center, size, color, uiScale); break;
    case IconKind::ChevronUp:    IconChevronUp(draw, center, size, color, uiScale); break;
    case IconKind::ChevronDown:  IconChevronDown(draw, center, size, color, uiScale); break;
    case IconKind::Error:        IconError(draw, center, size, color, uiScale); break;
    case IconKind::Warn:         IconWarn(draw, center, size, color, uiScale); break;
    case IconKind::Check:        IconCheck(draw, center, size, color, uiScale); break;
    case IconKind::Folder:       IconFolder(draw, center, size, color, uiScale); break;
    }
}

} // namespace studio::icons
