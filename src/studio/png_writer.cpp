#include "studio/png_writer.h"

#include <algorithm>
#include <cmath>
#include <array>
#include <fstream>
#include <limits>
#include <vector>

namespace studio {
namespace {

using Bytes = std::vector<std::uint8_t>;

void appendBigEndian(Bytes& bytes, std::uint32_t value) {
    bytes.push_back(static_cast<std::uint8_t>((value >> 24) & 0xffu));
    bytes.push_back(static_cast<std::uint8_t>((value >> 16) & 0xffu));
    bytes.push_back(static_cast<std::uint8_t>((value >> 8) & 0xffu));
    bytes.push_back(static_cast<std::uint8_t>(value & 0xffu));
}

std::uint32_t crc32(std::span<const std::uint8_t> bytes) {
    std::uint32_t crc = 0xffffffffu;
    for (const std::uint8_t byte : bytes) {
        crc ^= byte;
        for (int bit = 0; bit < 8; ++bit) {
            const std::uint32_t mask =
                0u - static_cast<std::uint32_t>(crc & 1u);
            crc = (crc >> 1u) ^ (0xedb88320u & mask);
        }
    }
    return ~crc;
}

std::uint32_t adler32(std::span<const std::uint8_t> bytes) {
    constexpr std::uint32_t modulus = 65521u;
    std::uint32_t a = 1u;
    std::uint32_t b = 0u;
    for (const std::uint8_t byte : bytes) {
        a = (a + byte) % modulus;
        b = (b + a) % modulus;
    }
    return (b << 16u) | a;
}

void appendChunk(Bytes& png, const std::array<char, 4>& type, const Bytes& data) {
    appendBigEndian(png, static_cast<std::uint32_t>(data.size()));
    const std::size_t crcStart = png.size();
    for (char value : type) {
        png.push_back(static_cast<std::uint8_t>(value));
    }
    png.insert(png.end(), data.begin(), data.end());
    appendBigEndian(
        png,
        crc32(std::span<const std::uint8_t>(png).subspan(crcStart))
    );
}

Bytes makeZlibStoredStream(std::span<const std::uint8_t> bytes) {
    Bytes compressed;
    compressed.reserve(bytes.size() + bytes.size() / 65535u * 5u + 16u);
    compressed.push_back(0x78u);
    compressed.push_back(0x01u);

    std::size_t offset = 0;
    while (offset < bytes.size()) {
        const std::size_t remaining = bytes.size() - offset;
        const std::uint16_t count = static_cast<std::uint16_t>(
            std::min<std::size_t>(remaining, 65535u)
        );
        const bool finalBlock = offset + count == bytes.size();
        compressed.push_back(finalBlock ? 0x01u : 0x00u);
        compressed.push_back(static_cast<std::uint8_t>(count & 0xffu));
        compressed.push_back(static_cast<std::uint8_t>(count >> 8u));
        const std::uint16_t inverse = static_cast<std::uint16_t>(~count);
        compressed.push_back(static_cast<std::uint8_t>(inverse & 0xffu));
        compressed.push_back(static_cast<std::uint8_t>(inverse >> 8u));
        compressed.insert(
            compressed.end(),
            bytes.begin() + static_cast<std::ptrdiff_t>(offset),
            bytes.begin() + static_cast<std::ptrdiff_t>(offset + count)
        );
        offset += count;
    }

    appendBigEndian(compressed, adler32(bytes));
    return compressed;
}

} // namespace

bool writeRgbaPng(
    const std::filesystem::path& path,
    std::uint32_t width,
    std::uint32_t height,
    std::span<const std::uint8_t> rgbaPixels,
    std::string& error
) {
    if (width == 0 || height == 0) {
        error = "PNG dimensions must be non-zero.";
        return false;
    }
    const std::uint64_t pixelBytes =
        static_cast<std::uint64_t>(width) * height * 4u;
    if (pixelBytes > std::numeric_limits<std::size_t>::max() ||
        rgbaPixels.size() != static_cast<std::size_t>(pixelBytes)) {
        error = "RGBA pixel count does not match PNG dimensions.";
        return false;
    }

    const std::size_t rowBytes = static_cast<std::size_t>(width) * 4u;
    Bytes filtered;
    filtered.reserve((rowBytes + 1u) * height);
    for (std::uint32_t y = 0; y < height; ++y) {
        filtered.push_back(0u); // PNG filter type: None
        const std::size_t rowStart = static_cast<std::size_t>(y) * rowBytes;
        filtered.insert(
            filtered.end(),
            rgbaPixels.begin() + static_cast<std::ptrdiff_t>(rowStart),
            rgbaPixels.begin() + static_cast<std::ptrdiff_t>(rowStart + rowBytes)
        );
    }

    Bytes png{
        0x89u, 0x50u, 0x4eu, 0x47u,
        0x0du, 0x0au, 0x1au, 0x0au,
    };
    Bytes header;
    appendBigEndian(header, width);
    appendBigEndian(header, height);
    header.insert(header.end(), {8u, 6u, 0u, 0u, 0u});
    appendChunk(png, {'I', 'H', 'D', 'R'}, header);
    appendChunk(png, {'I', 'D', 'A', 'T'}, makeZlibStoredStream(filtered));
    appendChunk(png, {'I', 'E', 'N', 'D'}, {});

    std::ofstream output(path, std::ios::binary | std::ios::trunc);
    if (!output) {
        error = "Could not open PNG for writing: " + path.string();
        return false;
    }
    output.write(
        reinterpret_cast<const char*>(png.data()),
        static_cast<std::streamsize>(png.size())
    );
    if (!output) {
        error = "Could not finish writing PNG: " + path.string();
        return false;
    }

    error.clear();
    return true;
}

// Mitchell-Netravali, B=C=1/3. Normalize truncated kernels at the image boundaries.
namespace {
struct Taps { int first; std::vector<float> weight; };
std::vector<Taps> filterTaps(unsigned source,unsigned target){
    std::vector<Taps> result(target);
    float scale=float(source)/target;
    for(unsigned x=0;x<target;++x){
        float center=(x+.5f)*scale-.5f;
        auto& taps=result[x];
        taps.first=std::max(0,int(std::ceil(center-2*scale)));
        float total=0;
        for(int i=taps.first;i<int(source) && i<=center+2*scale;++i){
            float d=std::abs(i-center)/scale;
            float w=d<1 ? ((21*d-36)*d*d+16)/18 : (((-7*d+36)*d-60)*d+32)/18;
            taps.weight.push_back(w);
            total+=w;
        }
        for(float& w:taps.weight) w/=total;
    }
    return result;
}
}
std::vector<uint8_t> downsamplePhoto(std::span<const uint8_t> rgba,unsigned width,unsigned height,unsigned outWidth,unsigned outHeight){
    const auto horizontal=filterTaps(width,outWidth), vertical=filterTaps(height,outHeight);
    std::array<float,256> linear{};
    for(int i=0;i<256;++i){
        float v=i/255.f;
        linear[i]=v<=.04045f?v/12.92f:std::pow((v+.055f)/1.055f,2.4f);
    }
    using Pixel=std::array<float,3>;
    // A sliding window retains only rows used by the vertical kernel.
    size_t rows=0;
    for(auto& taps:vertical) rows=std::max(rows,taps.weight.size());
    std::vector<Pixel> cache(rows*outWidth);
    std::vector<uint8_t> out(size_t(outWidth)*outHeight*4,255);
    int next=0;
    for(unsigned y=0;y<outHeight;++y){
        const auto& v=vertical[y];
        for(;next<v.first+int(v.weight.size());++next){
            for(unsigned x=0;x<outWidth;++x){
                auto& dest=cache[(next%rows)*outWidth+x];
                dest={};
                const auto& h=horizontal[x];
                for(size_t j=0;j<h.weight.size();++j){
                    auto idx=(size_t(next)*width+h.first+j)*4;
                    for(int c=0;c<3;++c) dest[c]+=linear[rgba[idx+c]]*h.weight[j];
                }
            }
        }
        for(unsigned x=0;x<outWidth;++x){
            Pixel sum{};
            for(size_t j=0;j<v.weight.size();++j){
                const auto& pixel=cache[((v.first+j)%rows)*outWidth+x];
                for(int c=0;c<3;++c) sum[c]+=pixel[c]*v.weight[j];
            }
            for(int c=0;c<3;++c){
                float a=std::clamp(sum[c],0.f,1.f);
                float encoded=a<=.0031308f?12.92f*a:1.055f*std::pow(a,1.f/2.4f)-.055f;
                out[(size_t(y)*outWidth+x)*4+c]=uint8_t(std::lround(encoded*255));
            }
        }
    }
    return out;
}

} // namespace studio
