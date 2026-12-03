#pragma once

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <utility>
#include <vector>
#include <string>

namespace studio {

enum class LightRole : std::uint32_t {
    Key = 0,
    Fill = 1,
    Rim = 2,
};

struct CameraState {
    bool operator==(const CameraState&) const = default;
    glm::vec3 position{0.0f, 1.12f, 4.8f};
    glm::vec3 target{0.0f, 0.96f, 0.0f};
    glm::vec3 up{0.0f, 1.0f, 0.0f};

    // The virtual camera uses a fixed 36 x 24 mm full-frame gate.
    float rollDegrees = 0.0f;
    float focalLengthMm = 50.0f;
    float apertureFNumber = 4.0f;
    float focusDistanceMeters = 4.72f;
    bool focusLocked = false;

    float nearPlaneMeters = 0.05f;
    float farPlaneMeters = 200.0f;
};

struct LightState {
    bool operator==(const LightState&) const = default;
    LightRole role = LightRole::Key;
    glm::vec3 position{0.0f};
    glm::vec3 target{0.0f, 1.2f, 0.0f};
    glm::vec3 color{1.0f};
    float intensity = 1.0f;
    bool enabled = true;

    // Only the key light consumes these values in the first demo.
    float widthMeters = 1.0f;
    float heightMeters = 1.0f;
    bool castsShadow = false;
};

struct SpringSnapshot {
    bool operator==(const SpringSnapshot&) const = default;
    std::string rig;
    unsigned pose = 0;
    std::vector<std::array<float, 6>> tails; // current xyz, previous xyz
};

inline constexpr std::array<const char*, 17> poseBones{"hips", "spine", "chest", "neck", "head", "leftShoulder", "leftUpperArm", "leftLowerArm", "leftHand", "rightShoulder", "rightUpperArm", "rightLowerArm", "rightHand", "leftUpperLeg", "leftLowerLeg", "rightUpperLeg", "rightLowerLeg"};

struct CharacterState {
    glm::vec3 position{};
    float yawDegrees=0, scale=1;
    float hairShadowStrength=.55f;
    float hairShadowOffset=1.f;
    float skinSssStrength=.35f;
    float eyeSpecularIntensity=.35f;
    float eyebrowThroughHair=.20f;
    int leftHandGesture=0, rightHandGesture=0;
    std::array<glm::vec3, poseBones.size()> boneOffsets{};
    bool operator==(const CharacterState&) const = default;
    std::string characterAsset = "AvatarSample_1.vrm";
    bool springBoneEnabled = true, breathingEnabled = true, autoBlinkEnabled = true;
    bool frozen = false;
    float windStrength = 0, windAzimuthDegrees = -65, windTurbulence = 0.35f, windPhaseSeconds = 0;
    std::uint64_t animationStep = 0;
    glm::vec3 frozenCameraLocal{};
    SpringSnapshot snapshot{};
    std::array<float, 12> expressionWeights{};
    std::uint32_t poseIndex = 0;
    std::uint32_t expressionIndex = 0;
    bool lookAtCamera = true;
    float lookAtWeight = 0.75f;
    float expressionWeight = 1.0f;
    float toonShadowStrength = 1.0f;
    float toonTransitionSoftness = 0.08f;
    bool outlineEnabled = true;
    float outlineWidthPixels = 1.5f;
    glm::vec3 outlineColor{0.08f, 0.06f, 0.09f};
};

void mirrorPose(CharacterState& character);

struct ColorGradeState {
    bool operator==(const ColorGradeState&) const = default;
    float exposureEv = 0.0f;
    float temperatureKelvin = 6500.0f;
    float tint = 0.0f;
    float contrast = 1.0f;
    float saturation = 1.0f;
};

struct PostProcessState {
    bool operator==(const PostProcessState&) const = default;
    bool edgeAA = true;
    int msaaSamples = 4, bokehShape = 0;
    float filmGrainIntensity = 0, chromaticAberration = 0, lutIntensity = .35f;
    std::string lutName = "01_fuji_daylight_fresh.cube";
    bool aoEnabled=true;
    float aoIntensity=.42f;
    float aoRadiusMeters=.26f;
    bool depthOfFieldEnabled = true;
    bool bloomEnabled = true;
    float bloomThreshold = 1.0f;
    float bloomIntensity = 0.12f;
    bool vignetteEnabled = true;
    float vignetteIntensity = 0.12f;
};

enum class BackgroundMode { StudioCyclorama, HdriEnvironment, GaussianSplat3D };
struct BackdropState {
    bool operator==(const BackdropState&) const = default;
    BackgroundMode mode = BackgroundMode::StudioCyclorama;
    std::string splatFile = "01_sakura_shrine_path.ply";
    glm::vec3 splatPosition{}, splatRotationDegrees{};
    float splatScale=1, splatExposureEv=0, splatOpacityScale=1, splatScaleBias=1;
    bool splatDepthOcclusion=true;
    std::string hdriFile = "01_golden_hour_terrace.hdr";
    float probeStrength=1, probeShadowTint=.65f;
    float hdriRotationDegrees = 0, hdriExposureEv = 0, iblIntensity = 1;
    int groundMode = 2; // hidden, pedestal, shadow catcher
    glm::vec3 color{0.42f, 0.50f, 0.58f};
    glm::vec3 pedestalColor{0.72f, 0.68f, 0.62f};
    float gradation = 1.0f;
    int goboMode = 0;
    float goboScale = 1.0f;
    float goboSoftness = 0.4f;
    bool practicalsEnabled = false;
    float practicalKelvin = 3200.0f;
    float practicalIntensity = 4.0f;
};

struct OutputState {
    bool operator==(const OutputState&) const = default;
    std::uint32_t width = 1920;
    std::uint32_t height = 1080;
    float exportSupersample = 1.f;
};

struct ShotState {
    bool operator==(const ShotState&) const = default;
    CameraState camera{};
    std::array<LightState, 3> lights{
        LightState{
            LightRole::Key,
            {-2.4f, 3.2f, 2.8f},
            {0.0f, 1.2f, 0.0f},
            {1.0f, 0.92f, 0.84f},
            6.0f,
            true,
            1.2f,
            1.2f,
            true,
        },
        LightState{
            LightRole::Fill,
            {2.5f, 2.0f, 2.2f},
            {0.0f, 1.1f, 0.0f},
            {0.78f, 0.88f, 1.0f},
            2.0f,
            true,
            1.5f,
            1.5f,
            false,
        },
        LightState{
            LightRole::Rim,
            {0.8f, 2.8f, -2.5f},
            {0.0f, 1.4f, 0.0f},
            {1.0f, 0.76f, 0.64f},
            3.5f,
            true,
            0.8f,
            1.4f,
            false,
        },
    };
    CharacterState character{};
    ColorGradeState colorGrade{};
    PostProcessState postProcess{};
    BackdropState backdrop{};
    OutputState output{};
};

// Returns the visible output aspect ratio. Invalid dimensions are treated as 1:1.
float outputAspect(const OutputState& output);

// Returns the part of a 36 x 24 mm gate used by the requested output aspect.
// Portrait output rotates the full-frame gate before applying the crop.
std::pair<float, float> croppedSensorGateMm(float outputAspectRatio);

float verticalFieldOfViewRadians(
    float focalLengthMm,
    float outputAspectRatio
);

glm::mat4 makeViewMatrix(const CameraState& camera);
glm::mat4 makeProjectionMatrix(
    const CameraState& camera,
    float outputAspectRatio
);

float distanceToFocusPoint(
    const CameraState& camera,
    const glm::vec3& worldPoint
);

// Clamps persisted or UI-provided values before they reach rendering code.
void sanitize(ShotState& state);

} // namespace studio
