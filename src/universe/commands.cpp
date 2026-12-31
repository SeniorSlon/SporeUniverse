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
// Failed background saves stop simulation. Explicit saves already have a modal pause.
static bool saveFromMenu(){
    const bool wasPlaying=playing;
    const bool written=save();
    playing=wasPlaying;
    return written;
}
void perform(UniverseAction action){
    if(action==UniverseAction::None || action==UniverseAction::Panel)return;
    if(overlay==season_view::UniverseOverlay::PlanetEditor && planetDraft){
        editPlanetDraft(action);
        return;
    }
    if(overlay==season_view::UniverseOverlay::ConfirmBuster){
        const auto target=busterConfirmation;
        overlay=season_view::UniverseOverlay::None;
        busterConfirmation.reset();
        if(action!=UniverseAction::ConfirmBuster)return;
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
    if(overlay==season_view::UniverseOverlay::Summary){
        if(action==UniverseAction::Toggle)overlay=season_view::UniverseOverlay::None;
        return;
    }
    if(overlay==season_view::UniverseOverlay::PlanetInventory){
        handleInventoryAction(action);
        return;
    }
    if(surfaceToolPending())return;
    if(action==UniverseAction::PlanetInventory && view.enabled[size_t(action)]){
        if(auto* record=selectedRecord())openPlanetInventory(*record);
        return;
    }
    if(action==UniverseAction::Toggle){
        overlay=overlay==season_view::UniverseOverlay::None?season_view::UniverseOverlay::Menu:season_view::UniverseOverlay::None;
        trace(overlay==season_view::UniverseOverlay::Menu?"atlas-menu-open":"atlas-menu-closed");
        return;
    }
    if(action==UniverseAction::History){
        if(native_menu::openHistory()){
            historyDeadline=GetTickCount64()+1800;
            trace("atlas-history-requested");
        }else{
            overlay=season_view::UniverseOverlay::None;
            notice=L"Штатная история пока недоступна.";
            trace("atlas-history-unavailable");
        }
        return;
    }
    using Overlay=season_view::UniverseOverlay;
    if(action==UniverseAction::LeaveStage){
        if(overlay==Overlay::Menu){
            overlay=Overlay::ConfirmExit;
            trace("atlas-exit-confirmation");
            return;
        }
        if(overlay==Overlay::ConfirmExit || overlay==Overlay::ExitFailed){
            if(!saveBlocked){
                saveStarted=GetTickCount64();
                overlay=Overlay::SavingExit;
                return;
            }
        }else if(overlay==Overlay::SavingExit){
            if(!saveFromMenu()){
                overlay=Overlay::ExitFailed;
                trace("atlas-stage-exit-save-failed");
                return;
            }
            trace("atlas-stage-exit-saved");
        }else return;
        if(Simulator::GetCurrentContext()==SpaceContext::Planet && !saveBlocked){
            leaveAfterLift=true;
            overlay=season_view::UniverseOverlay::None;
            if(borrowedSurface || Simulator::GetActivePlanetRecord())navigate(false);
            if(liftDeadline)trace("atlas-stage-exit-lifting");
            else{
                leaveAfterLift=false;
                notice=L"Не удалось начать взлёт. Повторите выход с орбиты.";
                trace("atlas-stage-exit-lift-unavailable");
            }
        }else startStageExit();
        return;
    }
    if(action==UniverseAction::SaveCampaign && overlay==Overlay::Saving){
        if(saveFromMenu()){
            overlay=Overlay::Saved;
            notice.clear();
            trace("atlas-manual-save");
        }else overlay=Overlay::SaveFailed;
        return;
    }
    if(!open || !view.enabled[size_t(action)])return;
    switch(action){
    case UniverseAction::Summary:overlay=season_view::UniverseOverlay::Summary;return;
    case UniverseAction::Previous:case UniverseAction::Next:{
        if(universeOpen && !galaxies.empty()){
            const size_t step=action==UniverseAction::Next?1:galaxies.size()-1;
            universeSelection=(universeSelection+step)%galaxies.size();
            universeCamera.x=galaxies[universeSelection].place.x;
            universeCamera.y=galaxies[universeSelection].place.y;
            notice.clear();
            return;
        }
        if(previousContext==SpaceContext::Galaxy && !nearbyStars.empty()){
            const size_t step=action==UniverseAction::Next?1:nearbyStars.size()-1;
            starIndex=(starIndex+step)%nearbyStars.size();
            if(starIndex<starChart.size()){
                starCamera.x=starChart[starIndex].x;
                starCamera.y=starChart[starIndex].y;
            }
            return;
        }
        for(size_t index=0;index<worlds.size();++index)if(selected==worlds[index].id){
            const size_t step=action==UniverseAction::Next?1:worlds.size()-1;
            selected=worlds[(index+step)%worlds.size()].id;
            break;
        }
        notice.clear();
        trace("atlas-world-selected");
        return;
    }
    case UniverseAction::NewGalaxy:createGalaxy();return;
    case UniverseAction::NewPlanet:openPlanetDraft();return;
    case UniverseAction::SaveCampaign:
        saveStarted=GetTickCount64();
        overlay=Overlay::Saving;
        return;
    case UniverseAction::EditSpecies:
        if(const auto* record=selectedRecord()){
            restoreInventory({record->mKey.internalValue,InventoryTab::Library,0},{});
            trace("atlas-seed-library-open");
        }
        return;
    case UniverseAction::EditObserved:
        if(observedPlanet==selected){
            if(editableObservedBranch())openEditor(observedBranch);
            else if(observedResident)openEditor({},observedResident);
        }
        return;
    case UniverseAction::Terraform:terraforming=!terraforming;notice.clear();return;
    case UniverseAction::FreeCamera:
        if(surfaceFlight){stopSurfaceFlight();notice.clear();trace("atlas-free-camera-stopped");}
        else if(beginSurfaceFlight()){notice.clear();trace("atlas-free-camera-started");}
        else notice=L"Поверхность ещё готовится.";
        return;
    case UniverseAction::StaffOfLife:
        if(!borrowedSurface){
            navigate(true,true);
            if(landingTarget && landingTarget==selected){
                staffAfterLanding=landingTarget;
                notice=L"Посох Жизни сработает после посадки.";
            }
        }else startStaffOnSurface();
        return;
    case UniverseAction::PlanetBuster:
        busterConfirmation=selected;
        overlay=season_view::UniverseOverlay::ConfirmBuster;
        return;
    case UniverseAction::Observe:
        if(viewingColony){
            galaxy_surface::exit();
            viewingColony=false;
        }
        if(Simulator::GetCurrentContext()==SpaceContext::SolarSystem)attemptedSettlementRefresh.reset();
        navigate(true);
        return;
    case UniverseAction::ObserveOcean:
        if(const auto* world=selectedWorld();world && !viewingColony &&
           Simulator::GetCurrentContext()==SpaceContext::SolarSystem)openOcean(*world);
        return;
    case UniverseAction::Settlement:
        if(startWildlife(true)){
            notice.clear();
            trace(focusKind==FocusKind::Tribe?"atlas-tribe-focused":"atlas-city-focused");
        }else{
            notice=L"Поблизости нет доступного поселения.";
            trace("atlas-settlement-unavailable");
        }
        return;
    case UniverseAction::Scale:
        if(borrowedSurface)attemptedSettlementRefresh.reset();
        navigate(false);
        return;
    case UniverseAction::Play:playing=!playing;notice.clear();return;
    default:break;
    }
    auto* world=editWorld();
    if(!world)return;
    std::optional<World> beforeIntroduction;
    const bool climateEdited=action>=UniverseAction::Cool && action<=UniverseAction::AddWater;
    if(climateEdited){
        float* score=nullptr;
        switch(action){
        case UniverseAction::Cool:case UniverseAction::Warm:score=&world->climate.temperature;break;
        case UniverseAction::ThinAir:case UniverseAction::ThickenAir:score=&world->climate.atmosphere;break;
        case UniverseAction::Drain:case UniverseAction::AddWater:score=&world->water;break;
        default:return;
        }
        beforeIntroduction=*world;
        const bool raise=action==UniverseAction::Warm || action==UniverseAction::ThickenAir || action==UniverseAction::AddWater;
        const auto suitable=[&]() -> std::optional<bool>{
            if(world->water<=0.f)return false;
            const auto level=spore_sdk::tScore(world->climate.atmosphere,world->climate.temperature);
            if(!level)return std::nullopt;
            return *level>=staffTScore;
        };
        if(!galaxy_stage::applyTerraformStep(*score,raise,world->staffOfLife,suitable)){
            notice=L"Изменение отменено. Расчёт T-уровня недоступен. Проверьте совместимость версии Spore.";
            return;
        }
        addJournal(*world,L"Изменена среда · температура "+
            std::to_wstring(int(std::lround(world->climate.temperature*100)))+L"% · воздух "+
            std::to_wstring(int(std::lround(world->climate.atmosphere*100)))+L"% · вода "+
            std::to_wstring(int(std::lround(world->water*100)))+L"%.");
        notice=L"Среда изменена. Следующие поколения отреагируют на новые условия.";
    }else if(action==UniverseAction::SowCell){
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
            world->playerColony=false;
            world->generation=0;
            world->playerFounded=true;
        }
        notice=L"Клетки посеяны в океане.";
        addJournal(*world,L"В океане посеяна новая клеточная линия.");
        trace("atlas-cell-seeded");
    }else if(action==UniverseAction::Seed){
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
            world->playerColony=false;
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
    }else if(action==UniverseAction::SowCell){
        const auto change=std::move(notice);
        openOcean(*world);
        if(viewingColony)notice=change;
    }
}
}
