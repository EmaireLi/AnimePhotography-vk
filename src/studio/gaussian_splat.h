#pragma once
#include <array>
#include <filesystem>
#include <vector>
#include <glm/glm.hpp>

namespace studio {
struct GaussianSplat {
    glm::vec4 positionOpacity{}, scale{}, rotation{}, color{};
    std::array<glm::vec4, 3> sh{}; // RGB coefficients for each first-order basis
};
static_assert(sizeof(GaussianSplat) == 112);
// Throws a descriptive exception before publishing any partial scene.
std::vector<GaussianSplat> loadGaussianSplats(const std::filesystem::path &path);
} // namespace studio
