#pragma once
#include <windows.h>
#include <d3d9.h>
#include <filesystem>

namespace game_window {
// A Canvas consumes ordinary Win32 keyboard events. The stage also accepts UI button clicks.
struct Position {float x,y;};
struct PointerInput {
    Position position{}, click{}, release{}, wheelPosition{};
    float deltaX=0,deltaY=0,wheel=0;
    int clientWidth=0,clientHeight=0;
    bool inside=false,dragging=false,clicked=false,released=false,leftDown=false;
};
#ifdef SPORE_ENTRY_PROBE
bool takeMenuClick(Position& click);
#endif
Position pointer();
PointerInput takePointerInput();
Position clientSize();
void attach();
void setStageActive(bool active);
void setMenuActive(bool active);
void detach();
void zoomOutOneStep();
void zoomInOneStep();
void cancelNativeSetup();
void read(bool (&held)[256], bool (&pressed)[256]);
#ifdef SPORE_CORE_PLAYTEST
bool captureTestLayer(IDirect3DDevice9*,const std::filesystem::path& file);
#endif
void captureRequestedFrame(IDirect3DDevice9*, const std::filesystem::path& directory);
}
