#include "galaxy_planet_native.h"
#include "galaxy_ecology.h"
#include "galaxy_planet_design.h"
#include "galaxy_planet_preview.h"

#include <Spore/ModAPI.h>
#include <Spore/App/IPropManager.h>
#include <Spore/App/PropertyList.h>
#include <Spore/Simulator/cSolarSystem.h>
#include <Spore/Simulator/cStar.h>
#include <Spore/Simulator/SubSystem/PlanetModel.h>
#include <Spore/Simulator/SubSystem/SpacePlayerData.h>
#include <Spore/Simulator/SubSystem/StarManager.h>
#include <Spore/Simulator/SubSystem/TerraformingManager.h>
#include <Spore/Terrain/ITerrainResourceManager.h>
#include <Spore/Terrain/cTerrainMapSet.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>

// Bind only these entries. Pulling in the SDK's whole Planets object duplicates the
// explicitly bound entry points that the Universe module already uses.
namespace Simulator {
auto_STATIC_METHOD_VOID(cPlanetRecord,Create,Args(PlanetID planetId,cPlanetRecordPtr& dst),Args(planetId,dst));
auto_METHOD_VOID_(cEllipticalOrbit,Precalculate);
auto_METHOD_VOID(cStarManager,RecordToPlanet,Args(cPlanetRecord* record,cPlanetPtr& dst),Args(record,dst));
}
namespace App {
auto_STATIC_METHOD_(IPropManager,IPropManager*,Get);
}
namespace Terrain {
auto_STATIC_METHOD_(ITerrainResourceManager,ITerrainResourceManager*,Get);
auto_METHOD_const(cTerrainMapSet,float,GetHeight,Args(const Vector3& direction),Args(direction));
}

namespace galaxy_planet_native {
namespace {

using namespace galaxy_planet_design;
using Simulator::cPlanetRecord;
using Simulator::cSolarSystem;
using Simulator::cStarRecord;
using Simulator::PlanetID;
using Simulator::PlanetRepresentationMode;

constexpr uint32_t customTerrainGroup=0x459A104A;
constexpr size_t maxPlanetIndex=std::numeric_limits<signed char>::max()-1;
constexpr float normalPlanetRadius=500.f;

// The fields below are those used by the native terrain generator and the stock
// Galactic Adventures terrain tools, also present in the base game's planet scripts.
constexpr uint32_t sourceScriptField=0x00B2CCCB;
constexpr uint32_t stampKeysField=0x02A907B5;
constexpr uint32_t stampTransformsField=0x02A907B6;
constexpr uint32_t terrainSeedField=0x02A907B7;
constexpr uint32_t stampTimesField=0x03A23F97;
constexpr uint32_t planetClimateField=0x03A23F98;
constexpr uint32_t planetInfoField=0x03A23F99;
constexpr uint32_t stampSeedsField=0x03DD8E59;
constexpr uint32_t stampStrengthsField=0x03DD8E5A;
constexpr uint32_t stampWaterLevelsField=0x7A6AA70B;

constexpr uint32_t temperateScripts=0x4184A700,dryScripts=0x4184A600;
constexpr std::array<std::array<uint32_t,2>,4> stockTerrains{{
    {id("kc-ContinentalDivide"),temperateScripts},
    {id("kc-HexArchipelagos"),temperateScripts},
    {id("kc-fastplanet-HighMountains"),temperateScripts},
    {id("kc-fractaldesert"),dryScripts}
}};
constexpr std::array<uint32_t,3> stockBrushes{
    0x03FD5265, // BR_raise
    0x03FD5261, // BR_lower
    0x053471DE  // BR_flatten
};
constexpr float referenceBrushAngle=.16f;
std::map<uint32_t,cStarRecordPtr> customSystems;

using TerrainMessageHandler=bool(__thiscall*)(App::IMessageListener*,uint32_t,void*);
TerrainMessageHandler originalTerrainMessage=nullptr;
TerrainMessageHandler* terrainMessageSlot=nullptr;

bool __fastcall handleTerrainMessage(App::IMessageListener* listener,void*,uint32_t message,void* payload){
    constexpr uint32_t impostorJobComplete=0x03D5BF9A;
    if(message==impostorJobComplete){
        const auto* sphere=static_cast<::Terrain::cTerrainSphere*>(listener);
        // The native listener is also called before an impostor has allocated
        // textures. Its completion handler dereferences the slots unchecked.
        if(!sphere->field_884 || !sphere->field_888 || !sphere->field_88C || !sphere->field_890)
            return false;
    }
    return originalTerrainMessage(listener,message,payload);
}

bool replaceTerrainMessage(TerrainMessageHandler* slot,TerrainMessageHandler expected,TerrainMessageHandler replacement){
    DWORD protection;
    if(!VirtualProtect(slot,sizeof(*slot),PAGE_READWRITE,&protection))return false;
    auto* previous=InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(slot),
        reinterpret_cast<void*>(replacement),reinterpret_cast<void*>(expected));
    DWORD discarded;
    VirtualProtect(slot,sizeof(*slot),protection,&discarded);
    return previous==reinterpret_cast<void*>(expected);
}

bool ensureTerrainMessageGuard(){
    if(terrainMessageSlot)return true;
    if(ModAPI::GetGameType()!=ModAPI::GameType::March2017)return false;
    constexpr uintptr_t imageBase=0x400000,messageEntry=0xfa92b0,messageVtableSlot=0x1490b88;
    constexpr unsigned char prologue[]{0x83,0xec,0x2c,0x55,0x33,0xed,0x57,0x8b,0xf9};
    auto* entry=reinterpret_cast<const void*>(baseAddress+messageEntry-imageBase);
    auto* slot=reinterpret_cast<TerrainMessageHandler*>(baseAddress+messageVtableSlot-imageBase);
    if(std::memcmp(entry,prologue,sizeof(prologue)))return false;
    originalTerrainMessage=reinterpret_cast<TerrainMessageHandler>(const_cast<void*>(entry));
    if(!replaceTerrainMessage(slot,originalTerrainMessage,reinterpret_cast<TerrainMessageHandler>(handleTerrainMessage)))
        return false;
    terrainMessageSlot=slot;
    return true;
}

bool isStellarSystem(const cStarRecord& star){
    return star.mType>=Simulator::StarType::StarG && star.mType<=Simulator::StarType::BinaryMM;
}

ResourceKey terrainKey(uint32_t planet){
    return {planet,TypeIDs::prop,customTerrainGroup};
}

Transform stampOnPlanet(const Brush& brush,float radius){
    const auto up=Math::Vector3{brush.x,brush.y,brush.z}.Normalized();
    const auto reference=std::abs(up.z)<.95f?Math::Vector3{0,0,1}:Math::Vector3{0,1,0};
    const auto east=reference.Cross(up).Normalized();
    const auto north=up.Cross(east);
    Math::Matrix3 basis;
    basis.m[0][0]=east.x; basis.m[0][1]=east.y; basis.m[0][2]=east.z;
    basis.m[1][0]=north.x; basis.m[1][1]=north.y; basis.m[1][2]=north.z;
    basis.m[2][0]=up.x; basis.m[2][1]=up.y; basis.m[2][2]=up.z;
    return Transform().SetOffset(up*radius).SetRotation(basis).SetScale(brush.radius/referenceBrushAngle);
}

PropertyListPtr newNativePropertyList(){
    if(ModAPI::GetGameType()!=ModAPI::GameType::March2017)return {};
    // The SDK's local PropertyList ctor links unsupported stream classes. Use the
    // same native allocator and ctor invoked by TerrainResourceManager::SaveTerrain.
    constexpr uintptr_t imageBase=0x400000,nativeAlloc=0xf47240,nativeCtor=0x6a1b90;
    constexpr uintptr_t terrainAllocLabel=0x14901f0,terrainCtorLabel=0x14901dc;
    constexpr unsigned char allocEntry[]{0x8b,0x44,0x24,0x18,0x8b,0x4c,0x24,0x14,0x8b,0x54,0x24,0x08};
    constexpr unsigned char ctorEntry[]{0x8b,0xc1,0xc7,0x00};
    const auto relocate=[imageBase](uintptr_t addr){return baseAddress+addr-imageBase;};
    if(std::memcmp(reinterpret_cast<const void*>(relocate(nativeAlloc)),allocEntry,sizeof(allocEntry)) ||
       std::memcmp(reinterpret_cast<const void*>(relocate(nativeCtor)),ctorEntry,sizeof(ctorEntry)))return {};
    using Alloc=void*(__cdecl*)(size_t,const void*,int,int,int,int);
    using Construct=App::PropertyList*(__thiscall*)(void*,const void*);
    auto* storage=reinterpret_cast<Alloc>(relocate(nativeAlloc))(sizeof(App::PropertyList),
        reinterpret_cast<const void*>(relocate(terrainAllocLabel)),0,0,0,0);
    if(!storage)return {};
    return PropertyListPtr(reinterpret_cast<Construct>(relocate(nativeCtor))(storage,
        reinterpret_cast<const void*>(relocate(terrainCtorLabel))));
}

void setTerrainClimate(App::PropertyList& terrain,galaxy_ecology::Climate climate,float water){
    App::Property value;
    terrain.SetProperty(planetClimateField,&value.SetValueVector3({water,climate.temperature,climate.atmosphere}));
}

bool registerTerrain(const ResourceKey& output,const Design& design,galaxy_ecology::Climate climate,float water){
    auto* props=App::IPropManager::Get();
    auto* terrain=::Terrain::ITerrainResourceManager::Get();
    if(!props || !terrain || !ensureTerrainMessageGuard())return false;
    const auto& source=stockTerrains[unsigned(design.terrain)];
    PropertyListPtr script;
    if(!props->GetPropertyList(source[0],source[1],script) || !script)return false;

    eastl::vector<ResourceKey> keys;
    eastl::vector<Transform> transforms;
    eastl::vector<float> times,strengths,waterLevels;
    App::Property::GetArrayKey(script.get(),stampKeysField,keys);
    App::Property::GetArrayTransform(script.get(),stampTransformsField,transforms);
    if(keys.size()!=transforms.size())return false;
    App::Property::GetArrayFloat(script.get(),stampTimesField,times);
    App::Property::GetArrayFloat(script.get(),stampStrengthsField,strengths);
    App::Property::GetArrayFloat(script.get(),stampWaterLevelsField,waterLevels);
    times.resize(keys.size(),0.f);
    strengths.resize(keys.size(),1.f);
    const bool hasWaterLevels=!waterLevels.empty();
    if(hasWaterLevels)waterLevels.resize(keys.size(),design.water);
    Math::Vector3 info{0.f,0.f,normalPlanetRadius};
    App::Property::GetVector3(script.get(),planetInfoField,info);

    for(const auto& brush:design.brushes){
        keys.push_back(ResourceKey(stockBrushes[unsigned(brush.tool)]));
        transforms.push_back(stampOnPlanet(brush,info.z));
        times.push_back(0.f);
        strengths.push_back(brush.strength);
        if(hasWaterLevels)waterLevels.push_back(design.water);
    }

    auto custom=newNativePropertyList();
    if(!custom)return false;
    // Retain the stock visual palette, low-level settings, and the terrain authoring defaults.
    custom->CopyFrom(script.get());
    const ResourceKey origin{source[0],TypeIDs::prop,source[1]};
    constexpr auto copy=App::Property::kPropertyFlagArrayByCopy;
    App::Property value;
    custom->SetProperty(sourceScriptField,&value.SetValueKey(origin));
    if(!custom->HasProperty(terrainSeedField))
        custom->SetProperty(terrainSeedField,&value.SetValueUInt32(source[0]));
    setTerrainClimate(*custom,climate,water);
    if(!keys.empty()){
        custom->SetProperty(stampKeysField,&value.SetArrayKey(keys.data(),keys.size(),copy));
        custom->SetProperty(stampTransformsField,&value.SetArrayTransform(transforms.data(),transforms.size(),copy));
        custom->SetProperty(stampTimesField,&value.SetArrayFloat(times.data(),times.size(),copy));
        custom->SetProperty(stampStrengthsField,&value.SetArrayFloat(strengths.data(),strengths.size(),copy));
        if(hasWaterLevels)
            custom->SetProperty(stampWaterLevelsField,&value.SetArrayFloat(waterLevels.data(),waterLevels.size(),copy));
    }
    // Old scripts may supply a seed for only their original entries. Use the
    // resource's deterministic seed for every stamp, including the new ones.
    if(!design.brushes.empty())custom->RemoveProperty(stampSeedsField);
    props->AddPropertyList(custom.get(),output.instanceID,output.groupID);
    if(terrain->GetPropertyList(output)==custom.get())return true;
    props->RemovePropertyList(custom.get());
    return false;
}

void removeRegisteredTerrain(const ResourceKey& key){
    if(auto* props=App::IPropManager::Get()){
        PropertyListPtr custom;
        if(props->GetPropertyList(key.instanceID,key.groupID,custom) && custom)
            props->RemovePropertyList(custom.get());
    }
}

float outerOrbit(const cStarRecord& star){
    float radius=0.f;
    for(const auto& record:star.mPlanets){
        if(!record || record->IsMoon() || record->mOrbit.mbNullOrbit)continue;
        const auto& orbit=record->mOrbit;
        const float edge=orbit.mCache.mSemiMajorAxis*(1.f+orbit.mEccentricity);
        if(std::isfinite(edge))radius=std::max(radius,edge);
    }
    return radius;
}

void setOrbit(cPlanetRecord& record,const cStarRecord& star,float position){
    const float existing=outerOrbit(star);
    const float distance=std::max(35.f,existing+std::max(18.f,existing*.15f))+
        position*std::max(55.f,existing*.48f);
    auto& orbit=record.mOrbit;
    orbit.mbNullOrbit=false;
    orbit.mPlaneNormal={0,0,1};
    orbit.mEccentricity=0.f;
    const float phase=float((record.mKey.internalValue>>24)%9u)*2.39996323f;
    orbit.mPerihelion={distance*std::cos(phase),distance*std::sin(phase),0};
    orbit.mPeriod=std::clamp(distance*.64f,25.f,420.f);
    orbit.Precalculate();
}

bool owns(const cPlanetRecord& record,uint32_t id){
    return record.mKey.internalValue==id && record.mGeneratedTerrainKey==terrainKey(id);
}

} // namespace

int terrascore(float atmosphere,float temperature){
    // This game's two-float helper uses cdecl, despite the SDK member declaration.
    // A member call would leave both arguments on the stack after returning.
    using Calculate=int(__cdecl*)(float,float);
    const auto address=Simulator::Addresses(cTerraformingManager)::CalculateTScore;
    return address?reinterpret_cast<Calculate>(baseAddress+address)(atmosphere,temperature):0;
}

std::optional<uint32_t> nextId(cStarRecord& star){
    if(!isStellarSystem(star) || !star.mKey.internalValue)return {};
    star.GetPlanetRecords();
    if(star.mPlanets.size()>maxPlanetIndex ||
       std::any_of(star.mPlanets.begin(),star.mPlanets.end(),[](const auto& record){return !record;}))return {};
    return PlanetID(star.mKey,unsigned(star.mPlanets.size())).internalValue;
}

static void setRecordClimate(cPlanetRecord& record,galaxy_ecology::Climate climate,float water){
    const int score=std::clamp(terrascore(climate.atmosphere,climate.temperature),0,3);
    record.mType=Simulator::PlanetType(int(Simulator::PlanetType::T0)+score);
    record.mTemperatureScore=climate.temperature;
    record.mAtmosphereScore=climate.atmosphere;
    record.mWaterScore=water;
}

bool attach(cStarRecord& star,cSolarSystem& system,uint32_t planetId,const Design& design,
    galaxy_ecology::Climate climate,float water,OrbitState state){
    if(!normalized(climate.temperature) || !normalized(climate.atmosphere) || !normalized(water) ||
       !valid(design) || design.name.empty() || !isStellarSystem(star) ||
       !system.mpOwnerStar || system.mpOwnerStar->mpStarRecord.get()!=&star ||
       PlanetID(planetId).GetStarID()!=star.mKey)return false;

    auto* manager=Simulator::cStarManager::Get();
    if(!manager)return false;
    star.GetPlanetRecords();
    const auto index=planetId>>24;
    if(index>maxPlanetIndex || index>star.mPlanets.size())return false;
    auto& live=system.mPlanets;
    const auto found=std::find_if(live.begin(),live.end(),[planetId](const auto& planet){
        return planet && planet->mpPlanetRecord && planet->mpPlanetRecord->mKey.internalValue==planetId;
    });
    if(found!=live.end()){
        auto& record=*(*found)->mpPlanetRecord;
        if(!owns(record,planetId))return false;
        if(state==OrbitState::Destroyed){
            record.mFlags|=Simulator::kPlanetFlagIsDestroyed;
            (*found)->SetRepresentationMode(PlanetRepresentationMode::Nothing);
            customSystems.insert_or_assign(star.mKey.internalValue,cStarRecordPtr(&star));
            return true;
        }
        auto* props=App::IPropManager::Get();
        if(!props)return false;
        PropertyListPtr script;
        if(props->GetPropertyList(planetId,customTerrainGroup,script) && script){
            setTerrainClimate(*script,climate,water);
        }else if(!registerTerrain(terrainKey(planetId),design,climate,water))return false;
        setRecordClimate(record,climate,water);
        customSystems.insert_or_assign(star.mKey.internalValue,cStarRecordPtr(&star));
        return true;
    }

    const bool append=index==star.mPlanets.size();
    cPlanetRecordPtr record;
    if(!append){
        record=star.mPlanets[index];
        if(!record || !owns(*record,planetId))return false;
    }
    if(state==OrbitState::Active && !registerTerrain(terrainKey(planetId),design,climate,water))return false;
    if(append){
        cPlanetRecord::Create(PlanetID(planetId),record);
        if(!record){
            if(state==OrbitState::Active)removeRegisteredTerrain(terrainKey(planetId));
            return false;
        }
        const auto name=std::u16string(design.name.begin(),design.name.end());
        record->mName.assign(name.c_str());
        record->mFlags=0;
        record->mbHomeWorld=false;
        record->mTechLevel=Simulator::TechLevel::None;
        record->mGeneratedTerrainKey=terrainKey(planetId);
        setRecordClimate(*record,climate,water);
        setOrbit(*record,star,design.orbit);
    }

    if(state==OrbitState::Destroyed){
        // Keep the native index and orbit radius for worlds created after this one.
        record->mFlags|=Simulator::kPlanetFlagIsDestroyed;
    }

    cPlanetPtr planet;
    if(state==OrbitState::Active){
        const auto oldType=record->mType;
        const auto oldTemperature=record->mTemperatureScore;
        const auto oldAtmosphere=record->mAtmosphereScore;
        const auto oldWater=record->mWaterScore;
        if(!append)setRecordClimate(*record,climate,water);
        manager->RecordToPlanet(record.get(),planet);
        if(!planet || planet->mpPlanetRecord!=record){
            record->mType=oldType;
            record->mTemperatureScore=oldTemperature;
            record->mAtmosphereScore=oldAtmosphere;
            record->mWaterScore=oldWater;
            removeRegisteredTerrain(terrainKey(planetId));
            return false;
        }
    }
    if(append){
        star.mPlanets.push_back(record);
        star.mPlanetCount=char(star.mPlanets.size());
    }
    if(planet){
        live.push_back(planet);
        if(!record->IsDestroyed())planet->SetRepresentationMode(PlanetRepresentationMode::VisiblePlanetAndHitSphere);
    }
    customSystems.insert_or_assign(star.mKey.internalValue,cStarRecordPtr(&star));
    return true;
}

namespace {
bool detachFromStar(cStarRecord& star,cSolarSystem* system,uint32_t planetId){
    if(star.mPlanets.empty() || !star.mPlanets.back() || !owns(*star.mPlanets.back(),planetId))return false;
    const auto record=star.mPlanets.back();
    if(system){
        auto& live=system->mPlanets;
        const auto found=std::find_if(live.begin(),live.end(),[&record](const auto& planet){
            return planet && planet->mpPlanetRecord==record;
        });
        if(found!=live.end()){
            (*found)->SetRepresentationMode(PlanetRepresentationMode::Nothing);
            live.erase(found);
        }
    }
    if(auto* manager=Simulator::cStarManager::Get()){
        auto& cached=manager->field_50;
        cached.erase(std::remove_if(cached.begin(),cached.end(),[&record](const auto& planet){
            return planet && planet->mpPlanetRecord==record;
        }),cached.end());
    }
    star.mPlanets.pop_back();
    star.field_98.erase(std::remove(star.field_98.begin(),star.field_98.end(),record),star.field_98.end());
    star.mPlanetCount=char(star.mPlanets.size());
    removeRegisteredTerrain(terrainKey(planetId));
    return true;
}

} // namespace

bool detach(cStarRecord& star,cSolarSystem& system,uint32_t planetId){
    return detachFromStar(star,&system,planetId);
}

void detachAll(){
    if(Simulator::GetCurrentContext()==Simulator::SpaceContext::Planet)return;
    auto* active=Simulator::GetActiveStar();
    for(auto& [id,star]:customSystems){
        if(!star)continue;
        auto* system=active && active->mpStarRecord.get()==star.get()?active->mpSolarSystem.get():nullptr;
        while(!star->mPlanets.empty() && star->mPlanets.back()){
            const auto planetId=star->mPlanets.back()->mKey.internalValue;
            if(!detachFromStar(*star,system,planetId))break;
        }
    }
    customSystems.clear();
}

void removeTerrainMessageGuard(){
    if(!terrainMessageSlot)return;
    replaceTerrainMessage(terrainMessageSlot,reinterpret_cast<TerrainMessageHandler>(handleTerrainMessage),originalTerrainMessage);
    terrainMessageSlot=nullptr;
}

bool sampleBaseTerrain(const Design& design,galaxy_planet_preview::HeightMap& result){
    using galaxy_planet_preview::HeightMap;
    if(!valid(design) || Simulator::GetCurrentContext()!=Simulator::SpaceContext::SolarSystem)return false;
    auto* terrain=::Terrain::ITerrainResourceManager::Get();
    if(!terrain)return false;

    // This property is scoped to the off-screen generator and cannot collide
    // with the registered recipe used to load or land on a real planet.
    const ResourceKey preview{id("UniversePlanetPreview")+unsigned(design.terrain),TypeIDs::prop,customTerrainGroup+1};
    Design base=design;
    base.brushes.clear();
    if(!registerTerrain(preview,base,{base.temperature,base.atmosphere},base.water))return false;
    eastl::intrusive_ptr<::Terrain::ITerrain> generated;
    const bool loaded=terrain->LoadPlanet(preview,generated,false,true,2.f);
    const auto* map=loaded && generated && !generated->IsLoading()?generated->GetTerrainMapSet():nullptr;
    bool available=map && map->mMaps[size_t(::Terrain::TerrainMapIndex::HeightMap)] &&
        std::isfinite(map->mPlanetRadius) && map->mPlanetRadius>0.f &&
        std::isfinite(map->mAltitudeRange) && map->mAltitudeRange>0.f &&
        std::isfinite(map->mWaterLevel);
    if(available){
        constexpr float pi=3.14159265358979323846f;
        for(size_t y=0;y<HeightMap::height;++y){
            const float latitude=-pi*.5f+pi*float(y)/float(HeightMap::height-1);
            const float latitudeScale=std::cos(latitude);
            const float z=std::sin(latitude);
            for(size_t x=0;x<HeightMap::width;++x){
                const float longitude=2.f*pi*float(x)/float(HeightMap::width);
                const Math::Vector3 direction{std::cos(longitude)*latitudeScale,std::sin(longitude)*latitudeScale,z};
                const float height=(map->GetHeight(direction)-map->mPlanetRadius)/map->mAltitudeRange;
                result.heights[y*HeightMap::width+x]=std::isfinite(height)?std::clamp(height,-1.f,1.f):0.f;
            }
        }
        const auto [low,high]=std::minmax_element(result.heights.begin(),result.heights.end());
        // A registered preview can still contain the generator's flat placeholder map.
        constexpr float minimumPreviewRelief=.04f;
        available=*high-*low>=minimumPreviewRelief;
        result.sea=map->mWaterLevel;
        result.water=base.water;
        result.terrain=base.terrain;
        result.appliedBrushes.clear();
        ++result.revision;
    }
    generated=nullptr;
    removeRegisteredTerrain(preview);
    return available;
}

bool terrainReady(cPlanetRecord& record){
    if(!owns(record,record.mKey.internalValue) || Simulator::GetActivePlanetRecord()!=&record)
        return false;
    const auto* model=Simulator::cPlanetModel::Get();
    if(!model)return false;
    auto* terrain=model->mpTerrain?model->mpTerrain.get():model->mpSphere.get();
    const auto* map=terrain?terrain->GetTerrainMapSet():nullptr;
    return map && map->mMaps[size_t(::Terrain::TerrainMapIndex::HeightMap)] &&
        std::isfinite(map->mPlanetRadius) && map->mPlanetRadius>1.f;
}

} // namespace galaxy_planet_native
