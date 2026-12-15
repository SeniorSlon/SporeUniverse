#include "../src/galaxy_routes.h"
#include "../src/galaxy_society.h"

#include <cassert>
#include <limits>

struct TestWorld {
    bool destroyed=false,playerFounded=false;
    uint32_t galaxy=1;
    struct Species {uint32_t instanceID=0;} species;
    galaxy_ecology::Climate climate{.5f,.8f};
    galaxy_ecology::Population population;
    galaxy_evolution::Lineage lineage;
    galaxy_evolution::Seed cell=galaxy_evolution::Seed::Ocean;
    galaxy_selection::Ecosystem ecosystem;
    galaxy_society::State society;
    std::optional<galaxy_expedition::Flight> flight;
};

void testRoutes(){
    using namespace galaxy_expedition;
    constexpr uint32_t first=1,second=2,target=3;
    constexpr unsigned population=galaxy_evolution::settlementPopulation;
    std::map<uint32_t,TestWorld> worlds;
    for(auto id:{first,second}){
        auto& world=worlds[id];
        world.population.count=population;
        world.species.instanceID=id;
        world.lineage.stage=galaxy_evolution::Stage::Space;
        world.lineage.founder=id;
    }
    auto& source=worlds.at(first);
    auto& other=worlds.at(second);
    auto& colony=worlds[target];
    const auto flora=[](const TestWorld&){return 6u;};
    const auto distance=[](uint32_t,uint32_t id){return float(id);};
    Routes departures;
    assert(departures.launch(first,source,population,worlds,flora,distance)==target);
    assert(!departures.launch(second,other,population,worlds,flora,distance));
    assert(!other.flight && !colony.population.count);

    auto occupied=colony;
    occupied.playerFounded=true;
    occupied.population.count=12;
    occupied.species.instanceID=9;
    auto cancelled=source;
    assert(Routes{}.resume(cancelled,population,&occupied,flora)==Outcome::ConditionsChanged);
    assert(!cancelled.flight && !cancelled.lineage.settlements);
    assert(occupied.playerFounded && occupied.species.instanceID==9 && occupied.population.count==12);
    auto unsupported=source;
    assert(Routes{}.resume(unsupported,population-1,&colony,flora)==Outcome::OriginLost);
    assert(!unsupported.flight);
    auto lost=source;
    TestWorld* missing=nullptr;
    assert(Routes{}.resume(lost,population,missing,flora)==Outcome::TargetLost);
    assert(!lost.flight);

    for(unsigned turn=1;turn<travelGenerations;++turn){
        Routes routes;
        assert(routes.resume(source,population,&colony,flora)==Outcome::Travelling);
        assert(!routes.launch(second,other,population,worlds,flora,distance));
        assert(!colony.population.count && !source.lineage.settlements);
    }
    Routes arrival;
    assert(arrival.resume(source,population,&colony,flora)==Outcome::Settled);
    assert(!source.flight && source.lineage.settlements==1 && !other.lineage.settlements);
    assert(colony.population.count && colony.lineage.founder==first && !colony.lineage.settlements);
    assert(!arrival.launch(second,other,population,worlds,flora,distance));

    worlds[target]=TestWorld{};
    colony.climate.atmosphere=0.f;
    other.playerFounded=true;
    other.lineage.progress=galaxy_evolution::expeditionReadiness;
    constexpr uint32_t farther=4;
    worlds.emplace(farther,TestWorld{});
    assert(arrival.launch(second,other,population,worlds,flora,distance)==farther);
    worlds.erase(farther);
    other.flight.reset();
    Routes prepared;
    assert(prepared.launch(second,other,population,worlds,flora,distance)==target);
    other.flight->elapsed=travelGenerations-1;
    assert(Routes{}.resume(other,population,&colony,flora)==Outcome::AtmospherePrepared);
    assert(colony.climate.atmosphere==galaxy_evolution::settlementAtmosphere);
}

int main(){
    testRoutes();
    using namespace galaxy_expedition;
    constexpr uint32_t origin=1,destination=2;

    const TargetState emptyWorld{false,false,false,true,false};
    assert(available(emptyWorld));
    for(auto flag:{&TargetState::destroyed,&TargetState::inhabited,&TargetState::reserved,
                   &TargetState::sameGalaxy,&TargetState::sameSystem}){
        auto unavailable=emptyWorld;
        unavailable.*flag=!(unavailable.*flag);
        assert(!available(unavailable));
    }

    DestinationChoice choice;
    choice.consider(2,false,std::numeric_limits<float>::quiet_NaN());
    choice.consider(3,true,std::numeric_limits<float>::infinity());
    assert(!choice.destination());
    choice.consider(2,true,1.f);
    assert(choice.destination()==2u);
    choice.consider(3,false,9.f);
    choice.consider(4,true,0.f);
    assert(choice.destination()==3u);
    choice.consider(5,false,4.f);
    choice.consider(6,false,4.f);
    assert(choice.destination()==5u);

    Flight flight{origin,destination};
    assert(valid(flight));
    assert(progress(flight)==0.f);
    assert(advance(flight,true,true)==Step::Travelling);
    assert(progress(flight)==.25f);
    assert(progress(flight,.5f)==.375f);
    assert(progress(flight)==.25f);

    const auto saved=flight;
    Flight resumed{saved.origin,saved.destination,saved.elapsed};
    assert(advance(resumed,false,true)==Step::Travelling);
    assert(progress(resumed,.5f)==.375f);
    assert(advance(resumed,true,true)==Step::Travelling);
    assert(progress(resumed)==.5f);
    assert(advance(resumed,true,true)==Step::Travelling);

    auto blockedAtArrival=resumed;
    assert(advance(blockedAtArrival,false,false)==Step::Travelling);
    assert(advance(blockedAtArrival,true,false)==Step::Aborted);
    assert(progress(blockedAtArrival)==.75f);

    assert(advance(resumed,true,true)==Step::Arrived);
    assert(progress(resumed)==1.f);
    assert(!valid(resumed));
    assert(advance(resumed,true,true)!=Step::Arrived);

    assert(!valid(Flight{origin,origin}));
    assert(!valid(Flight{0,destination}));
    assert(!valid(Flight{origin,0}));
    assert(!valid(Flight{origin,destination,travelGenerations+1}));
}
