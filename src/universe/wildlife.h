#pragma once
#include "world.h"

namespace native_galaxy::detail {
bool assignHabitatSpecies(const World& world,wildlife::State& population);
bool establishManagedWildlife(World& world,cPlanetRecord& record,const Math::Vector3& center);
void syncManagedWildlife(World& world);
void advanceManagedWildlife(World& world,float dt);
inline unsigned seededCreatures(const World& world){
    if(!world.foodWeb || (!world.playerFounded && !world.lineage.fromCell))return 0;
    unsigned creatures=0;
    if(world.lineage.fromCell){
        for(const auto& branch:world.ecosystem.branches)
            if(branch.stage==evolution::Stage::Creature)creatures+=branch.count;
    }else if(world.lineage.stage==evolution::Stage::Creature)creatures=world.population.count;
    return creatures;
}
inline food::Changes forecastWildlife(const World& world,food::State& forecast,const wildlife::State* planned=nullptr,
                               const wildlife::HabitatProfiles* profiles=nullptr,const species_habitat::PlantStocks* plants=nullptr){
    food::Changes changes;
    if(world.wildlifeHabitat || planned){
        auto model=planned?*planned:world.wildlifeHabitat->population;
        wildlife::reconcile(model,forecast);
        changes=wildlife::advance(model,forecast,foodConditions(world),
            std::max(0.f,evolution::generationSeconds-world.wildlifeAdvanced),
            profiles?*profiles:world.faunaProfiles,!world.plantStocks).changes;
    }else changes=food::advance(forecast,foodConditions(world),!world.plantStocks);
    if(world.plantStocks){
        auto stocks=plants?*plants:*world.plantStocks;
        species_habitat::graze(stocks,changes.grazed);
        const auto growth=species_habitat::advance(stocks,foodConditions(world));
        forecast.plants=species_habitat::biomass(stocks);
        changes.plantGrowth=growth.growth;
        changes.plantDeaths=growth.deaths;
    }
    changes.grazed+=food::forage(forecast.plants,seededCreatures(world)).eaten;
    return changes;
}
void prepareNativeHerds(const cPlanetRecord& record,const World* world,const Terrain::cTerrainMapSet& map);
void presentManagedWildlife(cPlanetRecord& record,float dt);
void updatePopulationView(const game_window::PointerInput& input,float dt);
}
