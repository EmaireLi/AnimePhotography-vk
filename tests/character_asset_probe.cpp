#include "studio/character_asset.h"
#include "studio/spring_bone.h"

#include <filesystem>
#include <limits>
#include <cmath>
#include <algorithm>
#include <iostream>
#include <vector>

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: character_asset_probe <character.vrm>\n";
        return 2;
    }

    studio::CharacterAsset asset;
    std::string error;
    if (!studio::loadCharacterAsset(std::filesystem::u8path(argv[1]), asset, error)) {
        std::cerr << error << '\n';
        return 1;
    }
    std::vector<glm::mat4> joints;
    studio::evaluateCharacterPose(asset, 0, joints);
    std::cout
        << "vertices=" << asset.vertices.size()
        << " indices=" << asset.indices.size()
        << " primitives=" << asset.primitives.size()
        << " materials=" << asset.materials.size()
        << " images=" << asset.images.size()
        << " joints=" << joints.size()
        << " bounds=[" << asset.boundsMin.x << ',' << asset.boundsMin.y << ','
        << asset.boundsMin.z << "]-[" << asset.boundsMax.x << ','
        << asset.boundsMax.y << ',' << asset.boundsMax.z << "]\n";
    std::cout<<"spring groups="<<asset.springGroups.size()<<" links="<<asset.links.size()
        <<" collider groups="<<asset.colliderGroups.size()<<" morph rows="<<asset.faceMorphDeltas.size()<<'\n';
    bool fixture=asset.sourcePath.filename()=="AvatarStress_v1.vrm" || asset.sourcePath.filename()=="AvatarSample_v1.vrm";
    if(fixture){
        if(!asset.vrm1)return 1;
        if(!asset.humanoidBones.contains("leftThumbIntermediate") || !asset.humanoidBones.contains("rightThumbProximal"))return 1;
        bool capsule=false,sphere=false;
        for(auto& group:asset.colliderGroups)for(auto& c:group){capsule|=c.capsule;sphere|=!c.capsule;}
        if(!capsule || !sphere)return 1;
        if(asset.materials.front().shadeColor.y<.60f || asset.materials.front().shadeColor.y>.64f)return 1;
        if(asset.sourcePath.filename()=="AvatarStress_v1.vrm"){
            if(joints.size()<520 || asset.materials.size()<131)return 1;
            studio::CharacterAsset contact;
            contact.nodes.resize(1);contact.nodeOrder={0};contact.nodeLink={0};contact.links={{0,0,{0,0,1}}};
            contact.springGroups={{1,.5f,0,0,{}, {0}}};
            contact.colliderGroups={{{0,{-.5f,0,1},.2f,{.5f,0,1},true}}};
            std::vector<glm::mat4> world{glm::mat4(1)};
            std::vector<glm::quat> restRotation{glm::quat(1,0,0,0)};
            studio::CharacterState simulation;
            studio::solveSpringBones(contact,simulation,world,restRotation,1);
            auto tip=glm::vec3(world[0]*glm::vec4(0,0,1,1));
            if(std::abs(glm::length(tip)-1)>.0001f || glm::length(glm::vec2(tip.y,tip.z-1))<.1999f)return 1;
            auto head=asset.humanoidBones.at("head");
            if(std::abs(asset.nodes[head].restWorldRotation.y)<.1)return 1;
            auto& ornament=asset.vertices.back();
            if(ornament.weights.x!=1 || asset.nodes[asset.joints[ornament.joints.x].nodeIndex].parentIndex!=int(head))return 1;
            if(asset.vertices[asset.vertices.size()-4].morphRow || !ornament.morphRow || ornament.tangent.x!=-1)return 1;
            const auto& row=asset.faceMorphDeltas.at(ornament.morphRow-1);
            if(std::abs(row[0].x+.005f)>1.e-6f || std::abs(row[12].x+.01f)>1.e-6f)return 1;
            if(asset.materials.front().normalImageIndex<0 || !asset.images[asset.materials.front().normalImageIndex].linear)return 1;
            auto before=joints[ornament.joints.x];
            studio::CharacterState tilt;tilt.boneOffsets[std::find(studio::poseBones.begin(),studio::poseBones.end(),std::string_view("head"))-studio::poseBones.begin()]={25,0,0};
            studio::evaluateCharacterPose(asset,0,joints,{},0,&tilt);
            auto after=joints[ornament.joints.x];
            auto rest=asset.nodes[head].restWorldRotation;
            auto rotation=glm::angleAxis(glm::radians(25.f),glm::vec3(1,0,0));
            auto expected=glm::mat3(before)*glm::mat3_cast(glm::inverse(rest)*rotation*rest);
            for(int axis=0;axis<3;++axis)if(glm::length(expected[axis]-glm::vec3(after[axis]))>.0001f)return 1;
        }
    }
    if(fixture || asset.sourcePath.filename()=="AvatarSample_1.vrm") {
        for(unsigned channel=0;channel<12;++channel) {
            bool found=false;
            for(const auto& row:asset.faceMorphDeltas) found |= glm::dot(row[channel],row[channel])>0;
            if(!found) { std::cerr<<"Empty morph channel "<<channel<<'\n'; return 1; }
        }
    }
    studio::CharacterState c;
    c.windStrength=3;
    auto evaluate=[&](unsigned steps){studio::evaluateCharacterPose(asset,0,joints,{},0,&c,steps);};
    evaluate(0);
    auto warm=c.snapshot;
    auto warmJoints=joints;
    evaluate(0);
    if(joints!=warmJoints || c.snapshot.tails!=warm.tails) return 1;
    evaluate(1);
    if(!asset.links.empty() && c.snapshot.tails==warm.tails) return 1;
    c.snapshot.rig="wrong rig"; evaluate(0);
    if(c.snapshot.tails!=warm.tails) return 1;
    c.snapshot.tails.push_back({}); evaluate(0);
    if(c.snapshot.tails!=warm.tails) return 1;
    if(!asset.links.empty()) {
        c.snapshot.tails[0][1]=std::numeric_limits<float>::quiet_NaN();
        evaluate(0);
        if(c.snapshot.tails!=warm.tails) return 1;
    }
    for (unsigned pose = 0; pose < 5; ++pose) {
        studio::evaluateCharacterPose(asset, pose, joints, {0,1.5f,-3}, 0.75f);
        glm::vec2 soles(std::numeric_limits<float>::max());
        for (const auto& v : asset.vertices) {
            if (v.position.y > asset.boundsMin.y + 0.12f) continue;
            float height = 0;
            for (int i = 0; i < 4; ++i) {
                if (v.weights[i] > 0)
                    height += v.weights[i] * (joints.at(v.joints[i]) * glm::vec4(v.position, 1)).y;
            }
            auto& sole = soles[v.position.x < 0 ? 0 : 1];
            sole = std::min(sole, height);
        }
        soles -= glm::vec2(asset.boundsMin.y);
        std::cout << "pose=" << pose << " sole clearance (m)=" << soles.x << ", " << soles.y << '\n';
        if (glm::any(glm::greaterThan(glm::abs(soles), glm::vec2(0.001f)))) return 1;
    }
    return 0;
}
