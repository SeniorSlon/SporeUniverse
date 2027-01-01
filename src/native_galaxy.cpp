#include "universe/camera.h"
#include "universe/world.h"
#include "universe/wildlife.h"
#include "universe/surface_tools.h"
#include "universe/editor.h"
#include "universe/generation.h"
#include "universe/navigation.h"
#include "universe/inventory.h"
#include "universe/commands.h"
#include "universe/hud.h"
#include "universe/map_hud.h"
#include "universe/persistence.h"

namespace native_galaxy {
using namespace detail;

static season_view::MapViewport mapViewport;
static bool mapPointer(float& x,float& y,int& width,int& height){
    if(!view.map)return true;
    if(!mapViewport.ready(float(width),float(height))){
        cancelPointer();
        return false;
    }
    const auto point=mapViewport.fromClient({x,y},float(width),float(height));
    x=point.x;y=point.y;
    width=int(mapViewport.width);height=int(mapViewport.height);
    return true;
}

void init(const std::filesystem::path& directory){
    folder=directory;
    campaignFolder=directory;
    if(GetEnvironmentVariableW(L"SPORE_ATLAS_CLEAN_RUN",nullptr,0) &&
       std::filesystem::exists(directory/L"e2e.flag")){
        campaignFolder=directory/L"atlas-clean-run";
        std::error_code error;
        std::filesystem::create_directories(campaignFolder,error);
    }
    galaxy_wildlife_view::setPlantPaintDirectory(campaignFolder/L"plant-paints");
    galaxy_surface::init();
    registerCameras();
}
#ifdef SPORE_CORE_PLAYTEST
void observeLineage(const std::filesystem::path& directory){
    const auto* world=selectedWorld();
    static std::string previous;
    if(!stageActive()){previous.clear();return;}
    // A private surface checkpoint may belong to a different star from the slot's home.
    const auto destination=directory/"lineage-replay-system.request";
    if(previousContext==SpaceContext::Galaxy && !universeOpen && std::filesystem::exists(destination)){
        uint32_t target=0;
        if(std::ifstream(destination)>>target){
            if(auto* star=starById(systemID(target));star && worldsByPlanetId.count(target)){
                if(collectStars(star))std::filesystem::remove(destination);
            }
        }
    }
    // Observe an off-screen lineage without opening the live campaign file
    // while Spore atomically replaces it on Windows.
    static uint32_t watched=0;
    static std::string lastWatch;
    if(!watched)std::ifstream(directory/"lineage-watch.request")>>watched;
    if(watched){
        const auto found=worldsByPlanetId.find(watched);
        if(found!=worldsByPlanetId.end()){
            const auto& target=found->second;
            const auto slot=target.playerHerd;
            const auto model=slot?galaxy_surface::landModel(target.ecosystem.branches[*slot]):ResourceKey{};
            std::ostringstream snapshot;
            snapshot<<watched<<' '<<target.lineage.founder<<' '<<(slot?int(*slot):-1)<<' '
                    <<model.instanceID<<' '<<model.groupID<<' '<<int(target.lineage.stage)<<' '
                    <<target.population.count;
            if(lastWatch!=snapshot.str()){
                lastWatch=snapshot.str();
                std::ofstream(directory/"lineage-watched.tsv",std::ios::app)<<lastWatch<<'\n';
            }
        }
    }
    std::ostringstream row;
    const auto shown=galaxy_surface::shownStage();
    unsigned nestMembers=0;
    bool nativeVisible=false;
    auto* manager=GameModeManager.GetCameraManager();
    auto* viewer=manager?manager->GetViewer():nullptr;
    if(world && world->playerHerd && borrowedSurface && viewer){
        const auto key=galaxy_surface::landModel(world->ecosystem.branches[*world->playerHerd]);
        for(const auto& herd:Simulator::GetData<Simulator::cHerd>().data){
            if(!herd || !herd->mpNest || herd->mbExtinction)continue;
            if(!galaxy_native_herds::matches(*herd,key))continue;
            for(const auto& animal:herd->mHerd)
                if(animal && !animal->mbDead && animal->GetModel())++nestMembers;
            if(!nestMembers || manager->GetActiveCameraID()!=wildlifeCamera)continue;
            const auto viewport=viewer->GetViewport();
            for(int dy=-2;dy<=2 && !nativeVisible;++dy)for(int dx=-2;dx<=2 && !nativeVisible;++dx){
                auto* hit=galaxy_surface::pickSurfaceModel(viewport.Width*(.5f+dx*.018f),
                                                           viewport.Height*(.5f+dy*.025f));
                if(hit)nativeVisible=std::any_of(herd->mHerd.begin(),herd->mHerd.end(),
                    [hit](const auto& animal){return animal && !animal->mbDead && animal->GetModel()==hit;});
            }
        }
    }
    bool branchVisible=false;
    if(world && world->playerHerd && viewer && galaxy_surface::cameraActive()){
        const auto viewport=viewer->GetViewport();
        for(int y=2;y<=8 && !branchVisible;++y)for(int x=2;x<=10 && !branchVisible;++x){
            const auto picked=galaxy_surface::pick(viewport.Width*x/16.f,viewport.Height*y/10.f);
            branchVisible=picked && !picked->cell && picked->branch==*world->playerHerd;
        }
    }
    static const Terrain::cTerrainMapSet* coverageMap=nullptr;
    static float lastTide=0.f,coverage=-1.f;
    auto* current=borrowedSurface?activeTerrain():nullptr;
    const auto* map=current?current->GetTerrainMapSet():nullptr;
    if(!map || !map->mMaps[int(Terrain::TerrainMapIndex::HeightMap)]){coverageMap=nullptr;coverage=-1.f;}
    else if(map!=coverageMap || map->GetWaterHeight()!=lastTide){
        coverageMap=map;
        lastTide=map->GetWaterHeight();
        unsigned wet=0;
        for(unsigned i=0;i<1024;++i){
            const float z=(float(i)+.5f)/512.f-1.f;
            const float r=std::sqrt(1.f-z*z),angle=float(i)*2.39996323f+.73f;
            if(map->GetHeight({r*std::cos(angle),r*std::sin(angle),z})<lastTide)++wet;
        }
        coverage=float(wet)/1024.f;
    }
    row<<selected.value_or(0)<<' '<<view.playing<<' '<<view.microscope<<' '
       <<view.enabled[size_t(UniverseAction::SowCell)]<<' '<<view.terraforming<<' '
       <<(world?world->population.count:0)<<' '<<(world?int(world->lineage.stage):-1)<<' '
       <<(world?world->climate.temperature:0.f)<<' '<<(world?world->climate.atmosphere:0.f)<<' '
       <<(world?world->water:0.f)<<' '<<(world?availableFlora(*world):0)<<' '
       <<(shown?int(*shown):-1)<<' '<<galaxy_surface::cameraActive()<<' '
       <<(world && world->playerHerd?int(*world->playerHerd):-1)<<' '<<nestMembers<<' '<<nativeVisible<<' '<<coverage<<' '<<branchVisible;
    const auto surfaceRequest=directory/"lineage-surface.request";
    const auto* surface=!editor && std::filesystem::exists(surfaceRequest) &&
        Simulator::GetCurrentContext()==SpaceContext::Planet?
        Simulator::GetActivePlanetRecord():nullptr;
    const bool snapshot=surface && selected==surface->mKey.internalValue;
    if(snapshot || previous!=row.str()){
        previous=row.str();
        std::ofstream output(directory/"lineage-state.tsv",std::ios::app);
        output<<previous<<'\n';
        output.close();
        if(snapshot && output)std::filesystem::remove(surfaceRequest);
    }
}
#endif
bool stageActive(){return separate;}
std::filesystem::path campaignFile(uint32_t home){
    return campaignFolder/("galaxy-stage-"+std::to_string(home)+".sav");
}
bool hasCampaign(uint32_t home){
    std::error_code error;
    return !campaignFolder.empty() && std::filesystem::is_regular_file(campaignFile(home),error);
}
bool beginStage(bool onSurface){
    const auto expected=onSurface?SpaceContext::Planet:SpaceContext::SolarSystem;
    const auto context=Simulator::GetCurrentContext();
    if(folder.empty() || !Simulator::GetPlayerHomePlanet())return false;
    if(context!=expected && (onSurface || context!=SpaceContext::Galaxy))return false;
    if(onSurface && !Simulator::GetActivePlanetRecord())return false;
    separate=open=true;
    openingUniverse=true;
    borrowedSurface=onSurface;
    surfaceReadySince=GetTickCount64();
    game_window::setStageActive(true);
    trace("atlas-stage-started");
    if(borrowedSurface)trace("atlas-stock-surface-open");
    return true;
}
void exit(){
    if(wildlifeDirty && !saveBlocked)save();
    galaxy_wildlife_view::clear();
    updateSettlementVisibility(true);
    if(historyReady || historyDeadline)closeHistory();
    closePlanetInventory();
    stopSurfaceFlight();
    stopPlanetOverview();
    stopWildlife();
    stopPopulationView();
    restoreOrbitCamera();
    stopStarView();
    releasePresentation();
    galaxy_universe::release();
    mapViewport={};
    restoreLandingSpecies();
    if(separate)game_window::setStageActive(false);
    visible=open=playing=separate=leaving=false;
    openingUniverse=false;
    overlay=season_view::UniverseOverlay::None;
    viewingColony=false;
    borrowedSurface=resumedSurface=false;
    resumePlanet.reset();
    resumePlanetDeadline=nextResumeNavigation=0;
    leaveAfterLift=false;
    landingTarget.reset();
    landingDeadline=landingSurfaceSince=0;
    liftDeadline=nextLift=orbitSince=0;
    staffPlanet.reset();
    staffAfterLanding.reset();
    requestedWildlife.reset();
    wildlifeDirty=false;
    nextWildlifeSetup=0;
    galaxy_native_herds::reset();
    pendingNativeAppearance.reset();
    staffStarted=0;
    observedPlanet.reset();
    observedBranch.reset();
    observedResident.reset();
    busterConfirmation.reset();
    busterAfterLift.reset();
    settlementAfterLift.reset();
    attemptedSettlementRefresh.reset();
    cityProfileRetry.reset();
    orbitalBlast.reset();
    planetDraft.reset();
    attachedSystem.reset();
    appliedPlanetDesign.reset();
    nearbyStars.clear();starIndex=0;
    editor.reset();campaign.reset();selected.reset();
    species={};traits={};notice.clear();lastNotice.clear();noticeExpires=0;regionalNotice.clear();planetOnlyNotice.clear();saveFile.clear();
    worldsByPlanetId.clear();diplomacyCursor.reset();surveyedSystems.clear();contacts.clear();worlds.clear();view={};
    surveys.clear();queuedSystems.clear();systemPositions.clear();
    galaxies.clear();activeGalaxy=0;universeOpen=terraforming=false;universeSelection=0;
    universeCamera=galaxy_universe::Camera{galaxy_stage::universeTravel};starChart.clear();
    sectorCounts.clear();galaxyRoots.clear();galaxyRootsReady=false;
    previousContext=SpaceContext::None;
    cancelPointer();
}
void update(const bool* down,const bool* pressed,float dt,uint32_t mode,bool otherStage){
    if(mode!=kGameSpace)checkedHome.reset();
    if(otherStage){visible=false;return;}
    if(!separate){
        if(mode!=kGameSpace || campaignFolder.empty())return;
        const auto* home=Simulator::GetPlayerHomePlanet();
        const auto context=Simulator::GetCurrentContext();
        if(!home || context==SpaceContext::None || checkedHome==home->mKey.internalValue)return;
        checkedHome=home->mKey.internalValue;
        if(!hasCampaign(*checkedHome))return;
        separate=open=true;
        resumedSurface=Simulator::GetCurrentContext()==SpaceContext::Planet && Simulator::GetActivePlanetRecord();
        borrowedSurface=resumedSurface;
        openingUniverse=!resumedSurface;
        if(resumedSurface)surfaceReadySince=GetTickCount64();
        game_window::setStageActive(true);
        trace(resumedSurface?"atlas-stage-resumed-on-surface":"atlas-stage-resumed");
    }
    if(leaving){
        if(mode!=kGameSpace){exit();return;}
        if(native_solar::universeQuitPending())return;
        leaving=false;
        overlay=season_view::UniverseOverlay::None;
        notice=galaxy_stage::interruptedExitMessage(saveBlocked);
        trace("atlas-stage-exit-interrupted");
    }
    if(updateEditor(mode,pressed[VK_ESCAPE]))return;
    if(mode!=kGameSpace){if(campaign)exit();return;}
    const bool handlingHistory=historyReady || historyDeadline;
    if(handlingHistory){
        visible=false;
        constexpr int layer=int(Graphics::LayerIndices::UI);
        if(hudLease && !Renderer.Layer(layer))Renderer.RegisterLayer(hudLease.get(),layer,hudFlags);
        if(native_menu::acknowledgeStockSave()){
            pointerAction=UniverseAction::None;
            historyClosePressed=false;
            trace("atlas-history-save-acknowledged");
            return;
        }
        if(historyUsesNativeInput()){
            pointerAction=UniverseAction::None;
            historyClosePressed=false;
            return;
        }
        if(pressed[VK_ESCAPE] || (historyReady && pointerAction==UniverseAction::Toggle)){
            pointerAction=UniverseAction::None;
            closeHistory();
            overlay=season_view::UniverseOverlay::Menu;
        }else if(native_menu::decorateHistory()){
            if(!historyReady)trace("atlas-native-history-open");
            historyReady=true;
            historyDeadline=0;
            return;
        }else if(historyReady || GetTickCount64()>=historyDeadline){
            const bool failed=!historyReady;
            closeHistory();
            if(failed)notice=L"Штатная история не открылась. Повторите позже.";
            else overlay=season_view::UniverseOverlay::Menu;
        }else return;
    }
    // A hidden save confirmation pauses Spore's planets and effects while the simulation keeps running.
    if(auto* time=Simulator::cGameTimeManager::Get();time &&
       time->GetPauseCount(Simulator::TimeManagerPause::ModalDialog)>0){
        static ULONGLONG nextCheck=0;
        const auto now=GetTickCount64();
        if(now>=nextCheck){
            nextCheck=now+250;
            if(native_menu::acknowledgeStockSave())trace("atlas-hidden-save-acknowledged");
        }
    }
    takePresentation();
    const auto* home=Simulator::GetPlayerHomePlanet();
    const auto context=Simulator::GetCurrentContext();
    if(folder.empty())return;
    if(home && campaign && campaign!=home->mKey.internalValue){exit();return;}
    updateLanding(context);
    updateSurfaceTools(home?context:SpaceContext::None);
    if(!home || context==SpaceContext::None)return;
    updateSettlementVisibility();
    const bool returningToOrbit=borrowedSurface && context==SpaceContext::SolarSystem;
    if(updateLift(context))return;
    const bool openingCampaign=!campaign;
    if(openingCampaign){
        campaign=home->mKey.internalValue;
        saveFile=campaignFile(*campaign);
        saveBlocked=!load();
        if(galaxies.empty()){
            auto* star=Simulator::GetActiveStarRecord();
            galaxies.push_back({star?star->mKey.internalValue:*campaign&0x00ffffff,
                star && !star->mName.empty()?wide(star->mName):L"Первая галактика"});
            for(auto& [id,world]:worldsByPlanetId)world.galaxy=galaxies.front().root;
        }
        activeGalaxy=galaxies.front().root;
        for(auto& galaxy:galaxies)
            galaxy.place=galaxy_stage::galaxyPlace(*campaign,galaxy.sector,sectorCounts[galaxy.sector]++);
        wchar_t resumeValue[16]{};
        const auto resumeLength=GetEnvironmentVariableW(L"SPORE_ATLAS_RESUME_PLANET",resumeValue,std::size(resumeValue));
        if(!saveBlocked && resumeLength && resumeLength<std::size(resumeValue) &&
           std::all_of(resumeValue,resumeValue+resumeLength,[](wchar_t c){return c>=L'0' && c<=L'9';})){
            wchar_t* end=nullptr;
            const auto target=std::wcstoull(resumeValue,&end,10);
            if(target<=UINT32_MAX){
                const auto world=worldsByPlanetId.find(static_cast<uint32_t>(target));
                if(world!=worldsByPlanetId.end() && !world->second.destroyed){
                    resumePlanet=world->first;
                    activeGalaxy=world->second.galaxy;
                    resumePlanetDeadline=GetTickCount64()+20000;
                }
            }
        }
        if(!resumePlanet)streamGalaxies();
        playing=!saveBlocked && !resumePlanet;
        elapsed=0.f;
        trace(saveBlocked?"atlas-load-failed":"atlas-available");
    }
    visible=true;
    game_window::setStageActive(true);
    const auto input=game_window::takePointerInput();
    if(borrowedSurface && context==SpaceContext::Planet){
        if(surfaceFlight)updateSurfaceFlight(input,down,dt);
        else updateWildlife(input,dt);
    }
    restoreCreatedPlanets(context);
    findWorlds(context);
    if(resumePlanet){
        const auto now=GetTickCount64();
        const auto planet=*resumePlanet;
        const auto* star=Simulator::GetActiveStarRecord();
        if(now>=resumePlanetDeadline){
            resumePlanet.reset();
            notice=L"Не удалось вернуться к сохранённой планете.";
            trace("atlas-resume-planet-timeout");
        }else if(context==SpaceContext::Planet && borrowedSurface && selected==planet){
            openingUniverse=universeOpen=false;
            resumePlanet.reset();
            trace("atlas-resume-planet-already-open");
        }else if(now>=nextResumeNavigation){
            nextResumeNavigation=now+400;
            if(context==SpaceContext::SolarSystem && star && star->mKey.internalValue==systemID(planet)){
                openingUniverse=universeOpen=false;
                selected=planet;
                navigate(true);
                if(viewingColony || landingTarget==planet){
                    resumePlanet.reset();
                    trace("atlas-resume-planet-requested");
                }
            }else if(context==SpaceContext::Galaxy){
                if(auto* target=starById(systemID(planet)))native_solar::universeSystem(target);
            }else if(context==SpaceContext::SolarSystem){
                native_solar::universeMap();
            }else if(context==SpaceContext::Planet && borrowedSurface && !liftDeadline){
                navigate(false);
            }
        }
        if(resumePlanet || landingTarget)return;
    }
    if(context==SpaceContext::Planet && borrowedSurface && GetTickCount64()-surfaceReadySince>=1200){
        auto* record=Simulator::GetActivePlanetRecord();
        if(record && appliedPlanetDesign!=record->mKey.internalValue){
            const auto world=worldsByPlanetId.find(record->mKey.internalValue);
            if(world!=worldsByPlanetId.end() && world->second.design &&
               galaxy_planet_native::applyTerrain(*record,*world->second.design)){
                appliedPlanetDesign=record->mKey.internalValue;
                trace("atlas-created-planet-terrain");
            }
        }
    }else appliedPlanetDesign.reset();
    if(staffAfterLanding && borrowedSurface && context==SpaceContext::Planet){
        const auto* record=Simulator::GetActivePlanetRecord();
        const auto sinceLanding=GetTickCount64()-surfaceReadySince;
        if(liftDeadline || !record || selected!=staffAfterLanding ||
           record->mKey.internalValue!=*staffAfterLanding){
            staffAfterLanding.reset();
            trace("atlas-staff-landing-cancelled");
        }else if(sinceLanding>=surfaceSettleMs && overlay==season_view::UniverseOverlay::None){
            const auto* world=selectedWorld();
            if(!world || !world->design || appliedPlanetDesign==staffAfterLanding)startStaffOnSurface();
            else if(sinceLanding>=surfaceSettleMs+landingTimeoutMs){
                staffAfterLanding.reset();
                notice=L"Посох Жизни отменён. Поверхность не загрузилась.";
                trace("atlas-staff-landing-unready");
            }
        }
    }
    if(planetDraft){
        const bool escapeCancels=pressed[VK_ESCAPE] && !planetDraft->naming;
        updatePlanetDraft(input,pressed[VK_RETURN] || pressed[VK_ESCAPE]);
        const auto action=escapeCancels?UniverseAction::Toggle:pointerAction;
        pointerAction=UniverseAction::None;
        perform(action);
        refresh(context);
        return;
    }
    if(context==SpaceContext::SolarSystem || borrowedSurface)discoverResidents();
    if(borrowedSurface && context==SpaceContext::Planet && !surfaceToolPending() &&
       GetTickCount64()-surfaceReadySince>=1200){
        updatePopulationView(input,dt);
        if(auto* record=Simulator::GetActivePlanetRecord();record && !liftDeadline)
            presentManagedWildlife(*record,dt);
        galaxy_wildlife_view::updateCamera(input.deltaX,input.deltaY,input.wheel);
    }
    const bool overviewOpened=borrowedSurface && context==SpaceContext::Planet && !openingUniverse &&
        GetTickCount64()-surfaceReadySince>=surfaceSettleMs && updatePlanetOverview(input);
    updateColonyOrbiter(dt);
    if(requestedWildlife && borrowedSurface && context==SpaceContext::Planet && !liftDeadline &&
       GetTickCount64()-surfaceReadySince>=surfaceSettleMs){
        if(focusSurfaceSpecies(*requestedWildlife))trace("atlas-requested-wildlife-focused");
        else notice=L"Модель этого вида пока недоступна на поверхности.";
        requestedWildlife.reset();
    }
    if(openingUniverse){
        if(context==SpaceContext::Planet && !borrowedSurface){
            borrowedSurface=true;
            surfaceReadySince=GetTickCount64();
            navigate(false);
        }else if(context==SpaceContext::Galaxy || (context==SpaceContext::SolarSystem && native_solar::universeMap())){
            if(collectStars())queueRegionalSurvey();
            universeOpen=true;
            openingUniverse=false;
            universeSelection=0;
            refresh(SpaceContext::Galaxy);
            trace("atlas-universe-open");
        }
        return;
    }
    if(!viewingColony && !landingTarget && context==SpaceContext::SolarSystem){
        if(clickedPlanet){
            selected=clickedPlanet;
            notice.clear();
            trace("atlas-world-selected");
        }
        orbitYaw-=input.deltaX*.005f;
        orbitPitch=std::clamp(orbitPitch+input.deltaY*.004f,-1.25f,1.25f);
        orbitZoom=std::clamp(orbitZoom*std::pow(.86f,input.wheel),.42f,3.5f);
        if(!borrowedSurface && !setOrbitCamera() && returningToOrbit){
            if(notice.empty())notice=L"Камера орбиты недоступна. Оставлена текущая камера.";
            trace("atlas-orbit-camera-unavailable");
        }
    }
    bool zoomNavigation=false,zoomOutToUniverse=false;
    if(context!=SpaceContext::Galaxy || universeOpen)stopStarView();
    if(context==SpaceContext::Galaxy && !viewingColony){
        auto& camera=universeCamera;
        const float clientW=float(input.clientWidth),clientH=float(input.clientHeight);
        const auto frame=view.map?mapViewport:season_view::MapViewport{};
        const auto dimensions=frame.fromClient({clientW,clientH},clientW,clientH);
        const float height=std::max(1.f,dimensions.y),width=dimensions.x;
        const auto delta=frame.fromClient({input.deltaX,input.deltaY},clientW,clientH);
        if(universeOpen){
            camera.move(delta.x/height+.52f*dt*(int(down['A'])-int(down['D'])),
                delta.y/height+.52f*dt*(int(down['W'])-int(down['S'])));
        }else if(!ensureStarView()){
            cancelPointer();
            refresh(context);
            return;
        }else if(overlay==season_view::UniverseOverlay::None){
            starView.yaw+=delta.x*3.f/height+dt*(int(down['D'])-int(down['A']));
            starView.pitch=std::clamp(starView.pitch+delta.y*3.f/height+
                dt*(int(down['W'])-int(down['S'])),-1.52f,1.52f);
        }
        if(universeOpen && clickedGalaxy && *clickedGalaxy<galaxies.size()){
            universeSelection=*clickedGalaxy;
            notice.clear();
            trace("atlas-galaxy-selected");
        }else if(!universeOpen && clickedStar && *clickedStar<nearbyStars.size()){
            starView.zoomUntil=0;
            starIndex=*clickedStar;
            notice.clear();
            trace("atlas-star-selected");
        }
        const auto point=frame.fromClient({input.wheelPosition.x,input.wheelPosition.y},clientW,clientH);
        if(input.wheel!=0.f && frame.ready(clientW,clientH) &&
           season_view::universeHit(layout(width,height),point,view)==UniverseAction::None){
            if(universeOpen){
                const auto hit=galaxy_universe::pick(camera,point.x,point.y,width,height,galaxies);
                camera.zoomAt((point.x-width*.36f)/height,(point.y-height*.5f)/height,std::pow(1.26f,input.wheel));
                if(hit && input.wheel>0.f){
                    universeSelection=*hit;
                    zoomNavigation=camera.zoom>=2.35f;
                }
            }else if(overlay==season_view::UniverseOverlay::None){
                const auto hit=galaxy_stage::pickStar(point.x,point.y,width,height,starChart);
                // Keep one target throughout a wheel gesture, even as stars move under the pointer.
                const auto now=GetTickCount64();
                const bool continuing=now<starView.zoomUntil &&
                    std::hypot(point.x-starView.zoomPoint.x,point.y-starView.zoomPoint.y)<8.f;
                if(input.wheel>0.f && (continuing || hit)){
                    if(!continuing && hit){
                        starIndex=*hit;
                        starView.focus=nearbyStars[starIndex]->mPosition;
                        starView.zoomPoint={point.x,point.y};
                    }
                    starView.zoomUntil=now+300;
                    zoomNavigation=starView.distance<=.32f;
                }else starView.zoomUntil=0;
                constexpr float farLimit=2200.f;
                zoomOutToUniverse=input.wheel<0.f && starView.distance>=farLimit;
                starView.distance=std::clamp(starView.distance*std::pow(.75f,input.wheel),.3f,farLimit);
            }
        }
        if(universeOpen && overlay==season_view::UniverseOverlay::None)streamGalaxies();
    }
    clickedGalaxy.reset();clickedStar.reset();
    clickedPlanet.reset();
    if(viewingColony){
        if(const auto* colony=selectedWorld()){
            galaxy_surface::setCellPopulation(colony->ecosystem,colony->oceanFood);
            const bool running=playing && !leaveAfterLift && overlay==season_view::UniverseOverlay::None;
            galaxy_surface::update(running?dt:0.f,input.deltaX,input.deltaY,input.wheel,colony->population.count);
        }
    }
    refresh(viewingColony?SpaceContext::Planet:context);
    if(clickedNative){
        const auto subject=clickedNative;
        clickedNative.reset();
        if(overlay==season_view::UniverseOverlay::None && borrowedSurface && !terraforming && !liftDeadline &&
           !surfaceToolPending() && nativeCreature(*subject)){
            observedPlanet=selected;
            observedBranch.reset();
            observedResident=subject;
            notice=L"Житель выбран. «Редактировать» откроет его в редакторе.";
            refresh(context);
        }
    }
    if(clickedSubject){
        const auto subject=clickedSubject;
        clickedSubject.reset();
        if(overlay==season_view::UniverseOverlay::None && (viewingColony || populationView) && !surfaceToolPending()){
            observedPlanet=selected;
            observedResident.reset();
            observedBranch=subject->branch;
            if(selected){
                const auto it=worldsByPlanetId.find(*selected);
                if(it!=worldsByPlanetId.end())it->second.oceanEvent.clear();
            }
            notice=L"Особь выбрана. «Редактировать» откроет её в редакторе.";
            refresh(SpaceContext::Planet);
        }
    }
    auto action=pointerAction;
    if(context==SpaceContext::Galaxy && (zoomNavigation || pressed[VK_RETURN]))action=UniverseAction::Scale;
    if(zoomOutToUniverse)action=UniverseAction::Observe;
    if(overlay!=season_view::UniverseOverlay::None)action=pointerAction;
    if(pressed[VK_ESCAPE] && !handlingHistory){
        using galaxy_stage::EscapeAction;
        const auto escape=galaxy_stage::escapeAction(landingTarget || liftDeadline || surfaceToolPending(),
            overlay!=season_view::UniverseOverlay::None,universeOpen);
        switch(escape){
        case EscapeAction::OpenMenu:case EscapeAction::CloseMenu:action=UniverseAction::Toggle;break;
        case EscapeAction::Back:action=previousContext==SpaceContext::Galaxy?
            UniverseAction::Observe:UniverseAction::Scale;break;
        case EscapeAction::None:action=UniverseAction::None;break;
        }
    }
    if(galaxy_stage::readyToWrite(saveStarted,GetTickCount64(),action==UniverseAction::Toggle,
                                  landingTarget || leaveAfterLift || liftDeadline || surfaceToolPending())){
        if(overlay==season_view::UniverseOverlay::Saving)action=UniverseAction::SaveCampaign;
        if(overlay==season_view::UniverseOverlay::SavingExit)action=UniverseAction::LeaveStage;
    }
    if(landingTarget || leaveAfterLift)action=UniverseAction::None;
    pointerAction=UniverseAction::None;
    perform(action);
    if(editor || leaving){visible=false;return;}
    if(playing && !leaveAfterLift && overlay==season_view::UniverseOverlay::None && !surfaceToolPending()){
        elapsed+=dt;
        if(evolution::simulationDue(playing,elapsed)){
            elapsed-=evolution::generationSeconds;
            advance();
            if(editor)return;
            updateSettlementVisibility();
        }
    }
    const bool settlementRefresh=action==UniverseAction::None && refreshNativeSettlement();
    if(action!=UniverseAction::None || playing || overviewOpened || settlementRefresh || handlingHistory || view.overlay!=overlay)
        refresh(viewingColony?SpaceContext::Planet:Simulator::GetCurrentContext());
}
void drawSettlementShipment(IDirect3DDevice9* device,App::cViewer& viewer,const World& world){
    const auto& shipment=world.society.shipment;
    if(shipment.cargo==society::Cargo::None)return;
    auto* terrain=activeTerrain();
    const auto* map=terrain?terrain->GetTerrainMapSet():nullptr;
    if(!map || !std::isfinite(map->mPlanetRadius) || map->mPlanetRadius<=1.f)return;
    std::array<std::pair<uint32_t,Math::Vector3>,2> sites{};
    const auto collect=[&](const auto& residents){
        for(const auto& resident:residents){
            if(!resident || !resident->mID)continue;
            const auto position=resident->GetPosition();
            const auto radius=position.Length();
            if(!std::isfinite(radius) || radius<10.f)continue;
            if(!sites[0].first || resident->mID<sites[0].first){
                sites[1]=sites[0];
                sites[0]={resident->mID,position/radius};
            }else if(resident->mID!=sites[0].first && (!sites[1].first || resident->mID<sites[1].first))
                sites[1]={resident->mID,position/radius};
        }
    };
    if(world.lineage.stage>=evolution::Stage::Civilization)
        collect(Simulator::GetData<Simulator::cCity>().data);
    else collect(Simulator::GetData<Simulator::cTribe>().data);
    if(!sites[0].first)return;
    if(!sites[1].first){
        const auto up=sites[0].second;
        const auto east=up.Cross(std::abs(up.z)>.85f?Math::Vector3{0,1,0}:Math::Vector3{0,0,1}).Normalized();
        const auto north=up.Cross(east);
        const auto step=std::clamp(48.f/map->mPlanetRadius,.01f,.22f);
        sites[1].second=(up+east*step).Normalized();
        for(const auto& tangent:{east,north,east*-1.f,north*-1.f}){
            const auto candidate=(up+tangent*step).Normalized();
            if(map->GetHeight(candidate)>map->GetWaterHeight()+.5f){
                sites[1].second=candidate;
                break;
            }
        }
    }
    const auto t=std::clamp(elapsed/evolution::generationSeconds,0.f,1.f);
    const auto path=sites[shipment.from].second*(1.f-t)+sites[1-shipment.from].second*t;
    if(path.Dot(path)<=.001f)return;
    const auto up=path.Normalized();
    const auto height=std::max(map->GetHeight(up),map->GetWaterHeight());
    if(!std::isfinite(height) || height<=1.f)return;
    const auto marker=up*(height+3.f);
    terrain3d::drawSolarSignal(device,viewer,{marker.x,marker.y,marker.z},2.8f,elapsed,
        shipment.cargo==society::Cargo::Materials?terrain3d::SolarSignal::Cruise:terrain3d::SolarSignal::Sail);
}
void draw(IDirect3DDevice9* device,App::cViewer* viewer){
    auto size=game_window::clientSize();
    if(landingTarget){
        const auto world=worldsByPlanetId.find(*landingTarget);
        season_view::drawSolarHud(device,layout(size.x,size.y),
            world==worldsByPlanetId.end()?L"Спуск на поверхность":world->second.name.c_str(),
            L"Готовим обзор планеты…",L"",false,-1,true,season_view::SolarShot::UniverseTransition);
        return;
    }
    if(leaving || openingUniverse){
        season_view::drawSolarHud(device,layout(size.x,size.y),leaving?L"Выход в главное меню":L"Вселенная",
            leaving?(saveBlocked?L"Выходим без записи…":L"Вселенная сохранена. Выходим…"):L"Открываем обзор Вселенной…",L"",false,-1,true,
            season_view::SolarShot::UniverseTransition);
        return;
    }
    if(!visible)return;
    auto cursor=game_window::pointer();
    if(view.map){
        D3DVIEWPORT9 viewport{};
        if(!device || FAILED(device->GetViewport(&viewport)) || !viewport.Width || !viewport.Height){
            mapViewport={};
            cancelPointer();
            return;
        }
        mapViewport={float(viewport.Width),float(viewport.Height)};
        const auto point=mapViewport.fromClient({cursor.x,cursor.y},size.x,size.y);
        cursor={point.x,point.y};
        size={mapViewport.width,mapViewport.height};
    }else mapViewport={};
    view.hovered=season_view::universeHit(layout(size.x,size.y),{cursor.x,cursor.y},view,season_view::PointerQuery::Hover);
    view.pressed=pointerHeld;
    std::optional<unsigned> hoveredObject;
    const auto origin=campaign && !galaxies.empty() && activeGalaxy==galaxies.front().root
        ?std::optional<uint32_t>(systemID(*campaign)):std::nullopt;
    if(!universeOpen && previousContext==SpaceContext::Galaxy){
        projectStars(viewer,size.x,size.y,origin);
#ifdef SPORE_CORE_PLAYTEST
        static const bool record=std::filesystem::exists(folder/"chart-test.flag");
        if(record && starIndex<starChart.size()){
            std::ofstream log(folder/"chart-test.tsv",std::ios::app);
            const auto& target=starChart[starIndex];
            log<<GetTickCount64()<<'\t'<<target.id<<'\t'<<starIndex<<'\t'<<starView.focus.x<<'\t'<<starView.focus.y
               <<'\t'<<starView.focus.z<<'\t'<<starView.yaw<<'\t'<<starView.pitch<<'\t'<<starView.distance
               <<'\t'<<target.point.x<<'\t'<<target.point.y<<'\t'<<starChart.size()<<'\n';
        }
#endif
    }
    view.chosen={};
    view.preview={};
    if(view.map && view.open && view.overlay==season_view::UniverseOverlay::None){
        const bool overMap=view.hovered==UniverseAction::None && cursor.x>=0 && cursor.y>=0;
        const auto marker=[](galaxy_stage::MapPoint point,const std::wstring& name){
            return season_view::UniverseView::MapMarker{{point.x,point.y},name};
        };
        if(universeOpen){
            const auto at=[&](size_t i){
                return marker(galaxy_universe::project(universeCamera,galaxies[i],size.x,size.y),galaxies[i].name);
            };
            if(universeSelection<galaxies.size())view.chosen=at(universeSelection);
            if(overMap){
                const auto hit=galaxy_universe::pick(universeCamera,cursor.x,cursor.y,size.x,size.y,galaxies);
                if(hit && *hit!=universeSelection){hoveredObject=hit;view.preview=at(*hit);}
            }
        }else{
            const auto at=[&](size_t i){
                auto name=wide(nearbyStars[i]->mName);
                if(starChart[i].id==origin)name+=L" · Родина капитана";
                return marker(starChart[i].point,name);
            };
            if(starIndex<starChart.size() && starChart[starIndex].depth)view.chosen=at(starIndex);
            if(overMap){
                const auto hit=galaxy_stage::pickStar(cursor.x,cursor.y,size.x,size.y,starChart);
                if(hit && *hit!=starIndex && *hit<nearbyStars.size()){hoveredObject=hit;view.preview=at(*hit);}
            }
        }
    }
    if(universeOpen){
        galaxy_universe::draw(device,universeCamera,galaxies,unsigned(universeSelection),hoveredObject);
    }else if(previousContext==SpaceContext::Galaxy){
        std::optional<galaxy_universe::Contact> signal;
        const auto find=[](uint32_t id){
            return std::find_if(nearbyStars.begin(),nearbyStars.end(),[&](const auto& star){
                return star->mKey.internalValue==systemID(id);
            });
        };
        if(const auto link=regionalContact(activeGalaxy)){
            const auto from=find(link->first),to=find(link->second);
            if(from!=nearbyStars.end() && to!=nearbyStars.end())
                signal.emplace(unsigned(from-nearbyStars.begin()),unsigned(to-nearbyStars.begin()));
        }
        std::vector<galaxy_universe::Expedition> flights;
        for(const auto& [id,world]:worldsByPlanetId){
            if(!world.flight || world.galaxy!=activeGalaxy)continue;
            const auto from=find(id),to=find(world.flight->destination);
            if(from!=nearbyStars.end() && to!=nearbyStars.end())
                flights.push_back({unsigned(from-nearbyStars.begin()),unsigned(to-nearbyStars.begin()),
                    expedition::progress(*world.flight,elapsed/evolution::generationSeconds)});
        }
        galaxy_universe::drawStars(device,starChart,unsigned(starIndex),signal,flights,hoveredObject);
    }
    if(planetDraft){
        const auto& draft=*planetDraft;
        galaxy_planet_preview::draw(device,int(size.x),int(size.y),draft.design,
            draft.yaw,draft.pitch,draft.zoom,draft.cursor,draft.radius,draft.heights?&*draft.heights:nullptr);
        season_view::drawUniverse(device,layout(size.x,size.y),view);
        return;
    }
    galaxy_wildlife_view::draw(device,viewer);
#ifdef SPORE_CORE_PLAYTEST
    const auto request=folder/"lineage-layer.request";
    const bool compare=populationView && galaxy_surface::cameraActive() &&
        std::filesystem::exists(request) && game_window::captureTestLayer(device,folder/"lineage-before.bmp");
#endif
    const bool drewPopulation=galaxy_surface::draw(device,viewer);
#ifdef SPORE_CORE_PLAYTEST
    if(compare && drewPopulation && game_window::captureTestLayer(device,folder/"lineage-after.bmp"))
        std::filesystem::remove(request);
#endif
    if(drewPopulation && !reportedCreatureFrame){
        reportedCreatureFrame=true;
        trace("atlas-colony-rendered");
    }
    if(viewer && borrowedSurface && previousContext==SpaceContext::Planet && !liftDeadline)
        if(const auto* world=selectedWorld())drawSettlementShipment(device,*viewer,*world);
    if(view.staffPending && viewer)
        if(auto* terrain=activeTerrain())
            if(const auto* map=terrain->GetTerrainMapSet();map && std::isfinite(map->mPlanetRadius) && map->mPlanetRadius>1.f)
                terrain3d::drawSolarSignal(device,*viewer,{0.f,0.f,0.f},map->mPlanetRadius*1.08f,
                    float(GetTickCount64()-staffStarted)*.001f,terrain3d::SolarSignal::Wind);
    if(open && orbitalBlast && viewer && previousContext==SpaceContext::SolarSystem){
        const auto* system=Simulator::GetActiveStarRecord();
        const float seconds=float(GetTickCount64()-orbitalBlast->start)*.001f;
        if(system && system->mKey.internalValue==orbitalBlast->system && seconds<2.f)
            terrain3d::drawSolarSignal(device,*viewer,orbitalBlast->center,orbitalBlast->radius,
                seconds,terrain3d::SolarSignal::Blast);
    }
    if(open && selected && viewer && previousContext==SpaceContext::SolarSystem){
        auto* star=Simulator::GetActiveStar();
        if(star && star->mpSolarSystem){
            for(const auto& planet:star->mpSolarSystem->mPlanets){
                if(!planet || !planet->mpPlanetRecord || !planet->mpVisiblePlanet ||
                   selected!=planet->mpPlanetRecord->mKey.internalValue)continue;
                const auto p=planet->GetPosition();
                const auto* world=selectedWorld();
                const auto signal=world && world->population.count?terrain3d::SolarSignal::Sail:terrain3d::SolarSignal::Beacon;
                const float radius=planet->mpSolarHitSphere?planet->mpSolarHitSphere->mRadius:planet->mPlanetScale;
                terrain3d::drawSolarSignal(device,*viewer,{p.x,p.y,p.z},std::max(.05f,radius)*1.3f,
                    float(GetTickCount64()%100000)*.001f,signal);
                break;
            }
        }
    }
    if(!season_view::drawUniverse(device,layout(size.x,size.y),view) && view.map){
        mapViewport={};
        cancelPointer();
    }
#ifdef SPORE_CORE_PLAYTEST
    const auto hudRequest=folder/"lineage-hud.request";
    if(const auto* world=selectedWorld();world && selected && view.title==world->name &&
       view.outcome.find(stageName(world->lineage.stage))==0 && std::filesystem::exists(hudRequest)){
        uint32_t planet=0;
        unsigned stage=0;
        if((std::ifstream(hudRequest)>>planet>>stage) && *selected==planet &&
           stage==unsigned(world->lineage.stage) && game_window::captureTestLayer(device,folder/"lineage-hud.bmp")){
            std::filesystem::remove(hudRequest);
        }
    }
#endif
}
bool historyUsesNativeInput(){
    return (historyReady || historyDeadline) && native_menu::stockDialogOpen();
}
static bool chartPress=false,chartDragged=false;
static float chartX=0,chartY=0;
bool chartActive(){
    return visible && !universeOpen && previousContext==SpaceContext::Galaxy &&
        overlay==season_view::UniverseOverlay::None && view.map;
}
void dragChart(float x,float y,int width,int height){
    if(!chartPress || !chartActive() || !mapPointer(x,y,width,height))return;
    if(!chartDragged && std::hypot(x-chartX,y-chartY)<5.f)return;
    chartDragged=true;
    starView.zoomUntil=0;
    starView.yaw+=(x-chartX)*3.f/height;
    starView.pitch=std::clamp(starView.pitch+(y-chartY)*3.f/height,-1.52f,1.52f);
    chartX=x;chartY=y;
}
bool pointerDown(float x,float y,int width,int height){
    if(landingTarget)return true;
    if(historyReady || historyDeadline){
        historyClosePressed=historyReady && native_menu::historyCloseHit(x,y);
        return true;
    }
    if(!visible)return false;
    if(!mapPointer(x,y,width,height))return true;
    pointerHeld=season_view::universeHit(layout(float(width),float(height)),{x,y},view);
    if(planetDraft)return pointerHeld!=UniverseAction::None;
    if(pointerHeld==UniverseAction::None){
        if(viewingColony || populationView){
            const auto* world=selectedWorld();
            if(world && world->lineage.fromCell && !saveBlocked)pickedSubject=galaxy_surface::pick(x,y);
            if(!pickedSubject && !viewingColony && !terraforming && !saveBlocked)pickedNative=pickNativeCreature(x,y);
        }else if(borrowedSurface){
            if(!terraforming && !saveBlocked)pickedNative=pickNativeCreature(x,y);
        }else if(universeOpen)pickedGalaxy=galaxy_universe::pick(universeCamera,x,y,float(width),float(height),galaxies);
        else if(previousContext==SpaceContext::Galaxy && overlay==season_view::UniverseOverlay::None){
            chartPress=true;chartDragged=false;chartX=x;chartY=y;
            pickedStar=galaxy_stage::pickStar(x,y,float(width),float(height),starChart);
            return true;
        }
        else pickedPlanet=pickPlanet(x,y);
    }
    return pointerHeld!=UniverseAction::None || pickedSubject || pickedNative || pickedPlanet || pickedGalaxy || pickedStar;
}
bool pointerUp(float x,float y,int width,int height){
    if(landingTarget)return true;
    if(historyReady || historyDeadline){
        if(historyClosePressed && native_menu::historyCloseHit(x,y))pointerAction=UniverseAction::Toggle;
        historyClosePressed=false;
        return true;
    }
    if(pickedSubject){
        const auto hit=galaxy_surface::pick(x,y);
        if(visible && hit && *hit==*pickedSubject)clickedSubject=hit;
        pickedSubject.reset();
        return true;
    }
    if(pickedNative){
        const auto hit=pickNativeCreature(x,y);
        if(visible && hit && *hit==*pickedNative)clickedNative=hit;
        pickedNative.reset();
        return true;
    }
    if(!mapPointer(x,y,width,height))return true;
    if(pickedGalaxy){
        if(visible && universeOpen && galaxy_universe::pick(universeCamera,x,y,float(width),float(height),galaxies)==pickedGalaxy)
            clickedGalaxy=pickedGalaxy;
        pickedGalaxy.reset();
        return true;
    }
    if(chartPress){
        chartPress=false;
        if(!chartDragged && pickedStar && chartActive() && std::hypot(x-chartX,y-chartY)<5.f &&
           season_view::universeHit(layout(float(width),float(height)),{x,y},view)==UniverseAction::None &&
           galaxy_stage::pickStar(x,y,float(width),float(height),starChart)==pickedStar)
            clickedStar=pickedStar;
        pickedStar.reset();
        return true;
    }
    if(pickedPlanet){
        if(visible && pickPlanet(x,y)==pickedPlanet)clickedPlanet=pickedPlanet;
        pickedPlanet.reset();
        return true;
    }
    if(pointerHeld==UniverseAction::None)return false;
    if(visible && season_view::universeHit(layout(float(width),float(height)),{x,y},view)==pointerHeld)
        // Both controls go back, but a press on one cannot be released on the other.
        pointerAction=pointerHeld==UniverseAction::MapMedallion?UniverseAction::Observe:pointerHeld;
    pointerHeld=UniverseAction::None;
    return true;
}
void textInput(wchar_t character){
    if(!planetDraft || !planetDraft->naming)return;
    auto& name=planetDraft->design.name;
    if(character==L'\b'){
        if(!name.empty())name.pop_back();
    }else if(character>=L' ' && character!=127 && (character<0xd800 || character>0xdfff) && name.size()<36)
        name.push_back(character);
}
void restoreFloraBuildInput(){
    if(!editor || !editsPlant(*editor))return;
    clearFloraBuildPreview(*editor);
    editor->previewAfterInput=GetTickCount64()+220;
}
void cancelPointer(){
    chartPress=false;
    historyClosePressed=false;
    pointerHeld=pointerAction=UniverseAction::None;
    clickedPlanet.reset();pickedPlanet.reset();
    clickedGalaxy.reset();pickedGalaxy.reset();
    clickedStar.reset();pickedStar.reset();
    clickedSubject.reset();pickedSubject.reset();
    clickedNative.reset();pickedNative.reset();
}
}
