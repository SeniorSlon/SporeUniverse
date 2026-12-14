#pragma once

#include <algorithm>
#include <cstdint>

namespace galaxy_expedition {
inline constexpr unsigned travelGenerations=4;

struct Flight {
    uint32_t origin=0,destination=0;
    unsigned elapsed=0;
};

enum class Step { Travelling, Arrived, Aborted };

constexpr bool valid(const Flight& flight){
    return flight.origin && flight.destination && flight.origin!=flight.destination &&
        flight.elapsed<travelGenerations;
}

constexpr float progress(const Flight& flight,float partialGeneration=0.f){
    return std::min(1.f,(float(flight.elapsed)+std::clamp(partialGeneration,0.f,1.f))/travelGenerations);
}

constexpr Step advance(Flight& flight,bool running,bool routeValid){
    if(!valid(flight))return Step::Aborted;
    if(!running)return Step::Travelling;
    if(!routeValid)return Step::Aborted;
    ++flight.elapsed;
    return flight.elapsed==travelGenerations?Step::Arrived:Step::Travelling;
}
}
