#pragma once

#include "galaxy_species_habitat.h"
#include <array>
#include <istream>
#include <limits>
#include <ostream>

namespace galaxy_wildlife {
namespace food=galaxy_food_web;
using food::Animal;
using HabitatProfile=galaxy_species_habitat::Profile;
enum class Behavior { Roaming, SeekingFood, Grazing, Hunting, Fleeing, SeekingMate };
enum class EventKind { Feed, Hunt, Death, Birth };
enum class DeathCause { None, Starvation, Habitat, StarvationAndHabitat, Predation, Age };

struct Position {float x,y;};
inline constexpr std::array<Position,6> plantSites{{
    {-.65f,-.40f},{-.24f,.64f},{.13f,-.56f},{.46f,.22f},{.67f,-.43f},{-.50f,.10f}
}};
inline constexpr unsigned maximumSpeciesIndex=31;
using HabitatProfiles=std::array<HabitatProfile,maximumSpeciesIndex+1>;
inline constexpr unsigned maximumAnimals=food::maximumHerbivores+food::maximumPredators;
inline constexpr float cycleSeconds=4.f;
inline constexpr float adulthoodSeconds=8.f;
inline constexpr unsigned baseLifespanSeconds=240, lifespanPerOriginSlotSeconds=4;

constexpr unsigned lifespanForOriginSlot(unsigned species){
    return baseLifespanSeconds+species*lifespanPerOriginSlotSeconds;
}

struct Individual {
    uint32_t id=0;
    Animal animal=Animal::Herbivore;
    unsigned species=0;
    float x=0.f,y=0.f,heading=0.f,hunger=0.f,health=1.f,age=0.f;
    float actionCooldown=0.f,breedingCooldown=0.f;
    Behavior behavior=Behavior::Roaming;
    unsigned lifespanSeconds=baseLifespanSeconds;
};

// Call only when first assigning a new individual to its species.
inline void assignInitialSpecies(Individual& animal,unsigned species){
    animal.species=species;
    animal.lifespanSeconds=lifespanForOriginSlot(species);
}

struct State {
    uint32_t nextId=1,random=1;
    float cycle=0.f;
    unsigned grazing=0;
    std::vector<Individual> animals;
};

struct Event {
    EventKind kind;
    uint32_t id,otherId;
    Animal animal;
    DeathCause cause=DeathCause::None;
};

struct Result {
    food::Changes changes;
    std::vector<Event> events;
};

inline unsigned count(const State& state,Animal kind){
    return static_cast<unsigned>(std::count_if(state.animals.begin(),state.animals.end(),[kind](const auto& animal){
        return animal.animal==kind;
    }));
}

inline bool matches(const State& state,const food::State& web){
    return state.animals.size()==web.herbivores+web.predators && count(state,Animal::Herbivore)==web.herbivores;
}

inline bool valid(const State& state){
    constexpr float pi=3.141592654f;
    if(!state.nextId || !state.random || state.cycle<0.f || !(state.cycle<cycleSeconds) ||
       state.grazing>2 || state.animals.size()>maximumAnimals)return false;
    uint32_t previous=0;
    unsigned herbivores=0;
    for(const auto& animal:state.animals){
        if(animal.id<=previous || animal.id>=state.nextId ||
           unsigned(animal.animal)>unsigned(Animal::Predator) || animal.species>maximumSpeciesIndex ||
           !(std::abs(animal.x)<=1.f) || !(std::abs(animal.y)<=1.f) || !(std::abs(animal.heading)<=pi) ||
           !galaxy_ecology::normalized(animal.hunger) || !galaxy_ecology::normalized(animal.health) ||
           animal.health<=0.f || animal.age<0.f || !(animal.age<=600.f) ||
           animal.actionCooldown<0.f || !(animal.actionCooldown<=4.f) ||
           animal.breedingCooldown<0.f || !(animal.breedingCooldown<=32.f) ||
           unsigned(animal.behavior)>unsigned(Behavior::SeekingMate) ||
           animal.lifespanSeconds<baseLifespanSeconds ||
           animal.lifespanSeconds>lifespanForOriginSlot(maximumSpeciesIndex) ||
           (animal.lifespanSeconds-baseLifespanSeconds)%lifespanPerOriginSlotSeconds)return false;
        previous=animal.id;
        herbivores+=animal.animal==Animal::Herbivore;
    }
    return herbivores<=food::maximumHerbivores && state.animals.size()-herbivores<=food::maximumPredators;
}

inline float draw(State& state){
    auto& random=state.random;
    random^=random<<13;
    random^=random>>17;
    random^=random<<5;
    return float(random>>8)/16777216.f;
}

inline Individual founder(State& state,Animal kind,unsigned species=0){
    constexpr float pi=3.141592654f;
    Individual animal;
    animal.id=state.nextId++;
    animal.animal=kind;
    assignInitialSpecies(animal,species);
    animal.x=(draw(state)-.5f)*1.5f;
    animal.y=(draw(state)-.5f)*1.5f;
    animal.heading=(draw(state)*2.f-1.f)*pi;
    animal.hunger=.15f+draw(state)*.55f;
    animal.age=12.f+draw(state)*20.f;
    animal.breedingCooldown=5.f+draw(state)*18.f;
    return animal;
}

inline bool introduce(State& state,food::State& web,Animal kind,unsigned species,unsigned amount){
    if(!amount || species>maximumSpeciesIndex || unsigned(kind)>unsigned(Animal::Predator) ||
       !valid(state) || !food::valid(web) || !matches(state,web))return false;
    const bool predator=kind==Animal::Predator;
    const auto capacity=predator?food::maximumPredators:food::maximumHerbivores;
    auto& population=predator?web.predators:web.herbivores;
    if(amount>capacity-population || amount>std::numeric_limits<uint32_t>::max()-state.nextId)return false;
    state.animals.reserve(state.animals.size()+amount);
    for(unsigned i=0;i<amount;++i)state.animals.push_back(founder(state,kind,species));
    population+=amount;
    return true;
}

inline void reconcile(State& state,const food::State& web){
    if(!valid(state) || !food::valid(web))return;
    for(const auto kind:{Animal::Herbivore,Animal::Predator}){
        const auto wanted=kind==Animal::Predator?web.predators:web.herbivores;
        auto existing=count(state,kind);
        for(auto i=state.animals.size();i && existing>wanted;--i){
            if(state.animals[i-1].animal!=kind)continue;
            state.animals.erase(state.animals.begin()+i-1);
            --existing;
        }
        while(existing<wanted && state.nextId!=std::numeric_limits<uint32_t>::max()){
            state.animals.push_back(founder(state,kind));
            ++existing;
        }
    }
}

// Individual numbers are local to a planet. Moving preserves the animal and allocates a number at arrival.
template<class SpeciesAtDestination>
bool transplantHerbivores(State& origin,State& destination,unsigned amount,SpeciesAtDestination speciesAtDestination){
    if(&origin==&destination || !amount || !valid(origin) || !valid(destination) ||
       amount>count(origin,Animal::Herbivore) || amount>food::maximumHerbivores-count(destination,Animal::Herbivore) ||
       amount>std::numeric_limits<uint32_t>::max()-destination.nextId)return false;
    std::vector<Individual> arrivals;
    std::vector<uint32_t> departures;
    for(auto it=origin.animals.rbegin();it!=origin.animals.rend() && arrivals.size()<amount;++it){
        if(it->animal!=Animal::Herbivore)continue;
        const auto species=speciesAtDestination(it->species);
        if(!species || *species>maximumSpeciesIndex)continue;
        departures.push_back(it->id);
        arrivals.push_back(*it);
        auto& arrival=arrivals.back();
        arrival.id=destination.nextId+uint32_t(arrivals.size()-1);
        arrival.species=*species;
        arrival.behavior=Behavior::Roaming;
        arrival.actionCooldown=0.f;
    }
    if(arrivals.size()!=amount)return false;
    destination.animals.insert(destination.animals.end(),arrivals.begin(),arrivals.end());
    destination.nextId+=amount;
    origin.animals.erase(std::remove_if(origin.animals.begin(),origin.animals.end(),[&](const auto& animal){
        return std::find(departures.begin(),departures.end(),animal.id)!=departures.end();
    }),origin.animals.end());
    return true;
}

inline State initial(const food::State& web,uint32_t seed){
    State state;
    if(seed)state.random=seed;
    reconcile(state,web);
    return state;
}

inline float distanceSquared(const Individual& animal,Position point){
    const float x=point.x-animal.x,y=point.y-animal.y;
    return x*x+y*y;
}

inline Position position(const Individual& animal){return {animal.x,animal.y};}

template<class Accept>
Individual* nearest(State& state,const Individual& animal,float range,Accept accept){
    Individual* found=nullptr;
    float distance=range*range;
    for(auto& candidate:state.animals){
        if(candidate.id==animal.id || candidate.health<=0.f || !accept(candidate))continue;
        const auto squared=distanceSquared(animal,position(candidate));
        if(squared<distance){found=&candidate;distance=squared;}
    }
    return found;
}

inline void move(Individual& animal,Position target,float speed,float seconds){
    const float x=target.x-animal.x,y=target.y-animal.y;
    const float distance=std::sqrt(x*x+y*y);
    if(distance<=.0001f)return;
    animal.heading=std::atan2(y,x);
    const float fraction=std::min(speed*seconds/distance,1.f);
    animal.x=std::clamp(animal.x+x*fraction,-1.f,1.f);
    animal.y=std::clamp(animal.y+y*fraction,-1.f,1.f);
}

inline bool readyToMate(const Individual& animal){
    return animal.breedingCooldown<=0.f && animal.age>=adulthoodSeconds && animal.hunger<.36f && animal.health>=.75f;
}

inline bool takePlant(State& state,food::State& web,food::Changes& changes){
    if(state.grazing){
        --state.grazing;
    }else{
        if(!web.plants)return false;
        --web.plants;
        ++changes.grazed;
        state.grazing=2;
    }
    ++changes.fedHerbivores;
    return true;
}

inline void death(Individual& animal,food::State& web,Result& result,DeathCause cause,uint32_t hunter=0){
    animal.health=0.f;
    if(animal.animal==Animal::Predator){--web.predators;++result.changes.predatorDeaths;}
    else {--web.herbivores;if(!hunter)++result.changes.herbivoreDeaths;}
    result.events.push_back({EventKind::Death,animal.id,hunter,animal.animal,cause});
}

inline void tick(State& state,food::State& web,float quality,float seconds,Result& result,
                 const HabitatProfiles& profiles){
    constexpr float sessionPi=3.141592654f;
    constexpr float hardyTolerance=.24f;
    const auto originalSize=state.animals.size();
    auto& changes=result.changes;
    for(size_t index=0;index<originalSize;++index){
        auto& animal=state.animals[index];
        if(animal.health<=0.f)continue;
        const bool predator=animal.animal==Animal::Predator;
        const auto profile=profiles[animal.species];
        const bool synthetic=galaxy_species_habitat::feedsOnMinerals(profile);
        float animalQuality=quality;
        if(synthetic)animalQuality=1.f;
        else if(profile==HabitatProfile::Hardy)animalQuality=std::min(1.f,quality+hardyTolerance);
        const bool foodAvailable=predator?web.herbivores>0:(web.plants || state.grazing);
        animal.age+=seconds;
        // Mineral-feeding animals forage when food is present, without starvation when it runs out.
        animal.hunger=synthetic && !foodAvailable?0.f:
            std::min(1.f,animal.hunger+(predator?.046f:.072f)*seconds);
        animal.breedingCooldown=std::max(0.f,animal.breedingCooldown-seconds);
        animal.actionCooldown=std::max(0.f,animal.actionCooldown-seconds);
        const bool starving=!synthetic && animal.hunger>=.94f;
        const float habitatPressure=std::max(0.f,.48f-animalQuality)*.43f;
        const float pressure=habitatPressure+(starving?.29f:0.f);
        animal.health=std::clamp(animal.health+(pressure>0.f?-pressure:.055f)*seconds,0.f,1.f);
        if(!animal.health){
            const auto cause=starving?(habitatPressure>0.f?DeathCause::StarvationAndHabitat:DeathCause::Starvation):
                DeathCause::Habitat;
            death(animal,web,result,cause);
            continue;
        }
        if(animal.age>=float(animal.lifespanSeconds)){
            death(animal,web,result,DeathCause::Age);
            continue;
        }

        if(!predator){
            const auto* enemy=nearest(state,animal,.14f,[](const auto& actor){
                return actor.animal==Animal::Predator && actor.hunger>=.58f;
            });
            if(enemy){
                animal.behavior=Behavior::Fleeing;
                move(animal,{2.f*animal.x-enemy->x,2.f*animal.y-enemy->y},.23f,seconds);
                continue;
            }
        }

        if(animal.actionCooldown>0.f && (animal.behavior==Behavior::Grazing || animal.behavior==Behavior::Hunting))continue;
        if(animal.hunger>=.55f){
            if(predator){
                auto* prey=nearest(state,animal,3.f,[](const auto& actor){return actor.animal==Animal::Herbivore;});
                if(prey){
                    animal.behavior=Behavior::Hunting;
                    move(animal,position(*prey),.29f,seconds);
                    if(distanceSquared(animal,position(*prey))<=.0144f){
                        ++changes.hunted;
                        result.events.push_back({EventKind::Hunt,animal.id,prey->id,animal.animal});
                        death(*prey,web,result,DeathCause::Predation,animal.id);
                        animal.hunger=std::max(0.f,animal.hunger-.76f);
                        animal.actionCooldown=1.2f;
                    }
                    continue;
                }
            }else if(web.plants || state.grazing){
                const auto patch=std::min_element(plantSites.begin(),plantSites.end(),[&](auto a,auto b){
                    return distanceSquared(animal,a)<distanceSquared(animal,b);
                });
                animal.behavior=Behavior::SeekingFood;
                move(animal,*patch,.25f,seconds);
                if(distanceSquared(animal,*patch)<=.0049f && takePlant(state,web,changes)){
                    animal.behavior=Behavior::Grazing;
                    animal.hunger=std::max(0.f,animal.hunger-.64f);
                    animal.actionCooldown=.65f;
                    result.events.push_back({EventKind::Feed,animal.id,0,animal.animal});
                }
                continue;
            }
        }

        const auto capacity=predator?food::maximumPredators:food::maximumHerbivores;
        auto& population=predator?web.predators:web.herbivores;
        const bool canBreed=animalQuality>=.5f && population<unsigned(float(capacity)*animalQuality) &&
            (synthetic || (predator?web.herbivores>=6*web.predators:web.plants>=population/2+6));
        if(readyToMate(animal) && canBreed && state.nextId!=std::numeric_limits<uint32_t>::max()){
            auto* mate=nearest(state,animal,3.f,[&](const auto& candidate){
                return candidate.animal==animal.animal && candidate.species==animal.species && readyToMate(candidate);
            });
            if(mate){
                animal.behavior=Behavior::SeekingMate;
                move(animal,position(*mate),.18f,seconds);
                if(distanceSquared(animal,position(*mate))<=.009f && state.animals.size()<maximumAnimals){
                    Individual child;
                    child.id=state.nextId++;
                    child.animal=animal.animal;
                    assignInitialSpecies(child,animal.species);
                    child.x=(animal.x+mate->x)*.5f;
                    child.y=(animal.y+mate->y)*.5f;
                    child.heading=animal.heading;
                    child.hunger=.18f;
                    child.breedingCooldown=18.f;
                    animal.breedingCooldown=mate->breedingCooldown=predator?28.f:20.f;
                    state.animals.push_back(child);
                    ++population;
                    if(predator)++changes.predatorBirths;
                    else ++changes.herbivoreBirths;
                    result.events.push_back({EventKind::Birth,child.id,animal.id,animal.animal});
                }
                continue;
            }
        }

        animal.behavior=Behavior::Roaming;
        const float turn=(animal.id%2)!=0 ? .8f : -.8f;
        animal.heading=std::remainder(animal.heading+turn*seconds,2.f*sessionPi);
        Position target=position(animal);
        target.x+=std::cos(animal.heading);
        target.y+=std::sin(animal.heading);
        if(std::abs(animal.x)>.95f || std::abs(animal.y)>.95f)target={0.f,0.f};
        move(animal,target,.085f,seconds);
    }
    state.animals.erase(std::remove_if(state.animals.begin(),state.animals.end(),[](const auto& animal){
        return animal.health<=0.f;
    }),state.animals.end());
}

inline Result advance(State& state,food::State& web,food::Conditions conditions,float seconds,
                      const HabitatProfiles& profiles={},bool regeneratePlants=true){
    Result result;
    if(!(seconds>0.f) || !std::isfinite(seconds) || !valid(state) || !food::valid(web) ||
       !food::valid(conditions) || !matches(state,web))return result;
    const float quality=food::suitability(conditions,web.adaptation);
    if(!state.animals.empty())state.animals.reserve(maximumAnimals);
    for(float left=std::min(seconds,cycleSeconds);left>0.f;){
        constexpr float movementStep=.25f;
        const float step=std::min(left,movementStep);
        left-=step;
        tick(state,web,quality,step,result,profiles);
        state.cycle+=step;
        if(state.cycle<cycleSeconds)continue;
        state.cycle-=cycleSeconds;
        if(regeneratePlants){
            const auto capacity=quality>=.2f?unsigned(float(food::maximumPlants)*quality):0u;
            const auto deaths=(food::excess(web.plants,capacity)+3)/4;
            web.plants-=deaths;
            const auto growth=web.plants?std::min((web.plants+3)/4,(food::excess(capacity,web.plants)+3)/4):0u;
            web.plants+=growth;
            result.changes.plantDeaths+=deaths;
            result.changes.plantGrowth+=growth;
        }
        web.supplies=std::min(food::maximumSupplies,web.supplies+1);
    }
    return result;
}

inline bool write(std::ostream& out,const State& state){
    if(!valid(state))return false;
    const auto precision=out.precision(std::numeric_limits<float>::max_digits10);
    out<<state.nextId<<' '<<state.random<<' '<<state.cycle<<' '<<state.grazing<<' '<<state.animals.size();
    for(const auto& animal:state.animals)
        out<<' '<<animal.id<<' '<<unsigned(animal.animal)<<' '<<animal.species<<' '<<animal.x<<' '<<animal.y
           <<' '<<animal.heading<<' '<<animal.hunger<<' '<<animal.health<<' '<<animal.age<<' '<<animal.actionCooldown
           <<' '<<animal.breedingCooldown<<' '<<unsigned(animal.behavior)<<' '<<animal.lifespanSeconds;
    out.precision(precision);
    return bool(out);
}

enum class LifespanEncoding { LegacySpeciesSlot, Explicit };

inline bool read(std::istream& in,State& output,LifespanEncoding encoding=LifespanEncoding::Explicit){
    State loaded;
    int64_t next,seed;
    unsigned size;
    constexpr int64_t maxId=std::numeric_limits<uint32_t>::max();
    if(!(in>>next>>seed>>loaded.cycle>>loaded.grazing>>size) || next<=0 || next>maxId ||
       seed<=0 || seed>maxId || size>maximumAnimals)return false;
    loaded.nextId=uint32_t(next);
    loaded.random=uint32_t(seed);
    loaded.animals.resize(size);
    for(auto& animal:loaded.animals){
        unsigned kind,behavior;
        if(!(in>>animal.id>>kind>>animal.species>>animal.x>>animal.y>>animal.heading>>animal.hunger
               >>animal.health>>animal.age>>animal.actionCooldown>>animal.breedingCooldown>>behavior) ||
           kind>unsigned(Animal::Predator) || behavior>unsigned(Behavior::SeekingMate) ||
           animal.species>maximumSpeciesIndex)return false;
        if(encoding==LifespanEncoding::LegacySpeciesSlot)animal.lifespanSeconds=lifespanForOriginSlot(animal.species);
        else if(!(in>>animal.lifespanSeconds))return false;
        animal.animal=Animal(kind);
        animal.behavior=Behavior(behavior);
    }
    if(!valid(loaded))return false;
    output=std::move(loaded);
    return true;
}
}
