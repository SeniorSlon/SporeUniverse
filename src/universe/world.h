#pragma once
#include "state.h"

namespace native_galaxy::detail {
void addJournal(World& world,std::wstring entry);
void publishEvent(World& world,std::wstring entry);
void publishDeath(World& world,std::wstring entry);
food::Conditions foodConditions(const World& world);
unsigned availableFlora(const World& world);
std::vector<ResourceKey> livingFlora(const World& world);
std::vector<ResourceKey> planetFlora(const cPlanetRecord& record,const World* world);
std::vector<ResourceKey> planetFauna(const cPlanetRecord& record,const World* world);
void applyLivingFlora(cPlanetRecord& record,const World& world);
void applyFaunaRoster(cPlanetRecord& record,const World& world);
bool rocky(const cPlanetRecord& record);
std::wstring worldName(const cPlanetRecord& record);
float nativeScore(float value);
World snapshot(const cPlanetRecord& record);
void discardExtinctBranchSelection(uint32_t planet,const World& world);
void destroyOrbitalPlanet(uint32_t target);
void findWorlds(SpaceContext context);
cPlanetRecord* selectedRecord();
const World* selectedWorld();
World* editWorld();
std::wstring assetName(const ResourceKey& key,const wchar_t* unnamed=L"Вид из редактора");
ResourceKey creatureKey(ResourceKey key);
const wchar_t* dietLabel(const ResourceKey& key);
std::wstring recentWildlife(const World& world,ResourceKey key);
inline unsigned livingWildlifeCount(const World& world,unsigned slot){
    if(!world.wildlifeHabitat || slot>=world.faunaRoster.size() || !world.faunaRoster[slot].instanceID)return 0;
    const auto& animals=world.wildlifeHabitat->population.animals;
    return unsigned(std::count_if(animals.begin(),animals.end(),[slot](const auto& animal){
        return animal.species==slot && animal.health>0.f;
    }));
}
inline bool livingWildlifeGroup(const World& world,const ResourceKey& key,WildlifeGroup group){
    return group.slot<world.faunaRoster.size() && group.slot<world.faunaProfiles.size() &&
        world.faunaRoster[group.slot]==key && world.faunaProfiles[group.slot]==group.profile &&
        livingWildlifeCount(world,group.slot)>0;
}
evolution::Stage nativeStage(const cPlanetRecord& record);
ResourceKey nativeSpecies(cPlanetRecord& record);
bool abandonedSettlement(const World& world,const cPlanetRecord& record);
void updateSettlementVisibility(bool restore=false);
ResourceKey nativeLandResident(const World& world,cPlanetRecord& record);
bool needsPopulationView(const World& world,cPlanetRecord& record);
std::optional<unsigned> findLivingWildlifeSpecies(const World& world,const ResourceKey& key);
bool focusManagedWildlife(const World& world,std::optional<unsigned> slot={});
void discoverResidents();
void queueRegionalSurvey();
bool surveyNextSystem();
}
