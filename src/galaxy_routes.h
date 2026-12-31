#pragma once

#include "galaxy_expedition.h"
#include "galaxy_selection.h"
#include <map>
#include <set>

namespace galaxy_expedition {
constexpr uint32_t systemID(uint32_t planet){return planet&0x00ffffff;}

enum class Outcome { Travelling, OriginLost, TargetLost, ConditionsChanged, Settled, AtmospherePrepared };

// One instance per generation. Resume all existing flights before offering new routes.
class Routes {
    std::set<uint32_t> incoming;

    template<class World,class Flora>
    static std::optional<galaxy_ecology::Climate> plan(const World& source,unsigned population,
                                                        const World& target,Flora flora,bool reserved,bool sameSystem){
        const TargetState state{target.destroyed,target.population.count!=0,
            reserved,target.galaxy==source.galaxy,sameSystem};
        if(!available(state))return {};
        return galaxy_evolution::settlementPlan(source.lineage,population,source.population.traits,
                                                target.climate,flora(target),source.playerFounded);
    }

public:
    template<class World,class Flora,class Distance>
    std::optional<uint32_t> launch(uint32_t origin,World& source,unsigned population,
                                   const std::map<uint32_t,World>& worldsByPlanetId,Flora flora,Distance distance){
        using namespace galaxy_evolution;
        if(!origin || source.destroyed || source.lineage.stage!=Stage::Space || source.flight ||
           source.lineage.settlements || population<settlementPopulation)return {};
        DestinationChoice choice;
        for(const auto& [id,world]:worldsByPlanetId){
            if(!id)continue; // The campaign reader rejects either endpoint of a flight with ID zero.
            const auto climate=plan(source,population,world,flora,incoming.count(id)!=0,systemID(id)==systemID(origin));
            if(climate)choice.consider(id,climate->atmosphere>world.climate.atmosphere,distance(origin,id));
        }
        const auto destination=choice.destination();
        if(destination){
            incoming.insert(*destination);
            source.flight=Flight{origin,*destination};
        }
        return destination;
    }

    template<class World,class Flora>
    Outcome resume(World& source,unsigned population,World* target,Flora flora){
        using namespace galaxy_evolution;
        const auto id=source.flight->destination;
        const bool supported=!source.destroyed && source.lineage.stage==Stage::Space &&
            population>=settlementPopulation;
        std::optional<galaxy_ecology::Climate> climate;
        if(supported && target)
            climate=plan(source,population,*target,flora,false,systemID(id)==systemID(source.flight->origin));
        const auto step=advance(*source.flight,true,climate.has_value());
        if(step==Step::Travelling){
            incoming.insert(id);
            return Outcome::Travelling;
        }
        source.flight.reset();
        if(!supported)return Outcome::OriginLost;
        if(!target)return Outcome::TargetLost;
        if(step==Step::Aborted)return Outcome::ConditionsChanged;

        const bool prepared=climate->atmosphere>target->climate.atmosphere;
        ++source.lineage.settlements;
        if(source.playerFounded)source.playerExpansion=true;
        target->climate=*climate;
        target->lineage=source.lineage;
        target->lineage.turns=target->lineage.progress=target->lineage.settlements=0;
        target->playerColony=source.playerFounded || source.playerColony;
        target->playerFounded=false;
        target->cell=source.cell;
        target->species=source.species;
        // The previous population may have left extinct branches in the save.
        target->generation=0;
        target->playerHerd.reset();
        target->ecosystem={};
        target->society={};
        galaxy_ecology::found(target->population,source.population.traits);
        if(target->lineage.fromCell){
            target->ecosystem.random=id?id:1;
            auto& branch=target->ecosystem.branches[unsigned(target->cell)];
            branch=source.ecosystem.branches[*galaxy_selection::leader(source.ecosystem)];
            branch.count=target->population.count;
            branch.progress=0;
        }
        return prepared?Outcome::AtmospherePrepared:Outcome::Settled;
    }
};
}
