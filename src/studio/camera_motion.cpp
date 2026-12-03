#include "studio/camera_motion.h"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <cmath>

studio::CameraState studio::motionCamera(const CameraState& anchor,CameraMotion motion,float t,bool trackFocus) {
    CameraState result=anchor;
    t=std::clamp(t,0.f,1.f);
    float ease=t*t*(3-2*t);
    glm::vec3 offset=anchor.position-anchor.target;
    float distance=glm::length(offset);
    if(distance<.0001f) return result;
    switch(motion) {
    case CameraMotion::Live:break;
    case CameraMotion::Dolly:result.position=anchor.target+offset*(1.06f-.12f*ease);break;
    case CameraMotion::Orbit:
    case CameraMotion::Turntable: {
        float angle=motion==CameraMotion::Orbit?glm::radians(-16.f+32.f*ease):glm::radians(360.f*t);
        result.position=anchor.target+glm::vec3(glm::rotate(glm::mat4(1),angle,glm::vec3(0,1,0))*glm::vec4(offset,0));
        break;
    }
    case CameraMotion::Crane:result.position.y+=distance*.12f*(ease-.5f);break;
    }
    if(trackFocus) {
        auto point=anchor.position-offset/distance*anchor.focusDistanceMeters;
        result.focusDistanceMeters=std::max(.05f,glm::dot(point-result.position,glm::normalize(result.target-result.position)));
    }
    return result;
}

studio::OutputState studio::clipSize(OutputState source,unsigned shortEdge) {
    if(shortEdge) {
        double factor=double(shortEdge)/std::max(1u,std::min(source.width,source.height));
        source.width=unsigned(std::lround(source.width*factor));
        source.height=unsigned(std::lround(source.height*factor));
    }
    return {std::max(2u,source.width&~1u),std::max(2u,source.height&~1u)};
}
