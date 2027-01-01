#pragma once
#include "state.h"

namespace native_galaxy::detail {
std::optional<std::pair<uint32_t,uint32_t>> regionalContact(uint32_t galaxy);
inline size_t knownSpaceSpecies(const std::map<uint32_t,World>& catalogue){
    std::set<std::array<uint32_t,3>> species;
    for(const auto& entry:catalogue){
        const auto& world=entry.second;
        if(world.destroyed || !world.population.count || world.lineage.stage!=evolution::Stage::Space ||
           !world.species.instanceID)continue;
        const auto& key=world.species;
        species.insert({key.instanceID,key.typeID,key.groupID});
    }
    return species.size();
}
inline bool showSettlementGoal(const World& world){
    // An earlier expansion survives even when only cells remain on the home planet.
    return world.lineage.settlements && world.population.count && world.lineage.stage!=evolution::Stage::Cell;
}
inline const wchar_t* populationStatus(const World& world){
    const auto& p=world.population;
    if(world.lineage.fromCell && world.lineage.stage==evolution::Stage::Cell){
        const auto food=ocean::selectionFood(world.oceanFood,world.water);
        const auto fitness=selection::oceanFitness(world.ecosystem,world.climate,world.water,food);
        return fitness<selection::collapseFitness?L"Среда губительна":L"Клетки могут жить в океане";
    }
    const auto climate=evolution::populationClimate(world.lineage.stage,world.climate);
    if(ecology::habitat(climate,p.traits,world.plants)<selection::collapseFitness)return L"Среда губительна";
    return p.adaptations?L"Потомки приспособились":L"Популяция развивается";
}
inline std::wstring emergenceGoal(const World& world,unsigned leading,float suitability){
    using evolution::Stage;
    using evolution::Requirement;
    const auto percent=[](float value){return std::to_wstring(int(std::lround(value*100.f)))+L"%";};
    const auto need=evolution::habitatRequirement(Stage::Cell,world.water,world.climate.atmosphere,0,suitability);
    // The climate panel rounds to whole percentages. The simulation compares the actual values.
    if(need==Requirement::Water){
        const auto target=percent(evolution::emergenceWater);
        if(percent(world.water)==target)return L"Для выхода на сушу добавь воды. Сейчас чуть меньше "+target+L".";
        return L"Для выхода на сушу нужно "+target+L" воды.";
    }
    if(need==Requirement::Atmosphere){
        const auto target=percent(evolution::emergenceAtmosphere);
        if(percent(world.climate.atmosphere)==target)return L"Для выхода на сушу добавь воздуха. Сейчас чуть меньше "+target+L".";
        return L"Для выхода на сушу нужно "+target+L" воздуха.";
    }
    if(suitability<evolution::viableHabitat)return L"Выход на сушу · ведущей линии не подходит температура.";
    if(leading<evolution::emergencePopulation)
        return L"Для выхода на сушу нужно "+std::to_wstring(evolution::emergencePopulation)+L" особей в ведущей линии.";
    return L"Выход на сушу · "+std::to_wstring(evolution::progressPercent(Stage::Cell,world.lineage.progress))+L"%";
}
inline void sceneEvents(season_view::UniverseView& panel,const World& world){
    panel.sceneEvent=panel.microscope?world.oceanEvent:world.sceneEvent;
    panel.deathReport=world.deathReport;
}
inline void speciesIntroduction(season_view::UniverseView& panel,SpaceContext context,bool landable){
    const bool available=panel.inventoryTab!=InventoryTab::Library && !panel.readOnly &&
        context==SpaceContext::SolarSystem && landable;
    panel.enabled[size_t(UniverseAction::InventoryIntroduce)]=available;
    if(panel.inventoryTab!=InventoryTab::Species || !panel.milestone.empty())return;
    if(!landable)panel.milestone=L"Чтобы добавить вид, выбери каменистую планету.";
    else if(panel.readOnly)panel.milestone=L"Запись отключена. Проверь сохранение кампании.";
    else if(context==SpaceContext::Planet)panel.milestone=L"Чтобы добавить новый вид, поднимись на орбиту.";
    else if(!available)panel.milestone=L"Открой состав каменистой планеты на орбите.";
    else panel.milestone=L"Здесь показаны виды планеты. Чтобы добавить вид, открой вкладку «Добавить».";
}
void refresh(SpaceContext context);
Orbit layout(float width,float height);
}
