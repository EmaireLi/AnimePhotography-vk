#pragma once

#include "studio/shot_state.h"

#include <filesystem>
#include <string>

namespace studio {

// Shot files contain only user-visible photographic state. GPU handles, cached
// resources and frame synchronization never enter the format.
bool saveShot(
    const ShotState& state,
    const std::filesystem::path& path,
    std::string& error
);

bool loadShot(
    const std::filesystem::path& path,
    ShotState& state,
    std::string& error
);

} // namespace studio
