#include "../src/season_camera.h"
#include <cassert>
#include <cmath>
#include <fstream>
#include <sstream>

static float azimuth(const Orbit& frame){
    return std::atan2(frame.eye[1]-frame.target[1],frame.eye[0]-frame.target[0]);
}

static void verticalDrag(SeasonCamera& camera,Orbit& frame){
    camera.reset();
    camera.frame(frame);
    const auto mark=camera.pick(frame,{700,354},{});
    assert(mark);
    const float initialY=camera.project(frame,*mark).y;
    const float initialAzimuth=azimuth(frame);
    camera.drag(0,50,frame.height);
    camera.update(.2f);
    camera.frame(frame);
    assert(camera.project(frame,*mark).y>initialY+30.f);
    assert(std::abs(azimuth(frame)-initialAzimuth)<.001f);

    camera.reset();
    camera.frame(frame);
    const ScreenPoint cursor{747,403};
    camera.zoomAt(frame,cursor,3.f,{});
    for(int i=0;i<6;++i)camera.update(.18f);
    camera.frame(frame);
    const auto anchor=camera.focus();
    const float start=azimuth(frame);
    for(int i=0;i<23;++i){
        camera.drag(0,15,frame.height);
        camera.update(.05f);
        camera.frame(frame);
        assert(std::abs(azimuth(frame)-start)<.001f);
        assert(camera.focus()==anchor);
    }
}

int main(){
    SeasonCamera camera;
    camera.reset();
    Orbit frame;
    frame.width=1280;
    frame.height=720;
    camera.frame(frame);
    const ScreenPoint cursor{710,389};
    const auto hit=camera.pick(frame,cursor,{});
    assert(hit);
    for(int i=0;i<10;++i){
        camera.zoomAt(frame,cursor,1.f,{});
        camera.update(.06f);
        camera.frame(frame);
        auto screen=camera.project(frame,*hit);
        assert(std::hypot(screen.x-cursor.x,screen.y-cursor.y)<2.f);
    }
    auto anchor=camera.focus();
    camera.drag(86,-40,frame.height);
    camera.update(.06f);
    camera.frame(frame);
    assert(camera.focus()==anchor);
    assert(std::hypot(frame.eye[0],frame.eye[1],frame.eye[2])>1.1f);
    std::stringstream state,error("nan");
    camera.save(state);
    SeasonCamera loaded;
    assert(loaded.load(state));
    assert(loaded.focus()==anchor && !loaded.load(error));

    camera.reset();
    camera.frame(frame);
    for(const ScreenPoint point: {ScreenPoint{610,390},ScreenPoint{682,355},ScreenPoint{625,368}}){
        const auto surface=camera.pick(frame,point,{});
        assert(surface);
        camera.zoomAt(frame,point,1.f,{});
        camera.update(.03f);
        camera.frame(frame);
        const auto projected=camera.project(frame,*surface);
        assert(std::hypot(projected.x-point.x,projected.y-point.y)<2.f);
    }
    camera.drag(690,65,frame.height);
    for(int i=0;i<40;++i){
        camera.update(.035f);
        camera.frame(frame);
        assert(std::hypot(frame.eye[0],frame.eye[1],frame.eye[2])>=1.159f);
    }
    verticalDrag(camera,frame);

    const SeasonCamera::Point region{.904f,.337f,.26f};
    camera.aimAt(region);
    for(int i=0;i<40;++i)camera.update(.035f);
    camera.frame(frame);
    const auto centered=camera.project(frame,region);
    assert(camera.focus()==region && !camera.following());
    assert(std::hypot(centered.x-frame.width*.5f,centered.y-frame.height*.5f)<1.f);
    camera.reset();
    assert(camera.focus()!=region);
}
