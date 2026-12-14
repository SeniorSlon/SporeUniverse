#pragma once

#include "galaxy_ecology.h"

namespace galaxy_food_web {
inline constexpr unsigned maximumPlants=240;
inline constexpr unsigned maximumHerbivores=120;
inline constexpr unsigned maximumPredators=48;
inline constexpr unsigned maximumAdaptation=5;
inline constexpr unsigned maximumSupplies=8;
inline constexpr unsigned relocationCost=3;

enum class Animal { Herbivore, Predator };
enum class Intervention { RestorePlants, Adapt };

struct State {
    unsigned plants=0,herbivores=0,predators=0,adaptation=0,supplies=maximumSupplies;

    bool operator==(const State& other) const {
        return plants==other.plants && herbivores==other.herbivores && predators==other.predators &&
            adaptation==other.adaptation && supplies==other.supplies;
    }
};

struct Conditions {
    galaxy_ecology::Climate climate;
    float water;
};

struct Changes {
    unsigned plantGrowth=0,grazed=0,plantDeaths=0,fedHerbivores=0;
    unsigned herbivoreBirths=0,herbivoreDeaths=0,hunted=0,predatorBirths=0,predatorDeaths=0;
    unsigned herbivoreHabitatLoss=0,predatorHabitatLoss=0;

    bool operator==(const Changes& other) const {
        return plantGrowth==other.plantGrowth && grazed==other.grazed && plantDeaths==other.plantDeaths &&
            fedHerbivores==other.fedHerbivores && herbivoreBirths==other.herbivoreBirths &&
            herbivoreDeaths==other.herbivoreDeaths && hunted==other.hunted &&
            predatorBirths==other.predatorBirths && predatorDeaths==other.predatorDeaths &&
            herbivoreHabitatLoss==other.herbivoreHabitatLoss && predatorHabitatLoss==other.predatorHabitatLoss;
    }
};

inline State initial(unsigned plantSpecies,unsigned animalSpecies){
    constexpr unsigned foodWebSlots=9;
    plantSpecies=std::min(plantSpecies,foodWebSlots);
    animalSpecies=std::min(animalSpecies,foodWebSlots);
    return {18*plantSpecies,6*animalSpecies,animalSpecies>=2?animalSpecies:0};
}

inline bool valid(const State& state){
    return state.plants<=maximumPlants && state.herbivores<=maximumHerbivores &&
        state.predators<=maximumPredators && state.adaptation<=maximumAdaptation &&
        state.supplies<=maximumSupplies;
}

inline bool valid(Conditions conditions){
    const auto& climate=conditions.climate;
    return galaxy_ecology::normalized(climate.temperature) && galaxy_ecology::normalized(climate.atmosphere) &&
        galaxy_ecology::normalized(conditions.water);
}

inline float suitability(Conditions conditions,unsigned adaptation){
    if(!valid(conditions))return 0.f;
    const auto& climate=conditions.climate;
    const float temperature=std::max(0.f,std::abs(climate.temperature-.5f)-float(adaptation)*.04f);
    const float air=std::max(0.f,.55f-climate.atmosphere);
    const float water=std::max(0.f,.35f-conditions.water);
    return std::clamp(1.f-1.75f*temperature-1.4f*air-1.7f*water,0.f,1.f);
}

inline unsigned excess(unsigned count,unsigned capacity){
    return count>capacity?count-capacity:0u;
}
struct Foraging {
    unsigned eaten=0,deaths=0;
};
inline Foraging forage(unsigned& plants,unsigned population){
    constexpr unsigned animalsPerUnit=12,unfedPerDeath=6;
    const auto needed=population/animalsPerUnit+unsigned(population%animalsPerUnit!=0);
    const auto eaten=std::min(plants,needed);
    plants-=eaten;
    const auto unfed=excess(population,eaten*animalsPerUnit);
    return {eaten,unfed/unfedPerDeath+unsigned(unfed%unfedPerDeath!=0)};
}

inline Changes advance(State& state,Conditions conditions,bool regeneratePlants=true){
    Changes changes;
    if(!valid(state) || !valid(conditions))return changes;
    constexpr float viableClimate=.2f;
    constexpr unsigned herbivoresPerPlant=3,preyPerHunter=6;
    const float quality=suitability(conditions,state.adaptation);
    const float capacityFactor=quality>=viableClimate?quality:0.f;
    const auto sustainable=[capacityFactor](unsigned maximum){return unsigned(float(maximum)*capacityFactor);};

    if(regeneratePlants){
        const auto plantCapacity=sustainable(maximumPlants);
        changes.plantDeaths=(excess(state.plants,plantCapacity)+3)/4;
        state.plants-=changes.plantDeaths;
        if(state.plants)
            changes.plantGrowth=std::min((state.plants+3)/4,(excess(plantCapacity,state.plants)+3)/4);
        state.plants+=changes.plantGrowth;
    }
    changes.grazed=std::min(state.plants,(state.herbivores+herbivoresPerPlant-1)/herbivoresPerPlant);
    state.plants-=changes.grazed;

    changes.fedHerbivores=std::min(state.herbivores,changes.grazed*herbivoresPerPlant);
    changes.herbivoreHabitatLoss=(excess(state.herbivores,sustainable(maximumHerbivores))+3)/4;
    changes.herbivoreDeaths=std::min(state.herbivores,changes.herbivoreHabitatLoss+
        (state.herbivores-changes.fedHerbivores+2)/3);
    state.herbivores-=changes.herbivoreDeaths;
    const auto preyBeforeHunting=state.herbivores;
    changes.hunted=std::min(state.predators,preyBeforeHunting/preyPerHunter);
    state.herbivores-=changes.hunted;
    const auto breedingHerbivores=std::min(changes.fedHerbivores,state.herbivores);
    changes.herbivoreBirths=std::min((breedingHerbivores+3)/5,
        (excess(sustainable(maximumHerbivores),state.herbivores)+3)/4);
    state.herbivores+=changes.herbivoreBirths;

    changes.predatorHabitatLoss=(excess(state.predators,sustainable(maximumPredators))+3)/4;
    changes.predatorDeaths=std::min(state.predators,changes.predatorHabitatLoss+
        (state.predators-changes.hunted+2)/3);
    state.predators-=changes.predatorDeaths;
    if(state.predators && preyBeforeHunting>=10*state.predators)
        changes.predatorBirths=std::min((changes.hunted+4)/6,excess(sustainable(maximumPredators),state.predators));
    state.predators+=changes.predatorBirths;
    state.supplies=std::min(maximumSupplies,state.supplies+1);
    return changes;
}

inline Changes forecast(State state,Conditions conditions){
    return advance(state,conditions);
}

constexpr unsigned cost(Intervention intervention){
    switch(intervention){
    case Intervention::RestorePlants:return 2u;
    case Intervention::Adapt:return 3u;
    }
    return 0;
}

inline bool intervene(State& state,Intervention intervention){
    const auto price=cost(intervention);
    if(!valid(state) || !price || state.supplies<price)return false;
    switch(intervention){
    case Intervention::RestorePlants:
        if(state.plants==maximumPlants)return false;
        state.plants=std::min(maximumPlants,state.plants+48);
        break;
    case Intervention::Adapt:
        if(state.adaptation==maximumAdaptation || (!state.herbivores && !state.predators))return false;
        ++state.adaptation;
        break;
    }
    state.supplies-=price;
    return true;
}

inline unsigned relocate(State& origin,State& destination,Conditions conditions,Animal animal=Animal::Herbivore){
    constexpr float relocationHabitat=.35f;
    if(&origin==&destination || !valid(origin) || !valid(destination) || origin.supplies<relocationCost ||
       suitability(conditions,destination.adaptation)<relocationHabitat)return 0;
    const bool predator=animal==Animal::Predator;
    if(predator?destination.herbivores<12:destination.plants<12)return 0;
    auto& source=predator?origin.predators:origin.herbivores;
    auto& target=predator?destination.predators:destination.herbivores;
    const unsigned capacity=predator?maximumPredators:maximumHerbivores;
    const unsigned group=predator?3u:8u;
    const auto moved=std::min({group,source/2,capacity-target});
    const unsigned minimumGroup=target?1u:2u;
    if(moved<minimumGroup)return 0;
    source-=moved;
    target+=moved;
    origin.supplies-=relocationCost;
    return moved;
}

inline unsigned recordDeath(State& state,Animal animal,unsigned count=1){
    if(!valid(state))return 0;
    auto& population=animal==Animal::Predator?state.predators:state.herbivores;
    const auto losses=std::min(population,count);
    population-=losses;
    return losses;
}
}
