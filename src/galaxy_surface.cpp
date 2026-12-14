#include "galaxy_surface.h"
#include "galaxy_stage.h"
#include <Spore/ModAPI.h>
#include "galaxy_camera_native.h"
#include <Spore/App/IGameModeManager.h>
#include <Spore/App/ICameraManager.h>
#include <Spore/Anim/IAnimManager.h>
#include <Spore/Swarm/IEffectsManager.h>
#include <Spore/Graphics/IRenderer.h>
#include <Spore/Graphics/ILightingManager.h>
#include <Spore/Graphics/IModelManager.h>
#include <Spore/Terrain/ITerrain.h>
#include <Spore/Terrain/cTerrainStateMgr.h>
#include <Spore/Graphics/ITextureManager.h>
#include <Spore/RenderWare/Raster.h>
#include <Spore/Terrain/cTerrainMapSet.h>
#include <Spore/Terrain/cTerrainSphere.h>
#include <Spore/Simulator/SubSystem/GameViewManager.h>
#include <Spore/Simulator/SubSystem/PlanetModel.h>
#include <array>
#include <cmath>
#include <algorithm>
namespace galaxy_surface {
namespace {
using Math::Vector3;
using galaxy_evolution::Stage;
constexpr uint32_t cameraId=id("GalaxyColonyObserver");
constexpr uint32_t worldId=id("GalaxyColonyModels");
ITerrainPtr terrain;
std::optional<Stage> renderedStage,readyStage;
bool cellWatch=false,borrowedTerrain=false;
float seaLevel=0.f;
struct CellActor {
    ModelPtr model;
    ResourceKey key;
    Vector3 position,velocity;
    float scale=1.f;
    std::optional<unsigned> branch;
};
constexpr unsigned cellSlots=12;
std::array<CellActor,cellSlots> cells;
const Vector3 foodSites[]{{-6.f,-2.5f,-.5f},{-2.f,3.f,-.5f},{3.f,-3.f,-.5f},{6.f,2.f,-.5f}};
static_assert(std::size(foodSites)==galaxy_ocean::patchCount);
unsigned cellFood=0;
galaxy_selection::Ecosystem cellPopulation;
ResourceKey excludedLandResident;
enum class WaterArt { Sediment, Glow, Algae, Bubbles, Drift, Caustics, Count };
constexpr uint32_t waterArt[]{
    id("cell_background_l0_screen"),id("cell_background_glowpatch"),
    id("cell_background_leaf_4pack"),id("cell_airbubble_texture"),
    id("cell_tracers_16pack_l0"),id("cell_light_caustics")
};
static_assert(std::size(waterArt)==size_t(WaterArt::Count));
std::array<TexturePtr,std::size(waterArt)> cellWaterTextures;
float cellTemperature=.5f;
float cellX=0.f,cellY=0.f;
struct NativeClimate {
    float temperature,atmosphere,waterLevel,materialWater;
};
std::optional<NativeClimate> nativeClimate;
using TerrainHeights=std::array<float,4096>;
std::optional<TerrainHeights> heights;
const Terrain::cTerrainMapSet* sampledMap=nullptr;
void refreshWaterShader(){
    auto* planet=Simulator::cPlanetModel::Get();
    if(planet && planet->mpTerrain.get()==terrain.get() && planet->mpSphere)
        planet->mpSphere->PrepareShaderData();
}
#ifdef SPORE_CORE_PLAYTEST
bool holdFlatHeights=false;
#endif
bool sampleHeights(const Terrain::cTerrainMapSet& map){
    if(heights && sampledMap==&map)return true;
    if(!std::isfinite(map.mAltitudeRange) || map.mAltitudeRange<=0.f)return false;
    TerrainHeights samples;
    for(size_t i=0;i<samples.size();++i){
        const float z=1.f-(float(i)+.5f)*(2.f/float(samples.size()));
        const float radial=std::sqrt(std::max(0.f,1.f-z*z));
        const float angle=float(i)*2.39996323f;
        float h=map.GetHeight({radial*std::cos(angle),radial*std::sin(angle),z});
#ifdef SPORE_CORE_PLAYTEST
        if(holdFlatHeights)h=map.mPlanetRadius;
#endif
        if(!std::isfinite(h) || h<=0.f)return false;
        samples[i]=(h-map.mPlanetRadius)/map.mAltitudeRange;
    }
    std::sort(samples.begin(),samples.end());
    if(samples.front()==samples.back())return false; // Native loading placeholder.
    heights=samples;
    sampledMap=&map;
    return true;
}
IModelWorldPtr models;
IAnimWorldPtr animations;
ILightingWorldPtr lighting;
struct Creature {
    AnimatedCreaturePtr actor;
    ResourceKey key;
    Transform placement;
    uint32_t color=0;
    float scale=1.f,foot=0.f;
    bool shown=false;
    std::optional<unsigned> branch;
};
std::array<Creature,5> animals;
Vector3 site{},up{},east{},north{};
ResourceKey surfaceSpecies;
bool hasBranches=false;
bool landForaging=false;
float foragingBlend=0.f;
uint32_t previousCamera=0;
bool observing=false;
App::cViewer* adjustedViewer=nullptr;
float originalNear=0.f,originalFar=0.f;
float yaw=0.f,pitch=.29f,distance=29.f,clock=0.f;
Vector3 focus(){return site+up*2.0f;}
Vector3 observationEye(){
    auto side=east*std::cos(yaw)+north*std::sin(yaw);
    return focus()+(side*std::cos(pitch)+up*std::sin(pitch))*distance;
}
class Observer final:public galaxy_camera::NativeCamera {
public:
    bool OnAttach(App::ICameraManager*) override{return true;}
    bool OnDeattach() override{return true;}
    void Update(int,App::cViewer* viewer) override{
        if(!viewer || !observing)return;
        if(adjustedViewer!=viewer){
            adjustedViewer=viewer;
            originalNear=viewer->GetNearPlane();
            originalFar=viewer->GetFarPlane();
        }
        viewer->SetNearPlane(.2f);
        viewer->SetFarPlane(3500.f);
        if(cellWatch){
            const Vector3 target{cellX+distance*.15f,cellY,0.f};
            const auto eye=target+Vector3{0,0,distance};
            viewer->SetCameraTransform(Transform().SetOffset(eye)
                .SetRotation(Math::Matrix3::LookAt(eye,target,{0,1,0})));
            return;
        }
        const auto eye=observationEye();
        viewer->SetCameraTransform(Transform().SetOffset(eye).SetRotation(Math::Matrix3::LookAt(eye,focus(),up)));
    }
};
Vector3 projectGround(const Vector3& position){
    const auto direction=position.Normalized();
    const auto map=terrain->GetTerrainMapSet();
    if(!map)return {};
    const float height=map->GetHeight(direction);
    return std::isfinite(height) && height>0.f?direction*height:Vector3{};
}
void sampleAnimals(unsigned population){
    constexpr uint32_t walk=0x02e6ea7d;
    for(unsigned i=0;i<animals.size();++i){
        auto& animal=animals[i];
        const auto branch=hasBranches?galaxy_selection::modelSample(cellPopulation,i,unsigned(animals.size()),Stage::Creature,
            [](const galaxy_selection::Branch& candidate){
                const auto model=landModel(candidate);
                return model.instanceID && model!=excludedLandResident;
            }):
            std::optional<unsigned>{};
        const auto key=branch?landModel(cellPopulation.branches[*branch]):
            !hasBranches && i<galaxy_stage::visibleAnimals(population)?surfaceSpecies:ResourceKey{};
        animal.branch=branch;
        if(animal.key==key)continue;
        if(animal.actor)models->SetInWorld(animal.actor->GetModel(),false);
        animal.actor=nullptr;
        animal.key=key;
        animal.color=0;
        animal.shown=false;
        if(!key.instanceID)continue;
        animal.actor=animations->LoadCreature(key);
        auto* model=animal.actor?animal.actor->GetModel():nullptr;
        if(!model){animal.actor=nullptr;continue;}
        models->StallUntilLoaded(model);
        const auto bounds=models->GetBoundingBox(model);
        const float height=bounds.upper.z-bounds.lower.z;
        animal.scale=std::isfinite(height) && height>.01f?3.5f/height:1.f;
        animal.foot=std::isfinite(bounds.lower.z)?-bounds.lower.z*animal.scale:0.f;
        const auto clip=animal.actor->LoadAnimation(walk);
        if(clip>=0 && animal.actor->StartAnimation(clip)){
            animal.actor->SetLoop(clip,true);
            animal.actor->SetLoopTimes(clip,-1.f);
        }
        models->SetInWorld(model,false);
    }
}
void place(float dt,unsigned population){
    clock+=dt;
    if(!terrain || !animations)return;
    foragingBlend+=((landForaging?1.f:0.f)-foragingBlend)*std::clamp(dt*2.f,0.f,1.f);
    const auto feedingCenter=site+east*(4.f*foragingBlend);
    sampleAnimals(population);
    for(unsigned i=0;i<animals.size();++i){
        auto& animal=animals[i];
        if(!animal.actor)continue;
        auto* model=animal.actor->GetModel();
        uint32_t color=0;
        if(animal.branch){
            const auto& branch=cellPopulation.branches[*animal.branch];
            if(!branch.landModel.instance)color=branch.color;
        }
        if(color!=animal.color){
            model->SetColor(Math::ColorRGBA(Math::Color(color?color:0xffffffffu)));
            animal.color=color;
        }
        const auto speed=animal.branch?cellPopulation.branches[*animal.branch].speed:0;
        const float angle=float(i)*2.39996f+clock*(.27f+.015f*float(i))*(1.f+.08f*float(speed));
        const float range=(6.f+float(i)*3.f)*(1.f-.2f*foragingBlend);
        const auto offset=feedingCenter-site+(east*std::sin(angle)+north*std::cos(angle))*range;
        auto point=site;
        // Shorten the stride on a narrow island so the herd stays on its dry slope.
        for(float stride=1.f;stride>=.125f;stride*=.5f){
            const auto sample=projectGround(site+offset*stride);
            if(sample.Dot(sample)>1.f && sample.Length()>seaLevel){point=sample;break;}
        }
        const auto vertical=point.Normalized();
        const auto forward=(east*std::cos(angle)-north*std::sin(angle)).Normalized();
        const auto aligned=Math::Quaternion::GetRotationTo({0,0,1},vertical);
        const auto natural=aligned.ToMatrix()*Vector3{0,1,0};
        const auto heading=std::atan2(vertical.Dot(natural.Cross(forward)),natural.Dot(forward));
        // A small clearance keeps the stride above the native terrain's LOD seam.
        const float clearance=borrowedTerrain?.65f:0.f;
        const auto rotation=Math::Quaternion::FromRotation(vertical,heading)*aligned;
        animal.placement.SetOffset(point+vertical*(animal.foot+clearance))
            .SetRotation(rotation.ToMatrix()).SetScale(animal.scale);
        model->SetTransform(Transform{});
        animal.shown=true;
    }
    // Evaluate the skeleton locally. The model alone gets the placement on the planet.
    animations->Update(dt);
    for(auto& animal:animals){
        if(!animal.actor || !animal.shown)continue;
        auto* model=animal.actor->GetModel();
        model->SetTransform(animal.placement);
        if(!model->IsVisible())models->SetInWorld(model,true);
        animal.shown=true;
    }
}
void placeCells(float dt=0.f){
    dt=std::clamp(dt,0.f,.06f);
    const auto previous=cells;
    bool visible=false;
    for(unsigned i=0;i<cellSlots;++i){
        auto& cell=cells[i];
        cell.branch=galaxy_selection::modelSample(cellPopulation,i,cellSlots,Stage::Cell);
        if(!cell.branch){
            if(cell.model && cell.model->IsVisible())models->SetInWorld(cell.model.get(),false);
            continue;
        }
        const auto& branch=cellPopulation.branches[*cell.branch];
        const auto key=cellModel(branch);
        if(cell.key!=key){
            if(cell.model)models->SetInWorld(cell.model.get(),false);
            cell.key=key;
            const auto load=[&](const ResourceKey& asset){
                cell.model=models->CreateModel(asset.instanceID,asset.groupID);
                if(!cell.model)return false;
                models->StallUntilLoaded(cell.model.get());
                const auto bounds=models->GetBoundingBox(cell.model.get());
                const auto size=bounds.upper-bounds.lower;
                const float diameter=std::max({size.x,size.y,size.z});
                if(!std::isfinite(diameter) || diameter<=.01f){cell.model=nullptr;return false;}
                cell.scale=(i?2.12f+.24f*float(i%3):3.05f)/diameter;
                return true;
            };
            if(!load(key) && branch.cellModel.instance){
                auto original=branch;
                original.cellModel={};
                load(cellModel(original));
            }
        }
        if(!cell.model)continue;
        const float phase=float(i)*2.39996f;
        if(previous[i].branch!=cell.branch){
            cell.position={std::cos(phase)*(3.f+float(i%5)),std::sin(phase)*(2.f+float(i%4)),-.5f};
            cell.velocity={std::cos(phase),std::sin(phase),0.f};
        }
        Vector3 feedingDirection{};
        float best=0.f;
        for(unsigned patch=0;patch<std::size(foodSites);++patch){
            const auto delta=foodSites[patch]-cell.position;
            const float score=galaxy_ocean::patchStrength(cellFood,patch)/(2.f+delta.Dot(delta));
            if(score>best){
                best=score;
                feedingDirection=delta;
            }
        }
        const float foodDistance=feedingDirection.Length();
        auto course=foodDistance>.75f?feedingDirection/foodDistance:Vector3{std::cos(clock+phase),std::sin(clock+phase),0.f};
        for(unsigned j=0;j<previous.size();++j){
            const auto& other=previous[j];
            if(j==i || !other.branch || *other.branch>=cellPopulation.branches.size())continue;
            auto away=cell.position-other.position;
            const auto square=away.Dot(away);
            if(square<.01f || square>6.25f)continue;
            const auto& opponent=cellPopulation.branches[*other.branch];
            if(!opponent.count || opponent.stage!=Stage::Cell)continue;
            if(other.branch!=cell.branch && opponent.attack>branch.attack)
                course+=away*(1.6f/square);
            else if(other.branch!=cell.branch && branch.attack>opponent.attack)
                course-=away*(.70f/square);
            else if(square<1.1f)course+=away*(.45f/square);
        }
        if(std::abs(cell.position.x)>8.f || std::abs(cell.position.y)>5.f)
            course+=Vector3{-cell.position.x*.23f,-cell.position.y*.43f,0.f};
        const float speed=(1.2f+.12f*float(branch.seed))*(1.f+.19f*float(branch.speed));
        const auto target=course*(speed/std::max(1.f,course.Length()));
        cell.velocity+=(target-cell.velocity)*std::min(1.f,dt*4.f);
        cell.position+=cell.velocity*dt;
        const float forward=std::atan2(cell.velocity.y,cell.velocity.x);
        const auto heading=Math::Quaternion::FromRotation({0,0,1},forward-1.5707963f);
        cell.model->SetTransform(Transform().SetOffset(cell.position)
            .SetRotation(heading.ToMatrix()).SetScale(cell.scale));
        if(!cell.model->IsVisible())models->SetInWorld(cell.model.get(),true);
        visible=true;
    }
    readyStage=visible?std::optional{Stage::Cell}:std::nullopt;
}
void drawCellWater(IDirect3DDevice9* device,App::cViewer& viewer){
    const auto vp=viewer.GetViewport();
    const float w=float(vp.Width),h=float(vp.Height);
    const DWORD deep=D3DCOLOR_XRGB(6,16,63),light=D3DCOLOR_XRGB(22,51,109);
    const float temperature=std::clamp(cellTemperature,0.f,1.f);
    const DWORD surface=D3DCOLOR_XRGB(unsigned(22+temperature*22),unsigned(31+temperature*32),100);
    device->Clear(0,nullptr,D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER,deep,1.f,0);
    device->SetVertexShader(nullptr);device->SetPixelShader(nullptr);
    device->SetRenderState(D3DRS_ZENABLE,FALSE);
    device->SetRenderState(D3DRS_LIGHTING,FALSE);
    device->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE);
    device->SetRenderState(D3DRS_ALPHATESTENABLE,FALSE);
    device->SetRenderState(D3DRS_ALPHABLENDENABLE,FALSE);
    device->SetRenderState(D3DRS_STENCILENABLE,FALSE);
    device->SetRenderState(D3DRS_SCISSORTESTENABLE,FALSE);
    device->SetRenderState(D3DRS_FOGENABLE,FALSE);
    device->SetRenderState(D3DRS_BLENDOP,D3DBLENDOP_ADD);
    device->SetRenderState(D3DRS_SRGBWRITEENABLE,FALSE);
    device->SetSamplerState(0,D3DSAMP_SRGBTEXTURE,FALSE);
    device->SetTextureStageState(1,D3DTSS_COLOROP,D3DTOP_DISABLE);
    struct Vertex {float x,y,z,rhw;DWORD color;float u,v;};
    device->SetFVF(D3DFVF_XYZRHW|D3DFVF_DIFFUSE|D3DFVF_TEX1);
    const auto quad=[&](float x,float y,float width,float height,DWORD topLeft,DWORD topRight,
                         DWORD bottomLeft,DWORD bottomRight,float u,float v,float span){
        x+=float(vp.X)-.5f;y+=float(vp.Y)-.5f;
        const Vertex vertices[]{{x,y,0,1,topLeft,u,v},{x+width,y,0,1,topRight,u+span,v},
            {x,y+height,0,1,bottomLeft,u,v+span},{x+width,y+height,0,1,bottomRight,u+span,v+span}};
        device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP,2,vertices,sizeof(Vertex));
    };
    device->SetTexture(0,nullptr);
    device->SetTextureStageState(0,D3DTSS_COLOROP,D3DTOP_SELECTARG1);
    device->SetTextureStageState(0,D3DTSS_COLORARG1,D3DTA_DIFFUSE);
    quad(0,0,w,h,light,surface,deep,D3DCOLOR_XRGB(9,11,49),0,0,1);
    device->SetRenderState(D3DRS_ALPHABLENDENABLE,TRUE);
    device->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_SRCALPHA);
    device->SetRenderState(D3DRS_DESTBLEND,D3DBLEND_INVSRCALPHA);
    device->SetTextureStageState(0,D3DTSS_COLOROP,D3DTOP_MODULATE);
    device->SetTextureStageState(0,D3DTSS_COLORARG1,D3DTA_TEXTURE);
    device->SetTextureStageState(0,D3DTSS_COLORARG2,D3DTA_DIFFUSE);
    device->SetTextureStageState(0,D3DTSS_ALPHAOP,D3DTOP_MODULATE);
    device->SetTextureStageState(0,D3DTSS_ALPHAARG1,D3DTA_TEXTURE);
    device->SetTextureStageState(0,D3DTSS_ALPHAARG2,D3DTA_DIFFUSE);
    device->SetSamplerState(0,D3DSAMP_MINFILTER,D3DTEXF_LINEAR);
    device->SetSamplerState(0,D3DSAMP_MAGFILTER,D3DTEXF_LINEAR);
    device->SetSamplerState(0,D3DSAMP_ADDRESSU,D3DTADDRESS_CLAMP);
    device->SetSamplerState(0,D3DSAMP_ADDRESSV,D3DTADDRESS_CLAMP);
    const auto layer=[&](WaterArt art,float x,float y,float width,float height,DWORD color,
                         unsigned atlas=1,unsigned tile=0){
        const auto i=size_t(art);
        auto* raster=cellWaterTextures[i]?cellWaterTextures[i]->GetLoadedRaster():nullptr;
        if(!raster || !raster->pTexture)return;
        device->SetTexture(0,raster->pTexture);
        const float span=1.f/float(atlas);
        quad(x,y,width,height,color,color,color,color,
            float(tile%atlas)*span,float(tile/atlas)*span,span);
    };
    layer(WaterArt::Sediment,-.10f*w-cellX*3.f,-.13f*h+cellY*3.f,w*1.22f,h*1.26f,
        D3DCOLOR_ARGB(38,56,77,151));
    layer(WaterArt::Glow,-.14f*w,-.49f*h,1.06f*h,1.44f*h,D3DCOLOR_ARGB(134,78,158,229));
    layer(WaterArt::Glow,.34f*w,.15f*h,1.16f*h,1.06f*h,D3DCOLOR_ARGB(102,80,73,202));

    const float zoom=13.f/distance;
    const auto sprite=[&](WaterArt art,float x,float y,float size,float depth,DWORD color,
                          unsigned atlas=1,unsigned tile=0){
        const float magnification=1.f+(zoom-1.f)*depth;
        const float radius=size*h*magnification*.5f;
        x=(.38f+(x-.38f)*magnification)*w-cellX*h*.042f*zoom*depth;
        y=(.5f+(y-.5f)*magnification)*h+cellY*h*.042f*zoom*depth;
        layer(art,x-radius,y-radius,2.f*radius,2.f*radius,color,atlas,tile);
    };
    constexpr float algaeSites[][3]{{.04f,.24f,.38f},{.11f,.82f,.28f},{.57f,.15f,.24f},
        {.66f,.80f,.31f},{.30f,1.03f,.34f},{.86f,.47f,.40f}};
    for(unsigned i=0;i<std::size(algaeSites);++i){
        const auto& leaf=algaeSites[i];
        const float sway=std::sin(clock*.16f+float(i)*1.7f);
        sprite(WaterArt::Algae,leaf[0]+sway*.014f,leaf[1]+sway*.018f,leaf[2],.52f,
            D3DCOLOR_ARGB(157,122,248,120),2,i%4);
    }
    const auto* camera=viewer.GetCamera();
    if(camera && camera->viewWindow.x>.01f && camera->viewWindow.y>.01f)
        for(unsigned i=0;i<std::size(foodSites);++i){
            const float strength=galaxy_ocean::patchStrength(cellFood,i);
            if(strength<=0.f)continue;
            const auto& site=foodSites[i];
            const float depth=distance-site.z;
            const float x=w*.5f*(1.f+(site.x-cellX-distance*.15f)/(depth*camera->viewWindow.x));
            const float y=h*.5f*(1.f-(site.y-cellY)/(depth*camera->viewWindow.y));
            const float size=h*.085f*zoom*(.40f+.60f*strength);
            layer(WaterArt::Algae,x-size*.5f,y-size*.5f,size,size,
                D3DCOLOR_ARGB(unsigned(222.f*strength),158,255,126),2,i);
        }
    for(unsigned i=0;i<56;++i){
        const float t=float(i);
        const float depth=.23f+.15f*float(i%5);
        const float x=std::fmod(t*.618034f+clock*(.011f+.013f*depth),1.f)*1.23f-.12f;
        const float y=std::fmod(t*.414214f+.17f,1.f)+std::sin(clock*.24f+t)*.028f;
        sprite(WaterArt::Drift,x,y,.012f+.009f*float(i%5),depth,
            D3DCOLOR_ARGB(112+i%4*20,131+i%3*37,173+i%3*23,225),4,i%16);
    }
    for(unsigned i=0;i<12;++i){
        const float t=float(i);
        const float y=1.1f-std::fmod(.21f+t*.371f+clock*(.024f+.008f*float(i%4)),1.25f);
        const float x=std::fmod(t*.618034f+.15f,1.f)*.83f+std::sin(clock*.68f+t)*.011f;
        sprite(WaterArt::Bubbles,x,y,.017f+.013f*float(i%5),.72f,
            D3DCOLOR_ARGB(129,193,223,255));
        if(i<5)sprite(WaterArt::Caustics,x+.04f,y,.18f,.29f,
            D3DCOLOR_ARGB(86,103,156,245),4,(i*3)%16);
    }
}

}
void init(){
    if(auto* manager=GameModeManager.GetCameraManager())
        manager->PutCamera(cameraId,new Observer(),u"Galaxy Colony Observer");
}
bool active(){return observing;}
bool cameraActive(){
    auto* manager=GameModeManager.GetCameraManager();
    return observing && manager && manager->GetActiveCameraID()==cameraId;
}
bool focus(){
    if(!observing)return false;
    if(auto* manager=GameModeManager.GetCameraManager()){
        if(manager->GetActiveCameraID()==cameraId)return true;
        previousCamera=manager->GetActiveCameraID();
        return manager->SetActiveCameraByID(cameraId);
    }
    return false;
}
void releaseCamera(){
    if(auto* manager=GameModeManager.GetCameraManager()){
        auto* viewer=manager->GetViewer();
        if(viewer && viewer==adjustedViewer){
            viewer->SetNearPlane(originalNear);
            viewer->SetFarPlane(originalFar);
        }
        if(manager->GetActiveCameraID()==cameraId)manager->SetActiveCameraByID(previousCamera);
    }
    adjustedViewer=nullptr;
}
ResourceKey cellModel(const galaxy_selection::Branch& branch){
    const auto& saved=branch.cellModel;
    if(saved.instance)return {saved.instance,saved.type,saved.group};
    constexpr uint32_t species[]{id("Pinky"),id("Ducky"),id("Squiggly")};
    return {species[unsigned(branch.seed)],TypeIDs::cll,GroupIDs::CellModels};
}
ResourceKey landModel(const galaxy_selection::Branch& branch){
    const auto& saved=branch.landModel;
    if(saved.instance)return {saved.instance,saved.type,saved.group};
    constexpr uint32_t species[]{0x065CB8EF,0x065CB7EC,0x065CBA19};
    return {species[unsigned(branch.seed)],TypeIDs::crt,GroupIDs::CreatureModels};
}
Graphics::Model* pickSurfaceModel(float x,float y){
    auto* manager=GameModeManager.GetCameraManager();
    auto* viewer=manager?manager->GetViewer():nullptr;
    auto* planet=Simulator::cPlanetModel::Get();
    Vector3 eye,ray;
    if(!planet || !viewer || !viewer->GetCameraToPoint(x,y,eye,ray))return nullptr;
    ray=ray.Normalized();
    constexpr float reach=180.f;
    float nearest=reach;
    auto* ground=planet->mpTerrain?planet->mpTerrain.get():planet->mpSphere.get();
    if(ground){
        const auto hit=ground->Raycast(eye,ray);
        const auto distance=(hit-eye).Dot(ray);
        if(hit.Dot(hit)>1.f && galaxy_stage::nearerSurfaceHit(distance,nearest))nearest=distance;
    }
    Graphics::FilterSettings filter;
    filter.flags=0;
    filter.filterFunction=[](Graphics::Model* model){return model->IsVisible();};
    Graphics::Model* first=nullptr;
    std::vector<Graphics::IModelWorld*> checked;
    const auto scan=[&](Graphics::IModelWorld* world){
        if(!world || std::find(checked.begin(),checked.end(),world)!=checked.end())return;
        checked.push_back(world);
        float fraction=1.f;
        if(auto* hit=world->FindFirstModelAlongLine2(eye,eye+ray*reach,&fraction,filter);
           hit && galaxy_stage::nearerSurfaceHit(fraction*reach,nearest)){
            nearest=fraction*reach;
            first=hit;
        }
    };
    scan(ModelManager.GetWorld(Simulator::cGameViewManager::GraphicsWorldID));
    scan(ModelManager.GetMainWorld());
    if(!cellWatch)scan(models.get());
    if(planet->mpSphere)
        for(const auto& ornament:planet->mpSphere->mModels)
            if(ornament && ornament->IsVisible())scan(ornament->GetModelWorld());
    return first;
}
std::optional<Subject> pick(float x,float y){
    if(!observing)return {};
    if(!cellWatch){
        const auto* hit=pickSurfaceModel(x,y);
        if(!hit)return {};
        for(unsigned i=0;i<animals.size();++i){
            const auto& animal=animals[i];
            if(animal.shown && animal.branch && animal.actor->GetModel()==hit)return Subject{i,*animal.branch,false};
        }
        return {};
    }
    Vector3 eye,ray;
    auto* manager=GameModeManager.GetCameraManager();
    auto* viewer=manager?manager->GetViewer():nullptr;
    if(!observing || !viewer || !viewer->GetCameraToPoint(x,y,eye,ray))return {};
    ray=ray.Normalized();
    std::optional<Subject> nearest;
    float best=3500.f;
    const auto consider=[&](unsigned slot,unsigned branch,const Vector3& center,float radius){
        const auto offset=center-eye;
        const float depth=offset.Dot(ray);
        const auto lateral=offset-ray*depth;
        if(depth>0.f && depth<best && lateral.Dot(lateral)<=radius*radius){
            best=depth;
            nearest=Subject{slot,branch,cellWatch};
        }
    };
    for(unsigned i=0;i<cellSlots;++i){
        const auto& cell=cells[i];
        if(cell.model && cell.branch && cell.model->IsVisible())
            consider(i,*cell.branch,cell.position,i?1.12f:1.53f);
    }
    return nearest;
}
std::optional<Stage> shownStage(){return renderedStage;}
bool climateAppliedTo(const Terrain::cTerrainMapSet& map){
    return nativeClimate && sampledMap==&map;
}
bool prepareNative(Terrain::ITerrain* current){
    const auto* map=current?current->GetTerrainMapSet():nullptr;
    if(!map || !map->mMaps[int(Terrain::TerrainMapIndex::HeightMap)] || map->mPlanetRadius<=1.f)return false;
    if(borrowedTerrain && terrain.get()==current)return true;
    exit();
    terrain=current;
    borrowedTerrain=true;
    return true;
}
#ifdef SPORE_CORE_PLAYTEST
void holdFlatHeightSamples(bool hold){holdFlatHeights=hold;}
#endif
bool applyClimate(galaxy_ecology::Climate climate,float water){
    if(!borrowedTerrain || !terrain)return false;
    auto* map=terrain->GetTerrainMapSet();
    auto* material=terrain->GetTerrainStateManager();
    if(!map || !material || !sampleHeights(*map))return false;
    if(!nativeClimate)nativeClimate=NativeClimate{material->mMaterial.mTemperatureScore,
        material->mMaterial.mAtmosphereReciprocalScore,map->mWaterLevel,material->mWaterLevel};
    material->mMaterial.mTemperatureScore=climate.temperature;
    material->mMaterial.mAtmosphereReciprocalScore=1.f-climate.atmosphere;
    const float level=std::clamp(galaxy_stage::shorelineHeight(*heights,water),-1.f,1.f);
    const float materialLevel=nativeClimate->materialWater+(level-nativeClimate->waterLevel);
    if(map->mWaterLevel!=level || material->mWaterLevel!=materialLevel){
        map->mWaterLevel=level;
        material->mWaterLevel=materialLevel;
        refreshWaterShader();
    }
    seaLevel=map->GetWaterHeight();
    return true;
}
void restoreClimate(){
    if(!terrain || !nativeClimate)return;
    if(auto* map=terrain->GetTerrainMapSet()){
        map->mWaterLevel=nativeClimate->waterLevel;
        seaLevel=map->GetWaterHeight();
    }
    if(auto* material=terrain->GetTerrainStateManager()){
        material->mMaterial.mTemperatureScore=nativeClimate->temperature;
        material->mMaterial.mAtmosphereReciprocalScore=nativeClimate->atmosphere;
        material->mWaterLevel=nativeClimate->materialWater;
    }
    refreshWaterShader();
    heights.reset();
    sampledMap=nullptr;
    nativeClimate.reset();
}
Entry enterCells(float temperature,float water,const galaxy_selection::Ecosystem& population,unsigned food){
    if(!galaxy_stage::canObserveCells(water,galaxy_selection::population(population)))return Entry::NoHabitat;
    exit();
    auto* manager=GameModeManager.GetCameraManager();
    if(!manager)return Entry::Unavailable;
    models=ModelManager.CreateWorld(worldId,"Galaxy Microscopic Life");
    lighting=LightingManager.CreateLightingWorld(worldId);
    if(!models || !lighting)return Entry::Unavailable;
    lighting->SetLightingState(id("CellGame"));
    models->SetLightingWorld(lighting.get(),0,false);
    models->SetActive(true);
    if(auto* manager=Graphics::ITextureManager::Get())
        for(unsigned i=0;i<cellWaterTextures.size();++i)
            cellWaterTextures[i]=manager->GetTexture({waterArt[i],TypeIDs::rw4,0},6);
    previousCamera=manager->GetActiveCameraID();
    cellWatch=observing=true;
    cellTemperature=temperature;
    clock=cellX=cellY=0.f;
    distance=13.f;
    if(!manager->SetActiveCameraByID(cameraId))return Entry::Unavailable;
    setCellPopulation(population,food);
    placeCells();
    return readyStage?Entry::Ready:Entry::Unavailable;
}
void setCellPopulation(const galaxy_selection::Ecosystem& population,unsigned food){
    cellPopulation=population;
    cellFood=food;
}
void setLandForaging(bool fed){landForaging=fed;}
void setLandPopulation(const galaxy_selection::Ecosystem& population,const ResourceKey& excludedResident){
    cellPopulation=population;
    excludedLandResident=excludedResident;
}
Entry enter(const ResourceKey& key,unsigned population,galaxy_evolution::Stage stage,const galaxy_selection::Ecosystem* ecosystem,
            bool focusOnEntry,const ResourceKey& excludedResident){
    if(observing)return Entry::Ready;
    auto* manager=GameModeManager.GetCameraManager();
    if(!key.instanceID)return Entry::MissingModels;
    if(!manager)return Entry::CameraUnavailable;
    if(!terrain)return Entry::MissingTerrain;
    const auto* map=terrain->GetTerrainMapSet();
    if(!map)return Entry::MissingTerrain;
    seaLevel=map->GetWaterHeight();
    if(!std::isfinite(seaLevel))return Entry::MissingTerrain;
    galaxy_stage::HabitatSite habitat(seaLevel,false);
    const auto sampleLand=[&](int samples){
        for(int i=0;i<samples;++i){
            const float z=1.f-(float(i)+.5f)*(2.f/float(samples));
            const float radial=std::sqrt(std::max(0.f,1.f-z*z));
            const Vector3 direction{radial*std::cos(float(i)*2.39996f),radial*std::sin(float(i)*2.39996f),z};
            const auto point=projectGround(direction);
            if(habitat.consider(point.Length()))site=point;
        }
    };
    sampleLand(96);
    if(!habitat.found())sampleLand(4096);
    if(!habitat.found())return habitat.hasTerrain()?Entry::NoHabitat:Entry::MissingTerrain;
    up=site.Normalized();
    east=up.Cross(std::abs(up.z)>.85f?Vector3{0,1,0}:Vector3{0,0,1}).Normalized();
    north=up.Cross(east);
    {
        models=ModelManager.CreateWorld(worldId,"Galaxy Colony");
        lighting=LightingManager.CreateLightingWorld(worldId);
        animations=AnimManager.CreateWorld(u"Galaxy Colony");
        if(!models || !lighting || !animations || !animations->SetModelWorld(models.get()))return Entry::MissingScene;
        lighting->SetLightingState(id("CreatureEditor"));
        models->SetLightingWorld(lighting.get(),0,false);
        models->SetActive(true);
        constexpr uint32_t walk=0x02e6ea7d;
        AnimManager.LoadRequiredAnimations(walk);
        surfaceSpecies=key;
        hasBranches=ecosystem!=nullptr;
        if(ecosystem)setLandPopulation(*ecosystem,excludedResident);
    }
    previousCamera=manager->GetActiveCameraID();
    observing=true;
    yaw=.45f;pitch=stage>=Stage::Tribe?.65f:.35f;
    distance=stage>=Stage::Tribe?40.f:32.f;
    clock=0.f;
    if(focusOnEntry && !manager->SetActiveCameraByID(cameraId))return Entry::CameraUnavailable;
    place(0.f,population);
    if(std::none_of(animals.begin(),animals.end(),[](const Creature& animal){return animal.actor.get()!=nullptr;}))
        return Entry::MissingModels;
    return std::any_of(animals.begin(),animals.end(),[](const Creature& animal){return animal.shown;})?
        Entry::Ready:Entry::NoVisiblePlacement;
}
void update(float dt,float dragX,float dragY,float wheel,unsigned population){
    if(!observing)return;
    if(cellWatch){
        clock+=dt;
        distance=std::clamp(distance*std::pow(.88f,wheel),9.f,23.f);
        cellX=std::clamp(cellX-dragX*.023f,-5.f,5.f);
        cellY=std::clamp(cellY+dragY*.023f,-4.f,4.f);
        placeCells(dt);
        return;
    }
    if(cameraActive()){
        yaw-=dragX*.007f;
        pitch=std::clamp(pitch+dragY*.005f,.12f,1.38f);
        distance=std::clamp(distance*std::pow(.84f,wheel),8.f,85.f);
    }
    place(dt,population);
    if(!population){readyStage.reset();renderedStage.reset();}
    readyStage=std::any_of(animals.begin(),animals.end(),[](const Creature& animal){return animal.shown;})?
        std::optional{Stage::Creature}:std::nullopt;
}
bool draw(IDirect3DDevice9* device,App::cViewer* viewer){
    if(!observing || !viewer || !device)return false;
    IDirect3DStateBlock9* state=nullptr;
    if(FAILED(device->CreateStateBlock(D3DSBT_ALL,&state)))return false;
    if(cellWatch)drawCellWater(device,*viewer);
    state->Apply();
    App::cViewer* viewers[]{viewer,viewer,viewer,viewer};
    Graphics::RenderStatistics stats{};
    if(models)models->AsLayer()->DrawLayer(Graphics::IModelWorld::kRenderAll,
        int(Graphics::LayerIndices::TerrainModels),viewers,stats);
    // The native model pass can render geometry without updating numDrawCalls.
    renderedStage=readyStage;
    state->Apply();
    state->Release();
    return true;
}
void exit(){
    if(observing)releaseCamera();
    observing=false;
    animals={};
    readyStage.reset();renderedStage.reset();
    cellWatch=false;
    cells={};
    cellPopulation={};
    cellFood=0;
    excludedLandResident={};
    cellWaterTextures={};
    surfaceSpecies={};
    hasBranches=false;
    landForaging=false;
    foragingBlend=0.f;
    seaLevel=0.f;
    if(animations){animations->Dispose();animations=nullptr;}
    if(models){models->SetActive(false);ModelManager.DisposeWorld(worldId);models=nullptr;}
    lighting=nullptr;
    restoreClimate();
    terrain=nullptr;
    borrowedTerrain=false;
    nativeClimate.reset();
}
}
