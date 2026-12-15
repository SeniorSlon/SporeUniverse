#pragma once
#include "state.h"

namespace native_galaxy::detail {
size_t occupiedSlots(const eastl::vector<ResourceKey>& slots);
bool restoreStaffHabitat(cPlanetRecord& record,World& world);
bool surfaceToolPending();
void openOcean(const World& world);
Simulator::TechLevel settlementTarget(cPlanetRecord& record,const World& world);
void navigate(bool approach,bool toolsLanding=false);
bool focusSurfaceSpecies(const ResourceKey& key);
bool observeWildlifeSpecies(const ResourceKey& key);
bool refreshNativeSettlement();
void updateSurfaceTools(SpaceContext context);
void updateLanding(SpaceContext context);
bool updateLift(SpaceContext context);
}
