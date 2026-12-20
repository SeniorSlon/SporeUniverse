#pragma once

#include "game_window.h"
namespace App { class cViewer; }
namespace Simulator { class cPlanet; class cStarRecord; }

namespace native_solar {
void init(const std::filesystem::path& directory);
void removeSurfaceCameraGuard();
void armStageLaunch();
void syncOpeningUI(bool overlayAvailable);
bool universeMap();
bool universeSystem(Simulator::cStarRecord*);
bool universeLand(Simulator::cPlanet*);
bool universeLift(bool resumingSurface=false);
void universeQuit(bool saveCampaign);
bool universeQuitPending();
void cancelStageLaunch();
bool stageLaunchPending();
void update(const bool* held,const bool* pressed,float dt,uint32_t mode,bool galleryReady,
            const std::filesystem::path& trace);
void exit();
void draw(IDirect3DDevice9*,App::cViewer*);
}
