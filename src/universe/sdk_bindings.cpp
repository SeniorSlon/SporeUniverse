#include "../sdk/terraforming.h"
#include "../sdk/citizens.h"
#include <cstring>
#include <Spore/ModAPI.h>
#include <Spore/App/IPropManager.h>
#include <Spore/Resource/IResourceManager.h>
#include <Spore/Simulator/cSimulatorSpaceGame.h>
#include <Spore/Simulator/SubSystem/SpacePlayerData.h>
#include <Spore/Terrain/ITerrainResourceManager.h>
#include <Spore/Terrain/cTerrainMapSet.h>
#include <Spore/Editors/SpeciesManager.h>
#include <Spore/Resource/Paths.h>
#include <Spore/Resource/Database.h>
#include <Spore/Simulator/SubSystem/StarManager.h>
#include <Spore/Simulator/SubSystem/TerraformingManager.h>
#include <Spore/Simulator/cPlanet.h>
#include <Spore/Terrain/cTerrainSphere.h>

// One definition per SDK entry. Linking entire SDK objects also pulls in duplicate bindings.
auto_STATIC_METHOD_VOID(Simulator, SpaceTeleportTo, Args(cStarRecord* star), Args(star));
namespace Simulator {
auto_STATIC_METHOD_VOID(cPlanetRecord,Create,Args(PlanetID planetId,cPlanetRecordPtr& dst),Args(planetId,dst));
auto_METHOD_VOID_(cEllipticalOrbit,Precalculate);
auto_METHOD_VOID(cStarManager,RecordToPlanet,Args(cPlanetRecord* record,cPlanetPtr& dst),Args(record,dst));
auto_STATIC_METHOD_(cStarManager,cStarManager*,Get);
auto_METHOD_VOID(cStarManager,RequirePlanetsForStar,Args(cStarRecord* target,StarRequestFilter* filter),Args(target,filter));
auto_STATIC_METHOD_(cSimulatorSpaceGame,cSimulatorSpaceGame*,Get);
auto_METHOD_(cStarRecord,eastl::vector<cPlanetRecordPtr>&,GetPlanetRecords);
auto_METHOD_VOID(cStarManager,GetDefaultTerrainThemeFlora,
    Args(const ResourceKey& terrain,eastl::vector<ResourceKey>& plants),Args(terrain,plants));
auto_METHOD_VOID(cStarManager,PickAnimalSpecies,
    Args(const eastl::vector<ResourceKey>& source,int score,int rows,int herbivores,int carnivores,eastl::vector<ResourceKey>& animals),
    Args(source,score,rows,herbivores,carnivores,animals));
auto_METHOD(cStarManager,cEmpire*,GetEmpireForStar,Args(cStarRecord* star),Args(star));
auto_METHOD_VOID(cPlanet,SetRepresentationMode,Args(PlanetRepresentationMode mode),Args(mode));
auto_METHOD_(cPlanetRecord,const ResourceKey&,GetCitizenSpeciesKey);
ResourceKey cPlanetRecord::GetTerrainScriptSource(){
    ResourceKey key;
    CALL(GetAddress(cPlanetRecord,GetTerrainScriptSource),void,Args(cPlanetRecord*,ResourceKey&),Args(this,key));
    return key;
}
auto_STATIC_METHOD_VOID(cPlanetRecord,FillPlanetDataForTechLevel,
    Args(cPlanetRecord* record,TechLevel level),Args(record,level));
}
namespace Editors {
auto_STATIC_METHOD_(cSpeciesManager,cSpeciesManager*,Get);
auto_METHOD(cSpeciesManager,Simulator::cSpeciesProfile*,GetSpeciesProfile,Args(const ResourceKey& key),Args(key));
}
namespace App {
auto_STATIC_METHOD_(IPropManager,IPropManager*,Get);
}
namespace Terrain {
auto_STATIC_METHOD_(ITerrainResourceManager,ITerrainResourceManager*,Get);
auto_METHOD_const(cTerrainMapSet,float,GetHeight,Args(const Vector3& direction),Args(direction));
auto_METHOD_VOID_(cTerrainSphere,PrepareShaderData);
}
namespace Resource {
auto_STATIC_METHOD_(IResourceManager,IResourceManager*,Get);
auto_STATIC_METHOD(Paths,Database*,GetSaveArea,Args(SaveAreaID area),Args(area));
}

spore_sdk::CalculateTScore spore_sdk::nativeTScore(){
    const auto address=Simulator::Addresses(cTerraformingManager)::CalculateTScore;
    return address?reinterpret_cast<CalculateTScore>(baseAddress+address):nullptr;
}

bool spore_sdk::resolveCitizenProfile(Simulator::cStarRecord& star){
    if(ModAPI::GetGameType()!=ModAPI::GameType::March2017)return false;
    constexpr uintptr_t imageBase=0x400000,resolveStarSpecies=0xbba670;
    constexpr unsigned char entry[]{0x56,0x8b,0xf1,0x8b,0x4e,0x74,0x8d,0x46,0x74};
    const auto address=baseAddress+resolveStarSpecies-imageBase;
    if(std::memcmp(reinterpret_cast<const void*>(address),entry,sizeof(entry)))return false;
    using Resolve=Simulator::cSpeciesProfile*(__thiscall*)(Simulator::cStarRecord*);
    return reinterpret_cast<Resolve>(address)(&star)!=nullptr;
}
