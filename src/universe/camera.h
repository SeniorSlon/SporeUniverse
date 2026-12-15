#pragma once
#include "state.h"

namespace native_galaxy::detail {
void restoreLandingSpecies();
void stopPlanetOverview();
void stopSurfaceFlight();
void updateSurfaceFlight(const game_window::PointerInput& input,const bool* down,float dt);
void stopWildlife();
Simulator::cCreatureBase* nativeCreature(NativeSubject target);
std::optional<NativeSubject> pickNativeCreature(float x,float y);
bool startWildlife(bool settlement=false,const ResourceKey& speciesKey={});
void updateWildlife(const game_window::PointerInput& input,float dt);
void restoreOrbitCamera();
void setOrbitCamera();
std::optional<uint32_t> pickPlanet(float x,float y);
void trace(const char* event);
void stopPopulationView();
Terrain::ITerrain* activeTerrain();
bool beginSurfaceFlight();
bool updatePlanetOverview(const game_window::PointerInput& input,bool fromLanding=false);
void updateColonyOrbiter(float dt);
void releasePresentation();
void takePresentation();
void closeHistory();
bool focusingCreature();
void registerCameras();

Simulator::cCreatureAnimal* findNativeAnimal(uint32_t id);
}
