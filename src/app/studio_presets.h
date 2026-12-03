#pragma once

#include "studio/shot_state.h"

#include <array>
#include <cmath>
#include <string_view>

namespace studio::presets {

inline constexpr std::array<const char*, 4> LensPresetNames{
    "35 mm 环境人像",
    "50 mm 标准",
    "85 mm 人像",
    "自定义",
};
inline constexpr std::array<float, 3> LensPresetValues{35.0f, 50.0f, 85.0f};

struct FramingPreset {
    const char* label;
    float lensMm;
    float heightMeters;
    float centerY;
};

inline constexpr std::array<FramingPreset, 4> FramingPresets{{
    {"面部特写 (85mm)", 85.0f, 0.46f, 1.56f},
    {"半身人像 (85mm)", 85.0f, 0.92f, 1.36f},
    {"七分身 (50mm)",   50.0f, 1.42f, 1.12f},
    {"全身 (50mm)",     50.0f, 1.94f, 0.95f},
}};

inline constexpr std::array<const char*, 5> LightPresetNames{
    "均衡棚拍",
    "明亮美颜",
    "冷暖轮廓",
    "戏剧侧光",
    "自定义",
};

inline constexpr std::array<const char*, 5> LookPresetNames{
    "自然",
    "暖调人像",
    "冷调棚拍",
    "高反差",
    "自定义",
};

struct BackdropTheme {
    const char* name;
    glm::vec3 wall;
    glm::vec3 platform;
    float gradient;
};

inline constexpr std::array<BackdropTheme, 5> BackdropThemes{{
    {"中性灰",   {0.42f, 0.50f, 0.58f},   {0.72f, 0.68f, 0.62f},   1.0f},
    {"暖奶油",   {0.86f, 0.61f, 0.37f},   {0.84f, 0.72f, 0.56f},   1.2f},
    {"樱花雾",   {0.68f, 0.37f, 0.48f},   {0.80f, 0.65f, 0.72f},   1.6f},
    {"落日琥珀", {0.55f, 0.25f, 0.09f},   {0.64f, 0.41f, 0.22f},   1.5f},
    {"午夜舞台", {0.009f, 0.017f, 0.043f}, {0.045f, 0.055f, 0.08f}, 0.75f},
}};

inline constexpr std::array<const char*, 6> BackdropThemeNames{
    "中性灰",
    "暖奶油",
    "樱花雾",
    "落日琥珀",
    "午夜舞台",
    "自定义",
};

inline constexpr std::array<const char*, 5> OutputFormatNames{
    "16:9 横幅",
    "3:2 横幅",
    "4:5 竖幅",
    "1:1 方形",
    "自定义",
};

struct OutputFormatSpec {
    std::uint32_t width;
    std::uint32_t height;
};

inline constexpr std::array<OutputFormatSpec, 4> OutputFormats{{
    {1920u, 1080u},
    {1800u, 1200u},
    {2160u, 2700u},
    {2048u, 2048u},
}};

namespace detail {

inline bool approx(float a, float b, float eps = 1.0e-3f) {
    return std::abs(a - b) <= eps;
}

inline bool approx3(const glm::vec3& a, const glm::vec3& b, float eps = 1.0e-3f) {
    return approx(a.x, b.x, eps) && approx(a.y, b.y, eps) && approx(a.z, b.z, eps);
}

inline bool lightEqual(const studio::LightState& a, const studio::LightState& b) {
    return a.role == b.role &&
           a.enabled == b.enabled &&
           a.castsShadow == b.castsShadow &&
           approx3(a.position, b.position) &&
           approx3(a.target, b.target) &&
           approx3(a.color, b.color) &&
           approx(a.intensity, b.intensity) &&
           approx(a.widthMeters, b.widthMeters) &&
           approx(a.heightMeters, b.heightMeters);
}

} // namespace detail

inline std::array<studio::LightState, 3> makeLightPreset(int preset) {
    auto lights = studio::ShotState{}.lights;
    auto& key = lights[0];
    auto& fill = lights[1];
    auto& rim = lights[2];
    switch (preset) {
    case 1: // 明亮美颜
        key.position = {-1.8f, 3.0f, 3.2f};
        key.color = {1.0f, 0.95f, 0.90f};
        key.intensity = 7.0f;
        key.widthMeters = 2.2f;
        key.heightMeters = 2.2f;
        fill.position = {2.2f, 1.8f, 2.7f};
        fill.color = {0.90f, 0.94f, 1.0f};
        fill.intensity = 3.5f;
        rim.intensity = 2.0f;
        break;
    case 2: // 冷暖轮廓
        key.color = {1.0f, 0.84f, 0.72f};
        key.intensity = 5.2f;
        fill.color = {0.55f, 0.72f, 1.0f};
        fill.intensity = 1.2f;
        rim.position = {1.8f, 2.6f, -2.2f};
        rim.color = {0.36f, 0.62f, 1.0f};
        rim.intensity = 7.5f;
        break;
    case 3: // 戏剧侧光
        key.position = {-3.5f, 2.6f, 1.2f};
        key.color = {1.0f, 0.72f, 0.52f};
        key.intensity = 8.0f;
        key.widthMeters = 0.65f;
        key.heightMeters = 1.2f;
        fill.intensity = 0.35f;
        rim.color = {0.48f, 0.65f, 1.0f};
        rim.intensity = 5.5f;
        break;
    default: // 均衡棚拍
        break;
    }
    return lights;
}

inline void applyLightPreset(studio::ShotState& state, int preset) {
    if (preset < 0 || preset >= 4) return;
    state.lights = makeLightPreset(preset);
}

inline int lightPresetIndex(const std::array<studio::LightState, 3>& lights) {
    for (int i = 0; i < 4; ++i) {
        const auto candidate = makeLightPreset(i);
        if (detail::lightEqual(lights[0], candidate[0]) &&
            detail::lightEqual(lights[1], candidate[1]) &&
            detail::lightEqual(lights[2], candidate[2])) {
            return i;
        }
    }
    return 4;
}

inline void applyLookPreset(studio::ShotState& state, int preset) {
    if (preset < 0 || preset >= 4) return;
    studio::ColorGradeState& grade = state.colorGrade;
    studio::PostProcessState& post = state.postProcess;
    switch (preset) {
    case 1:
        grade = {0.25f, 7200.0f, 0.05f, 1.05f, 1.03f};
        post.vignetteEnabled = true;
        post.vignetteIntensity = 0.16f;
        break;
    case 2:
        grade = {-0.1f, 5200.0f, -0.04f, 1.08f, 0.92f};
        post.vignetteEnabled = true;
        post.vignetteIntensity = 0.08f;
        break;
    case 3:
        grade = {-0.2f, 6500.0f, 0.0f, 1.28f, 0.78f};
        post.vignetteEnabled = true;
        post.vignetteIntensity = 0.24f;
        break;
    default:
        grade = {};
        post.vignetteEnabled = true;
        post.vignetteIntensity = 0.12f;
        break;
    }
}

inline int lookPresetIndex(const studio::ColorGradeState& grade, const studio::PostProcessState& post) {
    for (int i = 0; i < 4; ++i) {
        studio::ShotState temp{};
        applyLookPreset(temp, i);
        if (detail::approx(grade.exposureEv, temp.colorGrade.exposureEv) &&
            detail::approx(grade.temperatureKelvin, temp.colorGrade.temperatureKelvin, 0.5f) &&
            detail::approx(grade.tint, temp.colorGrade.tint) &&
            detail::approx(grade.contrast, temp.colorGrade.contrast) &&
            detail::approx(grade.saturation, temp.colorGrade.saturation) &&
            post.vignetteEnabled == temp.postProcess.vignetteEnabled &&
            (!post.vignetteEnabled || detail::approx(post.vignetteIntensity, temp.postProcess.vignetteIntensity))) {
            return i;
        }
    }
    return 4;
}

inline int lensPresetIndex(float focalLengthMm) {
    for (int i = 0; i < static_cast<int>(LensPresetValues.size()); ++i) {
        if (std::abs(LensPresetValues[static_cast<std::size_t>(i)] - focalLengthMm) < 0.05f) {
            return i;
        }
    }
    return 3;
}

inline void applyBackdropTheme(studio::BackdropState& b, int themeIndex) {
    if (themeIndex < 0 || themeIndex >= static_cast<int>(BackdropThemes.size())) return;
    const auto& t = BackdropThemes[static_cast<std::size_t>(themeIndex)];
    b.color = t.wall;
    b.pedestalColor = t.platform;
    b.gradation = t.gradient;
}

inline int backdropThemeIndex(const studio::BackdropState& b) {
    for (int i = 0; i < static_cast<int>(BackdropThemes.size()); ++i) {
        const auto& t = BackdropThemes[static_cast<std::size_t>(i)];
        if (detail::approx3(b.color, t.wall) &&
            detail::approx3(b.pedestalColor, t.platform) &&
            detail::approx(b.gradation, t.gradient)) {
            return i;
        }
    }
    return static_cast<int>(BackdropThemes.size());
}

inline void applyOutputPreset(studio::OutputState& out, int presetIndex) {
    if (presetIndex < 0 || presetIndex >= static_cast<int>(OutputFormats.size())) return;
    const auto& spec = OutputFormats[static_cast<std::size_t>(presetIndex)];
    out.width = spec.width;
    out.height = spec.height;
}

inline int outputPresetIndex(const studio::OutputState& out) {
    for (int i = 0; i < static_cast<int>(OutputFormats.size()); ++i) {
        const auto& spec = OutputFormats[static_cast<std::size_t>(i)];
        if (out.width == spec.width && out.height == spec.height) {
            return i;
        }
    }
    return static_cast<int>(OutputFormats.size());
}

inline bool isValidShotName(std::string_view name) {
    return !name.empty() &&
           name != "." &&
           name != ".." &&
           name.find_first_of("/\\:*?\"<>|") == std::string_view::npos;
}

inline constexpr std::array<const char*, studio::poseBones.size()> PoseBoneLabels{
    "骨盆",
    "腰椎",
    "胸腔",
    "颈部",
    "头部",
    "左肩",
    "左上臂",
    "左前臂",
    "左手",
    "右肩",
    "右上臂",
    "右前臂",
    "右手",
    "左大腿",
    "左小腿",
    "右大腿",
    "右小腿",
};

inline bool shotsMatchForPreset(const studio::ShotState& a, const studio::ShotState& b) {
    if (!(a.camera == b.camera &&
          a.lights == b.lights &&
          a.colorGrade == b.colorGrade &&
          a.postProcess == b.postProcess &&
          a.backdrop == b.backdrop &&
          a.output == b.output)) {
        return false;
    }
    const auto& ca = a.character;
    const auto& cb = b.character;
    // Exclude transient simulation state (animationStep, frozenCameraLocal, snapshot)
    // so live playback does not invalidate clean preset/baseline comparisons.
    return ca.position == cb.position &&
           ca.yawDegrees == cb.yawDegrees &&
           ca.scale == cb.scale &&
           ca.hairShadowStrength == cb.hairShadowStrength &&
           ca.hairShadowOffset == cb.hairShadowOffset &&
           ca.skinSssStrength == cb.skinSssStrength &&
           ca.eyeSpecularIntensity == cb.eyeSpecularIntensity &&
           ca.eyebrowThroughHair == cb.eyebrowThroughHair &&
           ca.leftHandGesture == cb.leftHandGesture &&
           ca.rightHandGesture == cb.rightHandGesture &&
           ca.boneOffsets == cb.boneOffsets &&
           ca.characterAsset == cb.characterAsset &&
           ca.springBoneEnabled == cb.springBoneEnabled &&
           ca.breathingEnabled == cb.breathingEnabled &&
           ca.autoBlinkEnabled == cb.autoBlinkEnabled &&
           ca.frozen == cb.frozen &&
           ca.windStrength == cb.windStrength &&
           ca.windAzimuthDegrees == cb.windAzimuthDegrees &&
           ca.windTurbulence == cb.windTurbulence &&
           ca.windPhaseSeconds == cb.windPhaseSeconds &&
           ca.expressionWeights == cb.expressionWeights &&
           ca.poseIndex == cb.poseIndex &&
           ca.expressionIndex == cb.expressionIndex &&
           ca.lookAtCamera == cb.lookAtCamera &&
           ca.lookAtWeight == cb.lookAtWeight &&
           ca.expressionWeight == cb.expressionWeight &&
           ca.toonShadowStrength == cb.toonShadowStrength &&
           ca.toonTransitionSoftness == cb.toonTransitionSoftness &&
           ca.outlineEnabled == cb.outlineEnabled &&
           ca.outlineWidthPixels == cb.outlineWidthPixels &&
           ca.outlineColor == cb.outlineColor;
}

} // namespace studio::presets
