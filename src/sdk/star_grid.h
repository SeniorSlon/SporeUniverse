#pragma once
#include <cstdint>

namespace spore_sdk {
// SDK 721b87f shifts the mask before applying it in PlanetID::GetPlanetIndex.
constexpr unsigned planetIndex(uint32_t planet){return planet>>24;}

// cStarManager::GetStarRecord indexes both vectors unchecked and special-cases
// zero as a temporary star. Campaign IDs must resolve to a matching grid record.
template<class Grid,class ID>
auto campaignStar(const Grid& grid,const ID& id) -> decltype(grid[0][0].get()){
    const auto sector=id.GetSectorIndex(),index=id.GetStarIndex();
    if(sector<grid.size() && index<grid[sector].size()){
        auto* record=grid[sector][index].get();
        if(record && record->mKey.internalValue==id.internalValue)return record;
    }
    // Retain the original lookup for a reordered grid or an older campaign.
    for(const auto& group:grid)
        for(const auto& record:group)
            if(record && record->mKey.internalValue==id.internalValue)return record.get();
    return nullptr;
}
}
