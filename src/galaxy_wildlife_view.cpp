#include "galaxy_wildlife_view.h"
#include "galaxy_camera_native.h"
#include "galaxy_wildlife.h"
#include "sdk/plants.h"
#include <Spore/ModAPI.h>
#include <Spore/App/IGameModeManager.h>
#include <Spore/App/ICameraManager.h>
#include <Spore/Anim/IAnimManager.h>
#include <Spore/Editors/BakeManager.h>
#include <Spore/Editors/Editor.h>
#include <Spore/Graphics/ILightingManager.h>
#include <Spore/Graphics/IModelManager.h>
#include <Spore/Graphics/ITextureManager.h>
#include <Spore/Resource/IResourceManager.h>
#include <Spore/Resource/Paths.h>
#include <Spore/Simulator/cGamePlant.h>
namespace Simulator { using eastl::intrusive_ptr; }
#include <Spore/Simulator/SubSystem/GameNounManager.h>
#include <Spore/Simulator/SubSystem/GamePlantManager.h>
#include <Spore/Terrain/ITerrain.h>
#include <Spore/Terrain/cTerrainMapSet.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <d3d9.h>
#include <fstream>
#include <map>
#include <set>
#include <string>

namespace galaxy_wildlife_view {
namespace {
using Math::Vector3;
using galaxy_wildlife::Behavior;
using galaxy_wildlife::Individual;
constexpr uint32_t cameraId=id("GalaxyWildlifeHabitatObserver");
constexpr uint32_t worldId=id("GalaxyWildlifeHabitatModels");
constexpr uint32_t floraLOD0Group=0x40667100;
constexpr uint32_t floraDiffuseGroup=0x40662900;
// TLSA groups in Spore's PatchData and EP1 packages.
constexpr uint32_t walk=0x0354559b,run=0x035455a4,graze=0x026deca8,bite=0x342ba71a,
    mate=0x31527640,hatch=0xf14faa57;
constexpr float habitatRadius=65.f,animalHeight=3.5f;
constexpr float adultAge=galaxy_wildlife::adulthoodSeconds;
constexpr size_t renderLimit=24;
constexpr auto& feedingSites=galaxy_wildlife::plantSites;
constexpr size_t managedPlantLimit=galaxy_species_habitat::maximumPlantSpecies;
constexpr size_t nativeRosterLimit=galaxy_wildlife::maximumSpeciesIndex+1;
constexpr size_t specimensPerSpecies=3;
constexpr size_t plantRenderLimit=nativeRosterLimit*specimensPerSpecies;
constexpr std::array<size_t,managedPlantLimit-feedingSites.size()> supplementalSites{1,2,4};
constexpr galaxy_wildlife::Position plantOffsets[]{{-.20f,.12f},{.10f,-.22f},{.21f,.12f},{-.12f,-.20f}};

constexpr size_t plantRosterSlot(size_t renderSlot,size_t speciesCount){
    const auto primary=std::max(feedingSites.size(),speciesCount);
    const auto count=primary+(specimensPerSpecies-1)*speciesCount;
    if(!speciesCount || renderSlot>=count)return speciesCount;
    return (renderSlot<primary?renderSlot:renderSlot-primary)%speciesCount;
}
static_assert(plantRosterSlot(5,2)==1 && plantRosterSlot(6,2)==0 && plantRosterSlot(10,2)==2);
static_assert(plantRosterSlot(6,9)==6 && plantRosterSlot(7,9)==7 && plantRosterSlot(8,9)==8);
static_assert(plantRosterSlot(11,9)==2 && plantRosterSlot(20,9)==2 && plantRosterSlot(27,9)==9);

struct Actor {
    AnimatedCreaturePtr creature;
    ResourceKey key;
    Transform transform;
    Vector3 ground;
    float scale=1.f,foot=0.f;
    float birthDisplay=0.f,matingDisplay=0.f,lastBreedingCooldown=0.f;
    Anim::AnimIndex clip=-1;
    uint32_t requestedAnimation=0;
    bool visible=false;
};
struct Plant {
    ModelPtr model;
    ResourceKey key,species;
    Vector3 ground{};
    float scale=1.f,foot=0.f;
    ULONGLONG retryAt=0;
};
ITerrainPtr terrain;
IModelWorldPtr models;
IAnimWorldPtr animations;
ILightingWorldPtr lighting;
std::map<uint32_t,Actor> actors;
std::array<Plant,plantRenderLimit> plants;
std::map<ResourceKey,ResourceKey> plantModels;
std::map<ResourceKey,std::optional<Math::ColorRGBA>> plantColors;
std::map<ResourceKey,PlantPaint> paintedTextures;
std::map<ResourceKey,IDirect3DTexture9*> uploadedPaint;
std::filesystem::path plantPaintDirectory;
std::map<ResourceKey,ResourceKey> plantReplacements;
std::set<ResourceKey> requestedPlantBakes;
std::vector<Individual> candidates;
std::optional<uint32_t> selected;
std::optional<unsigned> selectedSpecies;
ResourceKey selectedPlant;
Vector3 site{},up{},east{},north{},cameraTarget{};
uint32_t priorCamera=0;
ULONGLONG nextPlantLookup=0;
App::cViewer* adjustedViewer=nullptr;
float previousNear=0.f,previousFar=0.f;
float yaw=-.8f,pitch=.59f,distance=31.f;
bool hasDrawables=false;

void restoreClipping(){
    if(!adjustedViewer)return;
    adjustedViewer->SetNearPlane(previousNear);
    adjustedViewer->SetFarPlane(previousFar);
    adjustedViewer=nullptr;
}

class Observer final:public galaxy_camera::NativeCamera {
public:
    bool OnAttach(App::ICameraManager*) override{return true;}
    bool OnDeattach() override{return true;}
    void OnExit() override{restoreClipping();}
    void Update(int,App::cViewer* viewer) override{
        if(!viewer || (!selected && !selectedPlant.instanceID))return;
        if(adjustedViewer!=viewer){
            adjustedViewer=viewer;
            previousNear=viewer->GetNearPlane();
            previousFar=viewer->GetFarPlane();
        }
        viewer->SetNearPlane(.2f);
        viewer->SetFarPlane(std::max(3500.f,previousFar));
        const auto vertical=selectedPlant.instanceID?cameraTarget.Normalized():up;
        const auto horizontal=selectedPlant.instanceID?vertical.Cross(std::abs(vertical.z)<.9f?
            Vector3{0.f,0.f,1.f}:Vector3{0.f,1.f,0.f}).Normalized():east;
        const auto forward=vertical.Cross(horizontal);
        const auto side=horizontal*std::cos(yaw)+forward*std::sin(yaw);
        const auto eye=cameraTarget+(side*std::cos(pitch)+vertical*std::sin(pitch))*distance;
        viewer->SetCameraTransform(Transform().SetOffset(eye)
            .SetRotation(Math::Matrix3::LookAt(eye,cameraTarget,vertical)));
    }
};

Vector3 land(const Terrain::cTerrainMapSet& map,Vector3 offset){
    const auto length=offset.Length();
    if(!std::isfinite(length) || length<.01f)return {};
    const auto direction=offset/length;
    const float height=map.GetHeight(direction);
    return std::isfinite(height) && height>map.GetWaterHeight()+.25f?direction*height:Vector3{};
}
bool locate(const Terrain::cTerrainMapSet& map,const Vector3& anchor){
    const float length=anchor.Length();
    const auto preferred=std::isfinite(length) && length>.01f?anchor/length:Vector3{0.f,0.f,1.f};
    const auto cross=preferred.Cross(std::abs(preferred.z)<.9f?Vector3{0.f,0.f,1.f}:Vector3{0.f,1.f,0.f}).Normalized();
    const auto tangent=preferred.Cross(cross);
    auto placement=land(map,preferred);
    constexpr unsigned localSamples=36,globalSamples=72;
    for(unsigned i=0;i<localSamples+globalSamples && placement.Dot(placement)<1.f;++i){
        const float z=i<localSamples?1.f-.05f*float(i+1)/localSamples:
            1.f-2.f*(float(i-localSamples)+.5f)/globalSamples;
        const float skew=std::sqrt(std::max(0.f,1.f-z*z));
        const float angle=float(i)*2.3999632f;
        placement=land(map,preferred*z+(cross*std::cos(angle)+tangent*std::sin(angle))*skew);
    }
    if(placement.Dot(placement)<1.f)return false;
    site=placement;
    up=site.Normalized();
    east=up.Cross(std::abs(up.z)<.9f?Vector3{0.f,0.f,1.f}:Vector3{0.f,1.f,0.f}).Normalized();
    north=up.Cross(east);
    cameraTarget=site+up*2.f;
    return true;
}

Vector3 placeOnLand(const Terrain::cTerrainMapSet& map,float x,float y){
    const auto tangent=(east*x+north*y)*habitatRadius;
    for(float offset=1.f;offset>.1f;offset*=.5f){
        const auto point=land(map,site+tangent*offset);
        if(point.Dot(point)>1.f)return point;
    }
    return land(map,site);
}
Math::Matrix3 orientation(const Vector3& vertical,float heading){
    const auto forward=east*std::cos(heading)+north*std::sin(heading);
    const auto upright=Math::Quaternion::GetRotationTo({0.f,0.f,1.f},vertical);
    const auto axis=upright.ToMatrix()*Vector3{0.f,1.f,0.f};
    const float turn=std::atan2(vertical.Dot(axis.Cross(forward)),axis.Dot(forward));
    return (Math::Quaternion::FromRotation(vertical,turn)*upright).ToMatrix();
}

void animate(Actor& actor,uint32_t animation){
    if(actor.requestedAnimation==animation)return;
    actor.requestedAnimation=animation;
    if(!AnimManager.GetAnimGroup(animation))animation=walk;
    auto next=actor.creature->LoadAnimation(animation);
    if(next<0 && animation!=walk){
        animation=walk;
        next=actor.creature->LoadAnimation(walk);
    }
    if(next<0 || !actor.creature->StartAnimation(next))return;
    if(actor.clip>=0 && actor.clip!=next){
        actor.creature->SetLoop(actor.clip,false);
        actor.creature->SetLoopTimes(actor.clip,1.f);
    }
    actor.clip=next;
    const bool loop=animation==walk || animation==run || animation==graze;
    actor.creature->SetLoop(next,loop);
    actor.creature->SetLoopTimes(next,loop?-1.f:1.f);
}

uint32_t animationFor(Actor& actor,const Individual& animal,float dt){
    actor.birthDisplay=std::max(0.f,actor.birthDisplay-dt);
    actor.matingDisplay=std::max(0.f,actor.matingDisplay-dt);
    if(animal.breedingCooldown>actor.lastBreedingCooldown+1.f && animal.age>=adultAge)
        actor.matingDisplay=1.5f;
    actor.lastBreedingCooldown=animal.breedingCooldown;
    if(actor.birthDisplay>0.f)return hatch;
    if(animal.behavior==Behavior::Hunting && animal.actionCooldown>0.f)return bite;
    if(animal.behavior==Behavior::Grazing)return graze;
    if(actor.matingDisplay>0.f)return mate;
    if(animal.behavior==Behavior::Hunting || animal.behavior==Behavior::Fleeing ||
       animal.behavior==Behavior::SeekingFood)return run;
    return walk;
}

void fit(Graphics::Model* model,float height,float& scale,float& foot){
    models->StallUntilLoaded(model);
    const auto bounds=models->GetBoundingBox(model);
    const float actual=bounds.upper.z-bounds.lower.z;
    scale=std::isfinite(actual) && actual>.01f?height/actual:1.f;
    foot=std::isfinite(bounds.lower.z)?-bounds.lower.z*scale:0.f;
}
const std::optional<Math::ColorRGBA>& savedPlantColor(const ResourceKey& species){
    const ResourceKey key{species.instanceID,TypeIDs::flr,species.groupID};
    if(const auto entry=plantColors.find(key);entry!=plantColors.end())return entry->second;
    static const std::optional<Math::ColorRGBA> unavailable;
    auto* resources=Resource::IResourceManager::Get();
    if(!resources)return unavailable;
    auto* saved=Resource::Paths::GetSaveArea(Resource::SaveAreaID::Plants);
    if(!saved)return unavailable;
    const auto entry=plantColors.try_emplace(key).first;
    if(!resources->FindRecord({key.instanceID,TypeIDs::bem,key.groupID},nullptr,saved))
        return entry->second;
    auto creation=key;
    Editors::cCreatureDataResource* raw=nullptr;
    if(Editors::cEditor::LoadCreatureData(&creation,&raw) && raw){
        eastl::intrusive_ptr<Editors::cCreatureDataResource> plant(raw,false);
        const auto& paint=plant->mProperties.mSkinColor1;
        if(std::isfinite(paint.r) && std::isfinite(paint.g) && std::isfinite(paint.b))
            entry->second=Math::ColorRGBA{paint.r,paint.g,paint.b,1.f};
    }
    return entry->second;
}

void applyPlantColor(Graphics::Model& model,const Math::ColorRGBA& color){
    model.SetColor(color);
    model.mFlags|=Graphics::kModelFlagUseColor;
}

std::filesystem::path plantPaintPath(const ResourceKey& key){
    return plantPaintDirectory/(std::to_string(key.instanceID)+"-"+std::to_string(key.groupID)+".argb");
}

bool validPaintSize(uint32_t width,uint32_t height){
    return width>=128 && height>=128 && width<=2048 && height<=2048;
}

const PlantPaint& loadPlantPaint(const ResourceKey& species){
    const ResourceKey key{species.instanceID,TypeIDs::flr,species.groupID};
    auto [entry,inserted]=paintedTextures.try_emplace(key);
    if(!inserted || plantPaintDirectory.empty())return entry->second;
    std::ifstream paint(plantPaintPath(key),std::ios::binary);
    uint32_t size[2]{};
    if(!paint.read(reinterpret_cast<char*>(size),sizeof(size)) || !validPaintSize(size[0],size[1]))return entry->second;
    PlantPaint image{size[0],size[1],std::vector<uint32_t>(size[0]*size[1])};
    if(paint.read(reinterpret_cast<char*>(image.pixels.data()),image.pixels.size()*sizeof(uint32_t)))
        entry->second=std::move(image);
    return entry->second;
}

bool uploadPlantPaint(const ResourceKey& species,Graphics::Texture* texture){
    const auto& image=loadPlantPaint(species);
    if(image.pixels.empty())return false;
    auto* raster=texture?texture->GetRaster():nullptr;
    if(!raster || !raster->pTexture || raster->width!=image.width || raster->height!=image.height)return false;
    auto& uploaded=uploadedPaint[species];
    if(uploaded==raster->pTexture)return true;

    using LoadSurface=HRESULT (WINAPI*)(IDirect3DSurface9*,const PALETTEENTRY*,const RECT*,const void*,D3DFORMAT,
        UINT,const PALETTEENTRY*,const RECT*,DWORD,D3DCOLOR);
    using FilterTexture=HRESULT (WINAPI*)(IDirect3DBaseTexture9*,const PALETTEENTRY*,UINT,DWORD);
    static const auto library=LoadLibraryExW(L"d3dx9_43.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
    static const auto load=library?reinterpret_cast<LoadSurface>(GetProcAddress(library,"D3DXLoadSurfaceFromMemory")):nullptr;
    static const auto filter=library?reinterpret_cast<FilterTexture>(GetProcAddress(library,"D3DXFilterTexture")):nullptr;
    if(!load || !filter)return false;
    IDirect3DSurface9* surface=nullptr;
    if(FAILED(raster->pTexture->GetSurfaceLevel(0,&surface)))return false;
    const RECT source{0,0,LONG(image.width),LONG(image.height)};
    constexpr DWORD triangleFilter=4;
    const auto result=load(surface,nullptr,nullptr,image.pixels.data(),D3DFMT_A8R8G8B8,
        image.width*sizeof(uint32_t),nullptr,&source,triangleFilter,0);
    surface->Release();
    if(FAILED(result))return false;
    filter(raster->pTexture,nullptr,0,triangleFilter);
    uploaded=raster->pTexture;
    return true;
}

void applyPlantAppearance(Graphics::Model& model,const ResourceKey& species){
    if(!loadPlantPaint(species).pixels.empty()){
        auto* textures=Graphics::ITextureManager::Get();
        if(textures && uploadPlantPaint(species,textures->GetRasterTexture(species.instanceID,floraDiffuseGroup))){
            model.mFlags&=~Graphics::kModelFlagUseColor;
            return;
        }
    }
    if(const auto& color=savedPlantColor(species))applyPlantColor(model,*color);
}

ModelPtr loadPlant(Graphics::IModelWorld& world,const ResourceKey& key,const ResourceKey& species){
    ModelPtr model=world.CreateModel(key.instanceID,key.groupID);
    // Stock flora geometry and model configuration can be in different groups.
    if(!model && species.groupID!=key.groupID)
        model=world.CreateModel(key.instanceID,species.groupID);
    if(!model)return {};
    world.StallUntilLoaded(model.get());
    const auto bounds=world.GetBoundingBox(model.get());
    const auto size=bounds.upper-bounds.lower;
    const auto extent=size.Dot(size);
    if(!std::isfinite(extent) || extent<=.0001f)return {};
    applyPlantAppearance(*model,species);
    return model;
}

void refreshTerrainPlantColors(const std::vector<ResourceKey>& roster){
    std::map<std::pair<uint32_t,uint32_t>,ResourceKey> colors;
    for(const auto& species:roster){
        if(!species.instanceID)continue;
        if(savedPlantColor(species) || !loadPlantPaint(species).pixels.empty()){
            colors.emplace(std::make_pair(species.instanceID,species.groupID),species);
            colors.emplace(std::make_pair(species.instanceID,floraLOD0Group),species);
            if(const auto baked=plantModels.find(species);baked!=plantModels.end())
                colors.emplace(std::make_pair(baked->second.instanceID,baked->second.groupID),species);
        }
    }
    if(colors.empty())return;
    ModelPtr* scenery=nullptr;
    const auto count=terrain->GetModels(scenery);
    if(!scenery)return;
    for(size_t i=0;i<count;++i){
        auto* model=scenery[i].get();
        auto* world=model?model->GetModelWorld():nullptr;
        if(!world)continue;
        uint32_t instance=0,group=0;
        world->GetModelResourceIDs(model,&instance,&group);
        if(const auto paint=colors.find({instance,group});paint!=colors.end())
            applyPlantAppearance(*model,paint->second);
    }
}

void updatePlants(const Terrain::cTerrainMapSet& map,const std::vector<ResourceKey>& roster,unsigned biomass){
    const auto now=GetTickCount64();
    if(biomass && !roster.empty() && now>=nextPlantLookup && Simulator::cGameNounManager::Get()){
        nextPlantLookup=now+1000;
        auto* resources=Resource::IResourceManager::Get();
        for(const auto& species:roster){
            if(!species.instanceID || plantModels.count(species))continue;
            const ResourceKey baked{species.instanceID,TypeIDs::gmdl,floraLOD0Group};
            const ResourceKey stock{species.instanceID,TypeIDs::rw4,floraLOD0Group};
            if(resources && resources->GetResource(baked)){
                plantModels.emplace(species,baked);
            }else if(resources && resources->FindRecord(stock)){
                plantModels.emplace(species,stock);
            }
        }
        for(const auto& source:Simulator::GetData<Simulator::cGamePlant>().data){
            if(!source)continue;
            const auto model=source->GetModelKey();
            if(!model.instanceID)continue;
            const auto species=std::find_if(roster.begin(),roster.end(),[&](const auto& key){
                return key.instanceID==source->mSpecies.instanceID && key.groupID==source->mSpecies.groupID;
            });
            if(species!=roster.end())plantModels.try_emplace(*species,model);
        }
        if(const auto* manager=Simulator::cGamePlantManager::Get();manager && resources){
            for(const auto& slot:manager->Plants){
                if(!slot.mModelIDLOD0)continue;
                const auto species=std::find_if(roster.begin(),roster.end(),[&](const auto& key){
                    return key.instanceID==slot.plantKey.instanceID && key.groupID==slot.plantKey.groupID;
                });
                if(species==roster.end() || plantModels.count(*species))continue;
                for(uint32_t group:{floraLOD0Group,species->groupID,uint32_t(0)}){
                    const ResourceKey model{slot.mModelIDLOD0,TypeIDs::gmdl,group};
                    if(resources->GetResource(model)){
                        plantModels.emplace(*species,model);
                        break;
                    }
                    const ResourceKey stock{slot.mModelIDLOD0,TypeIDs::rw4,group};
                    if(resources->FindRecord(stock)){
                        plantModels.emplace(*species,stock);
                        break;
                    }
                }
            }
        }
        // Reuse live plants and stock LODs before asking the editor to build a model.
        for(const auto& species:roster){
            if(!resources || !species.instanceID || plantModels.count(species))continue;
            const ResourceKey source{species.instanceID,TypeIDs::flr,species.groupID};
            if(requestedPlantBakes.count(source) ||
               !resources->FindRecord({species.instanceID,TypeIDs::bem,species.groupID}))continue;
            if(auto* baker=Editors::IBakeManager::Get())
                spore_sdk::requestPlantBake(requestedPlantBakes,source,*baker,Editors::BakeParameters(0));
        }
        refreshTerrainPlantColors(roster);
        if(!plantReplacements.empty()){
            for(const auto& native:Simulator::GetData<Simulator::cGamePlant>().data){
                if(!native)continue;
                const auto replacement=plantReplacements.find(native->mSpecies.WithType(TypeIDs::flr));
                if(replacement==plantReplacements.end())continue;
                const auto key=plantModels.find(replacement->second);
                auto* previous=native->GetModel();
                auto* world=native->GetModelWorld();
                if(key==plantModels.end() || !previous || !world)continue;
                auto model=loadPlant(*world,key->second,replacement->second);
                if(!model)continue;
                model->SetTransform(previous->GetTransform());
                const bool visible=previous->IsVisible();
                world->SetInWorld(previous,false);
                native->SetModelKey(key->second);
                native->SetModel(model.get(),world);
                native->mSpecies=replacement->second;
                world->SetInWorld(model.get(),visible);
            }
        }
    }
    std::array<Vector3,plantRenderLimit> plantGround{};
    const auto primaryCount=std::max(feedingSites.size(),roster.size());
    for(size_t i=0;i<plants.size();++i){
        auto& plant=plants[i];
        plant.ground={};
        const auto slot=plantRosterSlot(i,roster.size());
        const auto species=biomass && slot<roster.size()?roster[slot]:ResourceKey{};
        ResourceKey key;
        if(const auto model=plantModels.find(species);model!=plantModels.end())key=model->second;
        if(!species.instanceID){
            if(plant.model)models->SetInWorld(plant.model.get(),false);
            plant={};
            continue;
        }
        const ResourceKey desired{species.instanceID,TypeIDs::flr,species.groupID};
        if(key.instanceID && (key!=plant.key || desired!=plant.species) && now>=plant.retryAt){
            auto model=loadPlant(*models,key,species);
            if(model){
                if(plant.model)models->SetInWorld(plant.model.get(),false);
                plant.model=std::move(model);
                plant.key=key;
                plant.species=desired;
                fit(plant.model.get(),2.1f,plant.scale,plant.foot);
                plant.retryAt=0;
            }else{
                plant.retryAt=now+1000;
            }
        }
        if(!plant.model)continue;
        Vector3 point{};
        if(i<feedingSites.size()){
            const auto& patch=feedingSites[i];
            point=placeOnLand(map,patch.x,patch.y);
        }else if(i<primaryCount){
            const auto extra=i-feedingSites.size();
            const auto angle=float(extra)*2.3999632f;
            const galaxy_wildlife::Position patch=extra<supplementalSites.size()?feedingSites[supplementalSites[extra]]:
                galaxy_wildlife::Position{.94f*std::cos(angle),.94f*std::sin(angle)};
            constexpr float minimumSpacing=1.5f;
            constexpr size_t additionalSites=32;
            for(size_t attempt=0;attempt<std::size(plantOffsets)+additionalSites;++attempt){
                const auto spread=float(attempt)*2.3999632f+angle;
                const auto& offset=plantOffsets[(extra+attempt)%std::size(plantOffsets)];
                const auto candidate=attempt<std::size(plantOffsets)?placeOnLand(map,patch.x+offset.x,patch.y+offset.y):
                    placeOnLand(map,1.4f*std::cos(spread),1.4f*std::sin(spread));
                if(candidate.Dot(candidate)<1.f)continue;
                // Shoreline fallback can put different offsets on the same dry point.
                if(std::none_of(plantGround.begin(),plantGround.begin()+i,[&](const auto& ground){
                    const auto delta=candidate-ground;
                    return delta.Dot(delta)<minimumSpacing*minimumSpacing;
                })){
                    point=candidate;
                    break;
                }
            }
        }else if(const auto anchor=plantGround[slot];anchor.Dot(anchor)>1.f){
            const auto angle=float(i)*2.3999632f;
            for(unsigned attempt=0;attempt<8;++attempt){
                const auto heading=angle+float(attempt)*2.3999632f;
                const auto radius=3.1f+float(attempt)*.45f;
                const auto candidate=land(map,anchor+(east*std::cos(heading)+north*std::sin(heading))*radius);
                if(candidate.Dot(candidate)>1.f && std::none_of(plantGround.begin(),plantGround.begin()+i,[&](const auto& ground){
                    const auto delta=candidate-ground;
                    return delta.Dot(delta)<4.f;
                })){
                    point=candidate;
                    break;
                }
            }
        }
        if(point.Dot(point)<1.f){
            models->SetInWorld(plant.model.get(),false);
            continue;
        }
        plantGround[i]=plant.ground=point;
        const auto vertical=point.Normalized();
        const float growth=.5f+.5f*std::min(1.f,float(biomass)/60.f);
        plant.model->SetTransform(Transform().SetOffset(point+vertical*(plant.foot*growth+.55f))
            .SetScale(plant.scale*growth).SetRotation(orientation(vertical,float(i))));
        models->SetInWorld(plant.model.get(),true);
        hasDrawables=true;
    }
}

const Individual* pick(std::optional<unsigned> species){
    const Individual* choice=nullptr;
    int best=-1;
    for(const auto& animal:candidates){
        if(species && animal.species!=*species)continue;
        const auto actor=actors.find(animal.id);
        const int score=(actor!=actors.end() && actor->second.visible?4:0)+
            (animal.behavior==Behavior::Hunting || animal.behavior==Behavior::Grazing?2:0)+
            (animal.age>=adultAge?1:0);
        if(score>best){best=score;choice=&animal;}
    }
    return choice;
}
std::optional<Vector3> visiblePlant(const ResourceKey& key){
    const auto plant=std::find_if(plants.begin(),plants.end(),[&](const auto& item){
        const auto replacement=plantReplacements.find(item.species);
        return (item.species==key || (replacement!=plantReplacements.end() && replacement->second==key)) &&
            item.ground.Dot(item.ground)>1.f;
    });
    if(plant!=plants.end())return plant->ground;
    if(!Simulator::cGameNounManager::Get())return {};
    auto* manager=GameModeManager.GetCameraManager();
    auto* viewer=manager?manager->GetViewer():nullptr;
    Vector3 anchor=cameraTarget,direction{};
    if(viewer){
        const auto viewport=viewer->GetViewport();
        Vector3 eye{};
        if(viewer->GetCameraToPoint(float(viewport.Width)*.5f,float(viewport.Height)*.5f,eye,direction) &&
           std::isfinite(eye.Dot(eye)))anchor=eye;
    }
    std::optional<Vector3> best;
    float nearest=std::numeric_limits<float>::infinity();
    for(const auto& native:Simulator::GetData<Simulator::cGamePlant>().data){
        if(!native || !native->GetModel() || native->mSpecies.instanceID!=key.instanceID ||
           native->mSpecies.groupID!=key.groupID)continue;
        const auto point=native->GetPosition();
        const auto radius=point.Dot(point);
        if(!std::isfinite(radius) || radius<=1.f)continue;
        const auto offset=point-anchor;
        const auto distance=offset.Dot(offset);
        if(distance<nearest){nearest=distance;best=point;}
    }
    return best;
}
}

void setPlantPaintDirectory(const std::filesystem::path& directory){
    plantPaintDirectory=directory;
}
bool applyPlantPaint(const ResourceKey& species,Graphics::Texture* texture){
    return uploadPlantPaint(species,texture);
}
bool savePlantPaint(const ResourceKey& key,const PlantPaint& image){
    if(plantPaintDirectory.empty() || !validPaintSize(image.width,image.height) ||
       image.pixels.size()!=size_t(image.width)*image.height)return false;
    std::error_code error;
    std::filesystem::create_directories(plantPaintDirectory,error);
    if(error)return false;
    const auto path=plantPaintPath(key);
    auto pending=path;
    pending+=L".tmp";
    std::ofstream out(pending,std::ios::binary|std::ios::trunc);
    const uint32_t size[]{image.width,image.height};
    out.write(reinterpret_cast<const char*>(size),sizeof(size));
    out.write(reinterpret_cast<const char*>(image.pixels.data()),image.pixels.size()*sizeof(uint32_t));
    out.close();
    if(!out || !MoveFileExW(pending.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING))return false;
    const ResourceKey species{key.instanceID,TypeIDs::flr,key.groupID};
    paintedTextures.erase(species);
    uploadedPaint.erase(species);
    return true;
}

bool update(Terrain::ITerrain* current,const Vector3& anchor,const galaxy_wildlife::State& state,
            const std::vector<ResourceKey>& fauna,const std::vector<ResourceKey>& flora,float dt,unsigned biomass,
            const std::vector<Vector3>* nests){
    if(terrain.get()!=current)clear();
    const auto* map=current?current->GetTerrainMapSet():nullptr;
    if(!map || !map->mMaps[size_t(Terrain::TerrainMapIndex::HeightMap)] ||
       !std::isfinite(map->mPlanetRadius) || map->mPlanetRadius<=1.f || !std::isfinite(map->GetWaterHeight())){
        if(models)clear();
        return false;
    }
    if(!models){
        if(state.animals.empty() && (!biomass || std::none_of(flora.begin(),flora.end(),
           [](const auto& species){return species.instanceID!=0;})))return false;
        if(!locate(*map,anchor))return false;
        terrain=current;
        models=ModelManager.CreateWorld(worldId,"Galaxy Wildlife Habitat");
        lighting=LightingManager.CreateLightingWorld(worldId);
        animations=AnimManager.CreateWorld(u"Galaxy Wildlife Habitat");
        if(!models || !lighting || !animations || !animations->SetModelWorld(models.get())){
            clear();
            return false;
        }
        lighting->SetLightingState(id("CreatureEditor"));
        models->SetLightingWorld(lighting.get(),0,false);
        models->SetActive(true);
        for(const auto animation:{walk,run,graze,bite,mate,hatch})
            if(AnimManager.GetAnimGroup(animation))AnimManager.LoadRequiredAnimations(animation);
    }else if(land(*map,site).Dot(site)<1.f && locate(*map,anchor)){
        for(auto& [id,actor]:actors)actor.ground={};
    }

    dt=std::clamp(dt,0.f,.12f);
    hasDrawables=false;
    candidates.clear();
    for(const auto& animal:state.animals)
        if(animal.species<fauna.size() && fauna[animal.species].instanceID)candidates.push_back(animal);
    if(selected && std::none_of(candidates.begin(),candidates.end(),[](const auto& animal){return animal.id==*selected;})){
        if(const auto* animal=pick(selectedSpecies))selected=animal->id;
        else releaseCamera();
    }
    const auto priority=[](const Individual& animal){
        if(selected==animal.id)return 100;
        return (actors.count(animal.id)?4:0)+(animal.age<adultAge?8:0)+
            (animal.behavior==Behavior::Hunting || animal.behavior==Behavior::Grazing?3:0);
    };
    std::stable_sort(candidates.begin(),candidates.end(),[&](const auto& a,const auto& b){return priority(a)>priority(b);});
    // Reserve one visible individual per species before filling the remaining slots.
    std::array<bool,nativeRosterLimit> represented{};
    auto next=candidates.begin();
    for(auto it=candidates.begin();it!=candidates.end();++it){
        if(represented[it->species])continue;
        represented[it->species]=true;
        std::rotate(next,it,it+1);
        ++next;
    }
    const size_t slots=std::min(std::max(renderLimit,size_t(next-candidates.begin())),candidates.size());
    const auto end=candidates.begin()+slots;
    for(auto it=actors.begin();it!=actors.end();){
        if(std::none_of(candidates.begin(),end,[&](const auto& animal){return animal.id==it->first;})){
            if(it->second.creature)models->SetInWorld(it->second.creature->GetModel(),false);
            it=actors.erase(it);
        }else ++it;
    }
    std::vector<Vector3> occupied;
    for(auto entry=candidates.begin();entry!=end;++entry){
        const auto& animal=*entry;
        auto& actor=actors[animal.id];
        auto key=fauna[animal.species];
        key.typeID=TypeIDs::crt;
        if(actor.key!=key){
            if(actor.creature)models->SetInWorld(actor.creature->GetModel(),false);
            actor={};
            actor.key=key;
            actor.creature=animations->LoadCreature(key);
            auto* model=actor.creature?actor.creature->GetModel():nullptr;
            if(!model){actor.creature=nullptr;continue;}
            fit(model,animalHeight,actor.scale,actor.foot);
            actor.birthDisplay=animal.age<.8f?1.25f:0.f;
            actor.lastBreedingCooldown=animal.breedingCooldown;
        }
        if(!actor.creature)continue;
        auto* model=actor.creature->GetModel();
        Vector3 desired{};
        const auto nest=nests && animal.species<nests->size()?(*nests)[animal.species]:Vector3{};
        const bool nested=nest.Dot(nest)>1.f;
        const auto localUp=nested?nest.Normalized():up;
        const auto localEast=nested?localUp.Cross(std::abs(localUp.z)<.9f?Vector3{0,0,1}:Vector3{0,1,0}).Normalized():east;
        const auto localNorth=localUp.Cross(localEast);
        const auto origin=(nested?nest:site)+(localEast*animal.x+localNorth*animal.y)*(nested?12.f:habitatRadius);
        for(unsigned attempt=0;attempt<24;++attempt){
            const float angle=(float(animal.id%97)+float(attempt))*2.3999632f;
            const float radius=animalHeight*1.8f*std::sqrt(float(attempt));
            const auto sample=land(*map,origin+(localEast*std::cos(angle)+localNorth*std::sin(angle))*radius);
            if(sample.Dot(sample)<1.f)continue;
            const auto normal=sample.Normalized();
            const auto hit=current->Raycast(normal*(map->mPlanetRadius*2.f),normal*-1.f);
            if(hit.Dot(normal)<=map->GetWaterHeight())continue;
            if(std::any_of(occupied.begin(),occupied.end(),[&](const auto& point){
                const auto delta=point-hit;
                return delta.Dot(delta)<animalHeight*animalHeight*2.25f;
            }))continue;
            desired=hit;
            break;
        }
        actor.visible=desired.Dot(desired)>1.f;
        if(!actor.visible){models->SetInWorld(model,false);continue;}
        actor.ground=desired;
        occupied.push_back(desired);
        const auto vertical=actor.ground.Normalized();
        const float growth=.45f+.55f*std::min(1.f,animal.age/adultAge);
        actor.transform.SetOffset(actor.ground+vertical*(actor.foot*growth+.6f))
            .SetScale(actor.scale*growth).SetRotation(orientation(vertical,animal.heading));
        animate(actor,animationFor(actor,animal,dt));
        model->SetTransform(Transform{});
        if(selected==animal.id)cameraTarget=actor.ground+vertical*(animalHeight*.45f*growth);
        hasDrawables=true;
    }
    animations->Update(dt);
    for(auto& [id,actor]:actors){
        if(!actor.visible)continue;
        auto* model=actor.creature->GetModel();
        model->SetTransform(actor.transform);
        if(!model->IsVisible())models->SetInWorld(model,true);
    }
    updatePlants(*map,flora,biomass);
    if(selectedPlant.instanceID){
        const auto current=selectedPlant;
        if(!focusPlant(current))releaseCamera();
    }
    return hasDrawables;
}

bool cameraActive(){
    auto* manager=GameModeManager.GetCameraManager();
    return manager && manager->GetActiveCameraID()==cameraId;
}
bool activateObserver(){
    auto* manager=GameModeManager.GetCameraManager();
    if(!manager)return false;
    if(!manager->GetCamera(cameraId))manager->PutCamera(cameraId,new Observer(),u"Galaxy Wildlife Habitat Observer");
    if(manager->GetActiveCameraID()!=cameraId){
        priorCamera=manager->GetActiveCameraID();
        yaw=-.8f;pitch=.59f;distance=31.f;
        if(!spore_sdk::activateCamera(*manager,cameraId))return false;
    }
    return true;
}
bool focus(std::optional<unsigned> species){
    const auto* animal=pick(species);
    if(!animal)return false;
    const auto actor=actors.find(animal->id);
    if(actor==actors.end() || !actor->second.visible || !activateObserver())return false;
    selectedPlant={};
    selected=animal->id;
    selectedSpecies=species;
    cameraTarget=actor->second.ground+up*1.6f;
    return true;
}
bool canFocus(const ResourceKey& key){
    if(key.typeID==TypeIDs::flr)return visiblePlant(key).has_value();
    return std::any_of(actors.begin(),actors.end(),[&](const auto& entry){
        const auto& actor=entry.second;
        return actor.visible && (!key.instanceID || (actor.key.instanceID==key.instanceID && actor.key.groupID==key.groupID));
    });
}
bool focusPlant(const ResourceKey& key){
    const auto plant=visiblePlant(key);
    if(!plant || !activateObserver())return false;
    if(selectedPlant!=key)distance=13.f;
    selected.reset();
    selectedSpecies.reset();
    selectedPlant=key;
    cameraTarget=*plant+plant->Normalized();
    return true;
}
void replacePlant(const ResourceKey& original,const ResourceKey& replacement){
    const ResourceKey before{original.instanceID,TypeIDs::flr,original.groupID};
    const ResourceKey after{replacement.instanceID,TypeIDs::flr,replacement.groupID};
    for(auto& [source,destination]:plantReplacements)
        if(destination==before)destination=after;
    plantReplacements[before]=after;
    if(selectedPlant==before)selectedPlant=after;
    nextPlantLookup=0;
}
ResourceKey focusedPlant(){return cameraActive()?selectedPlant:ResourceKey{};}
std::optional<uint32_t> focusedAnimal(){return cameraActive()?selected:std::nullopt;}
void updateCamera(float dragX,float dragY,float wheel){
    if(!cameraActive())return;
    yaw-=dragX*.007f;
    pitch=std::clamp(pitch+dragY*.005f,.2f,1.38f);
    distance=std::clamp(distance*std::pow(.86f,wheel),7.f,67.f);
}
void releaseCamera(){
    restoreClipping();
    auto* manager=GameModeManager.GetCameraManager();
    if(manager && manager->GetActiveCameraID()==cameraId && priorCamera!=cameraId)
        manager->SetActiveCameraByID(priorCamera);
    selected.reset();
    selectedSpecies.reset();
    selectedPlant={};
    priorCamera=0;
}
bool draw(IDirect3DDevice9* device,App::cViewer* viewer){
    if(!hasDrawables || !models || !viewer || !device)return false;
    IDirect3DStateBlock9* stateBlock=nullptr;
    if(FAILED(device->CreateStateBlock(D3DSBT_ALL,&stateBlock)))return false;
    App::cViewer* viewers[]{viewer,viewer,viewer,viewer};
    Graphics::RenderStatistics stats{};
    models->AsLayer()->DrawLayer(Graphics::IModelWorld::kRenderAll,
        int(Graphics::LayerIndices::TerrainModels),viewers,stats);
    stateBlock->Apply();
    stateBlock->Release();
    return true;
}
void clear(){
    releaseCamera();
    candidates.clear();
    actors.clear();
    plants={};
    plantModels.clear();
    plantColors.clear();
    paintedTextures.clear();
    uploadedPaint.clear();
    plantReplacements.clear();
    requestedPlantBakes.clear();
    nextPlantLookup=0;
    hasDrawables=false;
    if(animations){animations->Dispose();animations=nullptr;}
    if(models){models->SetActive(false);ModelManager.DisposeWorld(worldId);models=nullptr;}
    lighting=nullptr;
    terrain=nullptr;
}
}
