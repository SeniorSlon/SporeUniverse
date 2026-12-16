#include "../src/galaxy_ecology.h"
#include "../src/galaxy_food_web.h"
#include "../src/galaxy_wildlife.h"
#include <cassert>
#include <optional>
#include <sstream>
using namespace galaxy_ecology;
namespace food=galaxy_food_web;
namespace wild=galaxy_wildlife;

namespace {
void wildlifeTests(){
    using food::Animal;
    using wild::EventKind;
    constexpr food::Conditions habitat{{.5f,.65f},.45f};
    const auto saw=[](const auto& result,EventKind kind){
        return std::any_of(result.events.begin(),result.events.end(),[kind](const auto& event){return event.kind==kind;});
    };
    const auto encoded=[](const wild::State& state){
        std::ostringstream out;
        wild::write(out,state);
        return out.str();
    };

    food::State isolated{0,2,0};
    auto starving=wild::initial(isolated,17);
    const auto noFood=wild::advance(starving,isolated,habitat,4.f);
    assert(!saw(noFood,EventKind::Feed) && starving.animals.size()==2 && starving.animals.front().hunger>.1f);
    unsigned starvationDeaths=0;
    for(int i=0;i<60 && isolated.herbivores;++i){
        const auto step=wild::advance(starving,isolated,habitat,4.f);
        starvationDeaths+=unsigned(std::count_if(step.events.begin(),step.events.end(),[](const auto& event){
            return event.kind==EventKind::Death && event.cause==wild::DeathCause::Starvation;
        }));
    }
    assert(starvationDeaths==2);
    assert(starving.animals.empty() && !isolated.herbivores);
    const auto savedNext=starving.nextId;
    wild::advance(starving,isolated,habitat,4.f);
    assert(starving.animals.empty() && starving.nextId==savedNext);

    food::State habitatFood{100,2,1};
    auto wildlife=wild::initial(habitatFood,21);
    assert(wild::valid(wildlife) && wildlife.animals.size()==3);
    auto& grazer=wildlife.animals.front();
    grazer.x=wild::plantSites[0].x;
    grazer.y=wild::plantSites[0].y;
    grazer.hunger=.95f;
    grazer.actionCooldown=0.f;
    auto& prey=wildlife.animals[1];
    auto& predator=wildlife.animals[2];
    prey.x=predator.x=.8f;
    prey.y=predator.y=.8f;
    predator.hunger=.95f;
    predator.actionCooldown=0.f;
    const auto preyId=prey.id;
    const auto hunterId=predator.id;
    const auto result=wild::advance(wildlife,habitatFood,habitat,.25f);
    assert(saw(result,EventKind::Feed) && saw(result,EventKind::Hunt) && saw(result,EventKind::Death));
    assert(result.changes.hunted==1 && result.changes.grazed==1 && habitatFood.herbivores==1);
    assert(std::none_of(wildlife.animals.begin(),wildlife.animals.end(),[=](const auto& a){return a.id==preyId;}));
    assert(std::any_of(result.events.begin(),result.events.end(),[=](const auto& e){
        return e.kind==EventKind::Hunt && e.id==hunterId && e.otherId==preyId;
    }));
    assert(std::any_of(result.events.begin(),result.events.end(),[=](const auto& e){
        return e.kind==EventKind::Death && e.id==preyId && e.otherId==hunterId &&
            e.cause==wild::DeathCause::Predation;
    }));

    food::State exposed{30,1,0};
    auto cold=wild::initial(exposed,17);
    cold.animals.front().health=.01f;
    cold.animals.front().hunger=.1f;
    constexpr food::Conditions harsh{{.05f,.2f},0.f};
    const auto coldResult=wild::advance(cold,exposed,harsh,.25f);
    assert(coldResult.events.size()==1 && coldResult.events.front().cause==wild::DeathCause::Habitat);
    assert(!exposed.herbivores && cold.animals.empty());

    food::State longLived{30,1,0};
    auto old=wild::initial(longLived,17);
    old.animals.front().age=239.9f;
    old.animals.front().hunger=.1f;
    const auto ageResult=wild::advance(old,longLived,habitat,.25f);
    assert(ageResult.events.size()==1 && ageResult.events.front().cause==wild::DeathCause::Age);
    assert(!longLived.herbivores && old.animals.empty());

    const auto saved=encoded(wildlife);
    wild::State returned;
    std::istringstream in(saved);
    assert(wild::read(in,returned) && encoded(returned)==saved);
    auto restoredFood=habitatFood;
    wild::advance(wildlife,habitatFood,habitat,2.f);
    wild::advance(returned,restoredFood,habitat,2.f);
    assert(encoded(wildlife)==encoded(returned) && habitatFood==restoredFood);
    std::istringstream invalid("0 1 0 0 0");
    assert(!wild::read(invalid,returned) && encoded(returned)==encoded(wildlife));
    auto malformed=returned;
    malformed.animals[1].id=malformed.animals.front().id;
    std::ostringstream rejected;
    assert(!wild::write(rejected,malformed) && rejected.str().empty());
    auto staleProjection=restoredFood;
    ++staleProjection.herbivores;
    const auto noPartialUpdate=encoded(returned);
    assert(wild::advance(returned,staleProjection,habitat,4.f).events.empty() && encoded(returned)==noPartialUpdate);

    food::State fertile{130,2,0};
    auto herd=wild::initial(fertile,37);
    for(auto& a:herd.animals){
        a.x=a.y=0.f;
        a.age=12.f;
        a.hunger=.1f;
        a.breedingCooldown=0.f;
        a.species=7;
    }
    const auto next=herd.nextId;
    const auto birth=wild::advance(herd,fertile,habitat,.25f);
    assert(saw(birth,EventKind::Birth) && birth.changes.herbivoreBirths==1 && fertile.herbivores==3);
    assert(herd.animals.back().id==next && herd.animals.back().species==7);
    assert(!saw(wild::advance(herd,fertile,habitat,.25f),EventKind::Birth));
    const auto first=herd.animals.front().id;
    fertile.herbivores=2;
    wild::reconcile(herd,fertile);
    assert(herd.animals.size()==2 && herd.animals.front().id==first && herd.nextId==next+1);
    fertile.herbivores=3;
    wild::reconcile(herd,fertile);
    assert(herd.animals.size()==3 && herd.animals.back().id==next+1);

    auto balancedFood=food::initial(9,9);
    auto balanced=wild::initial(balancedFood,23);
    unsigned hunts=0,births=0;
    for(int generation=0;generation<100;++generation){
        const auto tick=wild::advance(balanced,balancedFood,habitat,4.f);
        hunts+=tick.changes.hunted;
        births+=tick.changes.herbivoreBirths+tick.changes.predatorBirths;
        assert(wild::matches(balanced,balancedFood) && wild::valid(balanced) && food::valid(balancedFood));
        assert(balancedFood.plants && balancedFood.herbivores && balancedFood.predators);
    }
    assert(hunts>0 && births>0);
}

void herdTransferTests(){
    using food::Animal;
    constexpr unsigned groupSize=2, sourceSpecies=7, targetSpecies=3;
    const food::State sourceFood{55,4,1}, targetFood{90,1,1};
    auto source=wild::initial(sourceFood,16);
    auto target=wild::initial(targetFood,21);
    auto& selected=source.animals[2];
    selected.species=sourceSpecies;
    selected.age=30.f;
    selected.hunger=.8f;
    selected.health=.6f;
    selected.behavior=wild::Behavior::Fleeing;
    const auto expected=selected;
    const auto firstNewId=target.nextId;
    const auto mapping=[=](unsigned species)->std::optional<unsigned>{
        if(species==sourceSpecies)return targetSpecies;
        return species;
    };
    const auto checkUnchanged=[&](){
        assert(wild::matches(source,sourceFood) && wild::matches(target,targetFood));
        assert(source.animals[2].id==expected.id && source.animals[2].hunger==expected.hunger);
        assert(target.nextId==firstNewId);
    };
    const auto oneAvailableSpecies=[=](unsigned species)->std::optional<unsigned>{
        if(species==sourceSpecies)return targetSpecies;
        return {};
    };
    assert(!wild::transplantHerbivores(source,target,groupSize,oneAvailableSpecies));
    checkUnchanged();
    assert(!wild::transplantHerbivores(source,target,sourceFood.herbivores+1,mapping));
    checkUnchanged();
    assert(wild::transplantHerbivores(source,target,groupSize,mapping));
    assert(wild::count(source,Animal::Herbivore)==sourceFood.herbivores-groupSize);
    assert(wild::count(target,Animal::Herbivore)==targetFood.herbivores+groupSize);
    assert(source.animals[2].animal==Animal::Predator && wild::valid(source) && wild::valid(target));
    const auto& arrived=target.animals[3];
    assert(arrived.id==firstNewId+1 && arrived.species==targetSpecies);
    assert(arrived.age==expected.age && arrived.hunger==expected.hunger && arrived.health==expected.health);
    assert(arrived.behavior==wild::Behavior::Roaming);
    std::ostringstream saved;
    assert(wild::write(saved,target));
    std::istringstream input(saved.str());
    wild::State restored;
    assert(wild::read(input,restored) && restored.animals[3].id==firstNewId+1 &&
        restored.animals[3].species==targetSpecies && restored.animals[3].age==expected.age);
}

void foragingTests(){
    unsigned plants=3;
    const auto emptyHerd=food::forage(plants,0);
    assert(!emptyHerd.eaten && !emptyHerd.deaths && plants==3);
    const auto fed=food::forage(plants,13);
    assert(fed.eaten==2 && !fed.deaths && plants==1);
    const auto shortage=food::forage(plants,19);
    assert(shortage.eaten==1 && shortage.deaths==2 && !plants);
    const auto starving=food::forage(plants,6);
    assert(!starving.eaten && starving.deaths==1 && !plants);
}

void foodWebTests(){
    constexpr food::Conditions fertile{{.5f,.65f},.45f};
    constexpr food::Conditions dry{{.5f,.65f},0.f};
    constexpr food::Conditions toxic{{1.f,.02f},0.f};
    auto world=food::initial(9,9);
    assert(food::valid(world) && world.plants && world.herbivores && world.predators);
    assert(!food::initial(0,0).herbivores);
    assert(!food::initial(0,0).plants);
    assert(!food::valid(food::State{food::maximumPlants+1}));

    const auto copy=world;
    assert(food::advance(world,{{.5f,.65f},-1.f})==food::Changes{} && world==copy);
    const auto prediction=food::forecast(world,fertile);
    assert(world==copy);
    const auto turn=food::advance(world,fertile);
    assert(prediction==turn && turn.grazed && turn.fedHerbivores && turn.hunted);
    assert(world.plants+turn.grazed+turn.plantDeaths==copy.plants+turn.plantGrowth);
    assert(world.herbivores+turn.herbivoreDeaths+turn.hunted==copy.herbivores+turn.herbivoreBirths);
    assert(world.predators+turn.predatorDeaths==copy.predators+turn.predatorBirths);
    for(int i=0;i<160;++i){
        food::advance(world,fertile);
        assert(food::valid(world));
        assert(world.plants && world.herbivores && world.predators);
    }

    auto stressed=food::initial(3,3);
    for(int i=0;i<80;++i)food::advance(stressed,toxic);
    assert(!stressed.plants && !stressed.herbivores && !stressed.predators);
    food::advance(stressed,fertile);
    assert(!stressed.plants && !stressed.herbivores && !stressed.predators);
    assert(food::intervene(stressed,food::Intervention::RestorePlants));
    assert(stressed.plants && stressed.supplies<food::maximumSupplies);

    auto restored=food::initial(1,3);
    restored.plants=2;
    auto depleted=restored;
    assert(food::intervene(restored,food::Intervention::RestorePlants));
    assert(food::advance(restored,dry).herbivoreDeaths<food::advance(depleted,dry).herbivoreDeaths);
    auto starved=food::initial(2,3);
    starved.supplies=0;
    const auto before=starved;
    assert(!food::intervene(starved,food::Intervention::RestorePlants) && starved==before);
    for(int i=0;i<4;++i)food::advance(starved,fertile);
    assert(food::intervene(starved,food::Intervention::Adapt) && starved.adaptation==1);
    auto adaptable=food::initial(9,9);
    auto unchangedClimate=adaptable;
    assert(food::intervene(adaptable,food::Intervention::Adapt));
    constexpr food::Conditions hot{{.95f,.65f},.45f};
    assert(food::advance(adaptable,hot).herbivoreDeaths<food::advance(unchangedClimate,hot).herbivoreDeaths);

    auto destination=food::initial(3,0);
    auto origin=food::initial(9,9);
    const auto sourceCount=origin.herbivores;
    const auto unchangedDest=destination;
    assert(!food::relocate(origin,destination,toxic) && destination==unchangedDest && origin.herbivores==sourceCount);
    assert(!food::relocate(origin,origin,fertile) && origin.herbivores==sourceCount);
    assert(!food::relocate(origin,destination,fertile,food::Animal::Predator) && !destination.predators);
    auto smallHerd=origin;
    smallHerd.herbivores=2;
    assert(!food::relocate(smallHerd,destination,fertile) && smallHerd.herbivores==2 && !destination.herbivores);
    const auto moved=food::relocate(origin,destination,fertile);
    assert(moved && destination.herbivores==moved && origin.herbivores+moved==sourceCount);
    const auto afterRelocation=destination.herbivores;
    assert(afterRelocation && food::recordDeath(destination,food::Animal::Herbivore)==1);
    assert(destination.herbivores+1==afterRelocation);
    assert(food::recordDeath(destination,food::Animal::Herbivore,food::maximumHerbivores)==afterRelocation-1);
    assert(!destination.herbivores && !food::recordDeath(destination,food::Animal::Herbivore));
}
}

int main(){
    wildlifeTests();
    herdTransferTests();
    foragingTests();
    foodWebTests();
    assert(!climateChanged({.5f,.5f},{.5f,.5f}));
    assert(climateChanged({.5f,.5f},{.8f,.5f}));
    Population empty;
    advance(empty,{.5f,.5f},12);
    assert(empty.count==0);
    Population temperate, cool, hostile;
    for(auto* world:{&temperate,&cool,&hostile})found(*world,{.5f,2});
    for(int i=0;i<16;++i){
        advance(temperate,{.5f,.65f},8);
        advance(cool,{.23f,.62f},7);
        advance(hostile,{1.f,.04f},0);
    }
    assert(temperate.count>60 && temperate.adaptations==0);
    assert(cool.count>=12 && cool.adaptations>0 && cool.traits.temperature<.5f);
    assert(hostile.count==0);
    const auto dead=hostile;
    advance(hostile,{.5f,.65f},8);
    assert(hostile.count==dead.count);
    assert(!valid(Population{105,0,{.5f,2}}));
    assert(valid(temperate) && valid(cool));
    const Asset a{1,2,3},b{2,2,3},c{3,2,3};
    assert(uniqueSavedAsset({a},{a},false)==Asset{});
    assert(uniqueSavedAsset({a},{a,b},false)==Asset{});
    assert(uniqueSavedAsset({a},{a,b},true)==b);
    assert(uniqueSavedAsset({a},{a,b,c},true)==Asset{});
}
