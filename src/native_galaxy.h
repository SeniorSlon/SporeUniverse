#pragma once

#include <cstdint>
#include <filesystem>
struct IDirect3DDevice9;

namespace App { class cViewer; }

namespace native_galaxy {
void init(const std::filesystem::path& directory);
bool beginStage(bool onSurface=false);
#ifdef SPORE_CORE_PLAYTEST
void observeLineage(const std::filesystem::path& directory);
#endif
bool stageActive();
bool historyUsesNativeInput();
bool hasCampaign(uint32_t home);
void update(const bool* down,const bool* pressed,float dt,uint32_t mode,bool otherStage);
void draw(IDirect3DDevice9*,App::cViewer*);
bool pointerDown(float x,float y,int width,int height);
bool pointerUp(float x,float y,int width,int height);
bool chartActive();
void dragChart(float,float,int,int);
void cancelPointer();
void textInput(wchar_t character);
void restoreFloraBuildInput();
void exit();
}
