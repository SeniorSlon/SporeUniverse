#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace galaxy_ecology {
struct Climate { float temperature, atmosphere; };
struct Asset {
    uint32_t instance=0, type=0, group=0;
    bool operator==(const Asset& other) const {
        return instance==other.instance && type==other.type && group==other.group;
    }
};
inline Asset uniqueSavedAsset(const std::vector<Asset>& before,const std::vector<Asset>& after,bool returned){
    Asset saved;
    if(!returned)return saved;
    for(const auto& item:after){
        if(!item.instance || std::find(before.begin(),before.end(),item)!=before.end() || item==saved)continue;
        if(saved.instance)return {};
        saved=item;
    }
    return saved;
}
struct Traits { float temperature=.5f; unsigned mobility=1; };
struct Population {
    unsigned count=0,adaptations=0;
    Traits traits;
    unsigned stress=0;
};
enum class LossCause { None, HabitatStress, CarryingCapacity };
struct PopulationChange {
    unsigned births=0,deaths=0;
    LossCause loss=LossCause::None;
};
inline bool normalized(float value){return std::isfinite(value) && value>=0.f && value<=1.f;}
inline bool valid(const Population& population,unsigned maximum=100){
    return population.count<=maximum && normalized(population.traits.temperature) &&
        population.traits.mobility>=1 && population.traits.mobility<=3 && population.stress<3;
}
inline bool climateChanged(Climate before,Climate after){
    return std::abs(before.temperature-after.temperature)>.001f ||
           std::abs(before.atmosphere-after.atmosphere)>.001f;
}
inline void found(Population& population,Traits traits){population={12,0,traits,0};}
inline float habitat(Climate climate,Traits traits,unsigned nativePlants){
    const float food=.035f*float(std::min(nativePlants,6u))+.02f*float(traits.mobility-1);
    return std::clamp(.93f+food-1.75f*std::abs(climate.temperature-traits.temperature)-
                      1.3f*std::max(0.f,.56f-climate.atmosphere),0.f,1.f);
}
inline PopulationChange advance(Population& population,Climate climate,unsigned nativePlants){
    if(!population.count)return {};
    const float quality=habitat(climate,population.traits,nativePlants);
    const int capacity=int(quality*100.f);
    const int count=int(population.count);
    const int growth=quality<.28f?-std::max(3,count/3):
        std::clamp((capacity-count)/5,-12,8);
    population.count=unsigned(std::clamp(count+growth,0,100));
    const float pressure=climate.temperature-population.traits.temperature;
    if(population.count>=12 && quality>=.43f && std::abs(pressure)>.12f){
        if(++population.stress==3){
            population.traits.temperature+=std::clamp(pressure,-.05f,.05f);
            ++population.adaptations;
            population.stress=0;
        }
    }else population.stress=0;
    const auto previous=unsigned(count);
    if(population.count<previous)
        return {0,previous-population.count,quality<.28f?LossCause::HabitatStress:LossCause::CarryingCapacity};
    return {population.count-previous,0,LossCause::None};
}
}
