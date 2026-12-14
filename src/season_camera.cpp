#include "season_camera.h"
#include <DirectXMath.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iomanip>
#include <istream>
#include <limits>
#include <ostream>

using namespace DirectX;
namespace {
using Point=SeasonCamera::Point;
XMVECTOR vec(const Point& p){return XMVectorSet(p[0],p[1],p[2],0);}
Point point(FXMVECTOR v){XMFLOAT3 x;XMStoreFloat3(&x,v);return {x.x,x.y,x.z};}
XMMATRIX mat(const D3DMATRIX& m){XMFLOAT4X4 f;std::memcpy(&f,&m,sizeof f);return XMLoadFloat4x4(&f);}
void store(D3DMATRIX& m,FXMMATRIX v){XMFLOAT4X4 f;XMStoreFloat4x4(&f,v);std::memcpy(&m,&f,sizeof f);}
float length(FXMVECTOR v){return XMVectorGetX(XMVector3Length(v));}
const auto up=XMVectorSet(0,0,1,0);
constexpr float fov=.82f;
constexpr float safeRadius=1.16f;
}

void SeasonCamera::reset(){*this=SeasonCamera{};}

void SeasonCamera::introShot(int page,bool snap){
    const SeasonCamera overview;
    desiredEye_=overview.eye_;
    desiredAim_=overview.aim_;
    if(page==0){
        desiredEye_={0,-4,.85f};
        desiredAim_={0.f,0.f,-.22f};
    }else if(page==1){
        desiredEye_={1.5f,-3.7f,1.45f};
        desiredAim_={.28f,0.f,.14f};
    }else if(page==2){
        desiredEye_={1.80f,-.67f,.75f};
        desiredAim_={.98f,-.08f,.21f};
    }
    pivot_=desiredAim_;
    following_=false;
    if(snap){eye_=desiredEye_;aim_=desiredAim_;}
}

void SeasonCamera::editorView(bool showFace){
    introShot(0,true);
    eye_=desiredEye_=showFace?Point{3.48f,-.48f,.85f}:Point{.55f,-3.33f,1.41f};
    aim_=desiredAim_=pivot_=showFace?Point{0.f,0.f,0.f}:Point{0.f,0.f,-.20f};
}

void SeasonCamera::aimAt(Point p,bool snap){
    const auto normal=XMVector3Normalize(vec(p));
    desiredEye_=point(XMVectorAdd(XMVectorScale(normal,2.04f),XMVectorScale(up,.22f)));
    desiredAim_=pivot_=p;
    following_=false;
    if(snap){eye_=desiredEye_;aim_=desiredAim_;}
}

void SeasonCamera::frame(Orbit& out)const{
    for(int i=0;i<3;++i){out.eye[i]=eye_[i];out.target[i]=aim_[i];out.up[i]=i==2?1.f:0.f;}
    store(out.view,XMMatrixLookAtRH(vec(eye_),vec(aim_),up));
    store(out.projection,XMMatrixPerspectiveFovRH(fov,out.width/std::max(1.f,out.height),.010f,130.f));
}

void SeasonCamera::update(float dt){
    const float weight=1-std::exp(-14.f*std::clamp(dt,0.f,.2f));
    auto eye=XMVectorLerp(vec(eye_),vec(desiredEye_),weight);
    if(length(eye)<safeRadius){
        if(length(eye)<.001f)eye=vec(desiredEye_);
        else eye=XMVectorScale(XMVector3Normalize(eye),safeRadius);
    }
    eye_=point(eye);
    aim_=point(XMVectorLerp(vec(aim_),vec(desiredAim_),weight));
}

void SeasonCamera::drag(float dx,float dy,float height){
    if(!std::isfinite(dx) || !std::isfinite(dy) || height<2)return;
    following_=false;
    const auto pivot=vec(pivot_);
    auto offset=XMVectorSubtract(vec(desiredEye_),pivot);
    auto look=XMVectorSubtract(vec(desiredAim_),pivot);
    const auto rotate=[&](FXMVECTOR axis,float angle){
        if(angle==0.f)return;
        const auto rotation=XMQuaternionRotationAxis(axis,angle);
        const auto candidate=XMVector3Rotate(offset,rotation);
        if(length(XMVectorAdd(candidate,pivot))<safeRadius)return;
        offset=candidate;
        look=XMVector3Rotate(look,rotation);
    };
    rotate(up,-dx*4.f/height);

    // Use the screen's horizontal axis, including when zoom has pinned an off-centre spot.
    const auto sight=XMVector3Normalize(XMVectorSubtract(offset,look));
    const auto right=XMVector3Cross(up,sight);
    if(length(right)>.001f){
        constexpr float pitchLimit=1.30f;
        const float pitch=std::asin(std::clamp(XMVectorGetZ(sight),-1.f,1.f));
        const float change=std::clamp(dy*4.f/height,std::min(0.f,-pitchLimit-pitch),
                                                    std::max(0.f,pitchLimit-pitch));
        rotate(XMVector3Normalize(right),-change);
    }
    desiredEye_=point(XMVectorAdd(offset,pivot));
    desiredAim_=point(XMVectorAdd(look,pivot));
}

std::optional<Point> SeasonCamera::pick(const Orbit& frame,ScreenPoint p,const SurfaceRadius& surface)const{
    if(frame.width<2 || frame.height<2)return {};
    const auto inv=XMMatrixInverse(nullptr,mat(frame.view)*mat(frame.projection));
    const float x=2*p.x/frame.width-1,y=1-2*p.y/frame.height;
    const auto start=XMVector3TransformCoord(XMVectorSet(x,y,0,1),inv);
    auto farPoint=XMVector3TransformCoord(XMVectorSet(x,y,.99f,1),inv);
    const auto ray=XMVector3Normalize(XMVectorSubtract(farPoint,start));
    const float nearest=-XMVectorGetX(XMVector3Dot(start,ray));
    if(nearest<=0)return {};
    auto radialError=[&](float d){
        Point pos=point(XMVectorAdd(start,XMVectorScale(ray,d)));
        const float magnitude=std::hypot(pos[0],pos[1],pos[2]);
        if(!surface)return magnitude-1.f;
        return magnitude-surface(std::atan2(pos[1],pos[0]),std::atan2(pos[2],std::hypot(pos[0],pos[1])));
    };
    const float closest=length(XMVectorAdd(start,XMVectorScale(ray,nearest)));
    if(closest>=1.32f)return {};
    const float begin=std::max(0.f,nearest-std::sqrt(1.32f*1.32f-closest*closest));
    float low=begin,high=begin;
    bool found=false;
    for(int i=0;i<=32;++i){
        high=begin+(nearest-begin)*(i/32.f);
        if(radialError(high)<=0){found=true;break;}
        low=high;
    }
    if(!found)return {};
    for(int i=0;i<12;++i){const float mid=(low+high)*.5f;if(radialError(mid)>0)low=mid;else high=mid;}
    return point(XMVectorAdd(start,XMVectorScale(ray,high)));
}

ScreenPoint SeasonCamera::project(const Orbit& frame,Point p)const{
    const auto v=XMVector3TransformCoord(vec(p),mat(frame.view)*mat(frame.projection));
    return {(1+XMVectorGetX(v))*frame.width*.5f,(1-XMVectorGetY(v))*frame.height*.5f};
}

void SeasonCamera::zoomAt(const Orbit& frame,ScreenPoint p,float notches,const SurfaceRadius& surface){
    if(!std::isfinite(notches) || notches==0)return;
    following_=false;
    if(auto hit=pick(frame,p,surface)){
        if(length(XMVectorSubtract(vec(*hit),vec(pivot_)))>.045f){
            desiredEye_=eye_;
            desiredAim_=aim_;
        }
        pivot_=*hit;
    }
    const auto pivot=vec(pivot_),eye=vec(desiredEye_),aim=vec(desiredAim_);
    auto offset=XMVectorSubtract(eye,pivot);
    const float distance=length(offset);
    if(distance<.04f)return;
    float factor=std::clamp(distance*std::pow(.77f,std::clamp(notches,-5.f,5.f)),.36f,5.f)/distance;
    if(factor<1.f){
        // Stop before a slanted zoom ray intersects the terrain.
        float low=factor,high=1.f;
        for(int i=0;i<12;++i){
            const float mid=(low+high)*.5f;
            if(length(XMVectorAdd(pivot,XMVectorScale(offset,mid)))<safeRadius)low=mid;else high=mid;
        }
        factor=high;
    }
    desiredEye_=point(XMVectorAdd(pivot,XMVectorScale(offset,factor)));
    desiredAim_=point(XMVectorAdd(pivot,XMVectorScale(XMVectorSubtract(aim,pivot),factor)));
}

void SeasonCamera::follow(Point p){
    if(!following_){
        const auto normal=XMVector3Normalize(vec(p));
        const auto right=XMVector3Normalize(XMVector3Cross(up,normal));
        desiredEye_=point(XMVectorAdd(vec(p),XMVectorAdd(XMVectorScale(normal,.39f),
                           XMVectorAdd(XMVectorScale(up,.22f),XMVectorScale(right,-.22f)))));
        desiredAim_=p;
    }else{
        const auto change=XMVectorSubtract(vec(p),vec(pivot_));
        desiredEye_=point(XMVectorAdd(vec(desiredEye_),change));
        desiredAim_=point(XMVectorAdd(vec(desiredAim_),change));
    }
    pivot_=p;
    following_=true;
}

void SeasonCamera::save(std::ostream& out)const{
    const auto precision=out.precision();
    out<<std::setprecision(std::numeric_limits<float>::max_digits10);
    for(const auto& p:{desiredEye_,desiredAim_,pivot_})for(float v:p)out<<v<<' ';
    out<<'\n';
    out.precision(precision);
}

bool SeasonCamera::load(std::istream& in){
    SeasonCamera replacement;
    for(auto* p:{&replacement.desiredEye_,&replacement.desiredAim_,&replacement.pivot_}){
        for(float& v:*p)if(!(in>>v) || !std::isfinite(v) || std::abs(v)>20)return false;
    }
    const auto eye=vec(replacement.desiredEye_),aim=vec(replacement.desiredAim_);
    const auto sight=XMVectorSubtract(eye,aim);
    if(length(eye)<safeRadius || length(sight)<.04f || length(XMVector3Cross(up,sight))<.001f)return false;
    replacement.eye_=replacement.desiredEye_;replacement.aim_=replacement.desiredAim_;
    *this=replacement;return true;
}
