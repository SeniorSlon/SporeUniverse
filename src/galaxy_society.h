#pragma once
#include "galaxy_evolution.h"
#include <algorithm>
#include <array>
#include <utility>

namespace galaxy_society {
using galaxy_evolution::Stage;

enum class Cargo { None, Food, Materials };
inline constexpr unsigned granary=0, workshop=1;
inline constexpr unsigned storageCapacity=40, shipmentCapacity=4, deliveryLimit=1'000'000;

struct Community {
    unsigned food=0, materials=0;
};
struct Shipment {
    Cargo cargo=Cargo::None;
    unsigned from=0, amount=0;
};
struct State {
    bool founded=false;
    std::array<Community,2> communities{};
    Shipment shipment;
    unsigned foodDeliveries=0, materialDeliveries=0;
};
struct Result {
    bool founded=false;
    Shipment dispatched, delivered;
    unsigned populationLoss=0;
    bool progressReady=false;
};

inline bool valid(const State& state){
    if(state.foodDeliveries>deliveryLimit || state.materialDeliveries>deliveryLimit)return false;
    for(const auto& community:state.communities){
        if(community.food>storageCapacity || community.materials>storageCapacity)return false;
        if(!state.founded && (community.food || community.materials))return false;
    }
    const auto& shipment=state.shipment;
    if(shipment.cargo==Cargo::None){
        if(shipment.from || shipment.amount)return false;
        return state.founded || (!state.foodDeliveries && !state.materialDeliveries);
    }
    return state.founded && shipment.amount>0 && shipment.amount<=shipmentCapacity &&
        ((shipment.cargo==Cargo::Food && shipment.from==granary) ||
         (shipment.cargo==Cargo::Materials && shipment.from==workshop));
}

inline Result advance(State& state,Stage stage,unsigned population,unsigned flora,float water,float atmosphere){
    Result result;
    if(!population || (stage!=Stage::Tribe && stage!=Stage::Civilization))return result;

    const bool industrial=stage==Stage::Civilization;
    const auto demand=[](unsigned residents){return residents/10u+unsigned(residents%10u!=0);};
    const auto granaryDemand=std::min(storageCapacity/3,demand(population-population/2));
    const auto workshopDemand=std::min(storageCapacity/3,demand(population/2));
    auto& farm=state.communities[granary];
    auto& works=state.communities[workshop];
    if(!state.founded){
        state.founded=true;
        result.founded=true;
        farm.food=2*granaryDemand;
        works.food=2*workshopDemand;
    }

    const auto add=[](unsigned stock,unsigned amount){return std::min(storageCapacity,stock+amount);};
    // Resuming play or loading a save delivers this cargo once, at the next generation.
    result.delivered=std::exchange(state.shipment,{});
    if(result.delivered.cargo==Cargo::Food){
        works.food=add(works.food,result.delivered.amount);
        state.foodDeliveries=std::min(deliveryLimit,state.foodDeliveries+1);
    }else if(result.delivered.cargo==Cargo::Materials){
        farm.materials=add(farm.materials,result.delivered.amount);
        state.materialDeliveries=std::min(deliveryLimit,state.materialDeliveries+1);
    }

    const bool canHarvest=galaxy_evolution::waterPercent(water)>=galaxy_evolution::minimumWaterPercent && atmosphere>=.36f;
    if(canHarvest){
        farm.food=add(farm.food,4+std::min(5u,flora));
        works.food=add(works.food,1+std::min(3u,flora/2)+unsigned(industrial));
    }
    const auto feed=[](unsigned& stock,unsigned required){
        const auto eaten=std::min(stock,required);
        stock-=eaten;
        return required-eaten;
    };
    const auto farmShortage=feed(farm.food,granaryDemand);
    const auto workshopShortage=feed(works.food,workshopDemand);
    result.populationLoss=std::min(population,2*(farmShortage+workshopShortage));

    const bool canProduce=industrial && canHarvest && atmosphere>=.45f && !workshopShortage;
    if(canProduce){
        works.materials=add(works.materials,2);
        if(farm.materials && !farmShortage)--farm.materials;
    }

    const auto reserve=(workshopShortage?1u:2u)*granaryDemand;
    const auto desiredFood=3*workshopDemand;
    const auto foodAvailable=farm.food>reserve?farm.food-reserve:0u;
    const auto foodNeeded=works.food<desiredFood?desiredFood-works.food:0u;
    const auto foodCargo=std::min({shipmentCapacity,foodAvailable,foodNeeded});
    if(canProduce && works.materials>=2 && farm.materials<4 && (!foodCargo || works.food>=workshopDemand)){
        works.materials-=2;
        state.shipment={Cargo::Materials,workshop,2};
    }else if(foodCargo){
        farm.food-=foodCargo;
        state.shipment={Cargo::Food,granary,foodCargo};
    }
    result.dispatched=state.shipment;
    result.progressReady=!result.populationLoss &&
        (industrial?(canProduce && state.materialDeliveries>0):(canHarvest && state.foodDeliveries>0));
    return result;
}
}
