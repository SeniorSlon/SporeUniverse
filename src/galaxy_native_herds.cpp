#include "galaxy_native_herds.h"
#include <Spore/ModAPI.h>
#include <Spore/Editors/SpeciesManager.h>
#include <Spore/Simulator/cCity.h>
#include <Spore/Simulator/cCreatureAnimal.h>
#include <Spore/Simulator/cHerd.h>
#include <Spore/Terrain/cTerrainMapSet.h>
namespace Simulator { using eastl::intrusive_ptr; }
#include <Spore/Simulator/SubSystem/GameNounManager.h>
#include <algorithm>
#include <cmath>
#include <map>

namespace galaxy_native_herds {
namespace food=galaxy_food_web;
namespace {
std::map<ResourceKey,Site> sites;
std::optional<uint32_t> currentPlanet;
ULONGLONG nextPlacement=0;
size_t placementCursor=0;
constexpr int herdSize=4;

void populate(Simulator::cHerd& herd,Site& site,Simulator::cSpeciesProfile* profile,
              const Terrain::cTerrainMapSet& map,void (*trace)(const char*)){
    // Space can register a herd before its nest exists, and may supply its own members.
    site.pendingPopulation=false;
    if(herd.mHerd.empty()){
        const auto direction=site.point.Normalized();
        const auto east=direction.Cross(std::abs(direction.z)<.9f?
            Math::Vector3{0.f,0.f,1.f}:Math::Vector3{0.f,1.f,0.f}).Normalized();
        const auto north=direction.Cross(east);
        for(int member=0;member<herdSize;++member){
            const auto tangent=member%2==0?east:north;
            const auto radial=(site.point+tangent*(member<2?4.f:-4.f)).Normalized();
            const auto ground=map.GetHeight(radial);
            if(!std::isfinite(ground) || ground<=map.GetWaterHeight())continue;
            auto* animal=Simulator::cCreatureAnimal::Create(radial*ground,profile,1,&herd);
            if(animal && std::none_of(herd.mHerd.begin(),herd.mHerd.end(),
               [animal](const auto& other){return other.get()==animal;}))herd.mHerd.emplace_back(animal);
        }
    }
    trace(herd.mHerd.empty()?"atlas-native-wildlife-nest-empty":"atlas-native-wildlife-nest-with-animals");
}
}

void reset(){
    sites.clear();
    currentPlanet.reset();
    nextPlacement=0;
    placementCursor=0;
}
const Site* find(const ResourceKey& key){
    const auto entry=sites.find(key);
    return entry==sites.end()?nullptr:&entry->second;
}
void replaceSpecies(const ResourceKey& original,const ResourceKey& replacement){
    const auto found=sites.find(original);
    if(found==sites.end())return;
    const auto site=found->second;
    sites.erase(found);
    sites.try_emplace(replacement,site);
}

bool matches(const Simulator::cHerd& herd,const ResourceKey& key){
    const auto* registered=find(key);
    return registered?registered->id==herd.mID:
        (herd.mOwnerSpeciesKey.instanceID==key.instanceID && herd.mOwnerSpeciesKey.groupID==key.groupID);
}

std::optional<food::Animal> diet(const Simulator::cSpeciesProfile* profile){
    if(!profile || (!profile->mMouthCarnivorous && !profile->mMouthHerbivorous))return {};
    return profile->mMouthHerbivorous?food::Animal::Herbivore:food::Animal::Predator;
}

void place(uint32_t planet,const std::vector<ResourceKey>& fauna,const Terrain::cTerrainMapSet& map,
           void (*trace)(const char*)){
    if(currentPlanet!=planet){
        sites.clear();
        currentPlanet=planet;
        placementCursor=0;
    }
    const auto now=GetTickCount64();
    if(fauna.empty() || now<nextPlacement)return;
    nextPlacement=now+400;
    auto* nouns=Simulator::cGameNounManager::Get();
    auto* species=Editors::cSpeciesManager::Get();
    if(!nouns || !species || !std::isfinite(map.GetWaterHeight()))return;
    const auto& herds=Simulator::GetData<Simulator::cHerd>().data;
    const auto& cities=Simulator::GetData<Simulator::cCity>().data;
    const size_t start=placementCursor%fauna.size();
    for(size_t offset=0;offset<fauna.size();++offset){
        const size_t index=(start+offset)%fauna.size();
        const auto& key=fauna[index];
        if(!key.instanceID)continue;
        const ResourceKey animalKey{key.instanceID,TypeIDs::crt,key.groupID};
        if(const auto entry=sites.find(animalKey);entry!=sites.end()){
            auto& site=entry->second;
            if(!site.pendingPopulation)continue;
            const auto herd=std::find_if(herds.begin(),herds.end(),[&](const auto& candidate){
                return candidate && candidate->mID==site.id;
            });
            if(herd==herds.end())continue;
            if((*herd)->mbExtinction){
                site.pendingPopulation=false;
                continue;
            }
            if(!(*herd)->mpNest)continue;
            if(auto* profile=species->GetSpeciesProfile(animalKey);profile && profile->mCreatureKey.instanceID){
                populate(**herd,site,profile,map,trace);
                placementCursor=index+1;
                return;
            }
            continue;
        }
        const auto same=[&](const ResourceKey& other){return key.instanceID==other.instanceID && key.groupID==other.groupID;};
        if(std::any_of(herds.begin(),herds.end(),[&](const auto& herd){
            if(!herd || !herd->mpNest || herd->mbExtinction || !same(herd->mOwnerSpeciesKey))return false;
            sites.emplace(animalKey,Site{herd->mID,herd->mInitialPosition});
            return true;
        }))continue;
        auto* profile=species->GetSpeciesProfile(animalKey);
        if(!profile || !profile->mCreatureKey.instanceID)continue;
        const auto role=diet(profile);
        if(!role)continue;
        constexpr unsigned samples=512;
        constexpr float separation=30.f;
        for(unsigned attempt=0;attempt<samples;++attempt){
            const auto slot=(key.instanceID%samples+attempt)%samples;
            const float z=1.f-2.f*(float(slot)+.5f)/samples;
            const float ring=std::sqrt(1.f-z*z),angle=float(slot)*2.3999632f;
            const Math::Vector3 direction{ring*std::cos(angle),ring*std::sin(angle),z};
            const float height=map.GetHeight(direction);
            if(!std::isfinite(height) || height<=map.GetWaterHeight()+.25f)continue;
            // Low coasts can support a nest when the whole footprint is dry.
            const auto tangent=direction.Cross(std::abs(z)<.9f?Math::Vector3{0,0,1}:Math::Vector3{0,1,0}).Normalized();
            const auto across=direction.Cross(tangent);
            const auto dry=[&](const Math::Vector3& offset){
                return map.GetHeight((direction*height+offset*4.f).Normalized())>map.GetWaterHeight()+.25f;
            };
            if(!dry(tangent) || !dry(tangent*-1.f) || !dry(across) || !dry(across*-1.f))continue;
            const auto point=direction*height;
            const auto tooClose=[&](const Math::Vector3& other){const auto delta=point-other;return delta.Dot(delta)<separation*separation;};
            if(std::any_of(sites.begin(),sites.end(),[&](const auto& site){return tooClose(site.second.point);}) ||
               std::any_of(herds.begin(),herds.end(),[&](const auto& herd){return herd && tooClose(herd->mInitialPosition);}) ||
               std::any_of(cities.begin(),cities.end(),[&](const auto& city){return city && tooClose(city->GetPosition());}))continue;
            const auto personality=*role==food::Animal::Predator?Simulator::CreaturePersonality::Stalker:
                Simulator::CreaturePersonality::Migrator;
            placementCursor=index+1;
            if(auto* herd=nouns->CreateHerd(point,profile,herdSize,false,int(personality),true)){
                herd->mbTransientHerd=true;
                auto& site=sites.emplace(animalKey,Site{herd->mID,point,true}).first->second;
                if(herd->mpNest)populate(*herd,site,profile,map,trace);
                else trace("atlas-native-wildlife-nest-pending");
            }
            return;
        }
    }
}
}
