#pragma once

#include "season.h"
#include <cmath>

namespace season_course {
struct Point { float x,y; };
inline constexpr float width=1200.f,height=680.f;
inline constexpr Point sun{472.f,311.f},home{470.f,331.f};
inline constexpr float orbitRadius=185.f,orbitTilt=.58f;
inline constexpr float readyPlanetRadius=74.f;

inline Point orbit(float angle,float radius){
    return {sun.x+radius*std::cos(angle),sun.y+radius*orbitTilt*std::sin(angle)};
}

inline Point route(season::Course course,float t,float rotation){
    const float angle=3.43f+(course==season::Course::Shadow?1.64f:-4.6431853f)*t;
    const float radius=orbitRadius+(148.f+17.f*std::sin(t*3.14159265f))*t;
    return orbit(angle+rotation,radius);
}

inline Point star(season::Star kind,float rotation){
    const float angle=(kind==season::Star::Cold?-2.43f:-.37f)+rotation;
    return {home.x+295.f*std::cos(angle),home.y+193.f*std::sin(angle)};
}

struct Scene {
    bool galaxy;
    season::Course course;
    season::Star target;
    float progress;
    float rotation;
    float clock;
};
}
