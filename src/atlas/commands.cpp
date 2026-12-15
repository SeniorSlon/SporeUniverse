#include "camera.h"
#include "world.h"
#include "surface_tools.h"
#include "editor.h"
#include "generation.h"
#include "navigation.h"
#include "inventory.h"
#include "commands.h"
#include "persistence.h"

namespace native_galaxy::detail {
void startStaffOnSurface(){
    staffAfterLanding.reset();
    if(surfaceToolPending() || !selectedRecord() || selectedRecord()!=Simulator::GetActivePlanetRecord())return;
    auto* terrain=activeTerrain();
    const auto* map=terrain?terrain->GetTerrainMapSet():nullptr;
    if(!map || !(map->mPlanetRadius>1.f)){
        notice=L"Посох Жизни пока недоступен: поверхность загружается.";
        trace("atlas-staff-no-terrain");
        return;
    }
    stopSurfaceFlight();
    stopWildlife();
    stopPopulationView();
    staffPlanet=selected;
    staffStarted=GetTickCount64();
    notice.clear();
    cancelPointer();
    trace("atlas-staff-of-life-started");
}
bool editableObservedBranch(){
    const auto* world=selectedWorld();
    if(!observedBranch || !world || *observedBranch>=world->ecosystem.branches.size())return false;
    const auto& branch=world->ecosystem.branches[*observedBranch];
    return branch.count && (viewingColony?branch.stage==evolution::Stage::Cell:
        borrowedSurface && populationView && branch.stage!=evolution::Stage::Cell);
}
void perform(AtlasAction action){
    if(action==AtlasAction::None || action==AtlasAction::Panel)return;
    if(overlay==season_view::AtlasOverlay::PlanetEditor && planetDraft){
        editPlanetDraft(action);
        return;
    }
    if(overlay==season_view::AtlasOverlay::ConfirmBuster){
        const auto target=busterConfirmation;
        overlay=season_view::AtlasOverlay::None;
        busterConfirmation.reset();
        if(action!=AtlasAction::ConfirmBuster)return;
        const auto* record=selectedRecord();
        if(surfaceToolPending() || saveBlocked || liftDeadline || !target || selected!=target ||
           !record || !rocky(*record)){
            notice=L"Уничтожение отменено. Выбранная планета недоступна.";
            return;
        }
        if(borrowedSurface && record==Simulator::GetActivePlanetRecord() &&
           Simulator::GetCurrentContext()==SpaceContext::Planet){
            busterAfterLift=target;
            navigate(false);
        }else destroyOrbitalPlanet(*target);
        return;
    }
    if(overlay==season_view::AtlasOverlay::Summary){
        if(action==AtlasAction::Toggle)overlay=season_view::AtlasOverlay::None;
        return;
    }
    if(overlay==season_view::AtlasOverlay::PlanetInventory){
        handleInventoryAction(action);
        return;
    }
    if(surfaceToolPending())return;
    if(action==AtlasAction::PlanetInventory && view.enabled[size_t(action)]){
        if(auto* record=selectedRecord())openPlanetInventory(*record);
        return;
    }
    if(action==AtlasAction::Toggle){
        overlay=overlay==season_view::AtlasOverlay::None?season_view::AtlasOverlay::Menu:season_view::AtlasOverlay::None;
        trace(overlay==season_view::AtlasOverlay::Menu?"atlas-menu-open":"atlas-menu-closed");
        return;
    }
    if(action==AtlasAction::History){
        if(native_menu::openHistory()){
            historyDeadline=GetTickCount64()+1800;
            trace("atlas-history-requested");
        }else{
            overlay=season_view::AtlasOverlay::None;
            notice=L"Штатная история пока недоступна.";
            trace("atlas-history-unavailable");
        }
        return;
    }
    if(action==AtlasAction::LeaveStage){
        if(!saveBlocked && !save()){
            notice=L"Вселенную не удалось сохранить. Попробуйте выйти снова.";
            overlay=season_view::AtlasOverlay::None;
            trace("atlas-stage-exit-save-failed");
            return;
        }
        if(Simulator::GetCurrentContext()==SpaceContext::Planet && !saveBlocked){
            leaveAfterLift=true;
            overlay=season_view::AtlasOverlay::None;
            navigate(false);
            trace("atlas-stage-exit-lifting");
        }else startStageExit();
        return;
    }
    if(!open || !view.enabled[size_t(action)])return;
    switch(action){
    case AtlasAction::Summary:overlay=season_view::AtlasOverlay::Summary;return;
    case AtlasAction::Previous:case AtlasAction::Next:{
        if(universeOpen && !galaxies.empty()){
            const size_t step=action==AtlasAction::Next?1:galaxies.size()-1;
            universeSelection=(universeSelection+step)%galaxies.size();
            universeCamera.x=galaxies[universeSelection].place.x;
            universeCamera.y=galaxies[universeSelection].place.y;
            notice.clear();
            return;
        }
        if(previousContext==SpaceContext::Galaxy && !nearbyStars.empty()){
            const size_t step=action==AtlasAction::Next?1:nearbyStars.size()-1;
            starIndex=(starIndex+step)%nearbyStars.size();
            if(starIndex<starChart.size()){
                starCamera.x=starChart[starIndex].x;
                starCamera.y=starChart[starIndex].y;
            }
            return;
        }
        for(size_t index=0;index<worlds.size();++index)if(selected==worlds[index].id){
            const size_t step=action==AtlasAction::Next?1:worlds.size()-1;
            selected=worlds[(index+step)%worlds.size()].id;
            break;
        }
        notice.clear();
        trace("atlas-world-selected");
        return;
    }
    case AtlasAction::NewGalaxy:createGalaxy();return;
    case AtlasAction::NewPlanet:openPlanetDraft();return;
    case AtlasAction::SaveAtlas:
        if(save()){notice=L"Вселенная сохранена.";trace("atlas-manual-save");}
        else notice=L"Не удалось сохранить Вселенную.";
        return;
    case AtlasAction::EditSpecies:
        if(const auto* record=selectedRecord()){
            restoreInventory({record->mKey.internalValue,InventoryTab::Library,0},{});
            trace("atlas-seed-library-open");
        }
        return;
    case AtlasAction::EditObserved:
        if(observedPlanet==selected){
            if(editableObservedBranch())openEditor(observedBranch);
            else if(observedResident)openEditor({},observedResident);
        }
        return;
    case AtlasAction::Terraform:terraforming=!terraforming;notice.clear();return;
    case AtlasAction::FreeCamera:
        if(surfaceFlight){stopSurfaceFlight();notice.clear();trace("atlas-free-camera-stopped");}
        else if(beginSurfaceFlight()){notice.clear();trace("atlas-free-camera-started");}
        else notice=L"Поверхность ещё готовится.";
        return;
    case AtlasAction::StaffOfLife:
        if(!borrowedSurface){
            navigate(true,true);
            if(landingTarget && landingTarget==selected){
                staffAfterLanding=landingTarget;
                notice=L"Посох Жизни сработает после посадки.";
            }
        }else startStaffOnSurface();
        return;
    case AtlasAction::PlanetBuster:
        busterConfirmation=selected;
        overlay=season_view::AtlasOverlay::ConfirmBuster;
        return;
    case AtlasAction::Observe:
        if(viewingColony){
            galaxy_surface::exit();
            viewingColony=false;
        }
        if(Simulator::GetCurrentContext()==SpaceContext::SolarSystem)attemptedSettlementRefresh.reset();
        navigate(true);
        return;
    case AtlasAction::ObserveOcean:
        if(const auto* world=selectedWorld();world && !viewingColony &&
           Simulator::GetCurrentContext()==SpaceContext::SolarSystem)openOcean(*world);
        return;
    case AtlasAction::Settlement:
        if(startWildlife(true)){
            notice.clear();
            trace(focusKind==FocusKind::Tribe?"atlas-tribe-focused":"atlas-city-focused");
        }else{
            notice=L"Поблизости нет доступного поселения.";
            trace("atlas-settlement-unavailable");
        }
        return;
    case AtlasAction::Scale:
        if(borrowedSurface)attemptedSettlementRefresh.reset();
        navigate(false);
        return;
    case AtlasAction::Play:playing=!playing;notice.clear();return;
    default:break;
    }
    auto* world=editWorld();
    if(!world)return;
    std::optional<World> beforeIntroduction;
    const bool climateEdited=action>=AtlasAction::Cool && action<=AtlasAction::AddWater;
    if(climateEdited){
        float* score=nullptr;
        switch(action){
        case AtlasAction::Cool:case AtlasAction::Warm:score=&world->climate.temperature;break;
        case AtlasAction::ThinAir:case AtlasAction::ThickenAir:score=&world->climate.atmosphere;break;
        case AtlasAction::Drain:case AtlasAction::AddWater:score=&world->water;break;
        default:return;
        }
        beforeIntroduction=*world;
        const bool raise=action==AtlasAction::Warm || action==AtlasAction::ThickenAir || action==AtlasAction::AddWater;
        *score=galaxy_stage::terraformStep(*score,raise);
        if(world->water<=0.f ||
           galaxy_planet_native::terrascore(world->climate.atmosphere,world->climate.temperature)<staffTScore)
            world->staffOfLife=false;
        addJournal(*world,L"Изменена среда · температура "+
            std::to_wstring(int(std::lround(world->climate.temperature*100)))+L"% · воздух "+
            std::to_wstring(int(std::lround(world->climate.atmosphere*100)))+L"% · вода "+
            std::to_wstring(int(std::lround(world->water*100)))+L"%.");
        notice=L"Среда изменена. Следующие поколения отреагируют на новые условия.";
    }else if(action==AtlasAction::SowCell){
        if(!canIntroduce(*world,true))return;
        beforeIntroduction=*world;
        const auto recipe=evolution::seedForClimate(world->climate.temperature);
        if(world->population.count){
            prepareEcosystem(*world,*selected);
            if(!selection::introduceOcean(world->ecosystem,recipe)){*world=std::move(*beforeIntroduction);return;}
            world->population.count=selection::population(world->ecosystem);
            syncLeader(*world);
        }else{
            world->species=founderCreature(recipe);
            world->society={};
            evolution::found(world->lineage,world->population,recipe,*selected);
            world->playerHerd.reset();
            world->ecosystem=selection::found(recipe,*selected^uint32_t(GetTickCount64()),world->population.count);
            world->cell=recipe;
            world->generation=0;
            world->playerFounded=true;
        }
        notice=L"Клетки посеяны в океане.";
        addJournal(*world,L"В океане посеяна новая клеточная линия.");
        trace("atlas-cell-seeded");
    }else if(action==AtlasAction::Seed){
        if(!canIntroduce(*world,false) || !species.instanceID)return;
        beforeIntroduction=*world;
        if(world->population.count){
            selection::Branch newcomer;
            newcomer.seed=evolution::seedForClimate(traits.temperature);
            newcomer.temperature=traits.temperature;
            newcomer.stage=evolution::Stage::Creature;
            newcomer.landModel={species.instanceID,species.typeID,species.groupID};
            const auto [speed,attack]=individualTraits(species,false);
            newcomer.speed=speed;
            newcomer.attack=attack;
            if(!introduce(*world,newcomer,*selected)){*world=std::move(*beforeIntroduction);return;}
            notice=L"Новый вид подселён. Местные виды остаются на планете.";
        }else{
            world->lineage={evolution::Stage::Creature,0,0,false,*selected,0,0};
            world->playerHerd.reset();
            world->ecosystem={};
            world->society={};
            world->species=species;
            ecology::found(world->population,traits);
            world->generation=0;
            world->playerFounded=true;
            notice.clear();
        }
        trace("atlas-world-seeded");
        if(!world->foodWeb)world->foodWeb=food::initial(world->plants,1);
        addJournal(*world,L"Игрок поселил на планете наземный вид.");
    }
    if(!save()){
        if(beforeIntroduction)*world=std::move(*beforeIntroduction);
    }else if(climateEdited){
        if(populationView && world->water!=beforeIntroduction->water)stopPopulationView();
        populationUnavailable.reset();
        trace("atlas-terraformed");
    }else if(action==AtlasAction::SowCell){
        const auto change=std::move(notice);
        openOcean(*world);
        if(viewingColony)notice=change;
    }
}
}
