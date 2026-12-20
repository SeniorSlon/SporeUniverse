#pragma once
#include <algorithm>
#include <cstddef>
#include <optional>

namespace spore_sdk {
// The staff prepares a copy. Keep known species in their slots and fill only
// vacancies with distinct defaults returned by the native StarManager.
template<class Slots>
bool completeRoster(Slots& slots,const Slots& defaults,std::size_t required){
    if(slots.size()<required)slots.resize(required);
    const auto occupied=[](const auto& key){return key.instanceID!=0;};
    auto vacancy=std::find_if_not(slots.begin(),slots.end(),occupied);
    for(const auto& key:defaults){
        if(vacancy==slots.end())break;
        if(!occupied(key) || std::find(slots.begin(),slots.end(),key)!=slots.end())continue;
        *vacancy=key;
        vacancy=std::find_if_not(vacancy,slots.end(),occupied);
    }
    return std::size_t(std::count_if(slots.begin(),slots.end(),occupied))>=required;
}

// The two-float game helper is cdecl, despite the SDK member declaration.
using CalculateTScore=int(__cdecl*)(float,float);

CalculateTScore nativeTScore();
inline std::optional<int> tScore(float atmosphere,float temperature,CalculateTScore calculate=nativeTScore()){
    if(!calculate)return std::nullopt;
    return std::clamp(calculate(atmosphere,temperature),0,3);
}

}
