#include "gaussian_splat.h"
#include <algorithm>
#include <cmath>
#include <charconv>
#include <cstring>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>

namespace studio {
namespace {
struct Property {
    std::string type, name;
    size_t offset;
};
size_t width(const std::string &t) {
    if (t == "float" || t == "float32" || t == "int" || t == "uint" || t == "int32" || t == "uint32")
        return 4;
    if (t == "double" || t == "float64")
        return 8;
    if (t == "uchar" || t == "char" || t == "int8" || t == "uint8")
        return 1;
    if (t == "short" || t == "ushort" || t == "int16" || t == "uint16")
        return 2;
    throw std::runtime_error("Unsupported PLY scalar: " + t);
}
template <class T> double scalar(const char *p) {
    T v;
    std::memcpy(&v, p, sizeof(v));
    return double(v);
}
double decode(const char *p, const std::string &t) {
    if (t == "float" || t == "float32")
        return scalar<float>(p);
    if (t == "double" || t == "float64")
        return scalar<double>(p);
    if (t == "char" || t == "int8")
        return scalar<int8_t>(p);
    if (t == "uchar" || t == "uint8")
        return scalar<uint8_t>(p);
    if (t == "short" || t == "int16")
        return scalar<int16_t>(p);
    if (t == "ushort" || t == "uint16")
        return scalar<uint16_t>(p);
    if (t == "int" || t == "int32")
        return scalar<int32_t>(p);
    return scalar<uint32_t>(p);
}
} // namespace
std::vector<GaussianSplat> loadGaussianSplats(const std::filesystem::path &path) {
    std::ifstream in(path, std::ios::binary);
    if (!in)
        throw std::runtime_error("Cannot open Gaussian PLY");
    std::string line;
    auto headerLine = [&] {
        line.clear();
        char c;
        while (in.get(c) && c != '\n') {
            if (line.size() >= 4096)
                throw std::runtime_error("Oversize PLY header line");
            line += c;
        }
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (!in || in.tellg() > 65536)
            throw std::runtime_error("Invalid PLY header");
    };
    headerLine();
    if (line != "ply")
        throw std::runtime_error("Missing PLY signature");
    headerLine();
    bool ascii = line == "format ascii 1.0";
    if (!ascii && line != "format binary_little_endian 1.0")
        throw std::runtime_error("Unsupported PLY encoding");
    size_t count = 0, stride = 0;
    bool vertex = false;
    std::vector<Property> props;
    std::map<std::string, int> ids;
    for (;;) {
        headerLine();
        if (line == "end_header")
            break;
        std::istringstream words(line);
        std::string cmd, a, b;
        words >> cmd >> a >> b;
        if (cmd == "element") {
            if (a == "vertex") {
                if (count)
                    throw std::runtime_error("Duplicate vertex element");
                auto parsed = std::from_chars(b.data(), b.data() + b.size(), count);
                if (parsed.ec != std::errc{} || parsed.ptr != b.data() + b.size())
                    throw std::runtime_error("Invalid PLY vertex count");
                if (!count || count > 1500000)
                    throw std::runtime_error("PLY vertex count outside 1..1500000");
            } else if (!count && b != "0")
                throw std::runtime_error("Expected vertex data first");
            vertex = a == "vertex";
        } else if (cmd == "property" && vertex) {
            if (props.size() >= 160 || b.empty() || ids.contains(b))
                throw std::runtime_error("Invalid PLY properties");
            ids[b] = int(props.size());
            props.push_back({a, b, stride});
            stride += width(a);
        }
    }
    auto field = [&](const std::string &n) {
        if (!ids.contains(n))
            throw std::runtime_error("Missing PLY property: " + n);
        return ids.at(n);
    };
    std::array<int, 14> idx{};
    int j = 0;
    for (auto n : {"x", "y", "z", "opacity", "scale_0", "scale_1", "scale_2", "rot_0", "rot_1", "rot_2",
                   "rot_3", "f_dc_0", "f_dc_1", "f_dc_2"})
        idx[j++] = field(n);
    int rest = 0;
    for (auto &p : props)
        if (p.name.starts_with("f_rest_"))
            ++rest;
    if (rest && (rest < 9 || rest % 3))
        throw std::runtime_error("Incomplete SH coefficients");
    std::array<int, 9> sh{};
    for (int k = 0; k < rest; ++k)
        field("f_rest_" + std::to_string(k));
    if (rest)
        for (int c = 0; c < 3; ++c)
            for (int k = 0; k < 3; ++k)
                sh[3 * c + k] = field("f_rest_" + std::to_string(c * rest / 3 + k));
    auto start = in.tellg();
    in.seekg(0, std::ios::end);
    auto bytes = in.tellg() - start;
    in.seekg(start);
    if (bytes < std::streamoff(count * (ascii ? props.size() : stride)))
        throw std::runtime_error("Truncated PLY vertices");
    std::vector<GaussianSplat> result;
    result.reserve(count);
    std::vector<char> record(stride);
    std::vector<float> values(props.size());
    // Bound a text record before parsing, so a corrupted single line cannot
    // exhaust memory. Standard ASCII PLY contains one record per line.
    std::array<char, 16384> asciiRecord{};
    std::istringstream row;
    for (size_t i = 0; i < count; ++i) {
        if (ascii) {
            if (!in.getline(asciiRecord.data(), asciiRecord.size()))
                throw std::runtime_error("Truncated or oversized ASCII PLY row");
            row.clear();
            row.str(asciiRecord.data());
        }
        if (!ascii && !in.read(record.data(), stride))
            throw std::runtime_error("Truncated binary PLY");
        for (size_t k = 0; k < props.size(); ++k) {
            double v;
            if (ascii) {
                if (!(row >> v))
                    throw std::runtime_error("Invalid ASCII PLY value");
            } else
                v = decode(record.data() + props[k].offset, props[k].type);
            values[k] = float(v);
            if (!std::isfinite(values[k]))
                throw std::runtime_error("Nonfinite PLY value at vertex " + std::to_string(i));
        }
        if (ascii && !(row >> std::ws).eof())
            throw std::runtime_error("Surplus ASCII PLY properties");
        GaussianSplat g{};
        auto v = [&](int n) { return values[idx[n]]; };
        g.positionOpacity = {v(0), v(1), v(2), float(1 / (1 + std::exp(-double(v(3)))))};
        glm::dvec4 q(v(8), v(9), v(10), v(7));
        double len = glm::length(q);
        if (len < 1e-20)
            throw std::runtime_error("Degenerate PLY quaternion");
        g.rotation = glm::vec4(q / len);
        for (int c = 0; c < 3; ++c) {
            g.scale[c] = std::exp(std::clamp(v(4 + c), -12.f, 8.f));
            g.color[c] = std::max(0.f, .5f + .28209479177387814f * v(11 + c));
            if (rest)
                for (int k = 0; k < 3; ++k)
                    g.sh[k][c] = values[sh[c * 3 + k]];
        }
        result.push_back(g);
    }
    return result;
}
} // namespace studio
