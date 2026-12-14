#include "fauna.h"
#include "world.h"
#include "work_party.h"
#include "terrain3d.h"
#include "season.h"
#include <Spore/ModAPI.h>
#include <Spore/CommonIDs.h>
#include <Spore/Anim/IAnimManager.h>
#include <Spore/Graphics/ILightingManager.h>
#include <Spore/Graphics/IModelManager.h>
#include <Spore/Swarm/IEffectsManager.h>
#include <Spore/Graphics/IRenderer.h>

namespace fauna {
namespace {
using Math::Quaternion;
using Math::Vector3;
constexpr float pi = living::pi;
constexpr uint32_t worldID = id("LivingPlanetFaunaWorld");
constexpr int cohortSize = 6;
constexpr int modelLayer = int(Graphics::LayerIndices::TerrainModels);
constexpr int animationLayer = int(Graphics::LayerIndices::CreatureAnim);

// Maxis creations with construction data and embedded portraits in Spore_Content.package.
constexpr uint32_t species[]={0x06577404,0x0675F7B8,0x067B3F14};
constexpr uint32_t wildlife[]={0x065CB8EF,0x065CB7EC,0x065CBA19};
constexpr uint32_t swim=0x02E6EA7D,lookAround=0x04866DAB;
constexpr int workerCount=3*cohortSize,delegates=6,wildCount=6;
constexpr int seasonCrewSize=8;

struct Pose {
    Vector3 position;
    Quaternion orientation;
    float radius = 0;
};

struct Resident {
    AnimatedCreaturePtr animal;
    float modelRadius = 1;
    float footOffset=0;
    bool shown=true;
    int animation = -1;
    Pose pose;
};
std::array<Resident,workerCount+delegates+wildCount> residents;
struct Prop {ModelPtr model;float radius=1.f,base=0;bool shown=false,requested=false;};
Prop module,freighter,researchSkiff,halls[3],workshops[3];
constexpr int maxHouses=15;
std::array<Prop,maxHouses> homes[3];

IModelWorldPtr models;
IAnimWorldPtr animations;
IEffectsWorldPtr effects;
ILightingWorldPtr lighting;
float lastTime = 0;
int previousRefuge=-1;
float refugeDeparture=-100.f;
bool crewWasSheltered=false;
float terraceDeparture=-100.f;
const Vector3 inactivePosition{0,0,-256};
constexpr float inactiveRadius=.001f;

struct SavedLayer {
    ILayerPtr previous;
    int flags = 0;
    void attach(Graphics::ILayer* layer, int index) {
        previous = Renderer.Layer(index);
        if (previous) {
            for (int i = 0; i < Renderer.NumLayers(); ++i) {
                const auto& info = Renderer.LayerInfoAtIndex(i);
                if (info.mIndex == index) { flags = info.mFlags; break; }
            }
        }
        Renderer.RegisterLayer(layer, index);
    }
    void detach(Graphics::ILayer* layer, int index) {
        if (Renderer.Layer(index) == layer) {
            if (previous) Renderer.RegisterLayer(previous.get(), index, flags);
            else Renderer.UnregisterLayer(index);
        }
        previous = nullptr;
        flags = 0;
    }
} oldModels, oldAnimations;

Vector3 vector(const terrain3d::Point& p){return {p[0],p[1],p[2]};}
Vector3 center(const living::World& w,int body){
    auto p=w.position(body);return {p[0],p[1],0};
}
Pose surfacePose(const living::World& w,int body,Vector3 p,float radius,Vector3 toward={}){
    const Vector3 up=(p-center(w,body)).Normalized();
    const float lon=std::atan2(up.y,up.x),lat=std::asin(std::clamp(up.z,-1.f,1.f));
    const Vector3 east{-std::sin(lon),std::cos(lon),0};
    const Vector3 north=up.Cross(east);
    const float heading=std::atan2(toward.Dot(east),-toward.Dot(north));
    auto aligned=Quaternion::FromRotation({0,0,1},lon)*Quaternion::FromRotation({0,1,0},pi/2-lat);
    return {p,aligned*Quaternion::FromRotation({0,0,1},pi/2+heading),radius*w.radius(body)};
}
Pose worker(const living::World& w,int body,int member){
    const auto& town=w.communities[body];
    const float side=work_party::lane(member)+(member>=3?.030f:0.f);
    const float cycle=town.gathering;
    if(body==0 && w.storm.active && !w.storm.restored &&
       member<std::min(4,w.storm.displaced)){
        const auto& storm=w.storm;
        const int refuge=storm.refuge<0?storm.coast:storm.refuge;
        const float direction=storm.evacuated?-1.f:1.f;
        const float progress=storm.evacuated?1.f-storm.recovery:storm.evacuation;
        if(storm.refuge<0 || progress<=.001f || (storm.evacuated && storm.recovery<=.001f)){
            const int shore=storm.evacuated?refuge:storm.coast;
            const float lon=storm.evacuated?-.15f+.073f*member:.025f+.063f*member;
            return surfacePose(w,0,vector(terrain3d::coastPoint(w,0,shore,lon,.17f+.047f*(member%2))),.029f);
        }
        const float t=std::clamp(progress+std::sin(pi*progress)*member*.025f,0.f,1.f);
        auto p=vector(terrain3d::roadPoint(w,0,storm.coast,refuge,t,side));
        auto next=vector(terrain3d::roadPoint(w,0,storm.coast,refuge,t+.006f*direction,side));
        return surfacePose(w,0,p,.029f,next-p);
    }
    int end=town.sourceShore;
    float t=1.f-std::abs(2*cycle-1);
    if(member>=3 && town.destination>=0){
        end=town.destination;
        t=town.construction<1 ? town.construction : town.migration;
    }else if(member>=3){
        const int port=town.portShore>=0?town.portShore:town.shore;
        const float step=.5f+.5f*std::sin(w.clock*.7f+member*2);
        const bool builder=town.builders && member>=4;
        const float lon=builder?.12f+.076f*(member-4)+.021f*step:-.16f+.093f*(member-3)+.018f*step;
        return surfacePose(w,body,vector(terrain3d::coastPoint(w,body,builder?port:town.shore,lon,
                    builder?.105f:.18f+.023f*(member-3))),.027f);
    }
    t=work_party::distance(t,member);
    const auto p=vector(terrain3d::roadPoint(w,body,town.shore,end,t,side));
    const float travel=member<3 && cycle>.5f?-1.f:1.f;
    auto ahead=vector(terrain3d::roadPoint(w,body,town.shore,end,std::clamp(t+.009f*travel,0.f,1.f),side));
    return surfacePose(w,body,p,.029f,ahead-p);
}
Pose crossing(const living::World& w,int member){
    const auto& trip=w.party;
    const float t=std::clamp(trip.progress*1.16f-member*.055f,0.f,1.f);
    const auto p=vector(terrain3d::vesselPoint(w,false,t));
    const auto next=vector(terrain3d::vesselPoint(w,false,std::min(1.f,t+.006f)));
    auto pose=surfacePose(w,t<.5f?trip.from:trip.to,p,.036f,next-p);
    const float heading=std::atan2(next.y-p.y,next.x-p.x)+pi/2;
    if(t>.1f && t<.9f) pose.orientation=Quaternion::FromEuler({0,0,heading});
    return pose;
}
Pose placement(const living::World& w,int n){
    if(n<workerCount){
        int body=n/cohortSize,member=n%cohortSize;
        if(member==5 && w.party.active && w.party.kind && body==w.party.from) return crossing(w,0);
        if(body==w.target && member>=3 && w.assistancePending() && w.adaptation==2){
            float progress=std::clamp(w.assistance.progress*3.f-(member-3),0.f,1.f);
            if(progress>=1)return {};
            if(progress>0){
                const auto p=vector(terrain3d::assistancePoint(w,progress));
                const auto next=vector(terrain3d::assistancePoint(w,std::min(1.f,progress+.012f)));
                return {p,Quaternion::FromEuler({0,0,std::atan2(next.y-p.y,next.x-p.x)+pi/2}),.029f};
            }
        }
        if(member>=w.communities[body].population)return {};
        return worker(w,body,member);
    }
    if(n<workerCount+delegates){
        const int i=n-workerCount,peer=1+i/3,member=i%3;
        if(w.party.active && !w.party.kind && w.party.to==peer && member<w.party.amount)
            return crossing(w,member);
        int assigned=0;
        for(const auto& record:w.history)
            if(record.type==living::Exchange && record.kind==0 && record.to==peer) assigned+=record.amount;
        const int body=member<assigned?peer:0;
        // The landing crew shares the home population with the work party.
        // Only as many reserve explorers appear as the settlement can supply.
        if(body==0 && 2*member+peer-1>=w.communities[0].population-cohortSize)return {};
        const int shore=w.communities[body].shore;
        const float phase=w.clock*.43f+i;
        constexpr float workSites[][2]={{-.20f,.265f},{.063f,.285f},{-.040f,.355f},
                                        {.105f,.180f},{-.215f,.345f},{.200f,.236f}};
        const float lon=workSites[i][0]+.023f*std::sin(phase);
        return surfacePose(w,body,vector(terrain3d::coastPoint(w,body,shore,lon,workSites[i][1])),.027f);
    }
    int member=n-workerCount-delegates,body=member/2;
    const auto& town=w.communities[body];
    const float cycle=w.clock*.19f+member;
    const float lon=.22f+.078f*std::sin(cycle);
    const float lat=.25f+.055f*std::cos(cycle*.68f);
    return surfacePose(w,body,vector(terrain3d::coastPoint(w,body,town.sourceShore,lon,lat,
             body==2?.008f:.036f+.013f*std::sin(cycle*2))),.033f);
}
void addProp(Prop& prop,uint32_t key,uint32_t group) {
    prop.requested=true;
    prop.model=models->CreateModel(key,group);
    if(!prop.model) return;
    models->StallUntilLoaded(prop.model.get());
    float r=models->GetBoundingRadius(prop.model.get());
    if(!std::isfinite(r) || r<=.001f){prop.model=nullptr;return;}
    const float bottom=models->GetBoundingBox(prop.model.get()).lower.z;
    prop.radius=r;prop.base=std::isfinite(bottom)?std::clamp(bottom/r,-1.5f,1.5f):0;
    models->SetInWorld(prop.model.get(),false);
}
void place(Prop& prop,const Pose& pose,bool visible=true) {
    if(!prop.model) return;
    if(prop.shown!=visible){
        models->SetInWorld(prop.model.get(),visible);
        // The stock particle systems are authored in simulator metres. Their
        // light cones and exhaust would span several worlds at this display scale.
        if(visible)models->SetEffectsRunning(prop.model.get(),false,true);
        prop.shown=visible;
    }
    if(!visible) return;
    Transform transform;
    transform.SetOffset(pose.position).SetRotation(pose.orientation).SetScale(pose.radius/prop.radius);
    prop.model->SetTransform(transform);
}
void foundation(Prop& prop,const living::World& w,int body,int shore,float lon,float lat,
                float size,float facing=0.f) {
    if(!prop.model)return;
    auto land=[&](float dx,float dy){
        return vector(terrain3d::coastPoint(w,body,shore,lon+dx,lat+dy));
    };
    const Vector3 ground=land(0,0),up=(ground-center(w,body)).Normalized();
    const float sample=size*.48f;
    Vector3 normal=(land(sample,0)-land(-sample,0)).Cross(land(0,sample)-land(0,-sample)).Normalized();
    if(normal.Dot(up)<0)normal=normal*-1.f;
    normal=(normal*.8f+up*.2f).Normalized();
    auto pose=surfacePose(w,body,ground,size);
    pose.orientation=Quaternion::GetRotationTo(up,normal)*pose.orientation*
                     Quaternion::FromRotation({0,0,1},facing);
    // The native model's pivot may sit at its centre or under its base.
    // Seat the lower model bound into the crust across the footprint.
    pose.position=ground-normal*(prop.base*pose.radius+.0024f*w.radius(body));
    place(prop,pose);
}
struct Lot {float lon,lat,size,facing;};
constexpr Lot preferredLots[]={
        {-.195f,.112f,.053f,.4f},{-.111f,.044f,.045f,-.34f},{-.056f,.113f,.051f,.13f},
        {.032f,.065f,.047f,-.61f},{-.240f,.032f,.044f,.72f},{-.162f,-.031f,.048f,.15f},
        {-.067f,-.017f,.043f,-.12f},{.020f,-.029f,.048f,-.23f},{-.292f,.152f,.045f,.54f},
        {-.279f,.238f,.049f,-.4f},{-.358f,.206f,.046f,.19f},{-.337f,.101f,.043f,.49f},
        {-.195f,.408f,.048f,-.3f},{-.098f,.424f,.046f,-.12f},{-.273f,.389f,.047f,.75f}
    };
const std::array<Lot,maxHouses>& buildingSites(int body,int shore) {
    static const auto plots=[]{
        std::array<std::array<std::array<Lot,maxHouses>,4>,3> result{};
        const living::World sector;
        for(int body=0;body<3;body++)for(int shore=0;shore<4;shore++){
            auto& sites=result[body][shore];const auto origin=center(sector,body);
            auto height=[&](float lon,float lat){
                const auto p=vector(terrain3d::coastPoint(sector,body,shore,lon,lat))-origin;
                return std::sqrt(p.Dot(p))/sector.radius(body);
            };
            for(int i=0;i<maxHouses;i++){
                const Lot preferred=preferredLots[i];
                float best=1e8f;
                for(int ring=0;ring<=(body==1?8:4);ring++)for(int j=0;j<(ring?12:1);j++){
                    const float angle=j*pi/6.f+.19f*ring,r=ring*.027f;
                    Lot candidate=preferred;
                    candidate.lon+=r*std::cos(angle);candidate.lat+=r*std::sin(angle);
                    const float x=candidate.lon,y=candidate.lat,foot=.49f*candidate.size;
                    float low=height(x,y),high=low;
                    for(int k=0;k<8;k++){
                        const float a=k*pi/4.f;
                        const float z=height(x+foot*std::cos(a),y+foot*std::sin(a));
                        low=std::min(low,z);high=std::max(high,z);
                    }
                    const float grade=(high-low)/(2*foot);
                    float cost=grade+1.25f*r;
                    if(body!=2 && low<1.006f)cost+=1.f;
                    auto clear=[&](float cx,float cy,float spacing){
                        cost+=45.f*std::max(0.f,spacing-std::hypot(x-cx,y-cy));
                    };
                    clear(-.09f,.29f,.10f);clear(.19f,.09f,.090f);
                    if(body==0 && shore==1)clear(-.235f,.202f,.115f);
                    for(int k=0;k<i;k++)clear(sites[k].lon,sites[k].lat,
                                              .83f*(sites[k].size+candidate.size));
                    if(cost<best){best=cost;sites[i]=candidate;}
                }
            }
        }
        return result;
    }();
    return plots[body][shore];
}
void housing(const living::World& w,int body) {
    // Residential Maxis models with a baked mesh and model configuration in
    // Spore_Content. Neighbours share architectural families within each town.
    constexpr uint32_t buildings[][4]={
        {0x06805037,0x06805038,0x06804BE5,0x06805039},
        {0x0680503B,0x06804BF8,0x06804BF5,0x0654CCF4},
        {0x0680503F,0x0680503E,0x06805040,0x0680B527}
    };
    const auto& town=w.communities[body];
    const int count=std::clamp((town.population+1)/2,1,maxHouses);
    const int moved=town.destination<0?0:int(town.migration*count);
    for(int i=0;i<maxHouses;i++) {
        auto& asset=homes[body][i];
        if(i>=count){if(asset.shown)place(asset,{},false);continue;}
        if(!asset.requested)addProp(asset,buildings[body][i%4],GroupIDs::BuildingModels);
        const int shore=i<moved?town.destination:town.shore;
        const auto& lot=buildingSites(body,shore)[i];
        foundation(asset,w,body,shore,lot.lon,lot.lat,lot.size,lot.facing);
    }
}
void updateProps(const living::World& w){
    foundation(module,w,0,1,-.235f,.202f,.079f);
    if(w.storm.active && !w.storm.restored){
        const float t=w.clock-w.storm.started;
        const float roll=w.storm.shielded?.02f:.22f+.11f*std::sin(.6f*t);
        Pose scout{vector(terrain3d::rescuePoint(w)),Quaternion::FromEuler({roll,0,0}),.148f};
        place(researchSkiff,scout);
    }else if(w.storm.restored){
        place(researchSkiff,surfacePose(w,0,vector(terrain3d::coastPoint(w,0,w.storm.coast,.31f,.11f,.043f)),.078f));
    }else place(researchSkiff,{},false);
    for(int i=0;i<3;i++){
        const auto& town=w.communities[i];
        housing(w,i);
        foundation(halls[i],w,i,town.shore,-.09f,.29f,.065f);
        const auto port=town.portShore>=0?town.portShore:town.shore;
        if(town.portWork>.30f || town.industry>0)foundation(workshops[i],w,i,port,.25f,.15f,.065f);
        else if(workshops[i].shown)place(workshops[i],{},false);
    }
    if(w.flight.active){
        const auto p=vector(terrain3d::vesselPoint(w,true));
        const float t=w.flight.progress;
        auto lead=vector(terrain3d::vesselPoint(w,true,std::clamp(t+.005f,.12f,.88f)));
        auto trail=vector(terrain3d::vesselPoint(w,true,std::clamp(t-.005f,.105f,.87f)));
        auto dir=lead-trail;
        Pose pose{p,Quaternion::FromEuler({-std::atan2(dir.z,std::hypot(dir.x,dir.y)),0,std::atan2(dir.y,dir.x)+pi/2}),.096f};
        place(freighter,pose);
    }else{
        int body=0;
        for(auto it=w.history.rbegin();it!=w.history.rend();++it) if(it->type==living::Arrival){body=it->to;break;}
        const auto& town=w.communities[body];
        auto berth=surfacePose(w,body,vector(terrain3d::coastPoint(w,body,std::max(0,town.portShore),
                                .19f,.018f,.076f)),.096f);
        place(freighter,berth,town.port);
    }
}
void addResident(Resident& resident, uint32_t key, uint32_t clip,bool liveModel) {
    resident.animal = animations->LoadCreature({key, TypeIDs::crt, GroupIDs::CreatureModels});
    if (!resident.animal) return;
    auto model = resident.animal->GetModel();
    if (!model) { resident.animal = nullptr; return; }
    models->StallUntilLoaded(model);
    const float radius = models->GetBoundingRadius(model);
    resident.modelRadius = std::isfinite(radius) && radius > .01f ? radius : 1.f;
    const float bottom=models->GetBoundingBox(model).lower.z;
    if(std::isfinite(bottom))resident.footOffset=std::clamp(-bottom/resident.modelRadius,-1.f,1.f);
    resident.animation = resident.animal->LoadAnimation(clip);
    if (resident.animation >= 0) {
        if (resident.animal->StartAnimation(resident.animation)) {
            resident.animal->SetLoop(resident.animation, true);
            resident.animal->SetLoopTimes(resident.animation, -1.f);
        }
        else resident.animation = -1;
    }
    models->SetInWorld(model,liveModel);
    models->SetEffectsRunning(model,false,true);
}
}

std::array<float,3> workerPosition(const living::World& w,int body){
    int member=w.storm.active && body==0?0:w.communities[body].destination>=0?3:1;
    auto p=worker(w,body,member).position;
    return {p.x,p.y,p.z};
}
bool enter(bool firstSeason) {
    if (models) return visibleCount() != 0;
    models = ModelManager.CreateWorld(worldID);
    lighting = LightingManager.CreateLightingWorld(worldID);
    if(!firstSeason)effects = EffectsManager.CreateWorld(worldID);
    animations = AnimManager.CreateWorld(u"LivingPlanetFauna");
    if (!models || !lighting || (!firstSeason && !effects) || !animations) { leave(); return false; }
    if(effects)animations->SetEffectWorld(effects.get());
    if (!animations->SetModelWorld(models.get())) { leave(); return false; }
    lighting->SetLightingState(id("CreatureEditor"));
    models->SetLightingWorld(lighting.get(), 0, false);
    models->SetActive(true);
    oldModels.attach(models->AsLayer(), modelLayer);
    oldAnimations.attach(animations.get(), animationLayer);
    AnimManager.LoadRequiredAnimations(swim);
    AnimManager.LoadRequiredAnimations(lookAround);
    const int count=firstSeason?seasonCrewSize+1:int(residents.size());
    for(int n=0;n<count;n++) {
        if(firstSeason && n==seasonCrewSize){
            addResident(residents[n],species[1],lookAround,false);
            continue;
        }
        const bool wild=n>=workerCount+delegates;
        const int body=wild?(n-workerCount-delegates)/2:(n<workerCount?n/cohortSize:0);
        addResident(residents[n],wild?wildlife[body]:species[body],wild && body!=2?swim:lookAround,!firstSeason);
    }
    addProp(researchSkiff,0x06576DBB,GroupIDs::UfoModels);
    if(firstSeason)return std::any_of(residents.begin(),residents.end(),[](const Resident& resident){
        return resident.animal.get()!=nullptr;
    });
    // Native model configurations are stored alongside the baked model in the
    // respective creation groups, as verified in the installed Spore_Content.
    addProp(module,0x1E286A78,GroupIDs::UfoModels);
    addProp(freighter,0x0665F6BE,GroupIDs::UfoModels);
    constexpr uint32_t hub[]={0x0654CCEC,0x06725715,0x06785BAC};
    constexpr uint32_t industry[]={0x0654CCF6,0x06725719,0x06785BC9};
    for(int i=0;i<3;i++){
        addProp(halls[i],hub[i],GroupIDs::BuildingModels);
        addProp(workshops[i],industry[i],GroupIDs::BuildingModels);
    }
    lastTime = 0;
    update(living::World{});
    return visibleCount() != 0;
}

void showSeasonActors(bool show){if(models)models->SetActive(show);}

template<class Position>
static void publishActors(float clock,Position position) {
    if (!animations || !models) return;
    for (int n = 0; n < int(residents.size()); ++n) {
        auto& resident = residents[n];
        if (!resident.animal) continue;
        resident.pose=position(n);
        const bool visible=resident.pose.radius>0;
        if(visible!=resident.shown){
            models->SetInWorld(resident.animal->GetModel(),visible);
            if(visible)models->SetEffectsRunning(resident.animal->GetModel(),false,true);
            resident.shown=visible;
        }
        const auto up=resident.pose.orientation.ToMatrix()*Vector3(0,0,1);
        resident.animal->mPosition=visible
            ?resident.pose.position+up*(resident.footOffset*resident.pose.radius)
            :inactivePosition;
        resident.animal->mOrientation = resident.pose.orientation;
    }
    animations->Update(std::clamp(clock-lastTime, 0.f, .1f));
    lastTime = clock;
    // The animation world publishes every loaded skeleton to ModelWorld in Update,
    // including inactive actors. Publish the full stage transform after that step.
    for (auto& resident:residents) {
        if(!resident.animal)continue;
        auto model=resident.animal->GetModel();
        if(!model)continue;
        if(!resident.shown && model->IsVisible())models->SetInWorld(model,false);
        Transform transform;
        transform.SetOffset(resident.animal->mPosition)
                 .SetRotation(resident.pose.orientation)
                 .SetScale((resident.shown?resident.pose.radius:inactiveRadius)/resident.modelRadius);
        model->SetTransform(transform);
    }
}

void introShip(const living::World& w,int page,float time,bool evolution){
    if(!models)return;
    models->SetActive(true);
    publishActors(time,[](int)->Pose{return {};});
    if(page==2){
        foundation(researchSkiff,w,0,0,-.139f,.148f,.084f,-.6f);
        return;
    }
    const float drift=.028f*std::sin(.65f*time);
    Pose ship;
    ship.position=page==0?Vector3{.67f,-.48f,.02f+drift}:Vector3{.69f,-1.22f,.80f+drift};
    ship.orientation=Quaternion::FromRotation({0,0,1},-.68f+.12f*std::sin(time*.21f))*
                     Quaternion::FromRotation({0,1,0},-.14f);
    ship.radius=page==0?.78f:.49f;
    if(evolution && page==1){
        ship.position=vector(terrain3d::landingCraft(w,time));
        ship.radius=.084f+.29f*(1.f-std::clamp(time/1.6f,0.f,1.f));
    }
    place(researchSkiff,ship);
}
void update(const living::World& w) {
    if (!animations || !models) return;
    updateProps(w);
    publishActors(w.clock,[&](int index){return placement(w,index);});
}

void updateSeason(const living::World& w,const season::View& scene,float elapsed,float launchScene) {
    if (!animations || !models) return;
    if(scene.voyage>=season::Voyage::Rescued){
        const auto parked=vector(terrain3d::coastPoint(w,0,0,-.139f,.148f,.022f));
        const float lift=launchScene/4.f;
        place(researchSkiff,surfacePose(w,0,parked+Vector3{.50f,.16f,.58f}*(lift*lift),.084f),lift<1.f);
    }else foundation(researchSkiff,w,0,0,-.139f,.148f,.084f,-.6f);
    using season::Chapter;
    using season::Region;
    const auto surface=[&](Region region,float lon,float lat,float height=.008f){
        return vector(terrain3d::seasonPoint(w,region,lon,lat,height));
    };
    if(previousRefuge>=0 && scene.refugeResidents>previousRefuge && !scene.flooded)refugeDeparture=elapsed;
    if(previousRefuge>=0 && scene.crewSheltered && !crewWasSheltered)terraceDeparture=elapsed;
    previousRefuge=scene.refugeResidents;
    crewWasSheltered=scene.crewSheltered;
    publishActors(elapsed,[&](int index)->Pose{
        if(index==seasonCrewSize && scene.evolution && scene.voyage<season::Voyage::FreePlay){
            const auto bed=surface(Region::Delta,-.095f,.075f,.022f);
            if(scene.voyage==season::Voyage::Rescued){
                if(launchScene>1.15f)return {};
                const auto hatch=vector(terrain3d::coastPoint(w,0,0,-.139f,.148f,.025f));
                const auto p=bed+(hatch-bed)*std::clamp(launchScene/1.15f,0.f,1.f);
                return surfacePose(w,0,p,.042f,hatch-bed);
            }
            auto sleeping=surfacePose(w,0,bed,.040f);
            sleeping.orientation=sleeping.orientation*Quaternion::FromRotation({1,0,0},pi*.48f);
            return sleeping;
        }
        const int total=std::min(seasonCrewSize,scene.deltaResidents+scene.terraceResidents+scene.refugeResidents);
        if(index>=total)return {};
        const float phase=elapsed*.78f+index*.77f;
        if(scene.crewSheltered && index<4 && elapsed-terraceDeparture<6.5f){
            const float t=std::clamp((elapsed-terraceDeparture-index*.36f)/4.8f,0.f,1.f);
            const auto onBridge=[&](float at){
                auto p=vector(terrain3d::seasonPath(w,at,index%2?.007f:-.007f));
                return p+(p-center(w,0)).Normalized()*(.046f*std::sin(at*pi));
            };
            const auto p=onBridge(t);
            return surfacePose(w,0,p,.029f,onBridge(std::min(1.f,t+.02f))-p);
        }
        if(scene.chapter==Chapter::Convoy && scene.convoyRoute && index<3){
            const float direction=scene.convoyLeg<4?1.f:-1.f;
            const float trail=terrain3d::convoyJourney(scene);
            const float t=std::clamp(trail-direction*index*.044f,0.f,1.f);
            const float lane=(index%2?-.009f:.009f);
            const auto p=vector(terrain3d::convoyPoint(w,scene.convoyRoute,t,lane));
            const float ahead=t+direction*.015f;
            const auto q=vector(terrain3d::convoyPoint(w,scene.convoyRoute,std::clamp(ahead,0.f,1.f),lane));
            const auto back=vector(terrain3d::convoyPoint(w,scene.convoyRoute,std::clamp(t-direction*.015f,0.f,1.f),lane));
            return surfacePose(w,0,p,.034f,q-back);
        }
        const bool evacuating=scene.chapter==Chapter::Flood && scene.moving && scene.previewWet &&
            scene.deltaResidents>0 && index<std::min(4,scene.deltaResidents);
        const bool pioneering=scene.chapter==Chapter::Split && scene.moving && scene.remaining==1 &&
            scene.previewDelta>=2.f && !scene.previewWet && scene.previewTerrace>=1.f && index>=scene.deltaResidents-4;
        const bool inRefuge=index<scene.refugeResidents;
        const bool retreating=inRefuge && elapsed-refugeDeparture<6.f;
        if(evacuating || pioneering || retreating){
            const int order=evacuating?index:index-(scene.deltaResidents-4);
            const float t=retreating?std::clamp((elapsed-refugeDeparture)/4.6f-index*.045f,0.f,.99f):
                std::clamp(1.72f*(scene.phaseProgress-.22f)-order*.056f,0.f,.99f);
            const auto step=[&](float progress){
                auto p=vector(terrain3d::seasonPath(w,progress,.005f*(index%2)));
                if(evacuating && !scene.canRetreat){
                    // Climb around the drowned road on the shoulder of the ice ridge.
                    const float bank=.24f*std::sin(progress*pi);
                    p=surface(Region::Delta,.355f*progress,.23f*progress+bank,.012f+.005f*(index%2));
                }else if(scene.organTrail)p=p+(p-center(w,0)).Normalized()*(.046f*std::sin(progress*pi));
                if((evacuating || retreating) && progress>.76f){
                    const float climb=(progress-.76f)/.24f;
                    const auto shelter=surface(Region::Terrace,.015f*(index%4)-.075f,.18f+.017f*(index%5));
                    p=p+(shelter-p)*climb;
                }
                return p;
            };
            const auto foot=step(t);
            return surfacePose(w,0,foot,.031f,step(t+.01f)-foot);
        }
        if(index==0 && scene.trail>.84f && scene.chapter==Chapter::Epilogue && !scene.evolution){
            const float t=.5f+.49f*std::sin(elapsed*.32f);
            const auto position=[&](float progress){
                return vector(scene.convoyRoute?terrain3d::convoyPoint(w,scene.convoyRoute,progress):terrain3d::seasonPath(w,progress));
            };
            const auto point=position(t);
            return surfacePose(w,0,point,.034f,position(std::clamp(t+.01f*std::cos(elapsed*.32f),0.f,1.f))-point);
        }
        if(index==0 && scene.chapter==Chapter::Landing){
            const float approach=scene.melt>0?std::clamp(scene.phaseProgress,0.f,1.f):0.f;
            const auto point=surface(Region::Delta,-.09f+.065f*approach,.040f+.067f*approach);
            return surfacePose(w,0,point,.035f,surface(Region::Delta,.028f,.094f)-point);
        }
        const Region region=!inRefuge && index<scene.deltaResidents?Region::Delta:Region::Terrace;
        const bool working=(region==Region::Delta?scene.delta:scene.terrace)>.35f;
        const float lon=.015f*(index%4)-.075f+.014f*std::sin(phase)*working;
        const float lat=.017f*(index%5)+(inRefuge?.18f:.038f)+.014f*std::cos(phase*1.31f)*working;
        const auto point=surface(region,lon,lat);
        const auto next=surface(region,lon+.008f*std::cos(phase),lat-.011f*std::sin(phase*1.31f));
        return surfacePose(w,0,point,.029f,next-point);
    });
}
std::array<float,3> seasonRunner(const living::World& w){
    if(residents[0].pose.radius<=0)return terrain3d::seasonPoint(w,season::Region::Delta);
    const auto p=residents[0].pose.position;
    return {p.x,p.y,p.z};
}

void leave() {
    if (animations) oldAnimations.detach(animations.get(), animationLayer);
    if (models) oldModels.detach(models->AsLayer(), modelLayer);
    for (auto& r : residents) r = {};
    module={};freighter={};researchSkiff={};
    for(auto& h:halls)h={};
    for(auto& h:workshops)h={};
    for(auto& town:homes)for(auto& h:town)h={};
    if (animations) { animations->Dispose(); animations = nullptr; }
    if (models) { models->SetActive(false); ModelManager.DisposeWorld(worldID); models = nullptr; }
    if (effects) { EffectsManager.RemoveWorld(worldID); effects = nullptr; }
    if (lighting) { LightingManager.RemoveLightingWorld(worldID); lighting = nullptr; }
    lastTime = 0;
    previousRefuge=-1;
    refugeDeparture=-100.f;
    crewWasSheltered=false;
    terraceDeparture=-100.f;
}

int visibleCount() {
    int n = 0;
    for (auto& r : residents) if (r.animal && r.shown && r.animal->GetModel()->IsVisible()) ++n;
    return n;
}
int animatedCount() {
    int n = 0;
    for (auto& r : residents) if (r.animal && r.animation >= 0) ++n;
    return n;
}
int strayCount() {
    int count=0;
    for(const auto& r:residents){
        if(!r.animal)continue;
        auto model=r.animal->GetModel();
        if(!model || !model->IsVisible())continue;
        auto transform=model->GetTransform();
        const float size=transform.GetScale()*r.modelRadius;
        const auto expected=r.shown?r.animal->mPosition:inactivePosition;
        const float error=(transform.GetOffset()-expected).SquaredLength();
        if(!std::isfinite(error) || error>.0001f || !std::isfinite(size) ||
           size>(r.shown?r.pose.radius:inactiveRadius)*1.05f)++count;
    }
    return count;
}
}
