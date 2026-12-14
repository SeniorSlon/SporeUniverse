#pragma once

#include "galaxy_planet_design.h"
#include <array>
#include <cstdint>
#include <optional>

struct IDirect3DDevice9;

namespace galaxy_planet_preview {
using Direction = std::array<float,3>;
inline constexpr float minimumZoom=.62f,maximumZoom=1.26f;

struct HeightMap {
    // Rows go from south to north. Column zero is +X and longitude rises toward +Y.
    static constexpr size_t width=256,height=129;
    std::array<float,width*height> heights{};
    float sea=0.f,water=.5f;
    galaxy_planet_design::Terrain terrain=galaxy_planet_design::Terrain::Continents;
    std::vector<galaxy_planet_design::Brush> appliedBrushes;
    uint32_t revision=0; // Advance after replacing the samples in place.
};

std::optional<Direction> hit(float x,float y,int width,int height,float yaw,float pitch,float zoom);
std::optional<Direction> hit(float x,float y,int width,int height,
    const galaxy_planet_design::Design&,float yaw,float pitch,float zoom,const HeightMap* = nullptr);

void draw(IDirect3DDevice9*,int width,int height,const galaxy_planet_design::Design&,
    float yaw,float pitch,float zoom,const std::optional<Direction>& brushCursor={},float brushRadius=.2f,
    const HeightMap* = nullptr);
}
