#include "studio/gaussian_splat.h"
#include "studio/shot_state.h"
#include "studio/shot_io.h"
#include <cassert>
#include <cmath>
#include <fstream>
#include <limits>
#include <sstream>

using namespace studio;
int main() {
    const auto dir = std::filesystem::temp_directory_path();
    const auto path = dir / "studio_gaussian_loader_test.ply";
    std::vector<std::string> names = {"x",     "y",     "z",     "opacity", "scale_0", "scale_1", "scale_2",
                                      "rot_0", "rot_1", "rot_2", "rot_3",   "f_dc_0",  "f_dc_1",  "f_dc_2"};
    std::vector<float> values = {1, 2, 3, 1, 0, 1, -1, 2, 0, 2, 0, 1, -8, 0};
    auto write = [&](bool binary, const char *count = "1") {
        std::ofstream out(path, std::ios::binary);
        out << "ply\nformat " << (binary ? "binary_little_endian" : "ascii") << " 1.0\nelement vertex "
            << count << "\n";
        for (auto &n : names)
            out << "property float " << n << "\n";
        out << "end_header\n";
        if (binary)
            out.write(reinterpret_cast<const char *>(values.data()), values.size() * 4);
        else
            for (float v : values)
                out << v << " ";
    };
    auto rejected = [&] {
        try {
            loadGaussianSplats(path);
        } catch (const std::exception &) {
            return true;
        }
        return false;
    };
    for (int i = 0; i < 45; ++i) {
        names.push_back("f_rest_" + std::to_string(i));
        values.push_back(float(i));
    }
    for (bool binary : {true, false}) {
        write(binary);
        auto data = loadGaussianSplats(path);
        assert(data.size() == 1);
        auto &g = data[0];
        assert(g.positionOpacity.x == 1 && g.positionOpacity.z == 3);
        assert(std::abs(g.positionOpacity.w - .7310586f) < 1e-6f);
        assert(std::abs(g.color.x - .78209479f) < 1e-6f && g.color.y == 0);
        assert(std::abs(g.rotation.y - .70710678f) < 1e-6f && g.rotation.y == g.rotation.w);
        assert(std::abs(g.scale.y - std::exp(1.f)) < 1e-6f && std::abs(g.scale.z - std::exp(-1.f)) < 1e-6f);
        assert(glm::vec3(g.sh[2]) == glm::vec3(2, 17, 32));
    }
    names.resize(23);
    values.resize(23);
    write(true);
    assert(glm::vec3(loadGaussianSplats(path)[0].sh[1]) == glm::vec3(1,4,7));
    names.resize(14);
    values.resize(14);
    write(false);
    assert(loadGaussianSplats(path)[0].sh[0] == glm::vec4(0));
    values[4]=1000;values[5]=-1000;
    write(true);
    auto extreme=loadGaussianSplats(path)[0];
    assert(std::isfinite(extreme.scale.x) && extreme.scale.y>0);
    write(false);
    std::ofstream(path,std::ios::app) << " 99";
    assert(rejected());
    write(true, "1bad");
    assert(rejected());
    write(true, "1500001");
    assert(rejected());
    write(true, "2");
    assert(rejected());
    values[0] = std::numeric_limits<float>::quiet_NaN();
    write(true);
    assert(rejected());
    values[0] = 1;
    names[0] = "unused";
    write(false);
    assert(rejected());
    std::filesystem::remove(path);
    ShotState shot;
    auto &env = shot.backdrop;
    env.mode = BackgroundMode::GaussianSplat3D;
    env.splatFile = "custom.ply";
    env.splatPosition = {1, 2, 3};
    env.splatRotationDegrees = {-60, 90, 180};
    env.splatScale = 100;
    env.splatScaleBias = -2;
    env.splatOpacityScale = -3;
    env.splatExposureEv = 18;
    env.splatDepthOcclusion = false;
    sanitize(shot);
    assert(env.splatScale == 50 && env.splatScaleBias == .25f && env.splatOpacityScale == .1f &&
           env.splatExposureEv == 6);
    auto json = dir / "studio_splat_shot_test.json";
    std::string error;
    assert(saveShot(shot, json, error));
    ShotState loaded;
    assert(loadShot(json, loaded, error));
    assert(loaded.backdrop == env);
    env.splatPosition.x = std::numeric_limits<float>::infinity();
    env.splatScale = .001f;
    env.splatOpacityScale = 4;
    env.splatScaleBias = 8;
    env.splatExposureEv = -12;
    sanitize(shot);
    assert(env.splatScale == .05f && env.splatOpacityScale == 2 && env.splatScaleBias == 2.5f &&
           env.splatExposureEv == -6 && std::isfinite(env.splatPosition.x));
    for (auto legacy : {"04_fullbody_studio", "05_golden_wind_portrait", "08_film_heart_bokeh"}) {
        assert(
            loadShot(std::filesystem::path("assets/shots") / (std::string(legacy) + ".json"), loaded, error));
        assert(loaded.backdrop.splatDepthOcclusion && loaded.backdrop.splatFile == BackdropState{}.splatFile);
        assert(loaded.backdrop.mode != BackgroundMode::GaussianSplat3D);
    }
    std::filesystem::remove(json);
}
