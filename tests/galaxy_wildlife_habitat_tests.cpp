#include "../src/galaxy_wildlife.h"

#include <cassert>
#include <iostream>
#include <optional>
#include <sstream>

namespace food=galaxy_food_web;
namespace wildlife=galaxy_wildlife;

namespace {
bool preservesLifetime(unsigned originSlot,unsigned destinationSlot,float age,bool diesAtNextTick){
    using food::Animal;
    food::State originWeb;
    wildlife::State origin,arrivals;
    if(!wildlife::introduce(origin,originWeb,Animal::Herbivore,originSlot,1))return false;
    origin.animals.front().age=age;
    const auto speciesAtDestination=[=](unsigned){return std::optional<unsigned>(destinationSlot);};
    if(!wildlife::transplantHerbivores(origin,arrivals,1,speciesAtDestination) || !origin.animals.empty())return false;

    std::ostringstream saved;
    if(!wildlife::write(saved,arrivals))return false;
    std::istringstream input(saved.str());
    wildlife::State restored;
    if(!wildlife::read(input,restored) || restored.animals.size()!=1 ||
       restored.animals.front().species!=destinationSlot || restored.animals.front().age!=age)return false;

    food::State destinationWeb{0,1,0};
    wildlife::HabitatProfiles profiles{};
    profiles[destinationSlot]=wildlife::HabitatProfile::Synthetic;
    constexpr food::Conditions sterile{{.5f,0.f},0.f};
    const auto result=wildlife::advance(restored,destinationWeb,sterile,.25f,profiles);
    if(diesAtNextTick)return restored.animals.empty() && destinationWeb.herbivores==0 &&
        result.events.size()==1 && result.events.front().cause==wildlife::DeathCause::Age;
    return result.events.empty() && destinationWeb.herbivores==1 &&
        restored.animals.size()==1 && restored.animals.front().age==age+.25f;
}
}

int main(){
    if(!preservesLifetime(2,0,241.f,false) || !preservesLifetime(0,2,239.75f,true)){
        std::cerr<<"Relocation and reload must preserve the animal's original age cutoff\n";
        return 1;
    }
    using food::Animal;
    using wildlife::DeathCause;
    using wildlife::EventKind;
    using wildlife::HabitatProfile;
    constexpr unsigned syntheticSpecies=3,hardySpecies=4,standardSpecies=5;
    constexpr food::Conditions sterile{{.5f,0.f},0.f};
    constexpr food::Conditions inhospitable{{.5f,.25f},.20f};
    wildlife::HabitatProfiles profiles{};
    profiles[syntheticSpecies]=HabitatProfile::Synthetic;
    profiles[hardySpecies]=HabitatProfile::Hardy;

    food::State web;
    wildlife::State colony;
    assert(wildlife::introduce(colony,web,Animal::Herbivore,syntheticSpecies,2));
    assert(wildlife::introduce(colony,web,Animal::Herbivore,standardSpecies,1));
    assert(wildlife::matches(colony,web));
    assert(colony.animals.front().species==syntheticSpecies);
    assert(colony.animals.back().species==standardSpecies);
    const auto standardId=colony.animals.back().id;
    const auto childId=colony.nextId;
    assert(standardId>colony.animals.front().id && childId==standardId+1);
    for(auto& animal:colony.animals){
        animal.x=animal.y=0.f;
        animal.age=12.f;
        animal.hunger=.96f;
        animal.breedingCooldown=0.f;
    }
    colony.animals.back().health=.01f;
    const auto birth=wildlife::advance(colony,web,sterile,.25f,profiles);
    assert(birth.changes.herbivoreBirths==1 && web.herbivores==3);
    assert(birth.changes.grazed==0 && web.plants==0);
    assert(colony.animals.back().species==syntheticSpecies && colony.animals.back().id==childId);
    assert(colony.animals.back().lifespanSeconds==252);
    assert(std::none_of(colony.animals.begin(),colony.animals.end(),[standardId](const auto& animal){
        return animal.id==standardId;
    }));
    assert(wildlife::matches(colony,web));
    for(unsigned i=0;i<20;++i)wildlife::advance(colony,web,sterile,4.f,profiles);
    assert(web.herbivores>3 && wildlife::matches(colony,web));

    food::State marginalWeb;
    wildlife::State marginal;
    assert(wildlife::introduce(marginal,marginalWeb,Animal::Herbivore,hardySpecies,1));
    assert(wildlife::introduce(marginal,marginalWeb,Animal::Herbivore,standardSpecies,1));
    for(auto& animal:marginal.animals){
        animal.health=.01f;
        animal.hunger=.10f;
    }
    const auto exposed=wildlife::advance(marginal,marginalWeb,inhospitable,.25f,profiles);
    assert(exposed.events.size()==1 && exposed.events.front().cause==DeathCause::Habitat);
    assert(marginal.animals.size()==1 && marginal.animals.front().species==hardySpecies);
    marginal.animals.front().hunger=.96f;
    const auto unfed=wildlife::advance(marginal,marginalWeb,inhospitable,.25f,profiles);
    assert(unfed.events.size()==1 && unfed.events.front().cause==DeathCause::Starvation);

    food::State huntedWeb;
    wildlife::State hunted;
    assert(wildlife::introduce(hunted,huntedWeb,Animal::Herbivore,syntheticSpecies,1));
    assert(wildlife::introduce(hunted,huntedWeb,Animal::Predator,syntheticSpecies,1));
    for(auto& animal:hunted.animals)animal.x=animal.y=0.f;
    hunted.animals.back().hunger=.96f;
    const auto preyId=hunted.animals.front().id;
    const auto predatorId=hunted.animals.back().id;
    const auto predation=wildlife::advance(hunted,huntedWeb,sterile,.25f,profiles);
    assert(predation.changes.hunted==1 && !huntedWeb.herbivores && huntedWeb.predators==1);
    assert(std::any_of(predation.events.begin(),predation.events.end(),[preyId,predatorId](const auto& event){
        return event.kind==EventKind::Death && event.cause==DeathCause::Predation &&
            event.id==preyId && event.otherId==predatorId;
    }));
    assert(wildlife::matches(hunted,huntedWeb));

    assert(wildlife::introduce(hunted,huntedWeb,Animal::Predator,syntheticSpecies,1));
    for(auto& animal:hunted.animals){
        animal.x=animal.y=0.f;
        animal.age=12.f;
        animal.breedingCooldown=0.f;
        animal.actionCooldown=0.f;
    }
    const auto predatorBirth=wildlife::advance(hunted,huntedWeb,sterile,.25f,profiles);
    assert(predatorBirth.changes.predatorBirths==1 && !predatorBirth.changes.hunted);
    assert(wildlife::matches(hunted,huntedWeb));

    const auto before=huntedWeb;
    assert(!wildlife::introduce(hunted,huntedWeb,Animal::Predator,syntheticSpecies,food::maximumPredators));
    hunted.nextId=std::numeric_limits<uint32_t>::max()-1;
    const auto nextId=hunted.nextId;
    const auto random=hunted.random;
    assert(!wildlife::introduce(hunted,huntedWeb,Animal::Predator,syntheticSpecies,2));
    assert(!wildlife::introduce(hunted,huntedWeb,Animal::Herbivore,wildlife::maximumSpeciesIndex+1,1));
    assert(!wildlife::introduce(hunted,huntedWeb,Animal::Herbivore,syntheticSpecies,0));
    assert(huntedWeb==before && hunted.nextId==nextId && hunted.random==random && wildlife::matches(hunted,huntedWeb));

    food::State managedPlantWeb{20,1,0,0,0};
    auto grazer=wildlife::initial(managedPlantWeb,17);
    grazer.animals.front().x=wildlife::plantSites.front().x;
    grazer.animals.front().y=wildlife::plantSites.front().y;
    grazer.animals.front().hunger=.9f;
    const auto grazing=wildlife::advance(grazer,managedPlantWeb,inhospitable,4.f,profiles,false);
    assert(grazing.changes.grazed>0 && managedPlantWeb.plants==20-grazing.changes.grazed);
    assert(!grazing.changes.plantGrowth && !grazing.changes.plantDeaths && managedPlantWeb.supplies==1);
}
