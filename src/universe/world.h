#pragma once
#include "state.h"

namespace native_galaxy::detail {
void addJournal(World& world,std::wstring entry);
void publishEvent(World& world,std::wstring entry);
void publishDeath(World& world,std::wstring entry);
inline food::Conditions foodConditions(const World& world){return {world.climate,world.water};}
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
void destroyOrbitalPlanet(uint32_t target);
void findWorlds(SpaceContext context);
cPlanetRecord* selectedRecord();
const World* selectedWorld();
World* editWorld();
std::wstring assetName(const ResourceKey& key,const wchar_t* unnamed=L"Вид из редактора");
ResourceKey creatureKey(ResourceKey key);
const wchar_t* dietLabel(const ResourceKey& key);
std::wstring recentWildlife(const World& world,ResourceKey key);
evolution::Stage nativeStage(const cPlanetRecord& record);
ResourceKey nativeSpecies(cPlanetRecord& record);
bool abandonedSettlement(const World& world,const cPlanetRecord& record);
void updateSettlementVisibility(bool restore=false);
ResourceKey nativeLandResident(const World& world,cPlanetRecord& record);
bool needsPopulationView(const World& world,cPlanetRecord& record);
std::optional<unsigned> findLivingWildlifeSpecies(const World& world,const ResourceKey& key);
bool focusManagedWildlife(const World& world,const ResourceKey& key={});
void discoverResidents();
void queueRegionalSurvey();
bool surveyNextSystem();
}
