#pragma once

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <tuple>
#include <vector>
#include <string>
#include <string_view>
#include "galaxy_evolution.h"

namespace galaxy_stage {
inline constexpr std::string_view campaignMagic="GALAXY";
enum class CampaignSchema : unsigned {
    Invalid, Worlds, Lineages, Galaxies, Ecosystems, StaffOfLife, Sectors, PlayerFounders, EditedBranches, Habitats,
    Settlements, DestroyedWorlds, CreatedWorlds, FoodWebs, WildlifeRoster, WildlifeIndividuals, ObservedEvents, PlayerHerd,
    ColonyHistory
};
inline constexpr auto currentCampaignSchema=CampaignSchema::ColonyHistory;
inline CampaignSchema readCampaignSchema(std::string_view header){
    if(header.substr(0,campaignMagic.size())!=campaignMagic)return CampaignSchema::Invalid;
    header.remove_prefix(campaignMagic.size());
    if(header.empty() || header.front()=='0')return CampaignSchema::Invalid;
    unsigned version=0;
    const auto end=header.data()+header.size();
    const auto result=std::from_chars(header.data(),end,version);
    if(result.ec!=std::errc{} || result.ptr!=end || version>unsigned(currentCampaignSchema))
        return CampaignSchema::Invalid;
    return CampaignSchema(version);
}
constexpr uint32_t mixSeed(uint32_t seed){
    seed^=seed>>16;
    seed*=0x7feb352du;
    seed^=seed>>15;
    return seed;
}
constexpr unsigned generatedGalaxyCount(uint32_t seed){return 5u+mixSeed(seed)%4u;}
inline constexpr float universeTravel=16000.f,sectorSpan=1.6f;
struct Sector {
    int x=0,y=0;
    constexpr bool operator<(Sector other)const{return std::tie(x,y)<std::tie(other.x,other.y);}
    constexpr bool origin()const{return x==0 && y==0;}
};
inline constexpr int campaignSectorLimit=10001;
constexpr bool validCampaignSector(Sector sector){
    return sector.x>=-campaignSectorLimit && sector.x<=campaignSectorLimit &&
           sector.y>=-campaignSectorLimit && sector.y<=campaignSectorLimit;
}
inline Sector sectorAt(float x,float y){
    return {int(std::floor(x/sectorSpan+.5f)),int(std::floor(y/sectorSpan+.5f))};
}
constexpr uint32_t sectorSeed(uint32_t seed,Sector sector){
    return mixSeed(seed ^ (uint32_t(sector.x)*0x9e3779b9u) ^ (uint32_t(sector.y)*0x85ebca6bu));
}
constexpr unsigned sectorGalaxyCount(uint32_t seed,Sector sector){
    return sector.origin()?generatedGalaxyCount(seed):2u+sectorSeed(seed,sector)%3u;
}
struct GalaxyPlace {float x,y,depth,radius,angle,flatten; uint32_t tint;};
constexpr float galaxyParallax(float depth){return 1.f/(1.f+.54f*depth);}
inline GalaxyPlace galaxyPlace(uint32_t seed,Sector sector,unsigned index){
    const auto cluster=sectorSeed(seed,sector);
    auto variation=mixSeed(cluster+(index+1u)*0x27d4eb2du);
    const auto next=[&](){
        variation=1664525u*variation+1013904223u;
        return float(variation>>8)/16777216.f;
    };
    const float phase=float(cluster>>8)*(6.2831853f/16777216.f);
    const float orbit=phase+2.39996323f*float(index)+(next()-.5f)*.25f;
    const float distance=.36f+.24f*next();
    const float depth=.12f+1.20f*next();
    const float radius=.20f+.13f*next();
    const float angle=6.2831853f*next();
    const float flatten=.28f+.52f*next();
    constexpr uint32_t tints[]{0xffd9f4u,0xffe9aeu,0xbbf2ffu,0xdecaffu,0xffa9bdu,0xe5efffu};
    return {sector.x*sectorSpan+distance*std::cos(orbit),sector.y*sectorSpan+.79f*distance*std::sin(orbit),
        depth,radius,angle,flatten,tints[variation%6]};
}
struct MapPoint { float x,y; };
// The same screen sample drives drawing, hover, wheel and click. Zero depth means hidden.
struct ProjectedStar {
    uint32_t id;
    MapPoint point{};
    float depth=0.f;
    // Routes still reach a projected star hidden behind a cell representative.
    bool projected=false;
    void resetProjection(){depth=0.f;projected=false;}
    bool project(MapPoint pos,float width,float height){
        if(!std::isfinite(pos.x) || !std::isfinite(pos.y))return false;
        point=pos;
        projected=true;
        return pos.x>=0 && pos.x<width && pos.y>=0 && pos.y<height;
    }
};
inline size_t chartIndex(const std::vector<ProjectedStar>& stars,uint32_t chosen){
    for(size_t i=0;i<stars.size();++i)if(stars[i].id==chosen)return i;
    return 0; // default to the anchor when the old system no longer exists
}
constexpr bool selectedContact(unsigned selected,unsigned from,unsigned to){
    return selected==from || selected==to;
}
// Keep the selected star first, then the captain's origin, then a stable ID.
constexpr bool preferChartStar(bool selected,bool previousSelected,uint32_t id,uint32_t previous,
                               std::optional<uint32_t> home){
    if(previousSelected)return false;
    if(selected)return true;
    if(home && (*home==id || *home==previous))return *home==id;
    return id<previous;
}
inline std::optional<unsigned> pickStar(float x,float y,float width,float height,const std::vector<ProjectedStar>& stars){
    if(!(x>=0 && y>=0 && x<width && y<height))return {};
    const float radius=14.f*height/720.f;
    float best=radius*radius;
    std::optional<unsigned> result;
    for(unsigned i=0;i<stars.size();++i){
        const auto& star=stars[i];
        if(!(star.depth>0))continue;
        const float dx=star.point.x-x,dy=star.point.y-y;
        const float d=dx*dx+dy*dy;
        if(d<best || (result && d==best && std::tie(star.depth,star.id)<std::tie(stars[*result].depth,stars[*result].id))){
            best=d;result=i;
        }
    }
    return result;
}
struct MapCamera {
    static constexpr float minimumZoom=.65f,maximumZoom=6.f;
    float x=0.f,y=0.f,zoom=1.f;
    constexpr MapCamera()=default;
    explicit constexpr MapCamera(float travel):travel(travel){}
    constexpr MapPoint project(float px,float py)const{return {(px-x)*zoom,(py-y)*zoom};}
    constexpr void move(float dx,float dy){
        x=std::clamp(x-dx/zoom,-travel,travel);
        y=std::clamp(y-dy/zoom,-travel,travel);
    }
    constexpr void zoomAt(float px,float py,float factor){
        const float next=std::clamp(zoom*factor,minimumZoom,maximumZoom);
        move(-px*(1.f-zoom/next),-py*(1.f-zoom/next));
        zoom=next;
    }
private:
    float travel=2.f;
};
enum class View { System, Surface, Galaxy };
// Allow a visible progress frame even when several updates precede rendering.
constexpr bool readyToWrite(uint64_t started,uint64_t now,bool cancelled,bool busy){
    constexpr uint64_t presentationMs=300;
    return !cancelled && !busy && now>=started && now-started>=presentationMs;
}
constexpr const wchar_t* interruptedExitMessage(bool readOnly){
    return readOnly?L"Выход прервался. Запись отключена.":L"Выход прервался. Вселенная сохранена.";
}
enum class ExpeditionNotice { Orbit, Journal };
inline std::wstring occupiedNotice(const std::wstring& name,ExpeditionNotice where){
    constexpr size_t planetNameLimit=36,orbitNameLimit=14;
    const bool orbit=where==ExpeditionNotice::Orbit;
    auto planet=name.substr(0,orbit?orbitNameLimit:planetNameLimit);
    // The single-line layout was measured for ordinary Latin and Cyrillic text.
    // Put the reason before names that may need a wider fallback font.
    const bool wide=std::any_of(planet.begin(),planet.end(),[](wchar_t ch){
        return !(ch>=L' ' && ch<=L'~') && !(ch>=L'А' && ch<=L'я') && ch!=L'ё' && ch!=L'Ё';
    });
    if(planet.size()<name.size()){
        if(!planet.empty() && planet.back()>=0xd800 && planet.back()<=0xdbff)planet.pop_back();
        planet+=L"…";
    }
    if(wide || (!orbit && name.size()>orbitNameLimit))
        return L"Экспедиция отменена · уже есть жители ("+planet+L").";
    return L"Экспедиция отменена · на планете "+planet+L" уже есть жители.";
}
enum class EscapeAction { None, OpenMenu, CloseMenu, Back };
constexpr EscapeAction escapeAction(bool busy,bool overlayOpen,bool universe){
    if(busy)return EscapeAction::None;
    if(overlayOpen)return EscapeAction::CloseMenu;
    return universe?EscapeAction::OpenMenu:EscapeAction::Back;
}
enum class Destination { None, Surface, System, Galaxy };
enum class LandingOverview { Pending, Ready };
enum class LandingResult { Waiting, Preparing, Arrived, WrongWorld, TimedOut, OverviewUnavailable };
constexpr LandingResult landingResult(uint32_t target,uint32_t surface,bool expired,LandingOverview overview){
    if(!surface)return expired?LandingResult::TimedOut:LandingResult::Waiting;
    if(surface!=target)return LandingResult::WrongWorld;
    if(overview==LandingOverview::Ready)return LandingResult::Arrived;
    return expired?LandingResult::OverviewUnavailable:LandingResult::Preparing;
}

constexpr Destination navigation(View from,bool approach,bool target,bool life){
    if(approach)return from==View::System && target && life?Destination::Surface:Destination::None;
    return from==View::System?Destination::Galaxy:Destination::System;
}
constexpr unsigned visibleAnimals(unsigned population){return std::min(population,5u);}
constexpr float systemCameraDistance(float extent,float zoom){
    return std::max(1.f,extent)*std::max(1.65f,2.75f*zoom);
}
enum class StaffPhase { Preparing, Applying, Interrupted };
constexpr StaffPhase staffPhase(uint32_t target,uint32_t surface,uint64_t now,uint64_t applyAt){
    if(!surface || surface!=target)return StaffPhase::Interrupted;
    return now>=applyAt?StaffPhase::Applying:StaffPhase::Preparing;
}
constexpr unsigned staffProgress(uint64_t now,uint64_t start,uint64_t finish){
    if(now>=finish || finish<=start)return 100u;
    return now<=start?0u:unsigned(100.0*double(now-start)/double(finish-start));
}
enum class CityLanding { Surface, City, Unavailable };
constexpr CityLanding cityLanding(bool hasCity,bool wantsCity,bool profileReady){
    if(!hasCity && !wantsCity)return CityLanding::Surface;
    if(profileReady)return CityLanding::City;
    return hasCity?CityLanding::Unavailable:CityLanding::Surface;
}
struct SettlementRefresh {
    uint32_t planet;
    galaxy_evolution::Stage stage;
};
constexpr bool needsSettlementRefresh(SettlementRefresh target,uint32_t surface,std::optional<SettlementRefresh> attempted){
    return surface && surface==target.planet &&
        (!attempted || attempted->planet!=target.planet || attempted->stage!=target.stage);
}
constexpr bool canResumeSettlementRefresh(SettlementRefresh requested,SettlementRefresh current){
    return requested.planet==current.planet && current.stage>=requested.stage;
}
enum class SettlementBuild { SaveRejected, Unavailable, Built };
template<class Save,class Build>
SettlementBuild buildUniverseSettlement(bool& owned,Save save,Build build){
    if(!owned){
        owned=true;
        if(!save()){
            owned=false;
            return SettlementBuild::SaveRejected;
        }
    }
    return build()?SettlementBuild::Built:SettlementBuild::Unavailable;
}
constexpr bool settlementAbandoned(bool owned,unsigned population,galaxy_evolution::Stage stage,
                                   galaxy_evolution::Stage minimumStage){
    return owned && (!population || stage<minimumStage);
}
constexpr bool canObserveCells(float water,unsigned population){return water>=.18f && population>0;}
constexpr bool needsPopulationView(galaxy_evolution::Stage stage,galaxy_evolution::Stage nativeStage,
                                   unsigned population,bool sameSpecies){
    using galaxy_evolution::Stage;
    return population && stage!=Stage::Cell && nativeStage<Stage::Tribe && (stage!=nativeStage || !sameSpecies);
}
constexpr bool nearerSurfaceHit(float distance,float limit){return distance>=0.f && distance<limit;}
constexpr float terraformStep(float score,bool raise){
    constexpr float step=.10f;
    return std::clamp(score+(raise?step:-step),0.f,1.f);
}
// Evaluate the proposed climate before the caller writes a journal entry or saves.
template<class Evaluate>
bool applyTerraformStep(float& value,bool raise,bool& staffOfLife,Evaluate evaluate){
    const float previous=value;
    value=terraformStep(value,raise);
    if(!staffOfLife)return true;
    const std::optional<bool> suitable=evaluate();
    if(!suitable.has_value()){
        value=previous;
        return false;
    }
    staffOfLife=*suitable;
    return true;
}
inline float wildlifeZoom(float distance,float wheel){
    return std::clamp(distance*std::pow(.84f,wheel),9.f,72.f);
}

// Sorted samples represent equal areas on the globe. Midpoints put the coast
// between neighboring samples rather than assigning a fixed height to a percentage.
template<size_t N>
float shorelineHeight(const std::array<float,N>& sorted,float coverage){
    const size_t submerged=size_t(std::lround(std::clamp(coverage,0.f,1.f)*float(N)));
    if(!submerged)return -1.f;
    if(submerged==N)return 1.f;
    return (sorted[submerged-1]+sorted[submerged])*.5f;
}

class HabitatSite {
    float seaLevel;
    bool underwater;
    bool sampled=false;
    float best=std::numeric_limits<float>::infinity();
public:
    HabitatSite(float seaLevel,bool underwater):seaLevel(seaLevel),underwater(underwater){}
    bool consider(float radius){
        if(!std::isfinite(radius) || radius<1.f)return false;
        sampled=true;
        const float elevation=radius-seaLevel;
        if(underwater?elevation>=0.f:elevation<=0.f)return false;
        const float distance=seaLevel>0.f?std::abs(elevation-(underwater?-8.f:7.f)):0.f;
        if(distance>=best)return false;
        best=distance;
        return true;
    }
    bool found()const{return std::isfinite(best);}
    bool hasTerrain()const{return sampled;}
};
}
