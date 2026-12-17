#pragma once
#include "../galaxy_ecology.h"
#include "../galaxy_evolution.h"
#include "../galaxy_expedition.h"
#include "../galaxy_food_web.h"
#include "../galaxy_ocean.h"
#include "../galaxy_planet_design.h"
#include "../galaxy_selection.h"
#include "../galaxy_society.h"
#include "../galaxy_species_habitat.h"
#include "../galaxy_universe.h"
#include "../galaxy_wildlife.h"
#include <Spore/MathUtils.h>
#include <Spore/ResourceKey.h>
#include <array>
#include <deque>
#include <map>
#include <set>

namespace native_galaxy::detail {
namespace ecology=galaxy_ecology;
namespace evolution=galaxy_evolution;
namespace food=galaxy_food_web;
namespace wildlife=galaxy_wildlife;
namespace selection=galaxy_selection;
namespace expedition=galaxy_expedition;
namespace ocean=galaxy_ocean;
namespace society=galaxy_society;
namespace species_habitat=galaxy_species_habitat;
namespace planet_design=galaxy_planet_design;
using galaxy_universe::Galaxy;
constexpr size_t journalCapacity=32,wildlifeSightingCapacity=18;
constexpr size_t nativeSpeciesCapacity=32;
constexpr unsigned galaxySaveCapacity=65536;
enum class WildlifeActivity : unsigned { Seen, Moving, Dead };
struct WildlifeHabitat {
    Math::Vector3 center{};
    wildlife::State population;
};

// Gas giants have cards but are outside the ecological simulation.
struct GasGiant {
    std::wstring name;
    uint32_t galaxy;
};
struct PlanetDirectory {
    std::map<uint32_t,GasGiant> gasGiants;
    std::set<uint32_t> bookmarks;
};

struct World {
    std::wstring name;
    ecology::Climate climate{.5f,.5f};
    unsigned plants=0;
    ResourceKey species;
    ecology::Population population;
    unsigned generation=0;
    int lastPopulationChange=0;
    float water=.5f;
    evolution::Lineage lineage;
    evolution::Seed cell=evolution::Seed::Ocean;
    selection::Ecosystem ecosystem;
    std::optional<unsigned> playerHerd;
    uint32_t galaxy=0;
    bool staffOfLife=false;
    bool playerFounded=false;
    bool builtUniverseTribe=false;
    bool builtUniverseCity=false;
    bool destroyed=false;
    std::optional<planet_design::Design> design;
    std::optional<food::State> foodWeb;
    std::deque<std::wstring> journal;
    std::wstring foodReport;
    std::wstring sceneEvent,deathReport;
    std::wstring oceanEvent;
    society::State society;
    std::optional<expedition::Flight> flight;
    unsigned oceanFood=ocean::initialFood;
    unsigned oceanMeal=0;
    bool landFed=false;
    std::optional<species_habitat::PlantStocks> plantStocks;
    std::array<species_habitat::Profile,wildlife::maximumSpeciesIndex+1> faunaProfiles{};
    bool provisionalWildlifeGround=false;
    std::map<ResourceKey,WildlifeActivity> wildlifeSightings;
    std::vector<ResourceKey> floraRoster,faunaRoster;
    std::optional<WildlifeHabitat> wildlifeHabitat;
    food::Changes wildlifeChanges;
    float wildlifeAdvanced=0.f;
    std::array<bool,4> wildlifeEventReported{};
};
}
