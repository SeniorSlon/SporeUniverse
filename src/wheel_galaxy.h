#pragma once
#include <array>
#include <cmath>
#include <cstdint>

namespace wheel_galaxy {
struct Star { float x,y,z; };
inline auto makeGalaxy(){
    std::array<Star,960> stars{};
    std::uint32_t seed=115;
    auto random=[&](){
        seed=1664525u*seed+1013904223u;
        return float(seed>>8)/16777216.f;
    };
    unsigned i=0;
    for(auto& star:stars){
        const float r=.85f*random();
        const float spread=random()+random()-1.f;
        const float angle=(i++%2)*3.14159265f-5.5f*r+spread*(.29f+.48f*r);
        star={r*std::cos(angle),r*std::sin(angle),(random()+random()-1.f)*(.102f-.075f*r)};
    }
    return stars;
}

struct Camera {
    float c,s,tilt,depth;
    explicit Camera(float seconds){
        c=std::cos(.42f*seconds);
        s=std::sin(.42f*seconds);
        const float pitch=.91f+.12f*std::sin(.26f*seconds);
        tilt=std::cos(pitch);
        depth=std::sin(pitch);
    }
    Star project(Star p) const {
        const float x=p.x*c-p.y*s, y=p.x*s+p.y*c;
        const float v=y*tilt-p.z*depth, z=y*depth+p.z*tilt;
        const float scale=1.f/(1.f-.28f*z);
        return {(.92f*x+.392f*v)*scale,(.92f*v-.392f*x)*scale,z};
    }
};
}
