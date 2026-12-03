#pragma once

#include <cstdint>
#include <filesystem>
#include <span>
#include <vector>
#include <string>

namespace studio {

std::vector<uint8_t> downsamplePhoto(std::span<const uint8_t> rgba,unsigned width,unsigned height,unsigned outWidth,unsigned outHeight);

// Writes an 8-bit RGBA PNG. The small built-in encoder uses lossless stored
// DEFLATE blocks: photo files are larger, but export has no third-party runtime
// dependency and the byte layout remains straightforward to test.
bool writeRgbaPng(
    const std::filesystem::path& path,
    std::uint32_t width,
    std::uint32_t height,
    std::span<const std::uint8_t> rgbaPixels,
    std::string& error
);

} // namespace studio
