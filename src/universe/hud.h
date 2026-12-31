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
inline std::wstring expeditionGoal(const World& world,unsigned leading,unsigned flora){
    if(leading<evolution::settlementPopulation)
        return L"Экспедиция · Нужно "+std::to_wstring(evolution::settlementPopulation)+L" особей в ведущей линии.";
    if(!world.playerFounded)return L"Экспедиция · Ищет пригодный мир в разведанных системах.";
    if(world.lineage.progress>=evolution::expeditionReadiness)
        return L"Поиск мира для колонии\nСмена атмосферы доступна.";
    const auto food=flora+std::min(4u,world.lineage.exchanges);
    ecology::Population census{leading,0,world.population.traits,0};
    // develop advances a temporary census for each land branch without storing its count.
    if(world.lineage.fromCell)ecology::advance(census,world.climate,food);
    const bool needsPopulation=census.count<evolution::preparationPopulation;
    const bool needsHabitat=ecology::habitat(world.climate,census.traits,food)<evolution::settlementHabitat;
    const auto progress=std::to_wstring(world.lineage.progress)+L"%";
    if(!needsPopulation && !needsHabitat)return L"Поиск пригодного мира\nПодготовка смены атмосферы · "+progress;
    auto hint=L"Ищем пригодный мир. Смена атмосферы "+progress+L"\nНужно ";
    if(needsPopulation)hint+=std::to_wstring(evolution::preparationPopulation)+L" особей";
    if(needsPopulation && needsHabitat)hint+=L" и ";
    if(needsHabitat)hint+=std::to_wstring(unsigned(evolution::settlementHabitat*100.f+.5f))+L"% пригодности среды";
    return hint;
}
void refresh(SpaceContext context);
Orbit layout(float width,float height);
}
