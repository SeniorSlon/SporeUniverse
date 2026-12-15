#pragma once
#include "state.h"

namespace native_galaxy::detail {
struct CivicPopulation {
    evolution::Stage stage=evolution::Stage::Cell;
    unsigned count=0;
    std::optional<unsigned> branch;
};
using expedition::systemID;
const wchar_t* stageName(evolution::Stage stage);
ResourceKey founderCreature(evolution::Seed seed);
unsigned leadingPopulation(const World& world);
const wchar_t* cargoName(society::Cargo cargo);
CivicPopulation civicPopulation(const World& world);
bool usesLogistics(CivicPopulation population);
void advance();
bool canIntroduce(const World& world,bool aquatic);
void prepareEcosystem(World& world,uint32_t planet);
bool introduce(World& world,selection::Branch branch,uint32_t planet);
}
