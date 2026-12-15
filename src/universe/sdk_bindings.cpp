#include <Spore/ModAPI.h>
#include <Spore/Editors/SpeciesManager.h>
#include <Spore/Resource/Paths.h>
#include <Spore/Resource/Database.h>
#include <Spore/Simulator/SubSystem/StarManager.h>
#include <Spore/Simulator/cPlanet.h>
#include <Spore/Terrain/cTerrainSphere.h>

// Bind the specific record accessor without importing the whole StarManager SDK object.
namespace Simulator {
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
namespace Terrain {
auto_METHOD_VOID_(cTerrainSphere,PrepareShaderData);
}
namespace Resource {
auto_STATIC_METHOD(Paths,Database*,GetSaveArea,Args(SaveAreaID area),Args(area));
}
