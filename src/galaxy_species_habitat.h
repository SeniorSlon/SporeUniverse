#pragma once

#include "galaxy_food_web.h"
#include <array>

namespace galaxy_species_habitat {
enum class Profile { Standard, Hardy, Synthetic };
enum class Organism { Plant, Animal };

inline constexpr unsigned maximumPlantSpecies=9;
inline constexpr unsigned introducedPlantBiomass=18;
inline constexpr unsigned maximumPlantBiomass=galaxy_food_web::maximumPlants/maximumPlantSpecies;
inline constexpr float minimumViableQuality=.20f;

struct PlantStock {
    Profile profile=Profile::Standard;
    unsigned biomass=0;
    bool operator==(const PlantStock& other) const{return profile==other.profile && biomass==other.biomass;}
};
using PlantStocks=std::array<PlantStock,maximumPlantSpecies>;

struct PlantChanges {
    unsigned growth=0, deaths=0;
};

constexpr bool feedsOnMinerals(Profile profile){return profile==Profile::Synthetic;}

inline float quality(Profile profile,galaxy_food_web::Conditions conditions,Organism organism){
    if(!galaxy_food_web::valid(conditions))return 0.f;
    const auto& climate=conditions.climate;
    const auto temperature=std::abs(climate.temperature-.50f);
    const auto thinAir=std::max(0.f,.55f-climate.atmosphere);
    const auto dryness=std::max(0.f,.35f-conditions.water);
    const bool animal=organism==Organism::Animal;
    switch(profile){
    case Profile::Standard:{
        const float mobilityCost=animal?.12f*temperature+.25f*(thinAir+dryness):0.f;
        return std::max(0.f,galaxy_food_web::suitability(conditions,0)-mobilityCost);
    }
    case Profile::Hardy:{
        const float mobilityCost=animal?.25f*temperature+.30f*thinAir+.34f*dryness:0.f;
        return std::max(0.f,1.f-1.20f*temperature-.95f*thinAir-1.20f*dryness-mobilityCost);
    }
    case Profile::Synthetic:
        return 1.f-(animal?.70f:.60f)*temperature-.10f*thinAir-(animal?.25f:.15f)*dryness;
    }
    return 0.f;
}

constexpr bool valid(PlantStock stock){
    return unsigned(stock.profile)<=unsigned(Profile::Synthetic) && stock.biomass<=galaxy_food_web::maximumPlants;
}
inline unsigned biomass(const PlantStocks& stocks){
    unsigned total=0;
    for(const auto& stock:stocks)total+=stock.biomass;
    return total;
}
inline bool valid(const PlantStocks& stocks){
    return std::all_of(stocks.begin(),stocks.end(),[](PlantStock stock){return valid(stock);}) &&
        biomass(stocks)<=galaxy_food_web::maximumPlants;
}
inline void restoreStaffPlants(PlantStocks& stocks,const std::array<bool,maximumPlantSpecies>& present){
    for(unsigned slot=0;slot<stocks.size();++slot)
        stocks[slot].biomass=present[slot]?std::max(stocks[slot].biomass,introducedPlantBiomass):0u;
    auto excess=galaxy_food_web::excess(biomass(stocks),galaxy_food_web::maximumPlants);
    for(auto& stock:stocks){
        const auto trimmed=std::min(excess,galaxy_food_web::excess(stock.biomass,introducedPlantBiomass));
        stock.biomass-=trimmed;
        excess-=trimmed;
    }
}

inline PlantChanges advance(PlantStock& stock,galaxy_food_web::Conditions conditions){
    if(!stock.biomass || !valid(stock) || !galaxy_food_web::valid(conditions))return {};
    const auto fitness=quality(stock.profile,conditions,Organism::Plant);
    const auto capacity=fitness>=minimumViableQuality?unsigned(float(maximumPlantBiomass)*fitness):0u;
    const auto losses=(galaxy_food_web::excess(stock.biomass,capacity)+3)/4;
    stock.biomass-=losses;
    const auto growth=std::min((stock.biomass+3)/4,(galaxy_food_web::excess(capacity,stock.biomass)+3)/4);
    stock.biomass+=growth;
    return {growth,losses};
}

inline PlantChanges advance(PlantStocks& stocks,galaxy_food_web::Conditions conditions,
                            std::array<PlantChanges,maximumPlantSpecies>* report=nullptr){
    PlantChanges total;
    auto current=biomass(stocks);
    for(unsigned slot=0;slot<stocks.size();++slot){
        auto& stock=stocks[slot];
        auto change=advance(stock,conditions);
        current-=change.deaths;
        const auto growth=std::min(change.growth,galaxy_food_web::excess(galaxy_food_web::maximumPlants,current));
        stock.biomass-=change.growth-growth;
        change.growth=growth;
        current+=growth;
        if(report)(*report)[slot]=change;
        total.growth+=change.growth;
        total.deaths+=change.deaths;
    }
    return total;
}

inline unsigned graze(PlantStocks& stocks,unsigned consumed){
    if(!valid(stocks))return 0;
    const auto total=biomass(stocks);
    const auto removed=std::min(total,consumed);
    if(!removed)return 0;
    unsigned seen=0,allocated=0;
    for(auto& stock:stocks){
        seen+=stock.biomass;
        const auto share=seen*removed/total;
        stock.biomass-=share-allocated;
        allocated=share;
    }
    return removed;
}
}
