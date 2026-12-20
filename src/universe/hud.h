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
void refresh(SpaceContext context);
Orbit layout(float width,float height);
}
