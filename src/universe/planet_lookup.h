#pragma once
#include "state.h"

namespace native_galaxy::detail {
void openPlanetLookup();
void handlePlanetLookupAction(UniverseAction action);
void typePlanetLookup(wchar_t character);
void updatePlanetLookup(SpaceContext context);
void showPlanetLookup(SpaceContext context);
void resetPlanetLookup();
}
