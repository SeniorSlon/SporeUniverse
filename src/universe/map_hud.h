#pragma once
#include "../season_view.h"
#include "../season_course.h"
#include <algorithm>

namespace season_view {
inline constexpr int canvasWidth=int(season_course::width),canvasHeight=int(season_course::height);
struct Rect {
    int x,y,w,h;
    bool contains(ScreenPoint point) const {
        return point.x>=x && point.y>=y && point.x<x+w && point.y<y+h;
    }
};
// Spore can stretch its existing D3D frame when Windows maximizes the client.
struct MapViewport {
    float width=0,height=0;
    bool ready(float w,float h)const{return width>0 && height>0 && w>0 && h>0;}
    ScreenPoint fromClient(ScreenPoint p,float w,float h)const{
        if(!ready(w,h))return p;
        return {p.x*width/w,p.y*height/h};
    }
};
struct Layout {
    float scale,x,y;
    explicit Layout(const Orbit& camera,int width=canvasWidth,int height=canvasHeight):
        scale(std::max(.05f,std::min(camera.width/width,camera.height/height))),
        x((camera.width-width*scale)*.5f),y((camera.height-height*scale)*.5f){}
    ScreenPoint local(ScreenPoint p) const {return {(p.x-x)/scale,(p.y-y)/scale};}
    ScreenPoint display(ScreenPoint p) const {return {p.x*scale+x,p.y*scale+y};}
};

struct UniverseButton { UniverseAction action; Rect bounds; const wchar_t* text; };
inline constexpr UniverseButton closeSummary{UniverseAction::Toggle,{510,578,180,33},L"Закрыть"};
// The reference artwork has a 1136 x 639 play area. The other HUDs keep their own layout.
inline constexpr int mapWidth=1136,mapHeight=639;
// The bottom strip is sampled from the original artwork. Keep the left controls
// against the edge and the action cluster around the same horizontal anchor.
inline constexpr float dockScale=.82f;
inline constexpr int dockTop=490;
inline ScreenPoint dockPoint(ScreenPoint p){
    // Extend the flat rail between the left controls and central cluster.
    const float center=mapWidth*.5f;
    const float source=p.x<220*dockScale?p.x/dockScale:std::max(220.f,center+(p.x-center)/dockScale);
    return {std::clamp(source,0.f,float(mapWidth-1)),
            mapHeight+(p.y-mapHeight)/dockScale};
}
struct MapSheet {
    const unsigned* pixels=nullptr;
    std::array<int,mapWidth> universeEdge{},starEdge{};
    unsigned sample(int x,int y)const{return pixels[(y+5)*1143+x];}
    static int dockSource(int x,bool universe){
        if(universe || x<590)return x;
        return std::min(x+194,mapWidth-1);
    }
    void set(const std::vector<unsigned>& data){
        if(data.size()!=1143*651)return;
        pixels=data.data();
        // The cyan edge separates the rail from the sky. Share that contour with hit testing.
        for(int x=0;x<mapWidth;++x){
            int y=dockTop;
            // Isolated blue stars above the rail must not capture a camera click.
            while(y<mapHeight-2 && ((sample(x,y)&255)<55 || (sample(x,y+1)&255)<55 ||
                                     (sample(x,y+2)&255)<55))++y;
            universeEdge[x]=y;
        }
        for(int x=0;x<mapWidth;++x)starEdge[x]=universeEdge[dockSource(x,false)];
        // Interpolate the valley between the remaining two sockets on the star map.
        for(int x=580;x<600;++x)
            starEdge[x]=(starEdge[580]*(600-x)+starEdge[600]*(x-580))/20;
    }
    const int* edge(bool universe)const{
        return !pixels?nullptr:(universe?universeEdge:starEdge).data();
    }
};
inline Layout universeLayout(const Orbit& orbit,const UniverseView& view){
    return view.open && view.map && !view.staffPending && view.overlay==UniverseOverlay::None?
        Layout(orbit,mapWidth,mapHeight):Layout(orbit);
}
inline constexpr Rect mapName{10,6,265,64},mapCounts{807,9,219,53};
inline Rect mapNoticeBounds(const UniverseView& view){
    const int height=view.actionStatus.size()>60?134:96;
    return {20,561-height,375,height};
}
inline Rect mapCounterBounds(const UniverseView& view){
    auto bounds=mapCounts;
    if(view.universe){
        // Leave space for both labels and ten pixels per additional decimal digit.
        const auto length=std::max(view.location.size(),view.species.size());
        const int extra=10*std::clamp(int(length)-20,0,25);
        bounds.x-=extra;
        bounds.w+=extra;
    }
    return bounds;
}
inline constexpr UniverseButton mapButtons[]{
    {UniverseAction::Previous,{75,15,40,42},L"‹"},
    {UniverseAction::Next,{227,15,40,42},L"›"},
    {UniverseAction::SaveCampaign,{1036,12,43,43},L""},
    {UniverseAction::Toggle,{1084,12,44,43},L""},
    {UniverseAction::Play,{14,584,47,47},L""},
    {UniverseAction::MapMedallion,{11,7,62,62},L""},
    {UniverseAction::Observe,{80,582,130,48},L"Назад"},
    {UniverseAction::Scale,{409,507,177,117},L""},
    {UniverseAction::NewGalaxy,{603,509,179,115},L"Создать галактику"},
    {UniverseAction::Summary,{814,536,114,88},L"Сводка"}
};
inline bool mapLarge(UniverseAction action){
    return action==UniverseAction::Scale || action==UniverseAction::NewGalaxy || action==UniverseAction::Summary;
}
inline Rect mapBounds(const UniverseButton& button,bool universe){
    auto r=button.bounds;
    if(!universe && button.action==UniverseAction::Summary)r.x-=194;
    return r;
}
struct MapFace {
    int cx,cy;
    float rx,ry;
    float squaredDistance(ScreenPoint p)const{
        const float dx=(p.x-cx)/rx,dy=(p.y-cy)/ry;
        return dx*dx+dy*dy;
    }
};
inline MapFace mapFace(UniverseAction action,Rect r){
    switch(action){
    case UniverseAction::Scale:return {496,565,65.f,54.f};
    case UniverseAction::NewGalaxy:return {684,566,65.f,54.f};
    case UniverseAction::Summary:return {r.x+55,574,41.f,35.f};
    default:return {r.x+r.w/2,r.y+r.h/2,r.w*.43f,r.w*.43f};
    }
}
inline bool mapButtonContains(const UniverseButton& b,ScreenPoint p,bool artwork){
    if(!b.bounds.contains(p))return false;
    if(!mapLarge(b.action) || p.y>=591)return true;
    return artwork && mapFace(b.action,b.bounds).squaredDistance(p)<=1.f;
}
inline UniverseAction mapHit(ScreenPoint p,const UniverseView& view,PointerQuery query,const int* edge){
    if(view.overlay==UniverseOverlay::Summary)
        return closeSummary.bounds.contains(p)?UniverseAction::Toggle:UniverseAction::Panel;
    const auto dock=edge?dockPoint(p):p;
    for(auto button:mapButtons){
        if(!view.shows(button.action) || (!edge && button.action==UniverseAction::MapMedallion))continue;
        button.bounds=mapBounds(button,view.universe);
        const auto target=button.bounds.y>=dockTop?dock:p;
        if(mapButtonContains(button,target,edge!=nullptr))return view.resolve(button.action,query);
    }
    if(mapName.contains(p) || mapCounterBounds(view).contains(p) || (!view.actionStatus.empty() && mapNoticeBounds(view).contains(p)) ||
       (edge && p.x>=0 && p.x<mapWidth && dock.y>=edge[int(dock.x)] && p.y<mapHeight))
        return UniverseAction::Panel;
    return UniverseAction::None;
}
}
