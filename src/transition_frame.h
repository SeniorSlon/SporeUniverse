#pragma once
#include <d3d9.h>
#include <filesystem>

namespace transition_frame {
void start(IDirect3DDevice9*,const std::filesystem::path&);
void beginApproach();
void drawPage();
bool pageShown();
bool primed();
void capture(IDirect3DDevice9*);
void end();
void stop();
}
