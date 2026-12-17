#pragma once
#include "galaxy_food_web.h"
#include <Spore/MathUtils.h>
#include <cstdint>
#include <optional>
#include <vector>

struct ResourceKey;
namespace Simulator { class cHerd; class cSpeciesProfile; }
namespace Terrain { class cTerrainMapSet; }

namespace galaxy_native_herds {
struct Site { uint32_t id; Math::Vector3 point; bool pendingPopulation=false; };
std::optional<galaxy_food_web::Animal> diet(const Simulator::cSpeciesProfile*);
void place(uint32_t planet,const std::vector<ResourceKey>& fauna,const Terrain::cTerrainMapSet& map,
           void (*trace)(const char*));
const Site* find(const ResourceKey&);
bool matches(const Simulator::cHerd&,const ResourceKey&);
void replaceSpecies(const ResourceKey& original,const ResourceKey& replacement);
void reset();
}
