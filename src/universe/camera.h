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
bool setOrbitCamera();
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
struct StarView {
    Math::Vector3 focus{};
    float yaw=-.75f,pitch=.68f,distance=4.f;
    ULONGLONG zoomUntil=0;
    galaxy_stage::MapPoint zoomPoint{};
};
extern StarView starView;
bool hideChartGuides();
void restoreChartGuides();
bool ensureStarView();
bool stopStarView();
void projectStars(App::cViewer*,float,float,std::optional<uint32_t> home);
void registerCameras();

Simulator::cCreatureAnimal* findNativeAnimal(uint32_t id);
}
