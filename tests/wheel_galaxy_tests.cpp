#include "../src/wheel_galaxy.h"
#include <cassert>

int main(){
    using namespace wheel_galaxy;
    const auto stars=makeGalaxy();
    const Camera start(0);
    assert(start.project({0,0,0}).x==0);
    assert(start.project({0,0,.1f}).y<0);
    assert(start.project({.2f,.4f,0}).z>0);
    assert(Camera(1).project(stars[1]).x!=start.project(stars[1]).x);
    for(int t=0;t<120;++t){
        const Camera camera(t*.25f);
        for(auto star:stars){
            const auto p=camera.project(star);
            assert(std::hypot(p.x,p.y)+.09f<1.f);
        }
    }
}
