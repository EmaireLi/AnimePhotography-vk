#include "studio/lut_loader.h"
#include <fstream>
#include <sstream>
#include <cmath>

namespace studio {
bool loadCube(const std::filesystem::path& path, ColorLut& result, std::string& error) {
    std::ifstream file(path);
    if(!file) {error="Cannot open LUT: "+path.string(); return false;}
    ColorLut cube;
    unsigned number=0;
    auto fail=[&](const char* reason){error=path.filename().string()+":"+std::to_string(number)+": "+reason; return false;};
    for(std::string line;std::getline(file,line);) {
        ++number;
        line=line.substr(0,line.find('#'));
        std::istringstream in(line);
        std::string key,extra;
        if(!(in>>key) || key=="TITLE") continue;
        if(key=="LUT_3D_SIZE") {
            if(cube.size || !(in>>cube.size) || cube.size<2 || cube.size>128 || in>>extra) return fail("invalid LUT_3D_SIZE");
            continue;
        }
        bool lo=key=="DOMAIN_MIN", hi=key=="DOMAIN_MAX";
        if(!lo && !hi) {in.clear();in.seekg(0);}
        glm::vec3 v{};
        if(!(in>>v.x>>v.y>>v.z) || in>>extra || !std::isfinite(v.x)||!std::isfinite(v.y)||!std::isfinite(v.z))
            return fail("expected three finite numbers");
        if(lo) cube.minimum=v;
        else if(hi) cube.maximum=v;
        else {
            if(cube.colors.size()>=size_t(cube.size)*cube.size*cube.size) return fail("unexpected LUT entry");
            cube.colors.emplace_back(v,1);
        }
    }
    if(!cube.size || cube.colors.size()!=size_t(cube.size)*cube.size*cube.size) return fail("incomplete cube");
    if(glm::any(glm::lessThanEqual(cube.maximum,cube.minimum))) return fail("invalid LUT domain");
    result=std::move(cube); error.clear(); return true;
}
}
