#pragma once
#include "studio/shot_state.h"

namespace studio {
enum class CameraMotion { Live, Dolly, Orbit, Crane, Turntable };
inline constexpr std::array<const char*,5> motionNames{"live","dolly","orbit","crane","turntable"};
CameraState motionCamera(const CameraState& anchor, CameraMotion motion, float t, bool trackFocus);
OutputState clipSize(OutputState source, unsigned shortEdge=0);
}
