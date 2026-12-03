#pragma once

#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace tinyobj {

struct index_t {
    int vertex_index = -1;
    int normal_index = -1;
    int texcoord_index = -1;
};

struct mesh_t {
    std::vector<index_t> indices;
};

struct shape_t {
    mesh_t mesh;
};

struct material_t {};

struct attrib_t {
    std::vector<float> vertices;
    std::vector<float> normals;
    std::vector<float> texcoords;
};

inline bool parse_face_vertex(const std::string& token, index_t& out) {
    std::stringstream ss(token);
    std::string v;
    std::string vt;
    std::string vn;

    if (!std::getline(ss, v, '/')) {
        return false;
    }
    std::getline(ss, vt, '/');
    std::getline(ss, vn, '/');

    out.vertex_index = std::atoi(v.c_str()) - 1;
    out.texcoord_index = vt.empty() ? -1 : std::atoi(vt.c_str()) - 1;
    out.normal_index = vn.empty() ? -1 : std::atoi(vn.c_str()) - 1;
    return out.vertex_index >= 0;
}

inline bool LoadObj(
    attrib_t* attrib,
    std::vector<shape_t>* shapes,
    std::vector<material_t>* materials,
    std::string* warn,
    std::string* err,
    const char* filename
) {
    (void)materials;
    if (warn) {
        warn->clear();
    }
    if (err) {
        err->clear();
    }

    std::ifstream file(filename);
    if (!file) {
        if (err) {
            *err = std::string("Could not open OBJ file: ") + filename;
        }
        return false;
    }

    shape_t shape;
    std::string line;
    while (std::getline(file, line)) {
        std::stringstream ss(line);
        std::string type;
        ss >> type;

        if (type == "v") {
            float x = 0.0f;
            float y = 0.0f;
            float z = 0.0f;
            ss >> x >> y >> z;
            attrib->vertices.push_back(x);
            attrib->vertices.push_back(y);
            attrib->vertices.push_back(z);
        } else if (type == "vn") {
            float x = 0.0f;
            float y = 0.0f;
            float z = 0.0f;
            ss >> x >> y >> z;
            attrib->normals.push_back(x);
            attrib->normals.push_back(y);
            attrib->normals.push_back(z);
        } else if (type == "vt") {
            float u = 0.0f;
            float v = 0.0f;
            ss >> u >> v;
            attrib->texcoords.push_back(u);
            attrib->texcoords.push_back(v);
        } else if (type == "f") {
            std::vector<index_t> face;
            std::string token;
            while (ss >> token) {
                index_t idx;
                if (parse_face_vertex(token, idx)) {
                    face.push_back(idx);
                }
            }
            for (std::size_t i = 1; i + 1 < face.size(); ++i) {
                shape.mesh.indices.push_back(face[0]);
                shape.mesh.indices.push_back(face[i]);
                shape.mesh.indices.push_back(face[i + 1]);
            }
        }
    }

    shapes->clear();
    shapes->push_back(shape);
    return !shape.mesh.indices.empty();
}

} // namespace tinyobj
