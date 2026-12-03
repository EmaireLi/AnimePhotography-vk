#include "studio/shot_io.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace studio {
namespace {

using Json = nlohmann::json;

constexpr std::uint32_t shotFormatVersion = 1;

Json vec3ToJson(const glm::vec3& value) {
    return Json::array({value.x, value.y, value.z});
}

bool readVec3(const Json& object, const char* key, glm::vec3& value) {
    const auto it = object.find(key);
    if (it == object.end() || !it->is_array() || it->size() != 3) {
        return false;
    }

    try {
        value = {
            (*it)[0].get<float>(),
            (*it)[1].get<float>(),
            (*it)[2].get<float>(),
        };
        return true;
    } catch (const Json::exception&) {
        return false;
    }
}

template <typename T>
void readValue(const Json& object, const char* key, T& value) {
    const auto it = object.find(key);
    if (it == object.end()) {
        return;
    }
    try {
        value = it->get<T>();
    } catch (const Json::exception&) {
        // A malformed optional field keeps the default ShotState value.
    }
}

Json cameraToJson(const CameraState& camera) {
    return {
        {"position", vec3ToJson(camera.position)},
        {"target", vec3ToJson(camera.target)},
        {"roll_degrees", camera.rollDegrees},
        {"up", vec3ToJson(camera.up)},
        {"focal_length_mm", camera.focalLengthMm},
        {"aperture_f_number", camera.apertureFNumber},
        {"focus_distance_m", camera.focusDistanceMeters},
        {"focus_locked", camera.focusLocked},
        {"near_plane_m", camera.nearPlaneMeters},
        {"far_plane_m", camera.farPlaneMeters},
    };
}

void readCamera(const Json& json, CameraState& camera) {
    if (!json.is_object()) {
        return;
    }
    readVec3(json, "position", camera.position);
    readVec3(json, "target", camera.target);
    readValue(json, "roll_degrees", camera.rollDegrees);
    readVec3(json, "up", camera.up);
    readValue(json, "focal_length_mm", camera.focalLengthMm);
    readValue(json, "aperture_f_number", camera.apertureFNumber);
    readValue(json, "focus_distance_m", camera.focusDistanceMeters);
    readValue(json, "focus_locked", camera.focusLocked);
    readValue(json, "near_plane_m", camera.nearPlaneMeters);
    readValue(json, "far_plane_m", camera.farPlaneMeters);
}

Json lightToJson(const LightState& light) {
    return {
        {"role", static_cast<std::uint32_t>(light.role)},
        {"position", vec3ToJson(light.position)},
        {"target", vec3ToJson(light.target)},
        {"color", vec3ToJson(light.color)},
        {"intensity", light.intensity},
        {"enabled", light.enabled},
        {"width_m", light.widthMeters},
        {"height_m", light.heightMeters},
        {"casts_shadow", light.castsShadow},
    };
}

void readLight(const Json& json, LightState& light) {
    if (!json.is_object()) {
        return;
    }
    readVec3(json, "position", light.position);
    readVec3(json, "target", light.target);
    readVec3(json, "color", light.color);
    readValue(json, "intensity", light.intensity);
    readValue(json, "enabled", light.enabled);
    readValue(json, "width_m", light.widthMeters);
    readValue(json, "height_m", light.heightMeters);
    readValue(json, "casts_shadow", light.castsShadow);
}

Json toJson(const ShotState& state) {
    Json lights = Json::array();
    for (const LightState& light : state.lights) {
        lights.push_back(lightToJson(light));
    }

    Json result = {
        {"format", "anime-photography-shot"},
        {"version", shotFormatVersion},
        {"camera", cameraToJson(state.camera)},
        {"lights", std::move(lights)},
        {"character", {
            {"character_asset", state.character.characterAsset},
            {"spring_bone_enabled", state.character.springBoneEnabled},
            {"breathing_enabled", state.character.breathingEnabled},
            {"auto_blink_enabled", state.character.autoBlinkEnabled},
            {"frozen", state.character.frozen},
            {"wind_strength", state.character.windStrength},
            {"wind_azimuth_degrees", state.character.windAzimuthDegrees},
            {"wind_turbulence", state.character.windTurbulence},
            {"wind_phase_seconds", state.character.windPhaseSeconds},
            {"animation_step", state.character.animationStep},
            {"expression_weights", state.character.expressionWeights},
            {"gaze_camera_local", vec3ToJson(state.character.frozenCameraLocal)},
            {"look_at_camera", state.character.lookAtCamera},
            {"look_at_weight", state.character.lookAtWeight},
            {"pose_index", state.character.poseIndex},
            {"expression_index", state.character.expressionIndex},
            {"expression_weight", state.character.expressionWeight},
            {"toon_shadow_strength", state.character.toonShadowStrength},
            {"toon_transition_softness", state.character.toonTransitionSoftness},
            {"outline_enabled", state.character.outlineEnabled},
            {"outline_width_px", state.character.outlineWidthPixels},
            {"outline_color", vec3ToJson(state.character.outlineColor)},
        }},
        {"color_grade", {
            {"exposure_ev", state.colorGrade.exposureEv},
            {"temperature_kelvin", state.colorGrade.temperatureKelvin},
            {"tint", state.colorGrade.tint},
            {"contrast", state.colorGrade.contrast},
            {"saturation", state.colorGrade.saturation},
        }},
        {"post_process", {
            {"edge_aa", state.postProcess.edgeAA},
            {"msaa_samples", state.postProcess.msaaSamples},
            {"bokeh_shape", state.postProcess.bokehShape},
            {"film_grain_intensity", state.postProcess.filmGrainIntensity},
            {"chromatic_aberration", state.postProcess.chromaticAberration},
            {"lut_intensity", state.postProcess.lutIntensity},
            {"lut_name", state.postProcess.lutName},
            {"depth_of_field_enabled", state.postProcess.depthOfFieldEnabled},
            {"aoEnabled",state.postProcess.aoEnabled},
            {"aoIntensity",state.postProcess.aoIntensity},
            {"aoRadiusMeters",state.postProcess.aoRadiusMeters},
            {"bloom_enabled", state.postProcess.bloomEnabled},
            {"bloom_threshold", state.postProcess.bloomThreshold},
            {"bloom_intensity", state.postProcess.bloomIntensity},
            {"vignette_enabled", state.postProcess.vignetteEnabled},
            {"vignette_intensity", state.postProcess.vignetteIntensity},
        }},
        {"backdrop", {
            {"background_mode", state.backdrop.mode},
            {"splat_file", state.backdrop.splatFile},
            {"splat_position", vec3ToJson(state.backdrop.splatPosition)},
            {"splat_rotation_degrees", vec3ToJson(state.backdrop.splatRotationDegrees)},
            {"splat_scale", state.backdrop.splatScale},
            {"splat_exposure_ev", state.backdrop.splatExposureEv},
            {"splat_opacity_scale", state.backdrop.splatOpacityScale},
            {"splat_scale_bias", state.backdrop.splatScaleBias},
            {"splat_depth_occlusion", state.backdrop.splatDepthOcclusion},
            {"hdri_file", state.backdrop.hdriFile},
            {"hdri_rotation_degrees", state.backdrop.hdriRotationDegrees},
            {"hdri_exposure_ev", state.backdrop.hdriExposureEv},
            {"probe_strength",state.backdrop.probeStrength},
            {"probe_shadow_tint",state.backdrop.probeShadowTint},
            {"ibl_intensity", state.backdrop.iblIntensity},
            {"ground_mode", state.backdrop.groundMode},
            {"color", vec3ToJson(state.backdrop.color)},
            {"pedestal_color", vec3ToJson(state.backdrop.pedestalColor)},
            {"gradation", state.backdrop.gradation},
            {"gobo_mode", state.backdrop.goboMode},
            {"gobo_scale", state.backdrop.goboScale},
            {"gobo_softness", state.backdrop.goboSoftness},
            {"practicals_enabled", state.backdrop.practicalsEnabled},
            {"practical_kelvin", state.backdrop.practicalKelvin},
            {"practical_intensity", state.backdrop.practicalIntensity},
        }},
        {"output", {
            {"width", state.output.width},
            {"export_supersample", state.output.exportSupersample},
            {"height", state.output.height},
        }},
    };
    auto& character=result["character"];
    character["hairShadowStrength"]=state.character.hairShadowStrength;
    character["hairShadowOffset"]=state.character.hairShadowOffset;
    character["skinSssStrength"]=state.character.skinSssStrength;
    character["eyeSpecularIntensity"]=state.character.eyeSpecularIntensity;
    character["eyebrowThroughHair"]=state.character.eyebrowThroughHair;
    character["position"]=vec3ToJson(state.character.position);
    for(size_t i=0;i<poseBones.size();++i)
        character["boneOffsets"][poseBones[i]]=vec3ToJson(state.character.boneOffsets[i]);
    character["yawDegrees"]=state.character.yawDegrees;
    character["scale"]=state.character.scale;
    character["leftHandGesture"]=state.character.leftHandGesture;
    character["rightHandGesture"]=state.character.rightHandGesture;
    const auto& snapshot = state.character.snapshot;
    if (!snapshot.rig.empty())
        result["character"]["snapshot"] = {{"rig",snapshot.rig},{"pose",snapshot.pose},{"tails",snapshot.tails}};
    return result;
}

bool fromJson(const Json& root, ShotState& state, std::string& error) {
    if (!root.is_object() || root.value("format", "") != "anime-photography-shot") {
        error = "Not an Anime Photography shot file.";
        return false;
    }

    const std::uint32_t version = root.value("version", 0u);
    if (version == 0 || version > shotFormatVersion) {
        std::ostringstream message;
        message << "Unsupported shot file version: " << version;
        error = message.str();
        return false;
    }

    ShotState loaded{};
    loaded.postProcess.msaaSamples = 2; // Legacy shots used 2x before v3.1.
    loaded.postProcess.lutIntensity=0; // Preserve the grade of v1/v1.5 shots.
    if (const auto it = root.find("camera"); it != root.end()) {
        readCamera(*it, loaded.camera);
    }
    if (const auto it = root.find("lights");
        it != root.end() && it->is_array()) {
        const std::size_t count = std::min(it->size(), loaded.lights.size());
        for (std::size_t index = 0; index < count; ++index) {
            readLight((*it)[index], loaded.lights[index]);
        }
    }
    if (const auto it = root.find("character");
        it != root.end() && it->is_object()) {
        readValue(*it, "look_at_camera", loaded.character.lookAtCamera);
        readValue(*it, "look_at_weight", loaded.character.lookAtWeight);
        readValue(*it, "pose_index", loaded.character.poseIndex);
        readValue(*it, "expression_index", loaded.character.expressionIndex);
        readValue(*it, "expression_weight", loaded.character.expressionWeight);
        readValue(*it, "character_asset", loaded.character.characterAsset);
        readValue(*it, "spring_bone_enabled", loaded.character.springBoneEnabled);
        readValue(*it, "breathing_enabled", loaded.character.breathingEnabled);
        readValue(*it, "auto_blink_enabled", loaded.character.autoBlinkEnabled);
        readValue(*it, "frozen", loaded.character.frozen);
        readValue(*it, "wind_strength", loaded.character.windStrength);
        readValue(*it, "wind_azimuth_degrees", loaded.character.windAzimuthDegrees);
        readValue(*it, "wind_turbulence", loaded.character.windTurbulence);
        readValue(*it, "wind_phase_seconds", loaded.character.windPhaseSeconds);
        readValue(*it, "animation_step", loaded.character.animationStep);
        auto& c = loaded.character;
        readValue(*it,"hairShadowStrength",c.hairShadowStrength);
        readValue(*it,"hairShadowOffset",c.hairShadowOffset);
        readValue(*it,"skinSssStrength",c.skinSssStrength);
        readValue(*it,"eyeSpecularIntensity",c.eyeSpecularIntensity);
        readValue(*it,"eyebrowThroughHair",c.eyebrowThroughHair);

        readVec3(*it,"position",c.position);
        if(auto offsets=it->find("boneOffsets");offsets!=it->end() && offsets->is_object())
            for(size_t i=0;i<poseBones.size();++i) readVec3(*offsets,poseBones[i],c.boneOffsets[i]);
        readValue(*it,"yawDegrees",c.yawDegrees);
        readValue(*it,"scale",c.scale);
        readValue(*it,"leftHandGesture",c.leftHandGesture);
        readValue(*it,"rightHandGesture",c.rightHandGesture);

        if (it->contains("expression_weights") && (*it)["expression_weights"].is_array() && (*it)["expression_weights"].size() == 12)
            readValue(*it, "expression_weights", c.expressionWeights);
        else if (c.expressionIndex >= 1 && c.expressionIndex <= 4)
            c.expressionWeights[c.expressionIndex-1] = c.expressionWeight;
        else if (c.expressionIndex == 5) {
            c.expressionWeights[0] = .35f*c.expressionWeight;
            c.expressionWeights[3] = .65f*c.expressionWeight;
        }
        readVec3(*it, "gaze_camera_local", c.frozenCameraLocal);
        if (auto snap = it->find("snapshot"); snap != it->end() && snap->is_object()) {
            try {
                SpringSnapshot candidate;
                candidate.rig = snap->at("rig").get<std::string>();
                candidate.pose = snap->at("pose").get<unsigned>();
                const auto& tails = snap->at("tails");
                if (!tails.is_array() || tails.size()>65535) candidate.rig.clear();
                else for (const auto& tail : tails) {
                    if (!tail.is_array() || tail.size()!=6) { candidate.rig.clear(); break; }
                    candidate.tails.push_back(tail.get<std::array<float,6>>());
                }
                c.snapshot = std::move(candidate);
            } catch (const Json::exception&) { c.snapshot = {}; }
        }
        readValue(*it, "toon_shadow_strength", loaded.character.toonShadowStrength);
        readValue(*it, "toon_transition_softness", loaded.character.toonTransitionSoftness);
        readValue(*it, "outline_enabled", loaded.character.outlineEnabled);
        readValue(*it, "outline_width_px", loaded.character.outlineWidthPixels);
        readVec3(*it, "outline_color", loaded.character.outlineColor);
    }
    if (const auto it = root.find("color_grade");
        it != root.end() && it->is_object()) {
        readValue(*it, "exposure_ev", loaded.colorGrade.exposureEv);
        readValue(*it, "temperature_kelvin", loaded.colorGrade.temperatureKelvin);
        readValue(*it, "tint", loaded.colorGrade.tint);
        readValue(*it, "contrast", loaded.colorGrade.contrast);
        readValue(*it, "saturation", loaded.colorGrade.saturation);
    }
    if (const auto it = root.find("post_process");
        it != root.end() && it->is_object()) {
        readValue(*it, "edge_aa", loaded.postProcess.edgeAA);
        readValue(*it, "msaa_samples", loaded.postProcess.msaaSamples);
        readValue(*it, "bokeh_shape", loaded.postProcess.bokehShape);
        readValue(*it, "film_grain_intensity", loaded.postProcess.filmGrainIntensity);
        readValue(*it, "chromatic_aberration", loaded.postProcess.chromaticAberration);
        readValue(*it, "lut_intensity", loaded.postProcess.lutIntensity);
        readValue(*it, "lut_name", loaded.postProcess.lutName);
        readValue(*it, "depth_of_field_enabled", loaded.postProcess.depthOfFieldEnabled);
        readValue(*it,"aoEnabled",loaded.postProcess.aoEnabled);
        readValue(*it,"aoIntensity",loaded.postProcess.aoIntensity);
        readValue(*it,"aoRadiusMeters",loaded.postProcess.aoRadiusMeters);
        readValue(*it, "bloom_enabled", loaded.postProcess.bloomEnabled);
        readValue(*it, "bloom_threshold", loaded.postProcess.bloomThreshold);
        readValue(*it, "bloom_intensity", loaded.postProcess.bloomIntensity);
        readValue(*it, "vignette_enabled", loaded.postProcess.vignetteEnabled);
        readValue(*it, "vignette_intensity", loaded.postProcess.vignetteIntensity);
    }
    if (const auto it = root.find("backdrop"); it != root.end() && it->is_object()) {
        readValue(*it, "background_mode", loaded.backdrop.mode);
        readValue(*it, "splat_file", loaded.backdrop.splatFile);
        readVec3(*it, "splat_position", loaded.backdrop.splatPosition);
        readVec3(*it, "splat_rotation_degrees", loaded.backdrop.splatRotationDegrees);
        readValue(*it, "splat_scale", loaded.backdrop.splatScale);
        readValue(*it, "splat_exposure_ev", loaded.backdrop.splatExposureEv);
        readValue(*it, "splat_opacity_scale", loaded.backdrop.splatOpacityScale);
        readValue(*it, "splat_scale_bias", loaded.backdrop.splatScaleBias);
        readValue(*it, "splat_depth_occlusion", loaded.backdrop.splatDepthOcclusion);
        readValue(*it, "hdri_file", loaded.backdrop.hdriFile);
        readValue(*it, "hdri_rotation_degrees", loaded.backdrop.hdriRotationDegrees);
        readValue(*it, "hdri_exposure_ev", loaded.backdrop.hdriExposureEv);
        readValue(*it,"probe_strength",loaded.backdrop.probeStrength);
        readValue(*it,"probe_shadow_tint",loaded.backdrop.probeShadowTint);
        readValue(*it, "ibl_intensity", loaded.backdrop.iblIntensity);
        readValue(*it, "ground_mode", loaded.backdrop.groundMode);
        readVec3(*it, "color", loaded.backdrop.color);
        readVec3(*it, "pedestal_color", loaded.backdrop.pedestalColor);
        readValue(*it, "gradation", loaded.backdrop.gradation);
        readValue(*it, "gobo_mode", loaded.backdrop.goboMode);
        readValue(*it, "gobo_scale", loaded.backdrop.goboScale);
        readValue(*it, "gobo_softness", loaded.backdrop.goboSoftness);
        readValue(*it, "practicals_enabled", loaded.backdrop.practicalsEnabled);
        readValue(*it, "practical_kelvin", loaded.backdrop.practicalKelvin);
        readValue(*it, "practical_intensity", loaded.backdrop.practicalIntensity);
    }
    if (const auto it = root.find("output");
        it != root.end() && it->is_object()) {
        readValue(*it, "width", loaded.output.width);
        readValue(*it, "export_supersample", loaded.output.exportSupersample);
        readValue(*it, "height", loaded.output.height);
    }

    sanitize(loaded);
    state = loaded;
    error.clear();
    return true;
}

} // namespace

bool saveShot(
    const ShotState& state,
    const std::filesystem::path& path,
    std::string& error
) {
    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output) {
        error = "Could not open shot file for writing: " + path.string();
        return false;
    }

    output << std::setw(2) << toJson(state) << '\n';
    if (!output) {
        error = "Could not finish writing shot file: " + path.string();
        return false;
    }

    error.clear();
    return true;
}

bool loadShot(
    const std::filesystem::path& path,
    ShotState& state,
    std::string& error
) {
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        error = "Could not open shot file: " + path.string();
        return false;
    }

    try {
        Json root;
        input >> root;
        return fromJson(root, state, error);
    } catch (const Json::exception& exception) {
        error = std::string("Could not parse shot file: ") + exception.what();
        return false;
    }
}

} // namespace studio
