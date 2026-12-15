#pragma once
#include "state.h"

namespace native_galaxy::detail {
bool assignHabitatSpecies(const World& world,wildlife::State& population);
bool establishManagedWildlife(World& world,cPlanetRecord& record,const Math::Vector3& center);
void syncManagedWildlife(World& world);
void advanceManagedWildlife(World& world,float dt);
food::Changes forecastWildlife(const World& world,food::State& forecast,const wildlife::State* planned=nullptr,
                               const wildlife::HabitatProfiles* profiles=nullptr,const species_habitat::PlantStocks* plants=nullptr);
void prepareNativeHerds(const cPlanetRecord& record,const World* world,const Terrain::cTerrainMapSet& map);
void presentManagedWildlife(cPlanetRecord& record,float dt);
void updatePopulationView(const game_window::PointerInput& input,float dt);
}
