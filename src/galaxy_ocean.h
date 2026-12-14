#pragma once

#include <algorithm>
#include <cmath>

namespace galaxy_ocean {
inline constexpr unsigned maximumFood=100,initialFood=maximumFood,patchCount=4;

inline unsigned advance(unsigned& stock,unsigned aquaticPopulation,float water,float temperature){
    if(water<=0.f){stock=0;return 0;}
    constexpr float maximumGrowth=14.f;
    constexpr unsigned cellsPerFood=7;
    const float warmth=1.f-.8f*std::abs(temperature-.5f);
    const auto growth=unsigned(std::round(maximumGrowth*water*warmth));
    stock=std::min(maximumFood,stock+growth);
    const auto consumed=std::min(stock,aquaticPopulation/cellsPerFood+unsigned(aquaticPopulation%cellsPerFood!=0));
    stock-=consumed;
    return consumed;
}

inline float fraction(unsigned stock){return float(std::min(maximumFood,stock))/float(maximumFood);}

inline unsigned selectionFood(unsigned stock,float water){
    const auto waterSupply=unsigned(water*6.f);
    return unsigned(std::round(float(waterSupply)*fraction(stock)));
}

inline float patchStrength(unsigned stock,unsigned patch){
    const float threshold=.12f*float(patch);
    return std::max(0.f,(fraction(stock)-threshold)/(1.f-threshold));
}
}
