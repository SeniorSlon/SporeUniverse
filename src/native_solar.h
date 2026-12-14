#pragma once

#include "game_window.h"
namespace App { class cViewer; }
namespace Simulator { class cPlanet; class cStarRecord; }

namespace native_solar {
void init(const std::filesystem::path& directory);
void removeSurfaceCameraGuard();
void armStageLaunch();
bool atlasMap();
bool atlasSystem(Simulator::cStarRecord*);
bool atlasLand(Simulator::cPlanet*);
bool atlasLift(bool resumingSurface=false);
void atlasQuit(bool saveCampaign);
bool atlasQuitPending();
void cancelStageLaunch();
bool stageLaunchPending();
void update(const bool* held,const bool* pressed,float dt,uint32_t mode,bool galleryReady,
            const std::filesystem::path& trace);
void exit();
void draw(IDirect3DDevice9*,App::cViewer*);
}
