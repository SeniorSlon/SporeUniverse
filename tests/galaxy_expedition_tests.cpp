#include "../src/galaxy_routes.h"
#include "../src/galaxy_society.h"

#include <cassert>
#include <limits>

struct TestWorld {
    bool destroyed=false,playerFounded=false,playerColony=false,playerExpansion=false;
    uint32_t galaxy=1;
    unsigned generation=0;
    std::optional<unsigned> playerHerd;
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
    // A dead species still has a model and a history, but no inhabitants.
    colony.species.instanceID=9;
    colony.generation=37;
    colony.playerFounded=true;
    colony.lineage.fromCell=true;
    colony.ecosystem.random=target;
    colony.ecosystem.branches.front().attack=galaxy_selection::maximumTrait;
    colony.population.count=1;
    colony.ecosystem.branches.front().count=1;
    assert(!Routes{}.launch(first,source,population,worlds,flora,distance));
    colony.population.count=0;
    colony.ecosystem.branches.front().count=0;
    colony.climate.temperature=0.f;
    assert(!Routes{}.launch(first,source,population,worlds,flora,distance) && !source.flight);
    colony.climate.temperature=source.population.traits.temperature;
    // A finite distance must not create a flight that the campaign reader cannot resume.
    auto invalidOrigin=source;
    assert(!Routes{}.launch(0,invalidOrigin,population,worlds,flora,distance) && !invalidOrigin.flight);
    worlds.emplace(0,colony);
    Routes departures;
    assert(departures.launch(first,source,population,worlds,flora,distance)==target);
    assert(!departures.launch(second,other,population,worlds,flora,distance));
    assert(!other.flight && !colony.population.count);
    worlds.erase(0);

    // A legacy record may contain two different planet IDs for the same star.
    constexpr uint32_t neighbour=first|(1u<<24);
    static_assert(neighbour!=first && systemID(neighbour)==systemID(first));
    for(unsigned elapsed=0;elapsed<travelGenerations;++elapsed){
        auto local=source;
        local.playerFounded=true;
        local.flight=Flight{first,neighbour,elapsed};
        const auto result=Routes{}.resume(local,population,&colony,flora);
        assert(result==Outcome::ConditionsChanged);
        assert(!local.flight && !local.lineage.settlements && !local.playerExpansion);
        assert(!colony.population.count && colony.species.instanceID==9 && colony.generation==37);
    }
    auto occupied=colony;
    occupied.playerFounded=true;
    occupied.lineage.fromCell=false;
    occupied.ecosystem={};
    occupied.population.count=12;
    occupied.species.instanceID=9;
    auto cancelled=source;
    cancelled.playerFounded=true;
    assert(Routes{}.resume(cancelled,population,&occupied,flora)==Outcome::ConditionsChanged);
    assert(!cancelled.flight && !cancelled.lineage.settlements);
    assert(cancelled.playerFounded && !cancelled.playerColony && !cancelled.playerExpansion);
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
    auto late=source;
    auto resettled=colony;
    constexpr unsigned newModel=17,newSeed=93;
    resettled.species.instanceID=newModel;
    resettled.cell=galaxy_evolution::Seed::Frost;
    galaxy_evolution::found(resettled.lineage,resettled.population,resettled.cell,target);
    resettled.generation=0;
    resettled.ecosystem=galaxy_selection::found(resettled.cell,newSeed,resettled.population.count);
    auto& branches=resettled.ecosystem.branches;
    for(unsigned i=0;i<branches.size();++i)branches[i].cellModel={newModel+i,1,2};
    const auto residents=branches;
    assert(Routes{}.resume(late,population,&resettled,flora)==Outcome::ConditionsChanged);
    assert(!late.flight && !late.lineage.settlements);
    assert(resettled.species.instanceID==newModel && !resettled.generation && resettled.playerFounded);
    assert(resettled.lineage.fromCell && resettled.lineage.founder==target && !resettled.playerHerd);
    assert(resettled.population.count==12 && resettled.ecosystem.random==newSeed);
    assert(galaxy_selection::valid(resettled.ecosystem) && branches.size()==residents.size());
    assert(galaxy_selection::population(resettled.ecosystem)==resettled.population.count);
    for(unsigned i=0;i<branches.size();++i){
        assert(branches[i].count==residents[i].count && branches[i].cellModel==residents[i].cellModel);
        assert(branches[i].seed==residents[i].seed && branches[i].stage==resettled.lineage.stage);
    }
    const auto leader=galaxy_selection::leader(resettled.ecosystem);
    assert(leader && branches[*leader].seed==resettled.cell && branches[*leader].progress==resettled.lineage.progress);
    auto withHerd=resettled;
    withHerd.playerHerd=leader;
    withHerd.generation=2;
    auto& herd=withHerd.ecosystem.branches[*leader];
    withHerd.lineage.stage=herd.stage=galaxy_evolution::Stage::Creature;
    herd.landModel={newModel,1,2};
    const auto landModel=herd.landModel;
    const auto rivalSlot=(*leader+1)%withHerd.ecosystem.branches.size();
    auto& rival=withHerd.ecosystem.branches[rivalSlot];
    rival.stage=herd.stage;
    rival.landModel={newModel+1,1,2};
    rival.count=16;
    withHerd.population.count=galaxy_selection::population(withHerd.ecosystem);
    const auto herds=withHerd.ecosystem.branches;
    assert(galaxy_selection::leader(withHerd.ecosystem)==rivalSlot && withHerd.playerHerd!=rivalSlot);
    auto retry=source;
    assert(Routes{}.resume(retry,population,&withHerd,flora)==Outcome::ConditionsChanged);
    assert(!retry.flight && !retry.lineage.settlements);
    assert(withHerd.generation==2 && withHerd.playerFounded && withHerd.playerHerd==leader);
    assert(galaxy_selection::population(withHerd.ecosystem)==withHerd.population.count);
    assert(withHerd.ecosystem.branches.size()==herds.size());
    for(unsigned i=0;i<herds.size();++i){
        const auto& current=withHerd.ecosystem.branches[i];
        assert(current.count==herds[i].count && current.landModel==herds[i].landModel);
        assert(current.stage==herds[i].stage && current.cellModel==herds[i].cellModel);
    }
    const auto& remaining=withHerd.ecosystem.branches[*leader];
    assert(remaining.count==residents[*leader].count && remaining.landModel==landModel);
    assert(remaining.stage==galaxy_evolution::Stage::Creature && remaining.stage==withHerd.lineage.stage);
    auto evolved=source;
    evolved.lineage.fromCell=true;
    evolved.ecosystem.random=first;
    evolved.cell=galaxy_evolution::Seed::Frost;
    const auto frost=unsigned(evolved.cell);
    auto& crew=evolved.ecosystem.branches[frost];
    crew.stage=evolved.lineage.stage;
    crew.count=population;
    crew.landModel=landModel;
    auto former=colony;
    former.ecosystem.branches.emplace_back();
    assert(Routes{}.resume(evolved,population,&former,flora)==Outcome::Settled);
    assert(former.ecosystem.branches.size()==galaxy_selection::founderCount);
    assert(former.ecosystem.random==target && !former.playerHerd && !former.playerFounded);
    assert(galaxy_selection::valid(former.ecosystem));
    assert(galaxy_selection::population(former.ecosystem)==former.population.count);
    assert(former.cell==evolved.cell && galaxy_selection::leader(former.ecosystem)==frost);
    assert(former.ecosystem.branches[frost].stage==galaxy_evolution::Stage::Space);
    assert(former.ecosystem.branches[frost].landModel==landModel);
    Routes arrival;
    assert(arrival.resume(source,population,&colony,flora)==Outcome::Settled);
    assert(!source.flight && source.lineage.settlements==1 && !other.lineage.settlements);
    assert(colony.population.count && colony.lineage.founder==first && !colony.lineage.settlements);
    assert(colony.species.instanceID==first && !colony.playerFounded && !colony.generation);
    assert(!colony.ecosystem.random && !colony.ecosystem.branches.front().attack);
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
    assert(other.playerExpansion && colony.playerColony && !colony.playerFounded && !colony.playerExpansion);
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
