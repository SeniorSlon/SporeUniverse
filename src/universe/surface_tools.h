#pragma once
#include "state.h"

namespace native_galaxy::detail {
size_t occupiedSlots(const eastl::vector<ResourceKey>& slots);
enum class StaffRestore { InMemory, SaveInventory };
bool restoreStaffHabitat(cPlanetRecord& record,World& world,std::wstring* failure=nullptr,
                         StaffRestore mode=StaffRestore::InMemory);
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
