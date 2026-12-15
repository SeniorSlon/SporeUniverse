#include "../galaxy_surface.h"
#include <Spore/ResourceKey.h>

namespace galaxy_surface {
ResourceKey cellModel(const galaxy_selection::Branch& branch){
    const auto& saved=branch.cellModel;
    if(saved.instance)return {saved.instance,saved.type,saved.group};
    constexpr uint32_t species[]{id("Pinky"),id("Ducky"),id("Squiggly")};
    return {species[unsigned(branch.seed)],TypeIDs::cll,GroupIDs::CellModels};
}
ResourceKey landModel(const galaxy_selection::Branch& branch){
    const auto& saved=branch.landModel;
    if(saved.instance)return {saved.instance,saved.type,saved.group};
    constexpr uint32_t species[]{0x065CB8EF,0x065CB7EC,0x065CBA19};
    return {species[unsigned(branch.seed)],TypeIDs::crt,GroupIDs::CreatureModels};
}
}
