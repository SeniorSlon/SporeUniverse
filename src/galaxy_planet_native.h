#pragma once

#include <cstdint>
#include <optional>

namespace Simulator {
class cPlanetRecord;
class cSolarSystem;
class cStarRecord;
}
namespace galaxy_ecology { struct Climate; }
namespace galaxy_planet_design { struct Design; }
namespace galaxy_planet_preview { struct HeightMap; }

namespace galaxy_planet_native {
int terrascore(float atmosphere,float temperature);
std::optional<uint32_t> nextId(Simulator::cStarRecord&);
enum class OrbitState { Active, Destroyed };
bool attach(Simulator::cStarRecord&,Simulator::cSolarSystem&,uint32_t,const galaxy_planet_design::Design&,
    galaxy_ecology::Climate,float water,OrbitState state=OrbitState::Active);
bool detach(Simulator::cStarRecord&,Simulator::cSolarSystem&,uint32_t);
void detachAll();
void removeTerrainMessageGuard();
bool sampleBaseTerrain(const galaxy_planet_design::Design&,galaxy_planet_preview::HeightMap&);
bool terrainReady(Simulator::cPlanetRecord&);
}
