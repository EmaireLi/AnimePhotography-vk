#pragma once
#include <filesystem>
#include <glm/glm.hpp>
#include <string>
#include <vector>
namespace studio {
struct ColorLut {
    unsigned size=0;
    glm::vec3 minimum{0}, maximum{1};
    std::vector<glm::vec4> colors;
};
bool loadCube(const std::filesystem::path&, ColorLut&, std::string& error);
}
