#pragma once
#include "studio/character_asset.h"
namespace studio {
void solveSpringBones(const CharacterAsset&, CharacterState&, std::vector<glm::mat4>&,
                      const std::vector<glm::quat>&, unsigned steps);
}
