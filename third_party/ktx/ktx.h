#pragma once

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

using ktx_uint8_t = std::uint8_t;
using ktx_size_t = std::size_t;

enum KTX_error_code {
    KTX_SUCCESS = 0,
    KTX_FILE_OPEN_FAILED = 1,
    KTX_FILE_DATA_ERROR = 2,
};

enum {
    KTX_TEXTURE_CREATE_LOAD_IMAGE_DATA_BIT = 1,
};

struct ktxTexture {
    std::uint32_t baseWidth = 0;
    std::uint32_t baseHeight = 0;
    std::uint32_t numLevels = 1;
    std::vector<ktx_uint8_t> imageData;
};

inline std::uint32_t ktx_read_u32_le(const ktx_uint8_t* p) {
    return static_cast<std::uint32_t>(p[0]) |
        (static_cast<std::uint32_t>(p[1]) << 8) |
        (static_cast<std::uint32_t>(p[2]) << 16) |
        (static_cast<std::uint32_t>(p[3]) << 24);
}

inline KTX_error_code ktxTexture_CreateFromNamedFile(
    const char* filename,
    unsigned int,
    ktxTexture** outTexture
) {
    *outTexture = nullptr;

    std::FILE* file = std::fopen(filename, "rb");
    if (!file) {
        return KTX_FILE_OPEN_FAILED;
    }

    std::fseek(file, 0, SEEK_END);
    long fileSize = std::ftell(file);
    std::fseek(file, 0, SEEK_SET);
    if (fileSize < 68) {
        std::fclose(file);
        return KTX_FILE_DATA_ERROR;
    }

    std::vector<ktx_uint8_t> bytes(static_cast<std::size_t>(fileSize));
    if (std::fread(bytes.data(), 1, bytes.size(), file) != bytes.size()) {
        std::fclose(file);
        return KTX_FILE_DATA_ERROR;
    }
    std::fclose(file);

    const ktx_uint8_t expectedIdentifier[12] = {
        0xAB, 0x4B, 0x54, 0x58, 0x20, 0x31,
        0x31, 0xBB, 0x0D, 0x0A, 0x1A, 0x0A,
    };
    if (std::memcmp(bytes.data(), expectedIdentifier, sizeof(expectedIdentifier)) != 0) {
        return KTX_FILE_DATA_ERROR;
    }

    std::uint32_t width = ktx_read_u32_le(bytes.data() + 36);
    std::uint32_t height = ktx_read_u32_le(bytes.data() + 40);
    std::uint32_t levels = ktx_read_u32_le(bytes.data() + 56);
    std::uint32_t keyValueBytes = ktx_read_u32_le(bytes.data() + 60);
    std::size_t imageSizeOffset = 64 + keyValueBytes;
    if (imageSizeOffset + 4 > bytes.size()) {
        return KTX_FILE_DATA_ERROR;
    }

    std::uint32_t imageSize = ktx_read_u32_le(bytes.data() + imageSizeOffset);
    std::size_t imageOffset = imageSizeOffset + 4;
    if (imageOffset + imageSize > bytes.size()) {
        return KTX_FILE_DATA_ERROR;
    }

    auto* texture = new ktxTexture;
    texture->baseWidth = width;
    texture->baseHeight = height;
    texture->numLevels = levels ? levels : 1;
    texture->imageData.assign(
        bytes.begin() + static_cast<std::ptrdiff_t>(imageOffset),
        bytes.begin() + static_cast<std::ptrdiff_t>(imageOffset + imageSize)
    );

    *outTexture = texture;
    return KTX_SUCCESS;
}

inline void ktxTexture_Destroy(ktxTexture* texture) {
    delete texture;
}

inline const ktx_uint8_t* ktxTexture_GetData(ktxTexture* texture) {
    return texture->imageData.data();
}

inline ktx_size_t ktxTexture_GetDataSize(ktxTexture* texture) {
    return texture->imageData.size();
}
