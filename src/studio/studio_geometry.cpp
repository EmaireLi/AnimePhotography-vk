#include "studio/studio_geometry.h"

#include <glm/gtc/constants.hpp>

#include <array>
#include <cmath>

namespace studio {
namespace {

std::uint32_t appendVertex(
    StudioGeometry& geometry,
    const glm::vec3& position,
    const glm::vec3& normal,
    const glm::vec2& uv,
    std::uint32_t objectIndex
) {
    geometry.vertices.push_back({position, normal, uv, objectIndex});
    return static_cast<std::uint32_t>(geometry.vertices.size() - 1);
}

MeshSpan appendCyclorama(StudioGeometry& geometry) {
    const std::uint32_t firstIndex = static_cast<std::uint32_t>(geometry.indices.size());
    constexpr float halfWidth = 30.0f;

    struct CrossSection {
        float y;
        float z;
        glm::vec3 normal;
    };
    std::vector<CrossSection> profile;
    profile.push_back({0.0f, 20.0f, {0.0f, 1.0f, 0.0f}});
    profile.push_back({0.0f, -2.0f, {0.0f, 1.0f, 0.0f}});

    constexpr std::uint32_t curveSegments = 48;
    for (std::uint32_t segment = 1; segment <= curveSegments; ++segment) {
        const float t = static_cast<float>(segment) /
            static_cast<float>(curveSegments);
        const float angle = -glm::half_pi<float>() +
            t * glm::half_pi<float>();
        profile.push_back({
            1.0f + std::sin(angle),
            -2.0f - std::cos(angle),
            {0.0f, -std::sin(angle), std::cos(angle)},
        });
    }
    profile.push_back({16.0f, -3.0f, {0.0f, 0.0f, 1.0f}});

    for (std::uint32_t row = 0; row < profile.size(); ++row) {
        const float v = static_cast<float>(row) /
            static_cast<float>(profile.size() - 1);
        appendVertex(
            geometry,
            {-halfWidth, profile[row].y, profile[row].z},
            profile[row].normal,
            {0.0f, v},
            1
        );
        appendVertex(
            geometry,
            {halfWidth, profile[row].y, profile[row].z},
            profile[row].normal,
            {1.0f, v},
            1
        );
    }

    for (std::uint32_t row = 0; row + 1 < profile.size(); ++row) {
        const std::uint32_t base = row * 2;
        geometry.indices.insert(
            geometry.indices.end(),
            {base, base + 2, base + 3, base, base + 3, base + 1}
        );
    }
    return {
        firstIndex,
        static_cast<std::uint32_t>(geometry.indices.size()) - firstIndex,
    };
}

MeshSpan appendPlatform(StudioGeometry& geometry) {
    const std::uint32_t firstIndex = static_cast<std::uint32_t>(geometry.indices.size());
    constexpr std::uint32_t segments = 128;
    constexpr float radius = 1.15f;
    constexpr float top = 0.16f;

    const std::uint32_t topCenter = appendVertex(
        geometry,
        {0.0f, top, 0.0f},
        {0.0f, 1.0f, 0.0f},
        {0.5f, 0.5f},
        2
    );
    for (std::uint32_t segment = 0; segment <= segments; ++segment) {
        const float angle = glm::two_pi<float>() *
            static_cast<float>(segment) / static_cast<float>(segments);
        const float x = std::cos(angle) * radius;
        const float z = std::sin(angle) * radius;
        appendVertex(
            geometry,
            {x, top, z},
            {0.0f, 1.0f, 0.0f},
            {x / (2.0f * radius) + 0.5f, z / (2.0f * radius) + 0.5f},
            2
        );
    }
    for (std::uint32_t segment = 0; segment < segments; ++segment) {
        geometry.indices.insert(
            geometry.indices.end(),
            {topCenter, topCenter + segment + 1, topCenter + segment + 2}
        );
    }

    // A rolled lip and recessed toe give the plinth a soft highlight and contact edge.
    constexpr std::array<glm::vec2, 6> profile{{
        {radius, top}, {1.16f, 0.156f}, {1.166f, 0.148f},
        {1.166f, 0.042f}, {1.18f, 0.035f}, {1.18f, 0.0f}
    }};
    for (std::size_t row = 1; row < profile.size(); ++row) {
        const auto a = profile[row - 1], b = profile[row];
        const auto base = static_cast<std::uint32_t>(geometry.vertices.size());
        for (unsigned i = 0; i <= segments; ++i) {
            const float angle = glm::two_pi<float>() * i / segments;
            glm::vec3 radial(std::cos(angle), 0, std::sin(angle));
            auto normal = glm::normalize(radial * (a.y - b.y) + glm::vec3(0, b.x - a.x, 0));
            for (auto point : {a, b})
                appendVertex(geometry, radial * point.x + glm::vec3(0, point.y, 0), normal, {}, 2);
            if (i > 0) {
                const auto k = base + 2 * i;
                geometry.indices.insert(geometry.indices.end(), {k-2, k, k-1, k-1, k, k+1});
            }
        }
    }
    return {
        firstIndex,
        static_cast<std::uint32_t>(geometry.indices.size()) - firstIndex,
    };
}

} // namespace

StudioGeometry makeStudioGeometry() {
    StudioGeometry geometry;
    geometry.cyclorama = appendCyclorama(geometry);
    geometry.platform = appendPlatform(geometry);
    // Three staggered strands at different depths. UVs describe the luminous bulb surface.
    geometry.practicals.firstIndex = static_cast<uint32_t>(geometry.indices.size());
    for (int row = 0; row < 3; ++row) {
        for (int column = -9; column <= 9; ++column) {
            const float phase = column * 1.73f + row * 2.23f;
            const float x = column * 0.235f + 0.09f * std::sin(phase);
            const float y = 0.75f + row * 0.52f + 0.28f * std::sin(column * 0.53f + row);
            const float z = -1.7f - row * 0.42f + 0.08f * std::cos(phase);
            const float r = 0.010f + 0.009f * (1 + std::sin(phase));
            const auto base = static_cast<uint32_t>(geometry.vertices.size());
            for (glm::vec2 uv : {glm::vec2(-1,-1), {1,-1}, {1,1}, {-1,1}})
                appendVertex(geometry, {x+r*uv.x,y+r*uv.y,z}, {0,0,1}, uv, 3);
            geometry.indices.insert(geometry.indices.end(), {base,base+1,base+2,base,base+2,base+3});
        }
    }
    geometry.practicals.indexCount = static_cast<uint32_t>(geometry.indices.size()) - geometry.practicals.firstIndex;
    return geometry;
}

} // namespace studio
