#pragma once
#include <cstdint>
#include <d3d9.h>
#include <optional>
#include <utility>
#include <vector>
#include <string>
#include "galaxy_stage.h"

namespace galaxy_universe {
using Camera=galaxy_stage::MapCamera;
struct Star {float x,y; uint32_t color;};
struct Galaxy {uint32_t root;std::wstring name;galaxy_stage::Sector sector{};galaxy_stage::GalaxyPlace place{};};
using Contact=std::pair<unsigned,unsigned>;
struct Expedition {unsigned from,to;float progress;};
galaxy_stage::MapPoint project(const Camera&,const Galaxy&,float width,float height);
galaxy_stage::MapPoint project(const Camera&,const Star&,float width,float height);
void draw(IDirect3DDevice9*,const Camera&,const std::vector<Galaxy>&,unsigned selected,std::optional<unsigned> hovered);
void drawStars(IDirect3DDevice9*,const Camera&,const std::vector<Star>&,unsigned selected,std::optional<Contact>,
               const std::vector<Expedition>& expeditions,std::optional<unsigned> hovered);
std::optional<unsigned> pick(const Camera&,float x,float y,float width,float height,const std::vector<Galaxy>&);
std::optional<unsigned> pickStar(const Camera&,float x,float y,float width,float height,const std::vector<Star>&,
                                 float hitRadius=14.f);
void release();
}
