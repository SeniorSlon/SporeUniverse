#include "camera.h"
#include "world.h"
#include "surface_tools.h"
#include "navigation.h"
#include "../sdk/star_grid.h"
#include "hud.h"
#include "persistence.h"

namespace native_galaxy::detail {
cStarRecord* starById(uint32_t root){
    auto* manager=Simulator::cStarManager::Get();
    if(!manager)return nullptr;
    return spore_sdk::campaignStar(manager->mStarRecordGrid,Simulator::StarID(root));
}
void prepareGalaxyRoots(){
    if(galaxyRootsReady || !campaign)return;
    auto* manager=Simulator::cStarManager::Get();
    if(!manager)return;
    std::set<uint32_t> seen;
    for(const auto& galaxy:galaxies)seen.insert(galaxy.root);
    for(const auto& sector:manager->mStarRecordGrid){
        for(const auto& star:sector){
            if(!star || star->mName.empty() || star->mType<Simulator::StarType::StarG ||
                star->mType>Simulator::StarType::StarM)continue;
            if(seen.insert(star->mKey.internalValue).second)galaxyRoots.push_back(star);
        }
    }
    const auto rank=[](const cStarRecordPtr& star){
        return galaxy_stage::mixSeed(star->mKey.internalValue ^ *campaign);
    };
    std::sort(galaxyRoots.begin(),galaxyRoots.end(),[&](const auto& a,const auto& b){return rank(a)<rank(b);});
    galaxyRootsReady=!galaxyRoots.empty();
}
cStarRecordPtr generateGalaxy(Sector sector){
    if(galaxies.size()>=galaxySaveCapacity || galaxyRoots.empty())return {};
    const auto star=galaxyRoots.back();
    galaxyRoots.pop_back();
    const auto place=galaxy_stage::galaxyPlace(*campaign,sector,sectorCounts[sector]++);
    galaxies.push_back({star->mKey.internalValue,wide(star->mName),sector,place});
    return star;
}
void streamGalaxies(){
    if(saveBlocked || !campaign)return;
    prepareGalaxyRoots();
    if(galaxyRoots.empty())return;
    const float reach=.68f/universeCamera.zoom;
    const auto first=galaxy_stage::sectorAt(universeCamera.x-reach,universeCamera.y-reach);
    const auto last=galaxy_stage::sectorAt(universeCamera.x+reach,universeCamera.y+reach);
    const auto before=galaxies.size();
    for(int y=first.y;y<=last.y;++y)
        for(int x=first.x;x<=last.x;++x){
            const Sector sector{x,y};
            if(!galaxy_stage::validCampaignSector(sector))continue;
            const auto count=galaxy_stage::sectorGalaxyCount(*campaign,sector);
            while(sectorCounts[sector]<count && generateGalaxy(sector)){}
        }
    if(galaxies.size()!=before && save())trace("atlas-galaxies-generated");
}
void createGalaxy(){
    auto sector=galaxy_stage::sectorAt(universeCamera.x,universeCamera.y);
    while(galaxy_stage::validCampaignSector(sector)){
        const auto count=sectorCounts.find(sector);
        if(count==sectorCounts.end() || count->second<8)break;
        ++sector.x;
    }
    if(!galaxy_stage::validCampaignSector(sector)){
        notice=L"У края карты нет места. Сдвинь карту и попробуй ещё раз.";
        return;
    }
    const auto star=generateGalaxy(sector);
    if(!star){notice=L"Свободная область не найдена.";return;}
    if(!save()){
        galaxies.pop_back();
        if(--sectorCounts.at(sector)==0)sectorCounts.erase(sector);
        galaxyRoots.push_back(star);
        notice=L"Не удалось сохранить галактику. Попробуй создать её ещё раз.";
        return;
    }
    universeSelection=galaxies.size()-1;
    universeCamera.x=galaxies.back().place.x;
    universeCamera.y=galaxies.back().place.y;
    notice=L"Новая галактика готова. Открой её первую систему.";
    trace("atlas-galaxy-created");
}
bool collectStars(cStarRecord* current){
    const bool returning=!current && starIndex<nearbyStars.size();
    const auto chosen=returning?nearbyStars[starIndex]->mKey.internalValue:0u;
    if(!current)current=Simulator::GetActiveStarRecord();
    auto* stars=Simulator::cStarManager::Get();
    if(!current){trace("atlas-no-current-star");return false;}
    if(!stars){trace("atlas-no-star-manager");return false;}
    // Steve can hand us the Galactic Core. It is a camera anchor, not a solar system.
    const auto anchor=current->mKey.internalValue;
    struct Neighbor { cStarRecordPtr star; float distance; };
    std::vector<Neighbor> nearby;
    for(const auto& sector:stars->mStarRecordGrid){
        for(const auto& candidate:sector){
            if(!candidate || candidate->mName.empty() ||
               candidate->mType<Simulator::StarType::StarG || candidate->mType>Simulator::StarType::BinaryMM)continue;
            const auto d=candidate->mPosition-current->mPosition;
            const float distance=d.Dot(d);
            if(std::isfinite(distance))nearby.push_back({candidate,candidate->mKey.internalValue==anchor?-1.f:distance});
        }
    }
    std::sort(nearby.begin(),nearby.end(),[](const auto& a,const auto& b){
        if(a.distance!=b.distance)return a.distance<b.distance;
        return a.star->mKey.internalValue<b.star->mKey.internalValue;
    });
    if(nearby.empty()){
        trace("atlas-no-stellar-systems");
        return false;
    }
    // Keep the previous selection and view intact until a catalogue is available.
    nearbyStars.clear();starChart.clear();starIndex=0;
    pickedStar.reset();clickedStar.reset();
    starView.zoomUntil=0;
    for(const auto& neighbor:nearby)nearbyStars.push_back(neighbor.star);
    for(const auto& star:nearbyStars)starChart.push_back({star->mKey.internalValue});
#ifdef SPORE_CORE_PLAYTEST
    if(std::filesystem::exists(folder/"chart-test.flag")){
        std::ofstream catalogue(folder/"chart-ids.txt");
        for(const auto& star:starChart)catalogue<<star.id<<'\n';
    }
#endif
    if(returning)starIndex=galaxy_stage::chartIndex(starChart,chosen);
    if(!returning || starChart[starIndex].id!=chosen){
        starView={};
        starView.focus=nearbyStars[starIndex]->mPosition;
    }
    return true;
}
void startStageExit(){
    updateSettlementVisibility(true);
    leaveAfterLift=false;
    stopSurfaceFlight();
    stopPlanetOverview();
    stopWildlife();
    stopPopulationView();
    restoreOrbitCamera();
    const bool hasCreated=std::any_of(worldsByPlanetId.begin(),worldsByPlanetId.end(),[](const auto& item){return item.second.design.has_value();});
    const auto context=Simulator::GetCurrentContext();
    if(context!=SpaceContext::Planet)restoreLandingSpecies();
    bool canCheckpoint=!hasCreated || context!=SpaceContext::Planet;
    if(hasCreated && canCheckpoint){
        if(context==SpaceContext::SolarSystem)
            if(const auto* record=Simulator::GetActivePlanetRecord()){
                const auto entry=worldsByPlanetId.find(record->mKey.internalValue);
                if(entry!=worldsByPlanetId.end() && entry->second.design)canCheckpoint=native_solar::universeMap();
            }
        if(canCheckpoint){
            galaxy_planet_native::detachAll();
            // An interrupted exit may resume inside the same star system.
            attachedSystem.reset();
        }
    }
    releasePresentation();
    leaving=true;
    native_solar::universeQuit(canCheckpoint && !saveBlocked);
    trace("atlas-stage-exiting");
}
void updateDraftHeightMap(PlanetDraft& draft){
    draft.heights.emplace();
    if(!galaxy_planet_native::sampleBaseTerrain(draft.design,*draft.heights))draft.heights.reset();
}
void openPlanetDraft(){
    const auto* system=Simulator::GetActiveStarRecord();
    if(!system || saveBlocked || Simulator::GetCurrentContext()!=SpaceContext::SolarSystem)return;
    planetDraft.emplace();
    planetDraft->system=system->mKey.internalValue;
    planetDraft->design.name=L"Новый мир "+std::to_wstring(unsigned(system->mPlanetCount)+1);
    overlay=season_view::UniverseOverlay::PlanetEditor;
    updateDraftHeightMap(*planetDraft);
    trace("atlas-planet-editor-open");
}
void commitPlanetDraft(){
    auto& draft=*planetDraft;
    auto* system=Simulator::GetActiveStarRecord();
    auto* star=Simulator::GetActiveStar();
    if(!system || !star || !star->mpSolarSystem || draft.system!=system->mKey.internalValue ||
       Simulator::GetCurrentContext()!=SpaceContext::SolarSystem || saveBlocked){
        draft.message=L"Вернись на орбиту выбранной системы.";
        return;
    }
    const auto target=galaxy_planet_native::nextId(*system);
    if(!target || worldsByPlanetId.count(*target)){
        draft.message=L"В этой системе нет свободной орбиты для новой планеты.";
        return;
    }
    const auto& design=draft.design;
    if(design.name.find_first_not_of(L" \t")==std::wstring::npos || !planet_design::valid(design)){
        draft.message=L"Задай имя и проверь параметры планеты.";
        return;
    }
    if(!spore_sdk::nativeTScore()){
        draft.message=L"Расчёт T-уровня недоступен. Проверьте совместимость версии Spore.";
        return;
    }
    World created;
    created.name=design.name;
    created.climate={design.temperature,design.atmosphere};
    created.water=design.water;
    created.galaxy=activeGalaxy;
    created.lineage.founder=*target;
    created.design=design;
    auto [entry,inserted]=worldsByPlanetId.emplace(*target,std::move(created));
    if(!inserted)return;
    if(!galaxy_planet_native::attach(*system,*star->mpSolarSystem,*target,design)){
        worldsByPlanetId.erase(entry);
        draft.message=L"Spore не смогла сформировать эту планету.";
        return;
    }
    if(!save()){
        galaxy_planet_native::detach(*system,*star->mpSolarSystem,*target);
        worldsByPlanetId.erase(entry);
        draft.message=L"Не удалось записать кампанию. Черновик остался открыт.";
        return;
    }
    selected=target;
    surveyedSystems.erase(system->mKey.internalValue);
    terraforming=false;
    notice=L"Планета «"+design.name+L"» создана.";
    planetDraft.reset();
    overlay=season_view::UniverseOverlay::None;
    trace("atlas-planet-created");
}
void editPlanetDraft(UniverseAction action){
    using planet_design::Terrain;
    using planet_design::Tool;
    auto& draft=*planetDraft;
    auto& design=draft.design;
    if(action==UniverseAction::Toggle){
        planetDraft.reset();
        overlay=season_view::UniverseOverlay::None;
        trace("atlas-planet-editor-cancelled");
        return;
    }
    if(action==UniverseAction::NamePlanet){
        draft.naming=!draft.naming;
        return;
    }
    draft.naming=false;
    draft.message.clear();
    switch(action){
    case UniverseAction::CommitPlanet:commitPlanetDraft();return;
    case UniverseAction::TerrainPrevious:case UniverseAction::TerrainNext:{
        constexpr unsigned count=unsigned(Terrain::Desert)+1;
        const unsigned offset=action==UniverseAction::TerrainNext?1:count-1;
        design.terrain=Terrain((unsigned(design.terrain)+offset)%count);
        updateDraftHeightMap(draft);
        return;
    }
    case UniverseAction::Cool:case UniverseAction::Warm:
        design.temperature=galaxy_stage::terraformStep(design.temperature,action==UniverseAction::Warm);return;
    case UniverseAction::ThinAir:case UniverseAction::ThickenAir:
        design.atmosphere=galaxy_stage::terraformStep(design.atmosphere,action==UniverseAction::ThickenAir);return;
    case UniverseAction::Drain:case UniverseAction::AddWater:
        design.water=galaxy_stage::terraformStep(design.water,action==UniverseAction::AddWater);return;
    case UniverseAction::OrbitCloser:case UniverseAction::OrbitFarther:
        design.orbit=std::clamp(design.orbit+(action==UniverseAction::OrbitFarther?.125f:-.125f),0.f,1.f);return;
    case UniverseAction::RaiseTerrain:draft.brush=Tool::Raise;return;
    case UniverseAction::LowerTerrain:draft.brush=Tool::Lower;return;
    case UniverseAction::SmoothTerrain:draft.brush=Tool::Smooth;return;
    case UniverseAction::BrushSmaller:case UniverseAction::BrushLarger:
        draft.radius=std::clamp(draft.radius+(action==UniverseAction::BrushLarger?.045f:-.045f),
            planet_design::minBrushRadius,planet_design::maxBrushRadius);
        return;
    case UniverseAction::BrushWeaker:case UniverseAction::BrushStronger:
        draft.strength=std::clamp(draft.strength+(action==UniverseAction::BrushStronger?.1f:-.1f),.1f,1.f);return;
    case UniverseAction::UndoBrush:
        if(!draft.strokeStarts.empty()){
            design.brushes.resize(draft.strokeStarts.back());
            draft.strokeStarts.pop_back();
        }
        return;
    default:return;
    }
}
void updatePlanetDraft(const game_window::PointerInput& input,bool finishNaming){
    auto& draft=*planetDraft;
    if(finishNaming)draft.naming=false;
    draft.yaw=std::remainder(draft.yaw-input.deltaX*.008f,6.2831853f);
    draft.pitch=std::clamp(draft.pitch+input.deltaY*.008f,-1.5f,1.5f);
    const auto p=input.position;
    if(input.wheel && season_view::universeHit(layout(float(input.clientWidth),float(input.clientHeight)),
        {input.wheelPosition.x,input.wheelPosition.y},view)==UniverseAction::None)
        draft.zoom=std::clamp(draft.zoom*std::pow(1.12f,input.wheel),galaxy_planet_preview::minimumZoom,galaxy_planet_preview::maximumZoom);
    const auto pick=[&](const auto& point){
        if(season_view::universeHit(layout(float(input.clientWidth),float(input.clientHeight)),
            {point.x,point.y},view)!=UniverseAction::None)return std::optional<terrain3d::Point>{};
        return galaxy_planet_preview::hit(point.x,point.y,input.clientWidth,input.clientHeight,
            draft.design,draft.yaw,draft.pitch,draft.zoom,draft.heights?&*draft.heights:nullptr);
    };
    draft.cursor=input.inside?pick(p):std::nullopt;
    if(!input.clicked && (!input.leftDown || draft.strokeStarts.empty()))return;
    const auto hit=input.clicked?pick(input.click):draft.cursor;
    if(!hit || input.dragging)return;
    auto& marks=draft.design.brushes;
    if(!input.clicked && !marks.empty()){
        const auto& last=marks.back();
        if(last.x*(*hit)[0]+last.y*(*hit)[1]+last.z*(*hit)[2]>std::cos(draft.radius*.62f))return;
    }
    const size_t start=marks.size();
    if(!planet_design::addBrush(draft.design,{(*hit)[0],(*hit)[1],(*hit)[2],draft.radius,draft.strength,draft.brush})){
        draft.message=L"Лимит мазков достигнут. Можно отменить последний.";
        return;
    }
    draft.naming=false;
    draft.message.clear();
    if(input.clicked)draft.strokeStarts.push_back(start);
}
void restoreCreatedPlanets(SpaceContext context){
    if(context!=SpaceContext::SolarSystem){attachedSystem.reset();return;}
    auto* system=Simulator::GetActiveStarRecord();
    auto* star=Simulator::GetActiveStar();
    if(!system || !star || !star->mpSolarSystem || attachedSystem==system->mKey.internalValue)return;
    attachedSystem=system->mKey.internalValue;
    for(auto& [id,world]:worldsByPlanetId){
        if(Simulator::PlanetID(id).GetStarID()!=system->mKey)continue;
        if(!world.destroyed && world.staffOfLife && !world.design && !saveBlocked){
            const auto& records=system->GetPlanetRecords();
            const auto index=spore_sdk::planetIndex(id);
            if(index==records.size()){
                planet_design::Design restored;
                restored.name=world.name;
                restored.temperature=world.climate.temperature;
                restored.atmosphere=world.climate.atmosphere;
                restored.water=world.water;
                if(!galaxy_planet_native::attach(*system,*star->mpSolarSystem,id,restored)){
                    notice=spore_sdk::nativeTScore()?
                        L"Не удалось вернуть «"+world.name+L"». Войдите в систему снова.":
                        L"T-уровень недоступен. Проверьте версию Spore.";
                    trace("atlas-staff-orbit-restore-failed");
                    continue;
                }
                trace("atlas-staff-orbit-restored");
            }
            if(index<records.size() && records[index] && records[index]->mKey.internalValue==id &&
               !records[index]->IsDestroyed() && !records[index]->mbHomeWorld &&
               !restoreStaffHabitat(*records[index],world,&notice))
                trace("atlas-staff-habitat-restore-failed");
        }
        if(!world.design)continue;
        using galaxy_planet_native::OrbitState;
        const auto state=world.destroyed?OrbitState::Destroyed:OrbitState::Active;
        if(!galaxy_planet_native::attach(*system,*star->mpSolarSystem,id,*world.design,state)){
            notice=L"Не удалось восстановить созданную планету «"+world.name+L"».";
            trace("atlas-created-planet-restore-failed");
            continue;
        }
        trace(world.destroyed?"atlas-destroyed-orbit-restored":"atlas-created-planet-restored");
    }
}
}
