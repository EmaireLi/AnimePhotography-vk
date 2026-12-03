#pragma once

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

namespace studio {

struct GeometryVertex {
    glm::vec3 position{};
    glm::vec3 normal{};
    glm::vec2 uv{};
    std::uint32_t objectIndex = 0;
};

struct MeshSpan {
    std::uint32_t firstIndex = 0;
    std::uint32_t indexCount = 0;
};

// A deliberately small, procedural photography set.  Keeping it procedural
// makes the demo reproducible and leaves the only external asset slot to the
// character.
struct StudioGeometry {
    std::vector<GeometryVertex> vertices;
    std::vector<std::uint32_t> indices;
    MeshSpan cyclorama;
    MeshSpan platform;
    MeshSpan practicals;
};

StudioGeometry makeStudioGeometry();

} // namespace studio
