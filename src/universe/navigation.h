#pragma once
#include "state.h"

namespace native_galaxy::detail {
cStarRecord* starById(uint32_t root);
void streamGalaxies();
void createGalaxy();
void collectStars(cStarRecord* current=nullptr);
void startStageExit(StageExitSave atlasSave);
void openPlanetDraft();
void editPlanetDraft(UniverseAction action);
void updatePlanetDraft(const game_window::PointerInput& input,bool finishNaming);
void restoreCreatedPlanets(SpaceContext context);
}
