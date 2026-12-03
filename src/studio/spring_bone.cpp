#include "studio/spring_bone.h"
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <cmath>

namespace studio {
static glm::vec3 unit(glm::vec3 v, glm::vec3 fallback) {
    float squared=glm::dot(v,v);
    return squared>1e-12f ? v/std::sqrt(squared) : fallback;
}

void solveSpringBones(const CharacterAsset& asset, CharacterState& c,
                      std::vector<glm::mat4>& world,const std::vector<glm::quat>& rotations,
                      unsigned steps) {
    auto& snap=c.snapshot;
    bool reset=snap.rig!=asset.rigId || snap.pose!=c.poseIndex || snap.tails.size()!=asset.links.size();
    if (!reset) for (const auto& pair:snap.tails)
        for(float value:pair) if(!std::isfinite(value) || std::abs(value)>1000.f) reset=true;
    if(reset) {
        snap={asset.rigId,c.poseIndex,{}};
        for(const auto& link:asset.links) {
            glm::vec3 tip=world[link.node]*glm::vec4(link.localTail,1);
            snap.tails.push_back({tip.x,tip.y,tip.z,tip.x,tip.y,tip.z});
        }
        steps=90;
    }
    const auto anchors=world;
    const float az=glm::radians(c.windAzimuthDegrees-c.yawDegrees);
    const glm::vec3 wind(std::sin(az),.12f,std::cos(az));
    // A zero-step evaluation reconstructs exactly the saved swing without changing history.
    for(unsigned iteration=0;iteration<std::max(steps,1u);++iteration) {
        float t=c.windPhaseSeconds+float(double(c.animationStep)/60.)-
            (steps ? float(steps-1-iteration)/60.f : 0.f);
        for(unsigned n:asset.nodeOrder) {
            const auto& node=asset.nodes[n];
            if(node.parentIndex>=0)
                world[n]=world[node.parentIndex]*glm::translate(glm::mat4(1),node.restTranslation)*
                    glm::mat4_cast(rotations[n])*glm::scale(glm::mat4(1),node.restScale);
            int idx=asset.nodeLink[n];
            if(idx<0) continue;
            const auto& link=asset.links[idx];
            const auto& group=asset.springGroups[link.group];
            auto& pair=snap.tails[idx];
            glm::vec3 tip(pair[0],pair[1],pair[2]), previous(pair[3],pair[4],pair[5]);
            glm::vec3 origin=world[n][3], rest=glm::mat3(world[n])*link.localTail;
            float length=glm::length(rest);
            if(length<1e-6f) continue;
            glm::vec3 axis=rest/length;
            if(steps) {
                auto last=tip;
                float gust=.65f*std::sin(t*2.1f+link.group*.71f)+.35f*std::sin(t*4.3f+n*.17f);
                glm::vec3 force=group.gravity*group.direction+
                    c.windStrength*std::clamp(length/.075f,.2f,1.f)*(1+c.windTurbulence*gust)*wind;
                tip+=(tip-previous)*(1-group.drag)+axis*(group.stiffness/60.f)+force*(1.f/360.f);
                tip=origin+length*unit(tip-origin,axis);
                for(auto g:group.colliders) if(g<asset.colliderGroups.size())
                    for(const auto& sphere:asset.colliderGroups[g]) {
                      for(int pass=0;pass<(sphere.capsule?6:1);++pass){
                        glm::vec3 center=anchors[sphere.node]*glm::vec4(sphere.offset,1);
                        glm::vec3 segment{};
                        if(sphere.capsule){
                            segment=glm::mat3(anchors[sphere.node])*(sphere.tail-sphere.offset);
                            float t=glm::dot(tip-center,segment)/std::max(1.e-12f,glm::dot(segment,segment));
                            center+=segment*std::clamp(t,0.f,1.f);
                        }
                        float radius=group.radius+sphere.radius;
                        glm::vec3 delta=tip-center;
                        if(glm::dot(delta,delta)>=radius*radius-1.e-9f) break;
                        // Intersect the bone-length sphere with the collider tangent circle.
                        glm::vec3 toCenter=center-origin;
                        float d=glm::length(toCenter);
                        if(d<1e-6f) break;
                        glm::vec3 normal=toCenter/d;
                        float cosine=std::clamp((length*length+d*d-radius*radius)/(2*length*d),-1.f,1.f);
                        glm::vec3 lateral=tip-origin-normal*glm::dot(tip-origin,normal);
                        glm::vec3 perpendicular=glm::cross(normal,std::abs(normal.y)<.9f?glm::vec3(0,1,0):glm::vec3(1,0,0));
                        // At the axis prefer a displacement across the cylinder.
                        glm::vec3 across=glm::cross(normal,segment);
                        if(glm::dot(across,across)>1.e-12f)perpendicular=across;
                        tip=origin+length*(cosine*normal+std::sqrt(1-cosine*cosine)*unit(lateral,glm::normalize(perpendicular)));
                      }
                    }
                pair={tip.x,tip.y,tip.z,last.x,last.y,last.z};
            }
            glm::mat4 rotated=glm::mat4_cast(glm::quat(axis,unit(tip-origin,axis)))*world[n];
            rotated[3]=glm::vec4(origin,1);
            world[n]=rotated;
        }
    }
}
}
