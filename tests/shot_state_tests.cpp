#include "studio/shot_state.h"
#include "studio/camera_motion.h"
#include "studio/shot_io.h"
#include "studio/lut_loader.h"
#include "studio/png_writer.h"

#include <glm/gtc/constants.hpp>

#include <cassert>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <string>
#include <vector>

namespace {

bool nearlyEqual(float a, float b, float epsilon = 1.0e-4f) {
    return std::abs(a - b) <= epsilon;
}

} // namespace

int main() {
    using namespace studio;

    assert(nearlyEqual(outputAspect({1920, 1080}), 16.0f / 9.0f));
    assert(nearlyEqual(outputAspect({0, 0}), 1.0f));

    const auto landscapeGate = croppedSensorGateMm(3.0f / 2.0f);
    assert(nearlyEqual(landscapeGate.first, 36.0f));
    assert(nearlyEqual(landscapeGate.second, 24.0f));

    const auto wideGate = croppedSensorGateMm(16.0f / 9.0f);
    assert(nearlyEqual(wideGate.first, 36.0f));
    assert(nearlyEqual(wideGate.second, 20.25f));

    const auto portraitGate = croppedSensorGateMm(4.0f / 5.0f);
    assert(nearlyEqual(portraitGate.first, 24.0f));
    assert(nearlyEqual(portraitGate.second, 30.0f));

    const float expectedFov =
        2.0f * std::atan(24.0f / (2.0f * 50.0f));
    assert(nearlyEqual(
        verticalFieldOfViewRadians(50.0f, 3.0f / 2.0f),
        expectedFov
    ));

    CameraState camera{};
    camera.position = {0.0f, 0.0f, 5.0f};
    assert(nearlyEqual(
        distanceToFocusPoint(camera, {0.0f, 0.0f, 0.0f}),
        5.0f
    ));

    ShotState invalid{};
    invalid.output = {0, 999999};
    invalid.camera.focalLengthMm = std::numeric_limits<float>::quiet_NaN();
    invalid.camera.apertureFNumber = -20.0f;
    invalid.camera.nearPlaneMeters = 3.0f;
    invalid.camera.farPlaneMeters = 1.0f;
    invalid.colorGrade.temperatureKelvin = 50000.0f;
    invalid.postProcess.vignetteIntensity = -1.0f;
    sanitize(invalid);

    assert(invalid.output.width == 1);
    assert(invalid.output.height == 16384);
    assert(nearlyEqual(invalid.camera.focalLengthMm, 50.0f));
    assert(nearlyEqual(invalid.camera.apertureFNumber, 0.7f));
    assert(invalid.camera.farPlaneMeters > invalid.camera.nearPlaneMeters);
    assert(nearlyEqual(invalid.colorGrade.temperatureKelvin, 12000.0f));
    assert(nearlyEqual(invalid.postProcess.vignetteIntensity, 0.0f));

    for (auto [weight, expected] : {std::pair{-1.0f, 0.0f}, {2.0f, 1.0f},
             {std::numeric_limits<float>::quiet_NaN(), 0.75f}}) {
        invalid.character.lookAtWeight = weight;
        sanitize(invalid);
        assert(nearlyEqual(invalid.character.lookAtWeight, expected));
    }
    ShotState atmosphere{};
    auto& b = atmosphere.backdrop;
    auto checkDefaults = [](const ShotState& shot) {
        const auto& b = shot.backdrop;
        assert(shot.camera.rollDegrees == 0 && b.goboMode == 0 && !b.practicalsEnabled);
        assert(b.color == glm::vec3(0.42f,0.50f,0.58f) && b.pedestalColor == glm::vec3(0.72f,0.68f,0.62f));
        assert(b.gradation == 1 && b.goboScale == 1 && b.goboSoftness == 0.4f);
        assert(b.practicalKelvin == 3200 && b.practicalIntensity == 4);
    };
    checkDefaults(atmosphere);
    atmosphere.camera.rollDegrees = 100;
    b.color = {-1,2,std::numeric_limits<float>::quiet_NaN()};
    b.pedestalColor = {4,-2,0};
    b.goboMode = 9; b.goboScale = -1; b.goboSoftness = 9;
    b.gradation = -1; b.practicalIntensity = 100; b.practicalKelvin = 0;
    sanitize(atmosphere);
    assert(atmosphere.camera.rollDegrees == 45 && b.color == glm::vec3(0,1,0.58f));
    assert(b.pedestalColor == glm::vec3(1,0,0) && b.goboMode == 3 && b.goboScale == 0.25f);
    assert(b.goboSoftness == 1 && b.gradation == 0 && b.practicalIntensity == 24 && b.practicalKelvin == 2000);
    camera.rollDegrees = -100;
    camera.target = {0,0,0};
    auto tilted = makeViewMatrix(camera) * glm::vec4(1,0,0,1);
    assert(nearlyEqual(tilted.x, std::sqrt(0.5f)) && nearlyEqual(tilted.y, -std::sqrt(0.5f)));
    const glm::mat4 view = makeViewMatrix(camera);
    const glm::mat4 projection = makeProjectionMatrix(camera, 16.0f / 9.0f);
    for (int column = 0; column < 4; ++column) {
        for (int row = 0; row < 4; ++row) {
            assert(std::isfinite(view[column][row]));
            assert(std::isfinite(projection[column][row]));
        }
    }

    const std::filesystem::path shotPath =
        std::filesystem::temp_directory_path() /
        "anime_photography_shot_state_test.json";
    ShotState saved{};
    saved.backdrop = atmosphere.backdrop;
    saved.backdrop.practicalsEnabled = true;
    saved.camera.rollDegrees = -13.5f;
    saved.camera.focalLengthMm = 85.0f;
    saved.camera.focusLocked = true;
    saved.lights[0].intensity = 17.5f;
    saved.character.lookAtWeight = 0.32f;
    saved.character.lookAtCamera = false;
    saved.character.poseIndex = 4;
    saved.colorGrade.temperatureKelvin = 7200.0f;
    saved.postProcess.vignetteIntensity = 0.37f;
    saved.output = {2160, 3840};

    std::string ioError;
    assert(saveShot(saved, shotPath, ioError));
    ShotState loaded{};
    assert(loadShot(shotPath, loaded, ioError));
    assert(nearlyEqual(loaded.camera.focalLengthMm, 85.0f));
    assert(loaded.camera.focusLocked);
    assert(nearlyEqual(loaded.lights[0].intensity, 17.5f));
    assert(loaded.character.poseIndex == 4);
    assert(nearlyEqual(loaded.colorGrade.temperatureKelvin, 7200.0f));
    assert(nearlyEqual(loaded.postProcess.vignetteIntensity, 0.37f));
    assert(loaded.output.width == 2160);
    assert(loaded.output.height == 3840);

    assert(loaded.camera.rollDegrees == -13.5f);
    const auto& restored = loaded.backdrop;
    assert(restored.color == b.color && restored.pedestalColor == b.pedestalColor);
    assert(restored.gradation == b.gradation && restored.goboMode == b.goboMode);
    assert(restored.goboScale == b.goboScale && restored.goboSoftness == b.goboSoftness);
    assert(restored.practicalsEnabled && restored.practicalKelvin == b.practicalKelvin && restored.practicalIntensity == b.practicalIntensity);
    assert(!loaded.character.lookAtCamera);
    assert(nearlyEqual(loaded.character.lookAtWeight, 0.32f));
    std::ofstream(shotPath) << R"({"format":"anime-photography-shot","version":1,"character":{}})";
    assert(loadShot(shotPath, loaded, ioError));
    checkDefaults(loaded);
    assert(loaded.character.lookAtCamera && nearlyEqual(loaded.character.lookAtWeight, 0.75f));
    assert(loaded.character.springBoneEnabled && loaded.character.autoBlinkEnabled && loaded.character.breathingEnabled);
    assert(!loaded.character.frozen && loaded.character.windStrength==0 && loaded.character.windAzimuthDegrees==-65);
    assert(loaded.backdrop.mode==BackgroundMode::StudioCyclorama && loaded.backdrop.iblIntensity==1);
    std::ofstream(shotPath) << R"({"format":"anime-photography-shot","version":1,"character":{"expression_index":5,"expression_weight":0.8}})";
    assert(loadShot(shotPath,loaded,ioError));
    assert(nearlyEqual(loaded.character.expressionWeights[0],.28f));
    assert(nearlyEqual(loaded.character.expressionWeights[3],.52f));
    loaded.character.windStrength=80;
    loaded.character.windTurbulence=-2;
    loaded.character.windAzimuthDegrees=400;
    loaded.character.windPhaseSeconds=3.2f;
    loaded.character.frozen=true;
    loaded.character.snapshot={"test-rig",0,{{1,2,3,4,5,6}}};
    loaded.backdrop.mode=BackgroundMode::HdriEnvironment;
    loaded.backdrop.hdriFile="city.hdr";
    loaded.backdrop.hdriRotationDegrees=360;
    loaded.backdrop.iblIntensity=11;
    loaded.backdrop.hdriExposureEv=-90;
    for(int i=0;i<12;++i) loaded.character.expressionWeights[i]=float(i)/10;
    sanitize(loaded);
    assert(saveShot(loaded,shotPath,ioError) && loadShot(shotPath,loaded,ioError));
    assert(loaded.character.windStrength==5 && loaded.character.windTurbulence==0 && loaded.character.windAzimuthDegrees==180);
    assert(loaded.character.frozen && loaded.character.snapshot.tails[0][4]==5);
    assert(loaded.backdrop.iblIntensity==2 && loaded.backdrop.hdriRotationDegrees==180 && loaded.backdrop.hdriExposureEv==-8);
    assert(loaded.backdrop.hdriFile=="city.hdr" && loaded.backdrop.mode==BackgroundMode::HdriEnvironment);
    for(int i=0;i<12;++i) assert(nearlyEqual(loaded.character.expressionWeights[i],std::min(float(i)/10,1.f)));
    const auto cubePath=shotPath.parent_path()/"studio_test_lut.cube";
    ColorLut cube;
    {
        std::ofstream table(cubePath);
        table<<"# display transform\nTITLE \"test\"\nDOMAIN_MIN -1 0 .2\nDOMAIN_MAX 2 1 3\nLUT_3D_SIZE 2\n\n";
        for(int b=0;b<2;++b) for(int g=0;g<2;++g) for(int r=0;r<2;++r)
            table<<r<<" "<<g<<" "<<b<<" # rgb\n";
    }
    assert(loadCube(cubePath,cube,ioError));
    assert(cube.size==2 && cube.colors.size()==8 && cube.minimum.x==-1 && cube.maximum.z==3);
    assert(cube.colors[1]==glm::vec4(1,0,0,1));
    for(auto invalid:{"LUT_3D_SIZE 4\n1 0 0","LUT_3D_SIZE 2\nbad","LUT_3D_SIZE 0","LUT_1D_SIZE 17"}) {
        std::ofstream(cubePath)<<invalid;
        assert(!loadCube(cubePath,cube,ioError) && !ioError.empty());
        assert(cube.size==2 && cube.colors.size()==8);
    }
    std::filesystem::remove(cubePath);
    auto& optics=loaded.postProcess;
    optics.msaaSamples=7; optics.bokehShape=9; optics.lutName="look.cube";
    optics.filmGrainIntensity=3; optics.chromaticAberration=-5; optics.lutIntensity=2;
    loaded.character.characterAsset="actor.vrm";
    sanitize(loaded);
    assert(saveShot(loaded,shotPath,ioError));
    ShotState restored18;
    assert(loadShot(shotPath,restored18,ioError));
    assert(restored18.postProcess==optics && restored18.character.characterAsset=="actor.vrm");
    assert(optics.msaaSamples==4 && optics.bokehShape==2 && optics.filmGrainIntensity==.5f);
    assert(optics.chromaticAberration==0 && optics.lutIntensity==1);
    std::ofstream(shotPath)<<R"({"format":"anime-photography-shot","version":1,"post_process":{"bloom_enabled":true},"character":{"wind_strength":2}})";
    assert(loadShot(shotPath,loaded,ioError) && loaded.character.windStrength==2 && loaded.postProcess.lutIntensity==0);
    assert(loaded.character.characterAsset=="AvatarSample_1.vrm");
    assert(ShotState{}.postProcess.msaaSamples==4);
    assert(loaded.postProcess.msaaSamples==2 && loaded.postProcess.edgeAA && loaded.output.exportSupersample==1.f);
    for(float scale:{-1.f,1.5f,10.f}){
        auto test=loaded;
        test.postProcess.msaaSamples=16;
        test.postProcess.edgeAA=false;
        test.output.exportSupersample=scale;
        sanitize(test);
        assert(test.postProcess.msaaSamples==8 && test.output.exportSupersample==std::clamp(scale,1.f,2.f));
        assert(saveShot(test,shotPath,ioError) && loadShot(shotPath,restored18,ioError));
        assert(restored18.output==test.output && restored18.postProcess==test.postProcess);
    }
    auto& character=loaded.character;
    assert(character.position==glm::vec3(0) && character.scale==1 && character.yawDegrees==0);
    assert(character.leftHandGesture==0 && character.rightHandGesture==0);
    for(auto offset:character.boneOffsets) assert(offset==glm::vec3(0));
    character.position={1,2,3}; character.scale=5; character.yawDegrees=375;
    character.leftHandGesture=-3; character.rightHandGesture=10;
    character.boneOffsets[5]={10,20,-150};
    sanitize(loaded);
    assert(character.scale==2 && character.yawDegrees==15 && character.leftHandGesture==0 && character.rightHandGesture==4);
    mirrorPose(character);
    assert(character.boneOffsets[9]==glm::vec3(10,-20,120) && character.leftHandGesture==4);
    assert(saveShot(loaded,shotPath,ioError) && loadShot(shotPath,restored18,ioError));
    assert(restored18.character==character);
    for(const auto& entry:std::filesystem::directory_iterator("assets/shots")) {
        auto name=entry.path().filename().string();
        if(name.size()<3 || name[2]!='_' || name.substr(0,2)>"12") continue;
        ShotState legacy;
        assert(loadShot(entry.path(),legacy,ioError));
        assert(nearlyEqual(legacy.character.hairShadowStrength,.55f) && legacy.postProcess.aoEnabled);
        if(name.substr(0,2)>"10") continue;
        assert(legacy.character.position==glm::vec3(0) && legacy.character.scale==1);
        for(auto v:legacy.character.boneOffsets) assert(v==glm::vec3(0));
    }
    ShotState v30;
    assert(nearlyEqual(v30.character.hairShadowStrength,.55f) && v30.postProcess.aoEnabled);
    assert(nearlyEqual(v30.character.hairShadowOffset,1) && nearlyEqual(v30.character.skinSssStrength,.35f));
    assert(nearlyEqual(v30.character.eyeSpecularIntensity,.35f) && nearlyEqual(v30.character.eyebrowThroughHair,.20f));
    assert(nearlyEqual(v30.postProcess.aoRadiusMeters,.26f) && nearlyEqual(v30.postProcess.aoIntensity,.42f));
    v30.character.hairShadowStrength=-5;v30.character.hairShadowOffset=9;v30.character.skinSssStrength=2;
    v30.character.eyeSpecularIntensity=-1;v30.character.eyebrowThroughHair=9;
    v30.postProcess.aoRadiusMeters=0;v30.postProcess.aoIntensity=2;v30.postProcess.aoEnabled=false;
    sanitize(v30);
    assert(v30.character.hairShadowStrength==0 && v30.character.hairShadowOffset==2.5f && v30.character.skinSssStrength==1);
    assert(v30.character.eyeSpecularIntensity==0 && v30.character.eyebrowThroughHair==.65f);
    assert(v30.postProcess.aoRadiusMeters==.05f && v30.postProcess.aoIntensity==1);
    assert(saveShot(v30,shotPath,ioError) && loadShot(shotPath,loaded,ioError));
    assert(loaded.character==v30.character && loaded.postProcess==v30.postProcess);
    CameraState anchor;anchor.position={0,1,4};anchor.target={0,1,0};anchor.focusDistanceMeters=7;
    for(auto motion:{CameraMotion::Live,CameraMotion::Dolly,CameraMotion::Orbit,CameraMotion::Crane,CameraMotion::Turntable}) {
        auto first=motionCamera(anchor,motion,0,true),mid=motionCamera(anchor,motion,.5f,true),last=motionCamera(anchor,motion,1,true);
        assert(glm::distance(mid.target,anchor.target)<1e-5f);
        assert(nearlyEqual(mid.focusDistanceMeters,glm::dot(glm::vec3(0,1,-3)-mid.position,glm::normalize(mid.target-mid.position))));
        if(motion==CameraMotion::Live) assert(first.position==mid.position && last.position==anchor.position);
        if(motion==CameraMotion::Dolly) assert(first.position.z>mid.position.z && mid.position.z>last.position.z);
        if(motion==CameraMotion::Crane) assert(first.position.y<mid.position.y && mid.position.y<last.position.y);
        if(motion==CameraMotion::Orbit) assert(nearlyEqual(first.position.x,-last.position.x) && mid.position==anchor.position);
        if(motion==CameraMotion::Turntable) assert(glm::distance(first.position,last.position)<.00001f && mid.position.z<0);
        assert(motionCamera(anchor,motion,1,false).focusDistanceMeters==7);
    }
    auto even=clipSize({961,1201});assert(even.width==960 && even.height==1200);
    std::error_code removeError;
    std::filesystem::remove(shotPath, removeError);

    const std::filesystem::path pngPath =
        std::filesystem::temp_directory_path() /
        "anime_photography_png_writer_test.png";
    const std::vector<std::uint8_t> pixels{
        255, 0, 0, 255,
        0, 255, 0, 255,
    };
    const auto mixed=downsamplePhoto(pixels,2,1,1,1);
    assert((mixed==std::vector<uint8_t>{188,188,0,255}));
    for(const auto& entry:std::filesystem::directory_iterator("assets/shots")){
        auto name=entry.path().filename().string();
        if(name.size()<3 || name[2]!='_' || name.substr(0,2)>"13") continue;
        ShotState legacy;
        assert(loadShot(entry.path(),legacy,ioError));
        assert(legacy.output.exportSupersample==1 && legacy.postProcess.edgeAA);
    }
    assert(writeRgbaPng(pngPath, 2, 1, pixels, ioError));
    std::ifstream pngInput(pngPath, std::ios::binary);
    const std::vector<std::uint8_t> pngBytes(
        std::istreambuf_iterator<char>(pngInput),
        {}
    );
    assert(pngBytes.size() > 32);
    assert(pngBytes[0] == 0x89 && pngBytes[1] == 'P');
    assert(pngBytes[16] == 0 && pngBytes[17] == 0);
    assert(pngBytes[18] == 0 && pngBytes[19] == 2);
    assert(pngBytes[20] == 0 && pngBytes[21] == 0);
    assert(pngBytes[22] == 0 && pngBytes[23] == 1);
    std::filesystem::remove(pngPath, removeError);

    return 0;
}
