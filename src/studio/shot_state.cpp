#include "studio/shot_state.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>
#include <limits>

namespace studio {
namespace {

constexpr float fullFrameWidthMm = 36.0f;
constexpr float fullFrameHeightMm = 24.0f;

float finiteOr(float value, float fallback) {
    return std::isfinite(value) ? value : fallback;
}

glm::vec3 finiteOr(glm::vec3 value, glm::vec3 fallback) {
    value.x = finiteOr(value.x, fallback.x);
    value.y = finiteOr(value.y, fallback.y);
    value.z = finiteOr(value.z, fallback.z);
    return value;
}

glm::vec3 clampColor(glm::vec3 value, glm::vec3 fallback) {
    return glm::clamp(finiteOr(value, fallback), glm::vec3(0.0f), glm::vec3(16.0f));
}

} // namespace

float outputAspect(const OutputState& output) {
    if (output.width == 0 || output.height == 0) {
        return 1.0f;
    }

    return static_cast<float>(output.width) /
           static_cast<float>(output.height);
}

std::pair<float, float> croppedSensorGateMm(float outputAspectRatio) {
    const float aspect = std::clamp(
        finiteOr(outputAspectRatio, 1.0f),
        0.05f,
        20.0f
    );

    // Treat portrait framing as rotating the physical full-frame gate.
    const float gateWidth = aspect < 1.0f
        ? fullFrameHeightMm
        : fullFrameWidthMm;
    const float gateHeight = aspect < 1.0f
        ? fullFrameWidthMm
        : fullFrameHeightMm;
    const float gateAspect = gateWidth / gateHeight;

    if (aspect > gateAspect) {
        return {gateWidth, gateWidth / aspect};
    }

    return {gateHeight * aspect, gateHeight};
}

float verticalFieldOfViewRadians(
    float focalLengthMm,
    float outputAspectRatio
) {
    const float focalLength = std::clamp(
        finiteOr(focalLengthMm, 50.0f),
        12.0f,
        300.0f
    );
    const auto [sensorWidth, sensorHeight] =
        croppedSensorGateMm(outputAspectRatio);
    static_cast<void>(sensorWidth);

    return 2.0f * std::atan(sensorHeight / (2.0f * focalLength));
}

glm::mat4 makeViewMatrix(const CameraState& camera) {
    glm::vec3 position = finiteOr(camera.position, {0.0f, 1.35f, 4.5f});
    glm::vec3 target = finiteOr(camera.target, {0.0f, 1.25f, 0.0f});
    glm::vec3 up = finiteOr(camera.up, {0.0f, 1.0f, 0.0f});

    if (glm::dot(target - position, target - position) < 1.0e-8f) {
        target = position + glm::vec3(0.0f, 0.0f, -1.0f);
    }
    if (glm::dot(up, up) < 1.0e-8f) {
        up = {0.0f, 1.0f, 0.0f};
    }

    glm::vec3 forward = glm::normalize(target-position);
    if (std::abs(glm::dot(forward, glm::normalize(up))) > 0.9999f)
        up = std::abs(forward.y) < 0.9f ? glm::vec3(0,1,0) : glm::vec3(1,0,0);
    const float roll = std::clamp(finiteOr(camera.rollDegrees, 0), -45.0f, 45.0f);
    return glm::rotate(glm::mat4(1), glm::radians(roll), glm::vec3(0,0,1)) *
        glm::lookAtRH(position, target, glm::normalize(up));
}

glm::mat4 makeProjectionMatrix(
    const CameraState& camera,
    float outputAspectRatio
) {
    const float aspect = std::clamp(
        finiteOr(outputAspectRatio, 1.0f),
        0.05f,
        20.0f
    );
    const float nearPlane = std::clamp(
        finiteOr(camera.nearPlaneMeters, 0.05f),
        0.005f,
        10.0f
    );
    const float farPlane = std::max(
        finiteOr(camera.farPlaneMeters, 200.0f),
        nearPlane + 0.1f
    );

    glm::mat4 projection = glm::perspectiveRH_ZO(
        verticalFieldOfViewRadians(camera.focalLengthMm, aspect),
        aspect,
        nearPlane,
        farPlane
    );
    // GLM produces an OpenGL-style upward clip-space Y. Vulkan framebuffers
    // use the opposite convention when the viewport height is positive.
    projection[1][1] *= -1.0f;
    return projection;
}

float distanceToFocusPoint(
    const CameraState& camera,
    const glm::vec3& worldPoint
) {
    const glm::vec3 position = finiteOr(
        camera.position,
        {0.0f, 1.35f, 4.5f}
    );
    const glm::vec3 point = finiteOr(worldPoint, camera.target);
    return std::max(glm::length(point - position), 0.05f);
}

void mirrorPose(CharacterState& c) {
    auto original=c.boneOffsets;
    for (size_t i=0;i<poseBones.size();++i) {
        std::string name=poseBones[i];
        if (name.starts_with("left")) name="right"+name.substr(4);
        else if (name.starts_with("right")) name="left"+name.substr(5);
        auto paired=std::find(poseBones.begin(),poseBones.end(),name);
        c.boneOffsets[i]=original[paired-poseBones.begin()]*glm::vec3(1,-1,-1);
    }
    std::swap(c.leftHandGesture,c.rightHandGesture);
    c.snapshot={};
}

void sanitize(ShotState& state) {
    state.output.width = std::clamp(state.output.width, 1u, 16384u);
    state.output.height = std::clamp(state.output.height, 1u, 16384u);

    auto& background = state.backdrop;
    BackdropState defaults{};
    background.color = glm::clamp(finiteOr(background.color, defaults.color), glm::vec3(0), glm::vec3(1));
    background.pedestalColor = glm::clamp(finiteOr(background.pedestalColor, defaults.pedestalColor), glm::vec3(0), glm::vec3(1));
    background.gradation = std::clamp(finiteOr(background.gradation, defaults.gradation), 0.0f, 3.0f);
    background.goboMode = std::clamp(background.goboMode, 0, 3);
    background.goboScale = std::clamp(finiteOr(background.goboScale, defaults.goboScale), 0.25f, 6.0f);
    background.goboSoftness = std::clamp(finiteOr(background.goboSoftness, defaults.goboSoftness), 0.0f, 1.0f);
    background.practicalKelvin = std::clamp(finiteOr(background.practicalKelvin, defaults.practicalKelvin), 2000.0f, 10000.0f);
    background.practicalIntensity = std::clamp(finiteOr(background.practicalIntensity, defaults.practicalIntensity), 0.0f, 24.0f);
    CameraState& camera = state.camera;
    camera.rollDegrees = std::clamp(finiteOr(camera.rollDegrees, 0), -45.0f, 45.0f);
    camera.position = finiteOr(camera.position, {0.0f, 1.35f, 4.5f});
    camera.target = finiteOr(camera.target, {0.0f, 1.25f, 0.0f});
    camera.up = finiteOr(camera.up, {0.0f, 1.0f, 0.0f});
    camera.focalLengthMm = std::clamp(
        finiteOr(camera.focalLengthMm, 50.0f),
        12.0f,
        300.0f
    );
    camera.apertureFNumber = std::clamp(
        finiteOr(camera.apertureFNumber, 4.0f),
        0.7f,
        32.0f
    );
    camera.focusDistanceMeters = std::clamp(
        finiteOr(camera.focusDistanceMeters, 4.5f),
        0.05f,
        1000.0f
    );
    camera.nearPlaneMeters = std::clamp(
        finiteOr(camera.nearPlaneMeters, 0.05f),
        0.005f,
        10.0f
    );
    camera.farPlaneMeters = std::clamp(
        finiteOr(camera.farPlaneMeters, 200.0f),
        camera.nearPlaneMeters + 0.1f,
        10000.0f
    );

    for (LightState& light : state.lights) {
        light.position = finiteOr(light.position, {0.0f, 2.0f, 2.0f});
        light.target = finiteOr(light.target, {0.0f, 1.2f, 0.0f});
        light.color = clampColor(light.color, {1.0f, 1.0f, 1.0f});
        light.intensity = std::clamp(
            finiteOr(light.intensity, 1.0f),
            0.0f,
            100000.0f
        );
        light.widthMeters = std::clamp(
            finiteOr(light.widthMeters, 1.0f),
            0.01f,
            20.0f
        );
        light.heightMeters = std::clamp(
            finiteOr(light.heightMeters, 1.0f),
            0.01f,
            20.0f
        );
    }

    CharacterState& character = state.character;
    character.lookAtWeight = std::clamp(finiteOr(character.lookAtWeight, 0.75f), 0.0f, 1.0f);
    character.hairShadowStrength=std::clamp(finiteOr(character.hairShadowStrength,.55f),0.0f,1.0f);
    character.hairShadowOffset=std::clamp(finiteOr(character.hairShadowOffset,1.f),0.2f,2.5f);
    character.skinSssStrength=std::clamp(finiteOr(character.skinSssStrength,.35f),0.0f,1.0f);
    character.eyeSpecularIntensity=std::clamp(finiteOr(character.eyeSpecularIntensity,.35f),0.0f,1.0f);
    character.eyebrowThroughHair=std::clamp(finiteOr(character.eyebrowThroughHair,.20f),0.0f,0.65f);
    character.position=finiteOr(character.position,glm::vec3(0));
    character.scale=std::clamp(finiteOr(character.scale,1),.5f,2.f);
    character.yawDegrees=std::remainder(finiteOr(character.yawDegrees,0),360.f);
    character.leftHandGesture=std::clamp(character.leftHandGesture,0,4);
    character.rightHandGesture=std::clamp(character.rightHandGesture,0,4);
    for(auto& offset:character.boneOffsets)
        offset=glm::clamp(finiteOr(offset,glm::vec3(0)),-120.f,120.f);
    character.poseIndex = std::min(character.poseIndex, 4u);
    character.expressionIndex = std::min(character.expressionIndex, 8u);
    for (auto& w : character.expressionWeights) w = std::clamp(finiteOr(w, 0), 0.f, 1.f);
    character.windStrength = std::clamp(finiteOr(character.windStrength,0),0.f,5.f);
    character.windAzimuthDegrees = std::clamp(finiteOr(character.windAzimuthDegrees,-65),-180.f,180.f);
    character.windTurbulence = std::clamp(finiteOr(character.windTurbulence,.35f),0.f,1.f);
    character.frozenCameraLocal = finiteOr(character.frozenCameraLocal,glm::vec3(0));
    character.windPhaseSeconds = finiteOr(character.windPhaseSeconds,0);
    auto& env = state.backdrop;
    env.splatPosition=finiteOr(env.splatPosition,glm::vec3(0));
    env.splatRotationDegrees=finiteOr(env.splatRotationDegrees,glm::vec3(0));
    env.splatScale=std::clamp(finiteOr(env.splatScale,1),.05f,50.f);
    env.splatExposureEv=std::clamp(finiteOr(env.splatExposureEv,0),-6.f,6.f);
    env.splatOpacityScale=std::clamp(finiteOr(env.splatOpacityScale,1),.1f,2.f);
    env.splatScaleBias=std::clamp(finiteOr(env.splatScaleBias,1),.25f,2.5f);
    if (env.mode != BackgroundMode::GaussianSplat3D && env.mode != BackgroundMode::HdriEnvironment) env.mode = BackgroundMode::StudioCyclorama;
    env.hdriRotationDegrees = std::clamp(finiteOr(env.hdriRotationDegrees,0),-180.f,180.f);
    env.hdriExposureEv = std::clamp(finiteOr(env.hdriExposureEv,0),-8.f,8.f);
    env.probeStrength=std::clamp(finiteOr(env.probeStrength,1),0.f,2.f);
    env.probeShadowTint=std::clamp(finiteOr(env.probeShadowTint,.65f),0.f,1.f);
    env.iblIntensity = std::clamp(finiteOr(env.iblIntensity,1),0.f,2.f);
    env.groundMode = std::clamp(env.groundMode,0,2);
    character.expressionWeight = std::clamp(
        finiteOr(character.expressionWeight, 1.0f),
        0.0f,
        1.0f
    );
    character.toonShadowStrength = std::clamp(
        finiteOr(character.toonShadowStrength, 1.0f),
        0.0f,
        2.0f
    );
    character.toonTransitionSoftness = std::clamp(
        finiteOr(character.toonTransitionSoftness, 0.08f),
        0.0f,
        1.0f
    );
    character.outlineWidthPixels = std::clamp(
        finiteOr(character.outlineWidthPixels, 1.5f),
        0.0f,
        12.0f
    );
    character.outlineColor = clampColor(
        character.outlineColor,
        {0.08f, 0.06f, 0.09f}
    );

    auto& optics=state.postProcess;
    optics.aoIntensity=std::clamp(finiteOr(optics.aoIntensity,.42f),0.0f,1.0f);
    optics.aoRadiusMeters=std::clamp(finiteOr(optics.aoRadiusMeters,.26f),0.05f,1.0f);
    auto& ss = state.output.exportSupersample;
    ss = std::isfinite(ss) ? (ss >= 1.75f ? 2.f : ss >= 1.25f ? 1.5f : 1.f) : 1.f;
    optics.msaaSamples=optics.msaaSamples>=8?8:optics.msaaSamples>=4?4:(optics.msaaSamples>=2?2:1);
    optics.bokehShape=std::clamp(optics.bokehShape,0,2);
    optics.filmGrainIntensity=std::clamp(finiteOr(optics.filmGrainIntensity,0),0.f,.5f);
    optics.chromaticAberration=std::clamp(finiteOr(optics.chromaticAberration,0),0.f,1.f);
    optics.lutIntensity=std::clamp(finiteOr(optics.lutIntensity,0),0.f,1.f);
    auto safeName=[](const std::string& name){
        return !name.empty() && name.find_first_of("/\\:")==std::string::npos && name!="." && name!="..";
    };
    if(!safeName(character.characterAsset)) character.characterAsset="AvatarSample_1.vrm";
    if(!safeName(optics.lutName)) optics.lutName.clear();
    ColorGradeState& grade = state.colorGrade;
    grade.exposureEv = std::clamp(
        finiteOr(grade.exposureEv, 0.0f),
        -10.0f,
        10.0f
    );
    grade.temperatureKelvin = std::clamp(
        finiteOr(grade.temperatureKelvin, 6500.0f),
        2000.0f,
        12000.0f
    );
    grade.tint = std::clamp(finiteOr(grade.tint, 0.0f), -1.0f, 1.0f);
    grade.contrast = std::clamp(
        finiteOr(grade.contrast, 1.0f),
        0.0f,
        2.0f
    );
    grade.saturation = std::clamp(
        finiteOr(grade.saturation, 1.0f),
        0.0f,
        2.0f
    );

    PostProcessState& post = state.postProcess;
    post.bloomThreshold = std::clamp(
        finiteOr(post.bloomThreshold, 1.0f),
        0.0f,
        64.0f
    );
    post.bloomIntensity = std::clamp(
        finiteOr(post.bloomIntensity, 0.12f),
        0.0f,
        4.0f
    );
    post.vignetteIntensity = std::clamp(
        finiteOr(post.vignetteIntensity, 0.12f),
        0.0f,
        1.0f
    );
}

} // namespace studio
