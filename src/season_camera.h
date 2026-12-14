#pragma once

#include "scene.h"
#include <array>
#include <functional>
#include <iosfwd>
#include <optional>

class SeasonCamera {
public:
    using Point=std::array<float,3>;
    using SurfaceRadius=std::function<float(float longitude,float latitude)>;
    void reset();
    void introShot(int page,bool snap=false);
    void editorView(bool showFace=false);
    void aimAt(Point,bool snap=false);
    void frame(Orbit&) const;
    void update(float dt);
    void drag(float dx,float dy,float viewportHeight);
    void zoomAt(const Orbit&,ScreenPoint,float notches,const SurfaceRadius&);
    std::optional<Point> pick(const Orbit&,ScreenPoint,const SurfaceRadius&) const;
    ScreenPoint project(const Orbit&,Point) const;
    void follow(Point);
    void stopFollowing(){following_=false;}
    bool following() const{return following_;}
    Point focus() const{return pivot_;}
    void save(std::ostream&) const;
    bool load(std::istream&);
private:
    Point eye_{3.62f,-1.02f,1.40f},aim_{0,0,.02f},pivot_{0,0,.02f};
    Point desiredEye_=eye_,desiredAim_=aim_;
    bool following_=false;
};
