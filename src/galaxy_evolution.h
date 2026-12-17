#pragma once
#include "galaxy_ecology.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>

namespace galaxy_evolution {
enum class Stage : unsigned { Cell, Creature, Tribe, Civilization, Space };
enum class Seed : unsigned { Ocean, Frost, Thermal };
constexpr float generationSeconds=4.f;
constexpr unsigned emergencePopulation=30;
constexpr unsigned emergenceProgress=23;
constexpr unsigned minimumWaterPercent=18;
constexpr unsigned emergenceWaterPercent=25;
// Ignore float drift at whole percentages while showing the amount actually reached.
constexpr unsigned waterPercent(float water){
    if(!(water>0.f))return 0;
    if(water>=1.f)return 100;
    return unsigned(double(water)*100.0+0.00001);
}
constexpr float emergenceAtmosphere=.32f;
inline constexpr std::array<unsigned,4> stagePopulation{emergencePopulation,55,62,70};
inline constexpr std::array<unsigned,4> stageProgress{emergenceProgress,32,44,53};
constexpr unsigned settlementPopulation=70;
constexpr unsigned expeditionReadiness=100;
constexpr float settlementHabitat=.72f;
constexpr float settlementAtmosphere=.56f;
constexpr float viableHabitat=.52f;
enum class Requirement { Met, Water, Atmosphere, Flora };
constexpr Requirement habitatRequirement(Stage stage,float water,float atmosphere,unsigned flora,float suitability){
    switch(stage){
    case Stage::Cell:
        if(waterPercent(water)<emergenceWaterPercent)return Requirement::Water;
        if(atmosphere<emergenceAtmosphere)return Requirement::Atmosphere;
        break;
    case Stage::Creature:
        if(!flora && suitability<.85f)return Requirement::Flora;
        break;
    case Stage::Tribe:
        if(waterPercent(water)<minimumWaterPercent)return Requirement::Water;
        if(atmosphere<.36f)return Requirement::Atmosphere;
        break;
    case Stage::Civilization:
        if(atmosphere<.45f)return Requirement::Atmosphere;
        break;
    case Stage::Space:break;
    }
    return Requirement::Met;
}
constexpr unsigned progressPercent(Stage stage,unsigned progress){
    return stage==Stage::Space?0u:std::min(progress,stageProgress[unsigned(stage)])*100u/stageProgress[unsigned(stage)];
}
constexpr bool simulationDue(bool running,float elapsed){return running && elapsed>=generationSeconds;}
constexpr Seed seedForClimate(float temperature){
    return temperature<.35f?Seed::Frost:temperature>.65f?Seed::Thermal:Seed::Ocean;
}

struct Lineage {
    Stage stage=Stage::Creature;
    unsigned progress=0,turns=0;
    bool fromCell=false;
    uint32_t founder=0;
    unsigned exchanges=0,settlements=0;
};
inline galaxy_ecology::Traits traits(Seed recipe){
    switch(recipe){
    case Seed::Ocean:return {.5f,3};
    case Seed::Frost:return {.22f,1};
    case Seed::Thermal:return {.78f,2};
    }
    return {};
}
inline void found(Lineage& lineage,galaxy_ecology::Population& population,Seed recipe,uint32_t origin){
    lineage={Stage::Cell,0,0,true,origin,0,0};
    galaxy_ecology::found(population,traits(recipe));
}
inline bool valid(const Lineage& line){
    return unsigned(line.stage)<=unsigned(Stage::Space) && line.progress<=100 &&
           line.turns<100000000 && line.exchanges<100000000 && line.settlements<100000000;
}
struct GenerationChanges {
    galaxy_ecology::PopulationChange population;
    unsigned waterDeaths=0;
};
enum class SettlementProgress { Ready, Blocked };
inline galaxy_ecology::Climate populationClimate(Stage stage,galaxy_ecology::Climate climate){
    if(stage==Stage::Cell)climate.atmosphere=std::max(climate.atmosphere,.56f);
    return climate;
}
inline bool advanceProgress(Lineage& line,const galaxy_ecology::Population& population,
                            galaxy_ecology::Climate climate,unsigned flora,float water,
                            SettlementProgress settlement=SettlementProgress::Ready){
    if(!population.count){line.progress=0;return false;}
    const unsigned stage=unsigned(line.stage);
    const unsigned bonus=std::min(4u,line.exchanges);
    const float suitability=galaxy_ecology::habitat(populationClimate(line.stage,climate),population.traits,flora+bonus);
    if(line.stage==Stage::Space){
        if(population.count>=80 && suitability>=settlementHabitat)
            line.progress=std::min(expeditionReadiness,line.progress+4u+bonus);
        return false;
    }
    const bool viable=population.count>=stagePopulation[stage] && suitability>=viableHabitat;
    const bool logisticsBlocked=(line.stage==Stage::Tribe || line.stage==Stage::Civilization) &&
        settlement==SettlementProgress::Blocked;
    if(logisticsBlocked)return false;
    if(!viable || habitatRequirement(line.stage,water,climate.atmosphere,flora,suitability)!=Requirement::Met){
        line.progress=line.progress>2?line.progress-2:0;
        return false;
    }
    line.progress+=2u+unsigned(suitability*4.f)+bonus;
    if(line.progress<stageProgress[stage])return false;
    line.stage=Stage(stage+1u);
    line.progress=0;
    return true;
}
inline bool advance(Lineage& line,galaxy_ecology::Population& population,galaxy_ecology::Climate climate,unsigned flora,float water,
                    SettlementProgress settlement=SettlementProgress::Ready,GenerationChanges* report=nullptr){
    if(report)*report={};
    if(!population.count)return false;
    ++line.turns;
    const unsigned bonus=std::min(4u,line.exchanges);
    const auto change=galaxy_ecology::advance(population,populationClimate(line.stage,climate),flora+bonus);
    if(report)report->population=change;
    if(line.stage==Stage::Cell && waterPercent(water)<minimumWaterPercent){
        const auto lost=std::min(6u,population.count);
        population.count-=lost;
        if(report)report->waterDeaths=lost;
    }
    return advanceProgress(line,population,climate,flora,water,settlement);
}
inline bool contact(const Lineage& first,const Lineage& second,unsigned population,unsigned neighbor,
                    uint32_t firstStar,uint32_t secondStar){
    return first.founder && second.founder && first.founder!=second.founder &&
        firstStar!=secondStar && population>=35 && neighbor>=35 &&
        first.stage==Stage::Space && second.stage==Stage::Space;
}
inline bool canSettle(const Lineage& founder,unsigned population,float suitability){
    return founder.stage==Stage::Space && population>=settlementPopulation && suitability>=settlementHabitat;
}
inline std::optional<galaxy_ecology::Climate> settlementPlan(const Lineage& founder,unsigned population,
    galaxy_ecology::Traits traits,galaxy_ecology::Climate climate,unsigned flora,bool playerFounded){
    if(founder.settlements)return {};
    if(canSettle(founder,population,galaxy_ecology::habitat(climate,traits,flora)))return climate;
    if(!playerFounded || founder.progress<expeditionReadiness ||
       climate.atmosphere>=settlementAtmosphere)return {};
    climate.atmosphere=settlementAtmosphere;
    if(canSettle(founder,population,galaxy_ecology::habitat(climate,traits,flora)))return climate;
    return {};
}
inline bool localContact(const Lineage& first,const Lineage& second,unsigned population,
                         unsigned neighbor,uint32_t firstStar,uint32_t secondStar,bool sameGalaxy){
    return sameGalaxy && contact(first,second,population,neighbor,firstStar,secondStar);
}
constexpr bool independentColony(const Lineage& origin,bool playerFounded){
    return playerFounded && origin.settlements>0;
}
}
