#pragma once

#include <algorithm>
#include <cstdint>
#include <cmath>
#include <optional>
#include <utility>

namespace galaxy_expedition {
inline constexpr unsigned travelGenerations=4;

struct TargetState {
    bool destroyed, inhabited, reserved, sameGalaxy, sameSystem;
};

constexpr bool available(const TargetState& target){
    return !target.destroyed && !target.inhabited && !target.reserved &&
        target.sameGalaxy && !target.sameSystem;
}

// Scan in Atlas order so equal candidates keep their original priority.
class DestinationChoice {
    std::optional<uint32_t> selected;
    std::pair<bool,float> rank{};
public:
    void consider(uint32_t id,bool needsAtmosphere,float distanceSquared){
        const auto candidate=std::pair{needsAtmosphere,distanceSquared};
        if(std::isfinite(distanceSquared) && (!selected || candidate<rank)){
            selected=id;
            rank=candidate;
        }
    }
    std::optional<uint32_t> destination() const {return selected;}
};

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
