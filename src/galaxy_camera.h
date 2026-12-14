#pragma once

#include <algorithm>
#include <cmath>

namespace galaxy_camera {
template<class Vector>
Vector transported(Vector direction,Vector originUp,Vector targetUp){
    const float angle=1.f+originUp.Dot(targetUp);
    if(angle<.001f)return direction;
    return (direction-(originUp+targetUp)*(direction.Dot(targetUp)/angle)).Normalized();
}
template<class Vector>
Vector look(Vector forward,Vector up,float pitch){
    return forward*std::cos(pitch)+up*std::sin(pitch);
}
template<class Vector>
void aim(Vector& forward,const Vector& up,float& pitch,float dx,float dy){
    const float yaw=std::clamp(dx*.004f,-1.f,1.f);
    forward=(forward*std::cos(yaw)+forward.Cross(up)*std::sin(yaw)).Normalized();
    pitch=std::clamp(pitch-dy*.004f,-1.47f,1.47f);
}
template<class Vector>
void orbit(Vector& radial,Vector& screenUp,float dx,float dy){
    const auto right=screenUp.Cross(radial);
    const auto next=(radial-right*std::clamp(dx*.005f,-1.f,1.f)+
        screenUp*std::clamp(dy*.005f,-1.f,1.f)).Normalized();
    screenUp=transported(screenUp,radial,next);
    radial=next;
}
}
