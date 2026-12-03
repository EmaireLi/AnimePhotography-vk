#include "app/studio_icons.h"
#include "app/studio_presets.h"
#include "app/studio_tokens.h"

#include <cmath>
#include <cstdlib>
#include <iostream>
#include <vector>

#define REQUIRE(cond)                                                               \
    do {                                                                            \
        if (!(cond)) {                                                              \
            std::cerr << "REQUIRE failed at " << __FILE__ << ":" << __LINE__        \
                      << " : " << #cond << "\n";                                    \
            return 1;                                                               \
        }                                                                           \
    } while (0)

namespace {

bool nearlyEqual(float a, float b, float eps = 1.0e-5f) {
    return std::abs(a - b) <= eps;
}

bool inUnitRange(const ImVec4& c) {
    return std::isfinite(c.x) && std::isfinite(c.y) && std::isfinite(c.z) && std::isfinite(c.w) &&
           c.x >= 0.0f && c.x <= 1.0f &&
           c.y >= 0.0f && c.y <= 1.0f &&
           c.z >= 0.0f && c.z <= 1.0f &&
           c.w >= 0.0f && c.w <= 1.0f;
}

bool inUnitRange(const glm::vec4& c) {
    return std::isfinite(c.x) && std::isfinite(c.y) && std::isfinite(c.z) && std::isfinite(c.w) &&
           c.x >= 0.0f && c.x <= 1.0f &&
           c.y >= 0.0f && c.y <= 1.0f &&
           c.z >= 0.0f && c.z <= 1.0f &&
           c.w >= 0.0f && c.w <= 1.0f;
}

float relativeLuminance(const ImVec4& srgb) {
    const float r = studio::tokens::srgbToLinearChannel(srgb.x);
    const float g = studio::tokens::srgbToLinearChannel(srgb.y);
    const float b = studio::tokens::srgbToLinearChannel(srgb.z);
    return 0.2126f * r + 0.7152f * g + 0.0722f * b;
}

float wcagContrast(const ImVec4& a, const ImVec4& b) {
    const float la = relativeLuminance(a);
    const float lb = relativeLuminance(b);
    const float hi = std::max(la, lb);
    const float lo = std::min(la, lb);
    return (hi + 0.05f) / (lo + 0.05f);
}

bool rectsOverlap(const studio::layout::Rect& a, const studio::layout::Rect& b) {
    if (a.w <= 0.0f || a.h <= 0.0f || b.w <= 0.0f || b.h <= 0.0f) return false;
    return a.x < b.right() && b.x < a.right() && a.y < b.bottom() && b.y < a.bottom();
}

} // namespace

int main() {
    using namespace studio::tokens;
    using namespace studio::layout;

    // 1. Gamut check on all color tokens
    for (const ImVec4& c : {
             Paper3, Paper, Paper2, Paper2Hi, Scrim,
             Ink, Ink2, Muted,
             Rule, Rule2, FieldBorder, FieldBorderHover,
             Accent, AccentHover, AccentActive, AccentInk, AccentSoft,
             Cool, CoolSoft, FocusRing,
             Ok, OkSoft, Warn, WarnSoft, Error, ErrorSoft,
             ViewfinderGrid, ViewfinderGridShadow, SplitLine,
             GizmoX, GizmoY, GizmoZ, GizmoCenterRing,
             BonePoint, BonePointSelected, FocusReticle
         }) {
        REQUIRE(inUnitRange(c));
    }
    for (const glm::vec4& c : {
             Paper3Linear, PaperLinear, Paper2Linear, Paper2HiLinear,
             InkLinear, Ink2Linear, MutedLinear,
             RuleLinear, Rule2Linear, FieldBorderLinear, FieldBorderHoverLinear,
             AccentLinear, AccentHoverLinear, AccentActiveLinear, AccentInkLinear, AccentSoftLinear,
             CoolLinear, CoolSoftLinear
         }) {
        REQUIRE(inUnitRange(c));
    }

    // 2. WCAG 2.1 contrast thresholds (UI_SPEC § 1.2)
    REQUIRE(wcagContrast(Ink, Paper) >= 7.0f);
    REQUIRE(wcagContrast(Ink, Paper2) >= 7.0f);
    REQUIRE(wcagContrast(Ink2, Paper2) >= 4.5f);
    REQUIRE(wcagContrast(Muted, Paper2) >= 4.5f);
    REQUIRE(wcagContrast(Muted, Paper) >= 4.5f);
    REQUIRE(wcagContrast(AccentInk, Accent) >= 7.0f);
    REQUIRE(wcagContrast(Accent, Paper2) >= 3.0f);
    REQUIRE(wcagContrast(Cool, Paper2) >= 4.5f);
    REQUIRE(wcagContrast(Ok, Paper2) >= 4.5f);
    REQUIRE(wcagContrast(Error, Paper2) >= 4.5f);
    REQUIRE(wcagContrast(Error, ErrorSoft) >= 4.5f);
    REQUIRE(wcagContrast(FieldBorder, Paper2) >= 3.0f);
    REQUIRE(wcagContrast(FieldBorder, Paper3) >= 3.0f);
    REQUIRE(wcagContrast(FieldBorderHover, Paper2) >= 3.0f);

    // 3. Linear <-> sRGB round-trip accuracy
    for (int i = 0; i <= 100; ++i) {
        const float v = static_cast<float>(i) / 100.0f;
        REQUIRE(nearlyEqual(linearToSrgbChannel(srgbToLinearChannel(v)), v, 1.0e-5f));
        REQUIRE(nearlyEqual(srgbToLinearChannel(linearToSrgbChannel(v)), v, 1.0e-5f));
    }
    const glm::vec3 sampleLinear{0.00194f, 0.47865f, 0.96974f};
    const glm::vec3 roundTrip = srgbToLinear(linearToSrgb(sampleLinear));
    REQUIRE(nearlyEqual(roundTrip.x, sampleLinear.x, 1.0e-5f));
    REQUIRE(nearlyEqual(roundTrip.y, sampleLinear.y, 1.0e-5f));
    REQUIRE(nearlyEqual(roundTrip.z, sampleLinear.z, 1.0e-5f));
    REQUIRE(nearlyEqual(linearToSrgbChannel(-0.5f), 0.0f));
    REQUIRE(nearlyEqual(linearToSrgbChannel(1.5f), 1.0f));

    // 4. ImGui theme completeness (all 61 slots) & constant 1.0f border widths
    ImGui::CreateContext();
    for (float scale : {1.0f, 1.5f}) {
        apply_studio_theme(scale);
        const ImGuiStyle& style = ImGui::GetStyle();
        for (int i = 0; i < ImGuiCol_COUNT; ++i) {
            REQUIRE(inUnitRange(style.Colors[i]));
        }
        REQUIRE(nearlyEqual(style.Colors[ImGuiCol_WindowBg].x, Paper2.x));
        REQUIRE(nearlyEqual(style.Colors[ImGuiCol_FrameBg].x, Paper3.x));
        REQUIRE(nearlyEqual(style.Colors[ImGuiCol_CheckMark].x, AccentInk.x));
        REQUIRE(nearlyEqual(style.Colors[ImGuiCol_CheckboxSelectedBg].x, Accent.x));
        REQUIRE(nearlyEqual(style.Colors[ImGuiCol_TextSelectedBg].w, CoolSoftSelectionAlpha));
        REQUIRE(nearlyEqual(style.Colors[ImGuiCol_ModalWindowDimBg].w, Scrim.w));
        REQUIRE(nearlyEqual(style.WindowBorderSize, BorderHairline));
        REQUIRE(nearlyEqual(style.ChildBorderSize, BorderHairline));
        REQUIRE(nearlyEqual(style.PopupBorderSize, BorderHairline));
        REQUIRE(nearlyEqual(style.FrameBorderSize, BorderHairline));
        REQUIRE(nearlyEqual(style.SeparatorSize, BorderHairline));
        REQUIRE(nearlyEqual(style.FontSizeBase, FontSizeMd));
        REQUIRE(nearlyEqual(style.FontScaleDpi, scale));
    }
    ImGui::DestroyContext();

    // 5. Layout region geometry invariants (UI_SPEC § 4.1, § 4.2, § 8.2)
    struct ViewportCase {
        float w;
        float h;
        float expectedStageW;
        float expectedStageH;
        float expectedPhotoW;
        float expectedPhotoH;
    };
    const ViewportCase desktopCases[] = {
        {1280.0f, 720.0f, 864.0f, 586.0f, 848.0f, 570.0f},
        {1280.0f, 800.0f, 864.0f, 666.0f, 848.0f, 650.0f},
        {1440.0f, 900.0f, 1024.0f, 766.0f, 1008.0f, 750.0f},
        {1920.0f, 1080.0f, 1504.0f, 946.0f, 1488.0f, 930.0f},
    };
    for (const auto& tc : desktopCases) {
        const auto openRects = compute_workspace_rects(tc.w, tc.h, true, true, 1.0f);
        REQUIRE(nearlyEqual(openRects.stageRect.w, tc.expectedStageW));
        REQUIRE(nearlyEqual(openRects.stageRect.h, tc.expectedStageH));
        REQUIRE(nearlyEqual(openRects.photoStageRect.w, tc.expectedPhotoW));
        REQUIRE(nearlyEqual(openRects.photoStageRect.h, tc.expectedPhotoH));

        for (bool filmOpen : {true, false}) {
            const auto r = compute_workspace_rects(tc.w, tc.h, true, filmOpen, 1.0f);
            const Rect regions[] = {r.topBarRect, r.leftRailRect, r.inspectorRect, r.filmstripRect, r.stageRect};
            for (int i = 0; i < 5; ++i) {
                for (int j = i + 1; j < 5; ++j) {
                    REQUIRE(!rectsOverlap(regions[i], regions[j]));
                }
            }
            REQUIRE(nearlyEqual(r.filmstripRect.x, r.leftRailRect.right()));
            REQUIRE(nearlyEqual(r.filmstripRect.right(), r.inspectorRect.x));
            REQUIRE(nearlyEqual(r.stageRect.x, r.leftRailRect.right()));
            REQUIRE(nearlyEqual(r.stageRect.right(), r.inspectorRect.x));
            REQUIRE(nearlyEqual(r.stageRect.y, r.topBarRect.bottom()));
            REQUIRE(nearlyEqual(r.stageRect.bottom(), r.filmstripRect.y));
            REQUIRE(r.inspectorWidth >= 320.0f && r.inspectorWidth <= 368.0f);

            const auto vf = compute_workspace_rects(tc.w, tc.h, false, filmOpen, 1.0f);
            REQUIRE(nearlyEqual(vf.stageRect.x, 0.0f) && nearlyEqual(vf.stageRect.y, 0.0f));
            REQUIRE(nearlyEqual(vf.stageRect.w, tc.w) && nearlyEqual(vf.stageRect.h, tc.h));
            REQUIRE(nearlyEqual(vf.photoStageRect.w, tc.w) && nearlyEqual(vf.photoStageRect.h, tc.h));
        }
    }

    // Narrow window clamp invariant (>= 1x1) and zero rail/inspector overlap
    for (float narrowW : {320.0f, 360.0f, 400.0f, 480.0f, 1066.0f}) {
        for (float narrowH : {240.0f, 720.0f}) {
            for (bool filmOpen : {true, false}) {
                const auto nr = compute_workspace_rects(narrowW, narrowH, true, filmOpen, 1.0f);
                REQUIRE(nr.stageRect.w >= 1.0f && nr.stageRect.h >= 1.0f);
                REQUIRE(nr.photoStageRect.w >= 1.0f && nr.photoStageRect.h >= 1.0f);
                REQUIRE(!rectsOverlap(nr.leftRailRect, nr.inspectorRect));
                REQUIRE(nr.leftRailRect.right() <= nr.inspectorRect.x);
            }
        }
    }

    // 6. Preset synchronization & shot-name validation invariants (UI_SPEC § 6.2, § 8.7)
    {
        using namespace studio::presets;
        REQUIRE(lensPresetIndex(35.0f) == 0);
        REQUIRE(lensPresetIndex(50.0f) == 1);
        REQUIRE(lensPresetIndex(85.0f) == 2);
        REQUIRE(lensPresetIndex(42.0f) == 3);

        for (int i = 0; i < 4; ++i) {
            studio::ShotState s{};
            applyLightPreset(s, i);
            REQUIRE(lightPresetIndex(s.lights) == i);
            s.lights[0].intensity += 0.5f;
            REQUIRE(lightPresetIndex(s.lights) == 4);
        }

        for (int i = 0; i < 4; ++i) {
            studio::ShotState s{};
            applyLookPreset(s, i);
            REQUIRE(lookPresetIndex(s.colorGrade, s.postProcess) == i);
            s.colorGrade.exposureEv += 0.25f;
            REQUIRE(lookPresetIndex(s.colorGrade, s.postProcess) == 4);
        }

        for (int i = 0; i < static_cast<int>(BackdropThemes.size()); ++i) {
            studio::BackdropState b{};
            applyBackdropTheme(b, i);
            REQUIRE(backdropThemeIndex(b) == i);
            b.gradation += 0.2f;
            REQUIRE(backdropThemeIndex(b) == static_cast<int>(BackdropThemes.size()));
        }

        for (int i = 0; i < static_cast<int>(OutputFormats.size()); ++i) {
            studio::OutputState o{};
            applyOutputPreset(o, i);
            REQUIRE(outputPresetIndex(o) == i);
        }
        studio::OutputState customOut{1234u, 567u, 1.0f};
        REQUIRE(outputPresetIndex(customOut) == static_cast<int>(OutputFormats.size()));

        REQUIRE(isValidShotName("portrait_01"));
        REQUIRE(isValidShotName("日落人像"));
        REQUIRE(!isValidShotName(""));
        REQUIRE(!isValidShotName("."));
        REQUIRE(!isValidShotName(".."));
        REQUIRE(!isValidShotName("bad/name*"));
        REQUIRE(!isValidShotName("a\\b"));
        REQUIRE(!isValidShotName("a:b"));
        REQUIRE(!isValidShotName("a?b"));
        REQUIRE(!isValidShotName("a\"b"));
        REQUIRE(!isValidShotName("a<b"));
        REQUIRE(!isValidShotName("a>b"));
        REQUIRE(!isValidShotName("a|b"));

        // Shot baseline comparison ignoring transient simulation state (Bug #1)
        studio::ShotState base{};
        studio::ShotState live = base;
        live.character.animationStep = 420;
        live.character.frozenCameraLocal = {1.2f, 3.4f, 5.6f};
        live.character.snapshot.rig = "AvatarSample_1.vrm";
        live.character.snapshot.pose = 2;
        live.character.snapshot.tails.push_back({1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f});
        REQUIRE(!(base == live));
        REQUIRE(shotsMatchForPreset(base, live));

        studio::ShotState edited = live;
        edited.camera.focalLengthMm = 85.0f;
        REQUIRE(!shotsMatchForPreset(base, edited));

        edited = live;
        edited.character.yawDegrees = 15.0f;
        REQUIRE(!shotsMatchForPreset(base, edited));

        edited = live;
        edited.character.boneOffsets[4].y = 12.0f;
        REQUIRE(!shotsMatchForPreset(base, edited));

        edited = live;
        edited.lights[0].intensity += 1.0f;
        REQUIRE(!shotsMatchForPreset(base, edited));

        // Localized bone display labels aligned 1:1 with studio::poseBones
        static_assert(PoseBoneLabels.size() == studio::poseBones.size());
        REQUIRE(PoseBoneLabels.size() == 17);
        for (const char* label : PoseBoneLabels) {
            REQUIRE(label != nullptr && label[0] != '\0');
        }
    }

    // 7. Vector icon DrawList emission smoke test (all 21 icons)
    {
        ImGui::CreateContext();
        apply_studio_theme(1.0f);
        ImGuiIO& io = ImGui::GetIO();
        io.DisplaySize = ImVec2(256.0f, 256.0f);
        io.DeltaTime = 1.0f / 60.0f;
        io.IniFilename = nullptr;
        io.Fonts->AddFontDefault();
        unsigned char* pixels = nullptr;
        int texW = 0;
        int texH = 0;
        io.Fonts->GetTexDataAsRGBA32(&pixels, &texW, &texH);
        ImGui::NewFrame();
        ImDrawList* dl = ImGui::GetForegroundDrawList();
        using studio::icons::IconKind;
        for (IconKind k : {
                 IconKind::Aperture, IconKind::Undo, IconKind::Redo,
                 IconKind::Play, IconKind::Pause, IconKind::Filmstrip,
                 IconKind::Viewfinder, IconKind::FocusReticle, IconKind::MoveAxes,
                 IconKind::RotateOrbit, IconKind::Bone, IconKind::Peaking,
                 IconKind::SplitAB, IconKind::Grid, IconKind::LightGuide,
                 IconKind::ChevronUp, IconKind::ChevronDown, IconKind::Error,
                 IconKind::Warn, IconKind::Check, IconKind::Folder
             }) {
            const int before = dl->VtxBuffer.Size;
            studio::icons::draw_icon(dl, k, ImVec2(32.0f, 32.0f), 16.0f, toU32(Ink), 1.0f);
            REQUIRE(dl->VtxBuffer.Size > before);
        }
        ImGui::EndFrame();
        ImGui::DestroyContext();
    }

    std::cout << "ui_tokens_and_layout_tests passed.\n";
    return 0;
}
