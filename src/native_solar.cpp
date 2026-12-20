#ifdef SPORE_CORE_PLAYTEST
#include <Spore/Simulator/SubSystem/ToolManager.h>
#endif
#include "native_solar.h"
#include "native_galaxy.h"
#include "native_solar_entry.h"
#include "native_solar_mission.h"
#include "living_stage.h"
#include "living_campaign.h"
#include "native_menu.h"
#include "season_view.h"
#include "terrain3d.h"
#include "season.h"
#include <Spore/App/DefaultCamera.h>
#include <Spore/App/ICameraManager.h>
#include <Spore/App/IGameModeManager.h>
#include <Spore/Graphics/IRenderer.h>
#include <Spore/Graphics/IModelManager.h>
#include <Spore/Graphics/ILightingManager.h>
#include <Spore/Simulator/SubSystem/GameModeManager.h>
#include <Spore/Simulator/SubSystem/SpacePlayerData.h>
#include <Spore/Simulator/SubSystem/StarManager.h>
#ifdef SPORE_ENTRY_PROBE
#include <Spore/Simulator/SubSystem/GameNounManager.h>
#include <Spore/Simulator/SubSystem/GamePersistenceManager.h>
#endif
#include <Spore/Simulator/SubSystem/CommManager.h>
#include <Spore/Simulator/SubSystem/GameInputManager.h>
#include <Spore/Simulator/SubSystem/GameTimeManager.h>
#include <Spore/Simulator/cMissionManager.h>
#include <Spore/Simulator/cSimulatorSpaceGame.h>
#include <Spore/Simulator/cPlayerInventory.h>
#include <Spore/Simulator/cSpaceToolData.h>
#include <Spore/Simulator/cSimPlanetHighLOD.h>
#include <Spore/ModAPI.h>
#include <Spore/Simulator/SpaceInputStrategy.h>
#include <Spore/Resource/IResourceManager.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <optional>
#include <sstream>
#include <iomanip>
#include "sdk/camera.h"

#include <Spore/Graphics/RenderUtils.h>
#include "transition_frame.h"
#include "transition_policy.h"

namespace native_solar {
namespace {
using SurfaceCameraUpdate=void(__thiscall*)(Simulator::cSimPlanetHighLOD*,void*,float);
using SurfaceIndexUpdate=void(__thiscall*)(DefaultRefCounted*,float);
constexpr uintptr_t imageBaseAddress=0x400000;
uintptr_t springAddress(uintptr_t address){return baseAddress+address-imageBaseAddress;}
constexpr uintptr_t surfaceCameraUpdate=0xff63d0,surfaceIndexUpdate=0xebe370;
constexpr uintptr_t settlementQuota=0xfd9420;
bool surfaceGuardsInstalled=false;
bool ensureSurfaceIndex(Simulator::cSimPlanetHighLOD* surface){
    if(!surface)return false;
    if(surface->field_1B0)return true;
    if(Simulator::GetCurrentContext()!=Simulator::SpaceContext::Planet || !Simulator::GetActivePlanetRecord())return false;
    constexpr uintptr_t allocate=0xf47240, construct=0xebc0b0, initialize=0xebd1b0, allocationLabel=0x17b0990;
    constexpr unsigned indexBytes=0x68;
    constexpr unsigned char allocationEntry[]{0x8b,0x44,0x24,0x18},ctorEntry[]{0x33,0xd2,0x8b,0xc1,0x89,0x50,0x04};
    constexpr unsigned char initEntry[]{0x51,0x53,0x56,0x57,0x8b,0xf9};
    if(std::memcmp(reinterpret_cast<const void*>(springAddress(allocate)),allocationEntry,sizeof(allocationEntry)) ||
       std::memcmp(reinterpret_cast<const void*>(springAddress(construct)),ctorEntry,sizeof(ctorEntry)) ||
       std::memcmp(reinterpret_cast<const void*>(springAddress(initialize)),initEntry,sizeof(initEntry)))return false;
    using Allocate=void*(__cdecl*)(unsigned,const char*,int,int,int,int);
    auto* memory=reinterpret_cast<Allocate>(springAddress(allocate))(
        indexBytes,reinterpret_cast<const char*>(springAddress(allocationLabel)),0,0,0,0);
    if(!memory)return false;
    using Construct=DefaultRefCounted*(__thiscall*)(void*);
    auto* index=reinterpret_cast<Construct>(springAddress(construct))(memory);
    surface->field_1B0=index;
    reinterpret_cast<void(__thiscall*)(DefaultRefCounted*)>(springAddress(initialize))(index);
    return true;
}

void __fastcall updateSurfaceCamera(Simulator::cSimPlanetHighLOD* surface,void*,void* actor,float dt){
    if(ensureSurfaceIndex(surface))
        reinterpret_cast<SurfaceCameraUpdate>(springAddress(surfaceCameraUpdate))(surface,actor,dt);
}
void __fastcall updateSurfaceIndex(DefaultRefCounted* index,void*,float dt){
    if(!index){
        auto* game=Simulator::cSimulatorSpaceGame::Get();
        auto* surface=game?game->GetPlanetHighLOD():nullptr;
        if(!ensureSurfaceIndex(surface))return;
        index=surface->field_1B0.get();
    }
    reinterpret_cast<SurfaceIndexUpdate>(springAddress(surfaceIndexUpdate))(index,dt);
}
float __fastcall readSettlementQuota(void* entry,void*){
    // The stock resumption pass can encounter an unbound population entry.
    return entry?reinterpret_cast<float(__thiscall*)(void*)>(springAddress(settlementQuota))(entry):0.f;
}
bool replaceSurfaceCall(uintptr_t address,uintptr_t entry,uintptr_t guard,bool install){
    auto* call=reinterpret_cast<unsigned char*>(springAddress(address));
    if(*call!=0xe8)return false;
    const auto next=reinterpret_cast<uintptr_t>(call+5);
    uint32_t current;
    std::memcpy(&current,call+1,sizeof(current));
    if(current!=uint32_t((install?springAddress(entry):guard)-next))return false;
    DWORD protection;
    if(!VirtualProtect(call,5,PAGE_EXECUTE_READWRITE,&protection))return false;
    const auto replacement=uint32_t((install?guard:springAddress(entry))-next);
    std::memcpy(call+1,&replacement,sizeof(replacement));
    FlushInstructionCache(GetCurrentProcess(),call,5);
    DWORD discarded;
    VirtualProtect(call,5,protection,&discarded);
    return true;
}
void setSurfaceCameraGuard(bool install){
    if(ModAPI::GetGameType()!=ModAPI::GameType::March2017 || install==surfaceGuardsInstalled)return;
    // Both callbacks can arrive before the stock surface start has created its index.
    const struct {uintptr_t call, entry, guard;} patches[]{
        {0x1061bdc,surfaceCameraUpdate,reinterpret_cast<uintptr_t>(updateSurfaceCamera)},
        {0xffba83,surfaceIndexUpdate,reinterpret_cast<uintptr_t>(updateSurfaceIndex)},
        {0xc82c77,settlementQuota,reinterpret_cast<uintptr_t>(readSettlementQuota)}
    };
    size_t applied=0;
    for(const auto& [call,entry,guard]:patches){
        if(!replaceSurfaceCall(call,entry,guard,install)){
            while(applied){
                const auto& patch=patches[--applied];
                replaceSurfaceCall(patch.call,patch.entry,patch.guard,!install);
            }
            return;
        }
        ++applied;
    }
    surfaceGuardsInstalled=install;
}
using Math::Vector3;
using Simulator::cPlanet;
using Simulator::cStar;
using Simulator::SpaceContext;

constexpr uint32_t cameraId=0x5ac701b0;
enum class Phase { Idle, Orbit, Flight, Arrived, Journey, Rescue, Rescued, Chart, FreeFlight };
Phase phase=Phase::Idle;
Handoff handoff;
Opening opening;
SolarJourney journey;
DistressEcho distressEcho;
Rendezvous rendezvous;
std::array<cStarRecordPtr,2> chart;
std::wstring nextStar;
Vector3 nextStarHeading{};
Vector3 shipPosition{},shipVelocity{},shipAnchor{};
float rescueTime=0.f,orbitAngle=0.f,departureBoost=0.f;
constexpr float orbitalRate=.26f,journeySpeed=.0039f;
float rescueRadius=1.f;
uint32_t randomizedPage=0;
unsigned setupAdvances=0,tutorialAdvances=0;
ULONGLONG loadStarted=0,nextSetupAction=0,abortSince=0;
ULONGLONG surfaceSince=0;
ULONGLONG galaxyLoadingSince=0,coreStarted=0,returnStarted=0,returnPoll=0;
ULONGLONG universeOrbitSince=0;
SteveDialogue dialogue;
ULONGLONG shotStarted=0;
bool launchedStock=false,abortRequested=false;
native_menu::WheelStatus dispatchStatus=native_menu::WheelStatus::Ready;
enum class Contact { Waiting, Opening, Visible, Closed, Unavailable };
Contact contactState=Contact::Waiting;
bool openingFilmDone=false,tutorialSkipRequested=false;
bool galaxyLoadFailed=false;
native_menu::SolarReturnStep returnStep=native_menu::SolarReturnStep::None;
LaunchView lastLaunchView=LaunchView::Wheel;
bool fromStageWheel=false;
ILayerPtr stockUI;
int stockUIFlags=0;
eastl::intrusive_ptr<cStar> star;
eastl::intrusive_ptr<cPlanet> body,destination,orbitBody;
uint32_t previousCamera=0;
Vector3 origin{},position{},velocity{};
Vector3 lastTarget{},targetVelocity{};
float scale=1.f,yaw=0.f,pitch=.42f,zoom=1.f,arrivalRadius=0.f;
float systemGap=1.f;
Vector3 courseAlong{1.f,0.f,0.f},courseAcross{0.f,1.f,0.f};
bool following=true,sailOpen=false,gravityEngaged=false,cruiseEngaged=false;
ULONGLONG lastTrace=0;
std::filesystem::path tracePath;
std::filesystem::path launchTracePath;
namespace lp=living_stage;
namespace expedition=living_campaign;
lp::Stage life;
expedition::Campaign campaign;
bool extendedStory=false,campaignPrompted=false;
enum class SavedStory { None, InProgress, Finished };
SavedStory savedStory=SavedStory::None;
season::Appearance lifeAppearance;
int previousPalette=0,editorChoice=0;
std::filesystem::path livingSaveDirectory;
bool organEditorOpen=false, planetAwake=false;
bool postSurveyed=false;
float postShield=0.f;
enum class LifeTarget { None, Beacon, Cover, Shelter, Direct, Local, SignalA, SignalB, LaneLeft, LaneRight };
LifeTarget picked=LifeTarget::None, arriving=LifeTarget::None;
Vector3 lifeFrom{},lifeTo{},escortStart{},escortEnd{},escortCheckpoint{};
Vector3 convoyFrom{};
float laneBlend=0.f;
float lifeLeg=0.f,lifeLegLength=0.f,faceAngle=0.f,lessonFlash=0.f;
float retreatTime=0.f;
float rescueClock=0.f;
bool crewLocked=false;
ULONGLONG hintUntil=0;
const wchar_t* lifeHint=L"";
game_window::Position pickPoint{};
bool pickPending=false;
cStarRecordPtr jumpTarget,jumpSource;
ULONGLONG jumpStarted=0,nextJumpAction=0;
bool jumpSent=false,jumpRecovering=false;
bool jumpOpenedGalaxy=false,jumpOpenedSystem=false;
int jumpModalLeases=0;
constexpr uint32_t shipWorldId=0x5ac701b2;
constexpr uint32_t maxisLongTail=0xbef6797b,stockUfoModels=0x40656200;
constexpr uint32_t maxisSteve=0x4da701e7; // sg_steve in Spore_Graphics.package
IModelWorldPtr shipWorld;
struct PrologueActor {
    ModelPtr model;
    Vector3 center{};
    float radius=0.f;
    bool requested=false;
};
PrologueActor captainShip,steveActor;
// Keep only the asset key. The simulator owns the live ship and can replace
// it during the core movie. The dialogue must never move that live object.
ResourceKey campaignShipKey{};
void rememberCampaignShip(){
    if(auto* ship=Simulator::GetPlayerUFO()){
        const auto& key=ship->GetModelKey();
        if(key.instanceID)campaignShipKey=key;
    }
}
#ifdef SPORE_CORE_PLAYTEST
bool shipFrameRecorded=false;
uint32_t drawnShipId=0,drawnShipGroup=0;
#endif

Vector3 navigationTarget();
float releaseAlignment();
float length(const Vector3& v){return std::sqrt(v.Dot(v));}
Vector3 unit(const Vector3& v){
    const float size=length(v);
    return size>.0001f?v/size:Vector3{1,0,0};
}
float radius(cPlanet* planet){
    const auto sphere=planet->mpSolarHitSphere;
    return sphere?std::max(.05f,sphere->mRadius):std::max(.05f,planet->mPlanetScale);
}
void log(const char* name){
    if(tracePath.empty())return;
    std::ofstream out(tracePath,std::ios::app);
    out<<name;
    if(body && destination){
        out<<'\t'<<body->mPlanetKey<<'\t'<<destination->mPlanetKey
           <<'\t'<<position.x<<'\t'<<position.y<<'\t'<<position.z
           <<'\t'<<length(position-origin)<<'\t'<<length(destination->GetPosition()-position)<<'\t'<<arrivalRadius
           <<'\t'<<yaw<<'\t'<<pitch<<'\t'<<zoom;
        if(body->mpVisiblePlanet){
            const auto shown=body->mpVisiblePlanet->GetPosition();
            out<<'\t'<<shown.x<<'\t'<<shown.y<<'\t'<<shown.z;
        }
        if(phase==Phase::Journey){
            const auto passage=journey.passage();
            out<<'\t'<<int(passage)<<'\t'<<length(position-navigationTarget())<<'\t'<<systemGap;
            if(passage==Passage::Orbit)out<<'\t'<<releaseAlignment();
            if(passage==Passage::ThroughWind || passage==Passage::Debris)out<<'\t'<<journey.gate();
        }
        if(phase==Phase::Rescue)
            out<<'\t'<<length(shipPosition-position)<<'\t'<<rescueRadius<<'\t'<<rendezvous.progress();
    }
    out<<'\n';
}

void logLaunch(const char* event){
    if(!launchTracePath.empty())
        std::ofstream(launchTracePath,std::ios::app)<<GetTickCount64()<<'\t'<<event<<'\n';
    log(event);
}

#ifdef SPORE_ENTRY_PROBE
DirectEntryProbe wheelCandidate;
StarterIDs wheelStarIDs;
std::optional<uint32_t> clickedStar;
std::optional<uint32_t> starAlongRay(float x,float y){
    auto* manager=GameModeManager.GetCameraManager();
    auto* viewer=manager?manager->GetViewer():nullptr;
    auto* stars=Simulator::cStarManager::Get();
    Vector3 eye,ray;
    if(!viewer || !stars || !viewer->GetCameraToPoint(x,y,eye,ray))return {};
    StarPick pick;
    for(const auto& star:stars->mStarterStarRecords){
        if(!star)continue;
        const auto offset=star->mPosition-eye;
        const float depth=offset.Dot(ray);
        const auto lateral=offset-ray*depth;
        pick.add(star->GetID().internalValue,depth,lateral.Dot(lateral));
    }
    return pick.result();
}
void sampleMenuClick(uint32_t mode){
    game_window::Position point{};
    const bool click=game_window::takeMenuClick(point);
    if(mode!=kGGEMode){
        if(!stageLaunchPending())clickedStar.reset();
        return;
    }
    if(stageLaunchPending())return;
    if(click)clickedStar=starAlongRay(point.x,point.y);
}

void inspectEntry(const char* phaseName,bool sampleWheel){
    if(launchTracePath.empty())return;
    auto* stars=Simulator::cStarManager::Get();
    auto* space=Simulator::SpacePlayerData::Get();
    auto* active=space && space->mpActiveStar?space->mpActiveStar->mpStarRecord.get():nullptr;
    std::ofstream out(launchTracePath,std::ios::app);
    out<<GetTickCount64()<<'\t'<<"entry-probe "<<phaseName
       <<" persistence="<<(Simulator::cGamePersistenceManager::Get()!=nullptr)
       <<" nouns="<<(Simulator::cGameNounManager::Get()!=nullptr)
       <<" stars="<<(stars!=nullptr)<<" space="<<(space!=nullptr);
    if(sampleWheel)wheelCandidate={};
    StarterIDs ids;
    if(stars)for(const auto& item:stars->mStarterStarRecords)
        if(item)ids.insert(item->GetID().internalValue);
    const auto report=[&](const char* name,std::optional<uint32_t> value){
        out<<' '<<name<<'=';
        if(value)out<<*value;
        else out<<"none";
    };
    out<<" starters="<<ids.size();
    if(sampleWheel){
        wheelStarIDs=ids;
        if(clickedStar && !ids.count(*clickedStar))clickedStar.reset();
        const auto size=game_window::clientSize();
        report("center",starAlongRay(size.x*.5f,size.y*.5f));
    }else if(stars)report("removed",removedStarter(wheelStarIDs,ids));
    report("click",clickedStar);
    if(!active){out<<" active=none\n";return;}
    const auto key=active->GetID().internalValue;
    out<<" active="<<key;
    if(sampleWheel && stars){
        const auto contains=[key](const auto& records){
            return std::any_of(records.begin(),records.end(),[key](const auto& item){
                return item && item->GetID().internalValue==key;
            });
        };
        wheelCandidate.observe(key,contains(stars->mStarterStarRecords),contains(stars->mSavedGameStarRecords));
    }
    switch(wheelCandidate.compare(key)){
    case StarMatch::Missing:out<<" wheel=missing";break;
    case StarMatch::Saved:out<<" wheel=saved";break;
    case StarMatch::NotStarter:out<<" wheel=not-starter";break;
    case StarMatch::Different:out<<" wheel=different";break;
    case StarMatch::Same:out<<" wheel=match";break;
    }
    out<<'\n';
}
#endif

enum class ContactStart { Wait, Rejected, Started };
ContactStart showNativeContact(){
    // The home empire supplies the officer reporting from the captain's ship.
    constexpr uint32_t contact=0x5ac701b1, conversationGroup=0x055ada23, conversationType=0x055ada24;
    auto* resources=Resource::IResourceManager::Get();
    auto* comm=Simulator::cCommManager::Get();
    const auto empire=Simulator::GetPlayerEmpireID();
    auto* home=Simulator::GetPlayerHomePlanet();
    if(!home)home=Simulator::GetActivePlanetRecord();
    if(!resources || !comm || !home || empire==uint32_t(-1) || comm->IsCommScreenActive())
        return ContactStart::Wait;
    ResourceObjectPtr conversation;
    const ResourceKey key(contact,conversationType,conversationGroup);
    if(!resources->FindRecord(key)){
        logLaunch("native-contact-resource-missing");
        return ContactStart::Rejected;
    }
    if(!resources->GetResource(key,&conversation) || !conversation){
        logLaunch("native-contact-resource-rejected");
        return ContactStart::Rejected;
    }
    cCommEventPtr event=comm->CreateSpaceCommEvent(empire,home->mKey,contact,contact);
    if(!event){
        logLaunch("native-contact-event-rejected");
        return ContactStart::Rejected;
    }
    comm->ShowCommEvent(event.get());
    return ContactStart::Started;
}

void zoomSurfaceOut(){
    const auto size=game_window::clientSize();
    auto* mode=GameModeManager.GetActiveMode();
    if(mode){
        const bool handled=mode->OnKeyDown(VK_HOME,KeyModifiers{});
        mode->OnKeyUp(VK_HOME,KeyModifiers{});
        if(handled){
            if(!tracePath.empty())log("native-zoom-game-key");
            return;
        }
    }
    if(mode && mode->OnMouseWheel(-WHEEL_DELTA,size.x*.5f,size.y*.5f,MouseState{0})){
        if(!tracePath.empty())log("native-zoom-game-mode");
        return;
    }
    const auto manager=GameModeManager.GetCameraManager();
    const auto camera=manager?manager->GetActiveCamera():nullptr;
    if(camera && camera->OnMouseWheel(-WHEEL_DELTA,size.x*.5f,size.y*.5f,MouseState{0})){
        if(!tracePath.empty())log("native-zoom-camera");
        return;
    }
    auto* input=Simulator::cGameInputManager::Get();
    if(input){
        const bool handled=input->OnKeyDown(VK_HOME,KeyModifiers{});
        input->OnKeyUp(VK_HOME,KeyModifiers{});
        if(handled){
            if(!tracePath.empty())log("native-zoom-input-key");
            return;
        }
    }
    if(input && input->ProcessTransition(Simulator::UIStateMachineEvent::TriggerDown,
        static_cast<Simulator::UIStateMachineEventKey>(Simulator::SpaceInputStrategy::kDiscreteZoomOut),
        nullptr,Vector3{},0,0)){
        if(!tracePath.empty())log("native-zoom-trigger");
        return;
    }
    if(input && input->ProcessTransition(Simulator::UIStateMachineEvent::MouseWheel,
        Simulator::UIStateMachineEventKey::BACK,nullptr,Vector3{},0,0)){
        if(!tracePath.empty())log("native-zoom-state");
        return;
    }
    if(!tracePath.empty())log("native-zoom-window");
    game_window::zoomOutOneStep();
}

bool skipFlightSchool(){
    constexpr uint32_t flightSchool=0xfe773af7; // The TutorialFlight101 mission definition.
    constexpr uint32_t rejectFlightTraining=0x1febc3ea;
    auto* missions=Simulator::cMissionManager::Get();
    auto* comm=Simulator::cCommManager::Get();
    auto* home=Simulator::GetPlayerHomePlanet();
    auto* empire=Simulator::GetPlayerEmpire();
    if(!missions || !comm || !home || !empire || missions->mbFlightSchoolFinished)return false;
    cMissionPtr flight=missions->GetMissionByID(flightSchool);
    if(!flight)flight=missions->CreateMission(flightSchool,home,empire);
    if(!flight || flight->mMissionID!=flightSchool)return false;
    comm->HandleSpaceCommAction({rejectFlightTraining,{}},Simulator::GetPlayerEmpireID(),home->mKey,flight.get());
    return true;
}

bool pollNativeContact(ULONGLONG now){
    if(contactState==Contact::Waiting){
        const auto result=showNativeContact();
        if(result==ContactStart::Wait)return false;
        if(result==ContactStart::Rejected){
            contactState=Contact::Unavailable;
            logLaunch("native-contact-unavailable");
            return false;
        }
        contactState=Contact::Opening;
        shotStarted=now;
    }
    if(contactState!=Contact::Opening && contactState!=Contact::Visible)return false;
    const auto comm=Simulator::cCommManager::Get();
    if(comm && comm->IsCommScreenActive()){
        if(contactState==Contact::Opening){
            contactState=Contact::Visible;
            game_window::setStageActive(false);
            logLaunch("native-contact-open");
        }
        return true;
    }
    if(contactState==Contact::Visible){
        contactState=Contact::Closed;
        game_window::setStageActive(true);
        logLaunch("native-contact-ended");
    }else if(now-shotStarted>=1500){
        contactState=Contact::Unavailable;
        logLaunch("native-contact-unavailable");
    }else return true;
    return false;
}
void traceSetup(){
    if(tracePath.empty())return;
    std::ostringstream setup;
    setup<<"engine\t"<<std::hex<<GameModeManager.GetActiveModeID()<<'\t'<<Simulator::GetGameModeID()
        <<'\t'<<int(Simulator::GetCurrentContext())<<'\t'<<native_menu::solarLoadingTitleVisible()
        <<'\t'<<native_menu::solarOpeningCinematic()<<'\n';
    native_menu::writeSolarSetup(setup);
    static std::string last;
    const auto state=setup.str();
    if(state==last)return;
    last=state;
    std::ofstream(tracePath.parent_path()/L"native-solar-setup.tsv",std::ios::app)<<state;
}

void moveBody(const Vector3& at){
    body->SetPosition(at);
    if(body->mpSolarHitSphere)body->mpSolarHitSphere->SetPosition(at);
    if(body->mpVisiblePlanet)body->mpVisiblePlanet->SetPosition(at);
}

ILightingWorldPtr shipLighting;
void releaseCaptainShip(){
    captainShip={};
    steveActor={};
    if(shipWorld){
        shipWorld->SetActive(false);
        ModelManager.DisposeWorld(shipWorldId);
        shipWorld=nullptr;
    }
    if(shipLighting){
        LightingManager.RemoveLightingWorld(shipWorldId);
        shipLighting=nullptr;
    }
}

bool loadActor(PrologueActor& actor,uint32_t resource,uint32_t group){
    if(actor.requested)return actor.model!=nullptr;
    if(!shipWorld){
        shipWorld=ModelManager.CreateWorld(shipWorldId,"LivingPlanetPrologue");
        if(!shipWorld)return false;
        shipLighting=LightingManager.CreateLightingWorld(shipWorldId);
        if(shipLighting){
            shipLighting->SetLightingState(id("CreatureEditor"));
            shipWorld->SetLightingWorld(shipLighting.get(),0,false);
        }
        if(!shipLighting || shipWorld->GetLightingWorld(0)!=shipLighting.get()){
            logLaunch(shipLighting?"maxis-actor-lighting-unbound":"maxis-actor-lighting-unavailable");
            releaseCaptainShip();
            // Both actors share this world. Retry only when the scene is reopened.
            captainShip.requested=steveActor.requested=true;
            return false;
        }
        shipWorld->SetActive(true);
    }
    actor.requested=true;
    actor.model=shipWorld->CreateModel(resource,group);
    if(!actor.model){logLaunch("maxis-actor-unavailable");return false;}
    shipWorld->StallUntilLoaded(actor.model.get());
    const auto& bounds=shipWorld->GetBoundingBox(actor.model.get());
    actor.center=bounds.GetCenter();
    actor.radius=length(bounds.upper-actor.center);
    if(!std::isfinite(actor.radius) || actor.radius<=.001f){
        actor.model=nullptr;
        logLaunch("maxis-actor-invalid-bounds");
        return false;
    }
    shipWorld->SetInWorld(actor.model.get(),false);
    if(&actor==&captainShip){
#ifdef SPORE_CORE_PLAYTEST
        drawnShipId=resource;
        drawnShipGroup=group;
        shipFrameRecorded=false;
#endif
        logLaunch(campaignShipKey.instanceID?"campaign-ship-loaded":"maxis-long-tail-loaded");
    }else logLaunch("maxis-steve-loaded");
    return true;
}

bool positionActor(const Vector3& center,float size,const Vector3& forward,
                   const Vector3& vertical,bool steve=false){
    auto& actor=steve?steveActor:captainShip;
    if(size<=0.f)return false;
    if(steve){
        if(!loadActor(actor,maxisSteve,0))return false;
    }else if(campaignShipKey.instanceID){
        if(!loadActor(actor,campaignShipKey.instanceID,campaignShipKey.groupID)){
            if(!shipWorld)return false;
            // A missing custom model must not leave an empty portrait. Retry
            // once with the stock UFO, without touching the simulator's ship.
            logLaunch("campaign-ship-fallback");
            campaignShipKey=ResourceKey{};
            actor={};
            if(!loadActor(actor,maxisLongTail,stockUfoModels))return false;
        }
    }else if(!loadActor(actor,maxisLongTail,stockUfoModels))return false;
    const auto sideways=unit(forward.Cross(vertical));
    const auto up=unit(sideways.Cross(forward));
    Math::Matrix3 pose;
    pose.m[0][0]=sideways.x;pose.m[0][1]=forward.x;pose.m[0][2]=up.x;
    pose.m[1][0]=sideways.y;pose.m[1][1]=forward.y;pose.m[1][2]=up.y;
    pose.m[2][0]=sideways.z;pose.m[2][1]=forward.z;pose.m[2][2]=up.z;
    const float modelScale=size/actor.radius;
    actor.model->SetTransform(Transform().SetOffset(center-(pose*actor.center)*modelScale)
        .SetRotation(pose).SetScale(modelScale));
    return true;
}

bool renderActors(IDirect3DDevice9* device,App::cViewer& viewer,bool showShip,bool showSteve){
    if(!showShip && !showSteve)return false;
    IDirect3DStateBlock9* state=nullptr;
    if(FAILED(device->CreateStateBlock(D3DSBT_ALL,&state)))return false;
    App::cViewer* viewers[]{&viewer,&viewer,&viewer,&viewer};
    Graphics::RenderStatistics stats{};
    const auto place=[](PrologueActor& actor,bool visible){
        if(!actor.model)return;
        shipWorld->SetInWorld(actor.model.get(),visible);
        if(visible)shipWorld->SetEffectsRunning(actor.model.get(),false,true);
    };
    place(captainShip,showShip);
    place(steveActor,showSteve);
    shipWorld->AsLayer()->DrawLayer(Graphics::IModelWorld::kRenderAll,
        int(Graphics::LayerIndices::TerrainModels),viewers,stats);
#ifdef SPORE_CORE_PLAYTEST
    if(showShip && showSteve && !shipFrameRecorded){
        std::ofstream(livingSaveDirectory/"core-ship.log",std::ios::app)
            <<"draw "<<drawnShipId<<' '<<drawnShipGroup<<'\n';
        shipFrameRecorded=true;
    }
#endif
    place(captainShip,false);
    place(steveActor,false);
    state->Apply();
    state->Release();
    return true;
}

bool placePrologueActor(App::cViewer& viewer,const terrain3d::Point& pixels,
                        float width,float height,bool steve=false,float axisX=1.f){
    const float nearPlane=viewer.GetNearPlane(),farPlane=viewer.GetFarPlane();
    if(farPlane<=nearPlane)return false;
    Vector3 eye,axis,position,ray,sizingEye,sizeRay,upEye,upRay;
    if(!viewer.GetCameraToPoint(width*.5f,height*.5f,eye,axis) ||
       !viewer.GetCameraToPoint(pixels[0],pixels[1],position,ray) ||
       !viewer.GetCameraToPoint(pixels[0]+pixels[2],pixels[1],sizingEye,sizeRay) ||
       !viewer.GetCameraToPoint(pixels[0],pixels[1]-pixels[2],upEye,upRay))return false;
    axis=unit(axis);
    const float depth=nearPlane+std::min((farPlane-nearPlane)*.25f,40.f);
    const auto onPlane=[&](const Vector3& start,const Vector3& direction){
        return start+direction*((depth-(start-eye).Dot(axis))/direction.Dot(axis));
    };
    const auto center=onPlane(position,ray);
    const auto across=onPlane(sizingEye,sizeRay)-center;
    const auto up=onPlane(upEye,upRay)-center;
    // Tilt both screen axes toward the camera to show the hull in three-quarter view.
    constexpr float yawSlope = .22f;
    constexpr float pitchSlope = .32f;
    return positionActor(center,length(across),unit(across*axisX-axis*length(across)*yawSlope),
        unit(up-axis*length(up)*pitchSlope),steve);
}

bool inSolarSystem(){
    return Simulator::IsSpaceGame() && Simulator::GetCurrentContext()==SpaceContext::SolarSystem;
}

constexpr int uiLayer=int(Graphics::LayerIndices::UI);
// Loading screens can present a colour target without depth. In that case the
// scene's combined colour/depth clear fails and the stock frame shows through.
class OpeningDepth {
    IDirect3DDevice9* attached=nullptr;
public:
    OpeningDepth(IDirect3DDevice9* device,bool needed){
        if(!needed)return;
        IDirect3DSurface9* depth=nullptr;
        const auto result=device->GetDepthStencilSurface(&depth);
        if(depth)depth->Release();
        if(result!=D3DERR_NOTFOUND)return;
        IDirect3DSurface9* target=nullptr;
        if(FAILED(device->GetRenderTarget(0,&target)))return;
        D3DSURFACE_DESC desc{};
        const auto status=target->GetDesc(&desc);
        target->Release();
        if(FAILED(status))return;
        if(FAILED(device->CreateDepthStencilSurface(desc.Width,desc.Height,D3DFMT_D16,
            desc.MultiSampleType,desc.MultiSampleQuality,TRUE,&depth,nullptr)))return;
        if(SUCCEEDED(device->SetDepthStencilSurface(depth)))attached=device;
        depth->Release();
    }
    ~OpeningDepth(){if(attached)attached->SetDepthStencilSurface(nullptr);}
};
void hideStockUI(){
    const auto current=Renderer.Layer(uiLayer);
    if(!current)return;
    stockUI=current;
    stockUIFlags=0;
    for(int i=0;i<Renderer.NumLayers();++i){
        const auto& layer=Renderer.LayerInfoAtIndex(i);
        if(layer.mIndex==uiLayer){stockUIFlags=layer.mFlags;break;}
    }
    Renderer.UnregisterLayer(uiLayer);
}
void restoreStockUI(){
    if(stockUI && !Renderer.Layer(uiLayer))Renderer.RegisterLayer(stockUI.get(),uiLayer,stockUIFlags);
    stockUI=nullptr;
    stockUIFlags=0;
}

Vector3 offsetInSystem(float along,float across,float height){
    return systemGap*(courseAlong*along+courseAcross*across+Vector3{0,0,height});
}
void setCourseFrom(Vector3 start){
    const auto direction=destination->GetPosition()-start;
    systemGap=std::max(.05f,length(direction));
    courseAlong=unit({direction.x,direction.y,0.f});
    courseAcross={-courseAlong.y,courseAlong.x,0.f};
}
float travelClock(){return float(GetTickCount64()%60000)*.001f;}
cPlanet* gravityBody(){return orbitBody?orbitBody.get():destination.get();}
float orbitRadius(){
    return std::max(systemGap*.075f,(radius(gravityBody())+radius(body.get()))*1.33f);
}
Vector3 interceptPoint(){
    return destination->GetPosition()+offsetInSystem(1.76f,-.62f,.32f);
}
Vector3 echoPosition(){
    const float drift=std::sin(travelClock()*.3141593f);
    return interceptPoint()+offsetInSystem(-.43f,-.19f+.045f*drift,.07f);
}
Vector3 windPassage(){
    constexpr std::array<std::array<float,3>,SolarJourney::gateCount> gates{{
        {-.49f,.12f,.18f},{-.68f,.42f,-.04f},{-.25f,.23f,.22f}
    }};
    const auto& gate=gates[journey.gate()];
    const float bend=.055f*std::sin(travelClock()*.6283185f);
    return destination->GetPosition()+offsetInSystem(gate[0],gate[1]+bend,gate[2]);
}
Vector3 debrisPassage(){
    constexpr std::array<std::array<float,3>,SolarJourney::gateCount> gates{{
        {.85f,-.39f,.28f},{1.15f,-.69f,.44f},{.97f,-.26f,.31f}
    }};
    const auto& gate=gates[journey.gate()];
    const float sway=std::sin(travelClock()*.3141593f+float(journey.gate()));
    return destination->GetPosition()+offsetInSystem(gate[0],gate[1]+.080f*sway,gate[2]+.050f*sway);
}
Vector3 orbitRadial(){
    return courseAlong*std::cos(orbitAngle)+courseAcross*std::sin(orbitAngle);
}
Vector3 orbitTangent(){
    return courseAcross*std::cos(orbitAngle)-courseAlong*std::sin(orbitAngle);
}
float releaseAlignment(){
    return orbitTangent().Dot(unit(debrisPassage()-position));
}
Vector3 navigationTarget(){
    if(fromStageWheel && planetAwake){
        if(arriving!=LifeTarget::None)return lifeTo;
        if(life.beat()==lp::Beat::Beacon || life.beat()==lp::Beat::Reply ||
            life.working() || life.beat()==lp::Beat::Independence)return shipPosition;
        return position+courseAlong*std::max(radius(body.get()),1.f);
    }
    if(phase==Phase::Rescue)return shipPosition;
    if(phase==Phase::FreeFlight){
        const Vector3 heading=nextStar.empty()?Vector3{std::cos(yaw),std::sin(yaw),0.f}:nextStarHeading;
        return position+heading*systemGap;
    }
    const auto center=destination->GetPosition();
    if(phase!=Phase::Journey)return center;
    switch(journey.passage()){
    case Passage::ApproachWind:return center+offsetInSystem(-.67f,-.11f,.08f);
    case Passage::ThroughWind:return windPassage();
    case Passage::ApproachMoon:
        return gravityBody()->GetPosition()+unit(position-gravityBody()->GetPosition())*orbitRadius();
    case Passage::Orbit:return debrisPassage();
    case Passage::WideArc:return center+offsetInSystem(-.29f,-.53f,.23f);
    case Passage::WideExit:return center+offsetInSystem(.47f,-.64f,.25f);
    case Passage::Debris:return debrisPassage();
    case Passage::Intercept:return distressEcho.state()==Echo::Tracking?echoPosition():interceptPoint();
    }
    return center;
}
void aim(){
    const auto toward=navigationTarget()-position;
    if(std::hypot(toward.x,toward.y)>.0001f)yaw=std::atan2(toward.y,toward.x);
}
float cameraLead(){return fromStageWheel?.19f:.6f;}
bool orbitBound(){return phase==Phase::Orbit;}
constexpr float seedFallSeconds=2.6f;
bool lookingAtOpeningPlanet(){
    return opening.beat()==OpeningBeat::Seed || opening.beat()==OpeningBeat::Awakening;
}
Vector3 openingSightline(){
    return unit({-std::cos(yaw),-std::sin(yaw),.32f});
}

class FollowCamera final:public App::DefaultCamera {
public:
    bool OnAttach(App::ICameraManager*) override{return true;}
    bool OnDeattach() override{return true;}
    void Update(int,App::cViewer* viewer) override {
        if(!viewer || phase==Phase::Idle || !body)return;
        if(!orbitBound() && !jumpStarted)moveBody(position);
        if(lookingAtOpeningPlanet()){
            const Vector3 center=body->GetPosition();
            const float r=radius(body.get());
            const Vector3 eye=center+openingSightline()*(r*4.6f);
            const Vector3 focal=center+Vector3{0,0,r*.16f};
            viewer->SetCameraTransform(Transform().SetOffset(eye).SetRotation(Math::Matrix3::LookAt(eye,focal,{0,0,1})));
            return;
        }
        const Vector3 ahead{std::cos(yaw),std::sin(yaw),0.f};
        const auto toward=following?unit(navigationTarget()-position):ahead;
        const bool livingView=fromStageWheel && planetAwake;
        const bool workshop=livingView && life.beat()==lp::Beat::FirstOrgan;
        const float farewell=livingView && following && life.beat()==lp::Beat::Farewell?
            std::clamp((6000.f-float(GetTickCount64()-shotStarted))/2100.f,0.f,1.f):0.f;
        const float crewFrame=livingView && following && (life.working() || life.beat()==lp::Beat::Independence)?
            1.f:farewell;
        const auto lead=workshop?Vector3{}:toward*scale*cameraLead();
        const auto focal=position+lead*(1.f-crewFrame)+(shipPosition-position)*(.42f*crewFrame);
        const float viewYaw=fromStageWheel && planetAwake?yaw-1.05f:yaw;
        const auto offset=Vector3{-std::cos(viewYaw)*std::cos(pitch),-std::sin(viewYaw)*std::cos(pitch),std::sin(pitch)};
        float distance=scale;
        if(livingView)distance=std::max(distance,radius(body.get())*7.5f);
        if(workshop)distance=radius(body.get())*5.9f;
        const float crewDistance=std::max(radius(body.get())*5.9f,length(shipPosition-position)*2.15f);
        distance+=(crewDistance-distance)*crewFrame;
        const auto eye=position+(focal-position)*crewFrame+offset*(distance*zoom);
        viewer->SetCameraTransform(Transform().SetOffset(eye).SetRotation(Math::Matrix3::LookAt(eye,focal,{0.f,0.f,1.f})));
    }
};

bool canFly(cPlanet* planet){
    return planet && planet->mpVisiblePlanet && planet->mpPlanetRecord && !planet->mpParent
        && planet->mpPlanetRecord->mType!=Simulator::PlanetType::AsteroidBelt;
}

bool enter(bool stageWheel){
    if(!inSolarSystem()){log("outside-system");return false;}
    auto current=Simulator::GetActiveStar();
    auto system=current?current->mpSolarSystem.get():nullptr;
    auto manager=GameModeManager.GetCameraManager();
    if(!system || !manager){log("system-loading");return false;}
    if(!manager->GetCamera(cameraId))manager->PutCamera(cameraId,new FollowCamera(),u"LivingPlanetSolarFollow");
    auto preferred=Simulator::GetActivePlanetRecord();
    if(!preferred)preferred=Simulator::GetPlayerHomePlanet();
    cPlanet* first=nullptr;
    for(const auto& planet:system->mPlanets){
        if(!canFly(planet.get()))continue;
        if(!first)first=planet.get();
        if(planet->mpPlanetRecord.get()==preferred){first=planet.get();break;}
    }
    float gap=std::numeric_limits<float>::max();
    cPlanet* neighbor=nullptr;
    if(first){
        for(const auto& planet:system->mPlanets){
            if(planet.get()==first || !canFly(planet.get()))continue;
            const float distance=length(planet->GetPosition()-first->GetPosition());
            if(distance>0.f && distance<gap){gap=distance;neighbor=planet.get();}
        }
    }
    if(!neighbor){log("no-neighbor");return false;}
    star=current;
    body=first;
    destination=neighbor;
    origin=position=body->GetPosition();
    velocity={};
    lastTarget=destination->GetPosition();
    targetVelocity={};
    journey=SolarJourney{};
    distressEcho=DistressEcho{};
    orbitBody=nullptr;
    for(const auto& planet:system->mPlanets){
        if(planet && planet->mpParent.get()==neighbor && planet->mpVisiblePlanet){
            orbitBody=planet;
            break;
        }
    }
    departureBoost=0.f;
    sailOpen=false;
    gravityEngaged=false;
    cruiseEngaged=false;
    rendezvous=Rendezvous{};
    chart={};
    nextStar.clear();
    scale=std::clamp(radius(first)*6.f,gap*.10f,gap*.43f);
    setCourseFrom(origin);
    arrivalRadius=std::clamp(radius(first)+radius(neighbor),gap*.055f,gap*.22f);
    pitch=.35f;
    zoom=1.f;
    following=true;
    aim();
    previousCamera=manager->GetActiveCameraID();
    phase=Phase::Orbit;
    if(!spore_sdk::activateCamera(*manager,cameraId)){
        exit();
        if(stageWheel)game_window::setStageActive(true);
        log("camera-unavailable");
        return false;
    }
    fromStageWheel=stageWheel;
    hideStockUI();
    game_window::setStageActive(true);
    log("orbit");
    return true;
}

void locateShip(){
    rescueRadius=std::max(radius(body.get())*1.6f,systemGap*.045f);
    shipAnchor=shipPosition=interceptPoint()+offsetInSystem(.055f,-.05f,.02f);
    shipVelocity={};
    rescueTime=0.f;
    velocity={};
    following=true;
    phase=Phase::Rescue;
    aim();
}
void updateShip(float dt){
    rescueTime+=dt;
    const float damping=1.f-rendezvous.progress()*.83f;
    const Vector3 next=shipAnchor+rescueRadius*damping*
        (courseAcross*(.46f*std::sin(rescueTime*.29f))+
         courseAlong*(.22f*std::cos(rescueTime*.29f))+Vector3{0,0,.25f*std::sin(rescueTime*.34f)});
    if(dt>0.f)shipVelocity+=( (next-shipPosition)/dt-shipVelocity)*(1.f-std::exp(-6.f*dt));
    shipPosition=next;
}

void plotNearbyStars(){
    chart={};
    const auto current=star?star->mpStarRecord.get():nullptr;
    auto* manager=Simulator::cStarManager::Get();
    if(!current || !manager)return;
    struct Nearby {
        cStarRecordPtr star;
        float distance=std::numeric_limits<float>::max();
    };
    std::array<Nearby,16> nearest{};
    for(const auto& sector:manager->mStarRecordGrid){
        for(const auto& candidate:sector){
            if(!candidate || candidate.get()==current || candidate->mName.empty() ||
               candidate->mType<Simulator::StarType::StarG || candidate->mType>Simulator::StarType::BinaryMM)continue;
            const auto offset=candidate->mPosition-current->mPosition;
            const float range=offset.x*offset.x+offset.y*offset.y;
            if(range>=nearest.back().distance)continue;
            const auto at=std::lower_bound(nearest.begin(),nearest.end(),range,
                [](const Nearby& entry,float distance){return entry.distance<distance;});
            if(at==nearest.end())continue;
            std::move_backward(at,nearest.end()-1,nearest.end());
            *at={candidate,range};
        }
    }
    size_t count=0;
    for(const auto& entry:nearest){
        if(!entry.star)break;
        const auto& worlds=entry.star->GetPlanetRecords();
        if(std::count_if(worlds.begin(),worlds.end(),[](const auto& planet){
            return planet && !planet->IsMoon() && planet->mType!=Simulator::PlanetType::AsteroidBelt;
        })<2)continue;
        chart[count++]=entry.star;
        if(count==chart.size())break;
    }
}

std::wstring chartName(const cStarRecordPtr& choice){
    return choice?std::wstring(choice->mName.begin(),choice->mName.end()):std::wstring{};
}

float localSpan(){return std::max(radius(body.get())*1.35f,systemGap*.052f);}
Vector3 escortPoint(float progress){
    return escortStart+(escortEnd-escortStart)*progress;
}
bool onExpedition(){return extendedStory && life.beat()==lp::Beat::Intercept;}
Vector3 expeditionWaypoint(unsigned lane){
    const float span=localSpan();
    const float step=float(campaign.completed()+1);
    const float angle=step*.91f;
    const auto center=escortPoint(.42f+.58f*step/expedition::totalLegs);
    const auto radial=unit(center);
    const Vector3 up{0,0,1};
    return center+radial*(span*(1.45f+.60f*std::cos(angle)))+
        courseAcross*(span*(1.08f*std::sin(angle)+(lane?.80f:-.80f)))+
        up*(span*(.70f+.44f*std::cos(angle*.73f)));
}
Vector3 expeditionMarker(unsigned lane){
    if(!campaign.flying())return expeditionWaypoint(lane);
    const auto ahead=position+(expeditionWaypoint(lane)-position)*.51f;
    return ahead+courseAcross*(localSpan()*(lane?.28f:-.28f));
}
Vector3 coverPoint(){
    return escortCheckpoint-unit(escortCheckpoint)*localSpan()*.60f;
}
LifeTarget crewSignal(){
    return life.workIndex()%2?LifeTarget::SignalB:LifeTarget::SignalA;
}
Vector3 crewWaypoint(LifeTarget target){
    const auto sunward=unit(shipPosition);
    if(life.organ()==lp::Organ::Membrane)
        return shipPosition+sunward*localSpan()*(target==crewSignal()?-.90f:.90f);
    const auto relay=shipPosition+courseAcross*localSpan()*(target==crewSignal()?0.f:1.20f);
    return relay-sunward*localSpan()*.80f;
}
void updateCrewDrift(){
    const float span=localSpan();
    if(life.beat()==lp::Beat::Transfer){
        const auto moon=gravityBody()->GetPosition();
        shipPosition=moon+unit(moon)*std::max(orbitRadius(),span*1.60f)+
            courseAcross*(span*(float(life.workIndex())-1.f)*.90f)+Vector3{0,0,span*.35f};
    }else{
        const float wave=rescueClock*.52f;
        shipPosition=escortPoint(.61f+.085f*life.workIndex())+courseAcross*(span*(.78f*std::sin(wave)+
            (life.workIndex()%2?.75f:-.75f)))+Vector3{0,0,span*(.72f+.19f*std::cos(wave))};
    }
}
Vector3 targetPosition(LifeTarget target){
    const float span=localSpan();
    switch(target){
    case LifeTarget::Beacon:return position+unit(shipPosition-position)*std::max(0.f,length(shipPosition-position)-span*.95f);
    case LifeTarget::Cover:return coverPoint();
    case LifeTarget::Shelter:return escortPoint((int(life.passage())+1)*.20f)+courseAcross*(span*.55f)+Vector3{0,0,span*.35f};
    case LifeTarget::Direct:return escortPoint((int(life.passage())+1)*.20f)-courseAcross*(span*.38f)+Vector3{0,0,span*.18f};
    case LifeTarget::Local:return destination->GetPosition()+unit((arriving==LifeTarget::Local?lifeFrom:position)-destination->GetPosition())*
        (std::max(radius(body.get())+radius(destination.get()),span)+span*.65f);
    case LifeTarget::SignalA:case LifeTarget::SignalB:return crewWaypoint(target);
    case LifeTarget::LaneLeft:case LifeTarget::LaneRight:return expeditionMarker(target==LifeTarget::LaneRight);
    default:return position;
    }
}
bool needsCover(){
    return life.beat()==lp::Beat::Escort && life.organ()==lp::Organ::Membrane &&
        arriving!=LifeTarget::Shelter && arriving!=LifeTarget::Direct &&
        length(position-coverPoint())>localSpan()*.23f;
}
void setEscortEnd(){
    const auto moon=gravityBody()->GetPosition();
    escortEnd=moon+unit(moon)*std::max(orbitRadius(),localSpan()*1.75f)+Vector3{0,0,localSpan()};
}
std::filesystem::path livingCheckpoint(const char* suffix="-427.sav"){
    return livingSaveDirectory/("native-living-"+std::to_string(star->mpStarRecord->mKey.internalValue)+
        suffix);
}
void saveLiving(){
    if(livingSaveDirectory.empty() || !star || !star->mpStarRecord)return;
    const auto file=livingCheckpoint();
    auto pending=file;pending+=L".tmp";
    std::ofstream out(pending,std::ios::trunc);
    const auto p=position-origin,start=escortStart-origin;
    out<<std::setprecision(9)<<"LIVING427 "<<int(life.beat())<<' '<<int(life.organ())<<' '
       <<unsigned(life.passage())<<' '<<life.targetStar()<<' '<<lifeAppearance.palette<<' '
       <<p.x<<' '<<p.y<<' '<<p.z<<' '<<start.x<<' '<<start.y<<' '<<start.z<<' '<<life.workIndex()
       <<' '<<extendedStory<<' '<<campaign.completed()<<' '<<campaign.evolved()<<'\n';
    out.close();
    if(!out || !MoveFileExW(pending.c_str(),file.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
        logLaunch("living-checkpoint-failed");
}
struct LivingCheckpoint {
    lp::Stage stage;
    expedition::Campaign route;
    int palette=0;
    Vector3 offset{},start{};
    SavedStory kind=SavedStory::None;
};
LivingCheckpoint readLiving(){
    LivingCheckpoint saved;
    if(livingSaveDirectory.empty() || !star || !star->mpStarRecord)return saved;
    std::ifstream in(livingCheckpoint());
    std::string version;
    int beat,organ;
    unsigned passage,choice,work,leg;
    bool extended,evolved;
    auto& p=saved.offset;
    auto& start=saved.start;
    if(!(in>>version>>beat>>organ>>passage>>choice>>saved.palette>>p.x>>p.y>>p.z>>
         start.x>>start.y>>start.z>>work>>extended>>leg>>evolved) ||
       version!="LIVING427" || !extended || work!=0 ||
       saved.palette<0 || saved.palette>2 || !std::isfinite(length(p)) ||
       !std::isfinite(length(start)) || length(p)>systemGap*4.f || length(start)>systemGap*4.f ||
       !saved.route.restore(leg,evolved) ||
       !saved.stage.resume(lp::Beat(beat),lp::Organ(organ),passage,choice))return {};
    switch(saved.stage.beat()){
    case lp::Beat::Beacon:case lp::Beat::Escort:
        if(leg==0)saved.kind=SavedStory::InProgress;
        break;
    case lp::Beat::Intercept:
        if(leg<expedition::totalLegs)saved.kind=SavedStory::InProgress;
        break;
    case lp::Beat::Independence:
        if(leg==expedition::totalLegs)saved.kind=SavedStory::InProgress;
        break;
    case lp::Beat::Farewell:case lp::Beat::NewStar:case lp::Beat::Settled:
        if(leg==expedition::totalLegs)saved.kind=SavedStory::Finished;
        break;
    default:break;
    }
    return saved;
}
void loadLiving(const LivingCheckpoint& saved){
    life=saved.stage;campaign=saved.route;
    lifeAppearance.palette=saved.palette;
    escortStart=origin+saved.start;
    position=escortCheckpoint=origin+saved.offset;
    setEscortEnd();
    shipPosition=position+unit(position)*localSpan()*.94f+courseAcross*(localSpan()*.25f);
    if(life.working())updateCrewDrift();
    moveBody(position);
    logLaunch("living-checkpoint-restored");
}
void beginLiving(const LivingCheckpoint& saved){
    life={};lifeAppearance={};
    campaign={};extendedStory=true;campaignPrompted=false;
    planetAwake=true;
    arriving=picked=LifeTarget::None;
    pickPending=false;
    organEditorOpen=false;editorChoice=0;
    lifeHint=L"";
    hintUntil=0;
    lessonFlash=0.f;
    retreatTime=0.f;
    rescueClock=0.f;
    crewLocked=false;
    postSurveyed=false;postShield=0.f;
    phase=Phase::Journey;
    shipPosition=position+courseAlong*(localSpan()*2.8f)+courseAcross*(localSpan()*.30f);
    escortCheckpoint=position;
    faceAngle=std::atan2(-std::sin(yaw-1.05f),-std::cos(yaw-1.05f));
    pitch=.25f;
    zoom=.82f;
    if(saved.kind==SavedStory::None){
        life.beginEvolution();
        organEditorOpen=true;
        logLaunch("living-first-editor");
    }else loadLiving(saved);
    logLaunch("living-awake");
}
void briefHint(const wchar_t* text){
    lifeHint=text;
    hintUntil=GetTickCount64()+3800;
}
void beginLeg(LifeTarget target,float seconds){
    lifeFrom=position;lifeTo=targetPosition(target);
    lifeLeg=0.f;lifeLegLength=seconds;
    arriving=target;
    following=true;
    moveBody(position);
}
bool isCrewWaypoint(LifeTarget target){
    return target==LifeTarget::SignalA || target==LifeTarget::SignalB;
}
void updateExpedition(const bool* pressed,float dt,LifeTarget selection){
    const bool eyes=life.organ()==lp::Organ::Eyes;
    const int lane=pressed['1'] || selection==LifeTarget::LaneLeft?0:
        pressed['2'] || selection==LifeTarget::LaneRight?1:-1;
    if(campaign.needsEvolution()){
        if(!organEditorOpen){
            if(pressed[VK_RETURN] || selection==LifeTarget::Beacon){
                organEditorOpen=true;
                previousPalette=lifeAppearance.palette;
            }
        }else if(pressed['E'])lifeAppearance.palette=(lifeAppearance.palette+1)%3;
        else if(pressed[VK_RETURN] && campaign.evolve()){
            organEditorOpen=false;
            lessonFlash=2.f;
            saveLiving();
            logLaunch("living-expedition-evolved");
        }
        return;
    }
    if(!campaign.flying()){
        if((lane>=0 || pressed[VK_RETURN]) && campaign.start(lane>=0?unsigned(lane):0u)){
            lifeFrom=position;
            convoyFrom=shipPosition;
            laneBlend=lane==1?1.f:0.f;
            following=true;
            campaignPrompted=false;
            logLaunch("living-expedition-leg");
        }
        return;
    }
    if(campaign.ready()){
        const auto command=campaign.requiredAction(eyes);
        if(!campaignPrompted){
            campaignPrompted=true;
            if(command==expedition::Action::Bank)
                logLaunch(campaign.safeLane(eyes)?"living-expedition-right":"living-expedition-left");
            else logLaunch(command==expedition::Action::Organ?"living-expedition-organ":"living-expedition-release");
        }
        const bool acted=(lane>=0 && campaign.act(expedition::Action::Bank,unsigned(lane),eyes)) ||
            (pressed['F'] && campaign.act(expedition::Action::Organ,0,eyes)) ||
            (pressed[VK_SPACE] && campaign.act(expedition::Action::Release,0,eyes));
        if(acted){
            if(command==expedition::Action::Organ)lessonFlash=2.4f;
            if(command==expedition::Action::Release)lessonFlash=.75f;
            logLaunch("living-expedition-maneuver");
        }else if(lane>=0 && command==expedition::Action::Bank && unsigned(lane)!=campaign.safeLane(eyes))
            briefHint(L"Этот коридор перекрыт. Смени курс на светлую метку.");
    }
    const auto laneRequested=float(campaign.lane());
    laneBlend+=std::clamp(laneRequested-laneBlend,-dt*.9f,dt*.9f);
    const auto left=expeditionWaypoint(0),right=expeditionWaypoint(1);
    const auto target=left+(right-left)*laneBlend;
    const auto result=campaign.tick(dt);
    const float progress=result==expedition::Result::Flying?campaign.progress():1.f;
    if(following){
        const auto ahead=target-position;
        if(std::hypot(ahead.x,ahead.y)>.01f)yaw=std::atan2(ahead.y,ahead.x);
        const float face=std::atan2(-std::sin(yaw-1.05f),-std::cos(yaw-1.05f));
        faceAngle+=std::clamp(std::remainder(face-faceAngle,6.2831853f),-dt*.7f,dt*.7f);
    }
    float advance=progress*progress*(3.f-2.f*progress);
    if(!campaign.prepared() && progress>.85f)advance*=std::max(0.f,(1.f-progress)/.15f);
    position=lifeFrom+(target-lifeFrom)*advance;
    moveBody(position);
    const float tow=std::max(0.f,advance-.14f*std::sin(advance*3.14159f));
    const auto shipEnd=target+unit(target)*localSpan()*.94f+courseAcross*(localSpan()*.25f);
    shipPosition=convoyFrom+(shipEnd-convoyFrom)*tow;
    switch(result){
    case expedition::Result::Retry:
        briefHint(L"Экипаж вернулся к предыдущей точке. Повтори манёвр, когда метка вспыхнет.");
        logLaunch("living-expedition-retry");
        return;
    case expedition::Result::Complete:
        life.finishExpedition();
        logLaunch("living-expedition-completed");
        break;
    case expedition::Result::Arrival:break;
    default:return;
    }
    escortCheckpoint=position;
    logLaunch("living-expedition-arrival");
    saveLiving();
}
bool switchSpaceView(SpaceContext current){
    if(ModAPI::GetGameType()!=ModAPI::GameType::March2017)return false;
    constexpr uintptr_t imageBase=0x400000;
    constexpr uintptr_t leaveSolar=0x1003860,openGalaxy=0x1003330,leaveGalaxy=0x10034c0,openSolar=0x10038f0;
    const unsigned char leaveSolarEntry[]={0x56,0x8b,0xf1,0xe8,0x28,0xa5,0x67,0xff};
    const unsigned char openGalaxyEntry[]={0x53,0x8b,0xd9,0x8b,0x4b,0x40,0x56,0x57};
    const unsigned char leaveGalaxyEntry[]={0x56,0x8b,0xf1,0xe8};
    const unsigned char openSolarEntry[]={0x83,0xec,0x0c,0x56,0xe8,0xe7,0xd7,0x01};
    const auto relocate=[&](uintptr_t address){return baseAddress+address-imageBase;};
    const auto matches=[&](uintptr_t address,const auto& entry){
        return std::memcmp(reinterpret_cast<const void*>(relocate(address)),entry,sizeof(entry))==0;
    };
    if(!matches(leaveSolar,leaveSolarEntry) || !matches(openGalaxy,openGalaxyEntry) ||
       !matches(leaveGalaxy,leaveGalaxyEntry) ||
       !matches(openSolar,openSolarEntry))return false;
    auto* sim=Simulator::cSimulatorSpaceGame::Get();
    auto* active=Simulator::GetActiveStar();
    if(!sim || !active)return false;
    if(current==SpaceContext::SolarSystem){
        CALL(relocate(leaveSolar),void,Args(Simulator::cSimulatorSpaceGame*,cStar*),Args(sim,active));
        VOID_THISCALL(relocate(openGalaxy),sim);
    }else if(current==SpaceContext::Galaxy){
        VOID_THISCALL(relocate(leaveGalaxy),sim);
        VOID_THISCALL(relocate(openSolar),sim);
    }
    else return false;
    return true;
}
void restoreJumpPause(){
    if(!jumpModalLeases)return;
    if(auto* time=Simulator::cGameTimeManager::Get()){
        for(int i=0;i<jumpModalLeases;++i)time->Pause(Simulator::TimeManagerPause::ModalDialog);
    }
    jumpModalLeases=0;
}
void startCrossing(unsigned selected){
    if(!chart[selected] || !life.depart(selected))return;
    jumpTarget=chart[selected];
    jumpSource=star->mpStarRecord;
    nextStar=chartName(jumpTarget);
    jumpStarted=GetTickCount64();
    nextJumpAction=jumpStarted;
    jumpSent=jumpRecovering=false;
    jumpOpenedGalaxy=jumpOpenedSystem=false;
    moveBody(origin);
    auto* manager=GameModeManager.GetCameraManager();
    if(manager && manager->GetActiveCameraID()==cameraId)manager->SetActiveCameraByID(previousCamera);
    restoreStockUI();
    logLaunch("living-star-departure");
}
bool updateCrossing(bool cancel){
    if(!jumpStarted)return false;
    const auto now=GetTickCount64();
    if(!Simulator::IsSpaceGame()){
        restoreJumpPause();
        jumpStarted=0;jumpTarget=nullptr;jumpSource=nullptr;life.transferFailed();
        return false;
    }
    const auto context=Simulator::GetCurrentContext();
    const auto record=Simulator::GetActiveStarRecord();
    if(cancel && !jumpRecovering){
        jumpTarget=jumpSource;
        jumpRecovering=true;
        jumpSent=false;
        jumpOpenedGalaxy=false;
        jumpOpenedSystem=false;
        jumpStarted=now;
        nextJumpAction=now;
    }
    if(inSolarSystem() && ((jumpSent && record==jumpTarget.get()) || (jumpRecovering && record==jumpSource.get()))){
        if(enter(true)){
            restoreJumpPause();
            if(jumpRecovering){
                life.transferFailed();
                plotNearbyStars();
                briefHint(L"Переход сорвался. Выбери звезду ещё раз.");
                logLaunch("living-star-returned");
            }else{
                life.transferArrived();
                postSurveyed=false;postShield=0.f;
                escortStart=position;
                saveLiving();
                logLaunch("living-star-arrived");
            }
            phase=Phase::Journey;
            faceAngle=std::atan2(-std::sin(yaw-1.05f),-std::cos(yaw-1.05f));
            jumpStarted=0;jumpTarget=nullptr;jumpSource=nullptr;
            escortCheckpoint=position;
            return true;
        }
        if(!jumpStarted)return true;
    }
    if(now-jumpStarted>=18000){
        if(inSolarSystem() && record==jumpSource.get()){
            jumpRecovering=true;
            jumpStarted=now;
        }else if(!jumpRecovering){
            jumpTarget=jumpSource;
            jumpRecovering=true;jumpSent=false;jumpOpenedGalaxy=false;jumpOpenedSystem=false;jumpStarted=now;
        }else{
            jumpStarted=0;jumpTarget=nullptr;jumpSource=nullptr;
            exit();
            logLaunch("living-star-aborted");
        }
    }else if(now>=nextJumpAction){
        nextJumpAction=now+950;
        if(context==SpaceContext::Galaxy && jumpTarget && !jumpSent){
            // A stock Space modal is hidden while this stage owns the view.
            // Its pause lease otherwise causes native interstellar travel to discard the request.
            if(auto* time=Simulator::cGameTimeManager::Get()){
                const auto modal=Simulator::TimeManagerPause::ModalDialog;
                const int leases=time->GetPauseCount(modal);
                for(int i=0;i<leases;++i)time->Resume(modal);
                jumpModalLeases+=std::max(0,leases);
                if(leases>0)logLaunch("living-star-native-modal-resumed");
            }
            jumpSent=true;
            logLaunch("living-star-native-teleport");
            Simulator::SpaceTeleportTo(jumpTarget.get());
        }else if(context==SpaceContext::SolarSystem && !jumpOpenedGalaxy){
            // The stock wheel may clamp to system overview in a fresh prologue
            // slot. Use the same teardown and setup routines as the stock view.
            jumpOpenedGalaxy=switchSpaceView(context);
            if(jumpOpenedGalaxy)logLaunch("living-star-galaxy");
            else zoomSurfaceOut();
        }else if(context==SpaceContext::Planet && !jumpSent)zoomSurfaceOut();
        else if(context==SpaceContext::Galaxy && jumpSent && !jumpOpenedSystem && record==jumpTarget.get()){
            const auto* ufo=Simulator::GetPlayerUFO();
            if(ufo && ufo->mbAtDestination){
                jumpOpenedSystem=switchSpaceView(context);
                if(jumpOpenedSystem)logLaunch("living-star-native-system");
            }
        }
    }
    return true;
}

void updateLiving(const bool* held,const bool* pressed,float dt,const game_window::PointerInput& pointer){
    const auto beat=life.beat();
    if(pointer.deltaX || pointer.deltaY){
        following=false;
        yaw-=pointer.deltaX*.006f;
        pitch=std::clamp(pitch+pointer.deltaY*.005f,-1.15f,1.35f);
    }
    if(pointer.wheel)zoom=std::clamp(zoom*std::pow(.83f,pointer.wheel),.65f,3.f);
    if(pressed['R']){following=true;pitch=.25f;}
    if(pointer.released && std::hypot(pointer.release.x-pointer.click.x,pointer.release.y-pointer.click.y)<9.f){
        pickPoint=pointer.release;pickPending=true;
    }
    const auto selection=picked;
    picked=LifeTarget::None;
    if(beat==lp::Beat::FirstOrgan || beat==lp::Beat::Evolve){
        const bool first=beat==lp::Beat::FirstOrgan;
        pickPending=false;
        if(!organEditorOpen && (pressed[VK_RETURN] || selection==LifeTarget::Beacon)){
            organEditorOpen=true;editorChoice=0;previousPalette=lifeAppearance.palette;return;
        }
        if(!organEditorOpen)return;
        if(pressed['E'])lifeAppearance.palette=(lifeAppearance.palette+1)%3;
        Orbit layout;layout.width=float(pointer.clientWidth);layout.height=float(pointer.clientHeight);
        const int mouse=pointer.released && std::hypot(pointer.release.x-pointer.click.x,
            pointer.release.y-pointer.click.y)<9.f?
            season_view::solarOrganHit(layout,{pointer.release.x,pointer.release.y}):0;
        const int choice=pressed['1']?1:pressed['2']?2:mouse>0?mouse:0;
        if(choice)editorChoice=choice;
        if(editorChoice && (pressed[VK_RETURN] || mouse<0) &&
           life.grow(editorChoice==1?lp::Organ::Eyes:lp::Organ::Membrane)){
            organEditorOpen=false;
            escortStart=escortCheckpoint=position;
            setEscortEnd();
            if(first){following=true;pitch=.25f;zoom=.82f;}
            lessonFlash=1.f;
            saveLiving();
            logLaunch(editorChoice==1?"living-organ-eyes":"living-organ-membrane");
        }
        return;
    }
    if(beat==lp::Beat::Adapt){
        pickPending=false;
        if(!organEditorOpen){
            if(pressed[VK_RETURN] || selection==LifeTarget::Beacon){
                organEditorOpen=true;
                previousPalette=lifeAppearance.palette;
            }
            return;
        }
        if(pressed['E'])lifeAppearance.palette=(lifeAppearance.palette+1)%3;
        Orbit layout;
        layout.width=float(pointer.clientWidth);layout.height=float(pointer.clientHeight);
        const bool confirmed=pointer.released && season_view::solarRefineHit(layout,{pointer.release.x,pointer.release.y});
        if((pressed[VK_RETURN] || confirmed) && life.upgrade()){
            organEditorOpen=false;
            lessonFlash=2.f;
            updateCrewDrift();
            saveLiving();
            logLaunch("living-organ-refined");
        }
        return;
    }
    if(beat==lp::Beat::Independence && (pressed['F'] || pressed[VK_RETURN] || selection==LifeTarget::Beacon)){
        if(life.finishRescue()){
            shotStarted=GetTickCount64();
            lessonFlash=3.2f;
            saveLiving();
            logLaunch("living-captain-rescued");
        }
        return;
    }
    if(beat==lp::Beat::Farewell || beat==lp::Beat::Settled || beat==lp::Beat::NewStar){
        if(pressed[VK_TAB] || (beat!=lp::Beat::NewStar && pressed[VK_RETURN])){
            life.openChart();plotNearbyStars();return;
        }
    }
    if(beat==lp::Beat::Chart){
        Orbit layout;
        layout.width=float(pointer.clientWidth);layout.height=float(pointer.clientHeight);
        const int mouse=pointer.released && std::hypot(pointer.release.x-pointer.click.x,pointer.release.y-pointer.click.y)<9.f?
            season_view::solarStarRouteHit(layout,{pointer.release.x,pointer.release.y}):0;
        pickPending=false;
        if(pressed['1'] || mouse==1)startCrossing(0);
        else if(pressed['2'] || mouse==2)startCrossing(1);
        else if(pressed[VK_RETURN] || pressed[VK_TAB])life.cancelChart();
        return;
    }
    if(beat==lp::Beat::Reply && (pressed['F'] || pressed[VK_RETURN])){
        lessonFlash=1.8f;life.reply();organEditorOpen=true;editorChoice=0;previousPalette=lifeAppearance.palette;
        if(life.beat()==lp::Beat::Escort){
            organEditorOpen=false;
            escortStart=escortCheckpoint=position;
            setEscortEnd();
            saveLiving();
        }
        logLaunch("living-contact");
        return;
    }
    lessonFlash=std::max(0.f,lessonFlash-dt);
    retreatTime=std::max(0.f,retreatTime-dt);
    if(onExpedition()){
        updateExpedition(pressed,dt,selection);
        return;
    }
    life.tick(dt);
    if(life.working()){
        rescueClock+=dt;
        updateCrewDrift();
        if(pressed['F'] && life.revealSignal())lessonFlash=1.6f;
        const auto target=pressed['1']?LifeTarget::SignalA:pressed['2']?LifeTarget::SignalB:selection;
        if(isCrewWaypoint(target) && life.signalVisible() && target!=arriving){
            crewLocked=false;
            beginLeg(target,beat==lp::Beat::Intercept?6.5f:5.5f);
        }
        if(crewLocked){
            position=crewWaypoint(crewSignal());
            moveBody(position);
        }else if(pressed['F'] && life.signalVisible() && arriving==LifeTarget::None &&
                 life.organ()==lp::Organ::Membrane){
            briefHint(L"Зайди на освещённую метку между звездой и кораблём.");
        }
        const auto work=life.track(crewLocked,held['F'],dt);
        if(work!=lp::Work::Waiting){
            crewLocked=false;
            lessonFlash=1.8f;
            escortCheckpoint=position;
            if(life.working())updateCrewDrift();
            saveLiving();
            logLaunch(work==lp::Work::Linked?"living-crew-link":
                beat==lp::Beat::Intercept?"living-crew-recovered":"living-captain-transferred");
            return;
        }
    }
    if(beat==lp::Beat::Beacon && (selection==LifeTarget::Beacon || pressed[VK_RETURN] || pressed[VK_SPACE]))
        beginLeg(LifeTarget::Beacon,5.f);
    const bool postVisible=life.organ()==lp::Organ::Membrane || postSurveyed;
    if((beat==lp::Beat::Settled || beat==lp::Beat::Farewell || (beat==lp::Beat::NewStar && postVisible)) &&
       (selection==LifeTarget::Local || (beat==lp::Beat::NewStar && pressed[VK_RETURN])))
        beginLeg(LifeTarget::Local,7.f);
    if(beat==lp::Beat::NewStar){
        const bool inRange=arriving==LifeTarget::None && length(position-targetPosition(LifeTarget::Local))<localSpan()*.45f;
        const bool eyes=life.organ()==lp::Organ::Eyes;
        if(eyes && pressed['F'] && !postSurveyed){
            postSurveyed=true;lessonFlash=1.6f;
            briefHint(L"Сигнал виден. Щёлкни по метке и подлети к нему.");
        }else if(pressed['F'] && !inRange)briefHint(L"Сначала подлети к отмеченной цели.");
        postShield=!eyes && held['F'] && inRange?postShield+dt:0.f;
        if(inRange && (eyes?postSurveyed && pressed['F']:postShield>=2.4f) && life.settle()){
            lessonFlash=2.4f;
            postShield=0.f;
            saveLiving();
            logLaunch("living-new-star-task");
        }
    }
    if(beat==lp::Beat::Escort){
        if(pressed['F']){
            if(life.ability(!needsCover()))lessonFlash=1.15f;
            else if(needsCover())briefHint(L"Сначала встань между звездой и кораблём. Щёлкни по маркеру.");
        }
        if(arriving==LifeTarget::None && (selection==LifeTarget::Cover || (needsCover() && pressed[VK_RETURN])))
            beginLeg(LifeTarget::Cover,4.f);
        const bool safe=selection==LifeTarget::Shelter || (pressed['1'] && !needsCover());
        const bool direct=selection==LifeTarget::Direct || (pressed['2'] && !needsCover());
        if((arriving==LifeTarget::Shelter && direct) || (arriving==LifeTarget::Direct && safe)){
            const auto route=safe?lp::Route::Shelter:lp::Route::Direct;
            const float seconds=std::clamp(lifeLegLength-lifeLeg+1.5f,2.5f,life.flightTime(route));
            if(life.divert(route,seconds))beginLeg(safe?LifeTarget::Shelter:LifeTarget::Direct,seconds);
            else briefHint(L"Этот проход закрыт. Корабль держится текущего маршрута.");
        }
        if(arriving==LifeTarget::None && retreatTime==0.f && (safe || direct)){
            const auto route=safe?lp::Route::Shelter:lp::Route::Direct;
            if(life.start(route))beginLeg(safe?LifeTarget::Shelter:LifeTarget::Direct,life.flightTime(route));
            else switch(life.order(route)){
            case lp::Order::ScanFirst:briefHint(L"Корабль ждёт в укрытии. Нажми F, чтобы увидеть волну.");break;
            case lp::Order::WaitForOpening:retreatTime=1.35f;briefHint(L"Вспышка перекрыла путь. Корабль возвращается в укрытие.");break;
            case lp::Order::ShieldFirst:briefHint(L"Корабль ждёт в укрытии. Разверни мембрану на F.");break;
            case lp::Order::ShieldTooShort:retreatTime=1.35f;briefHint(L"Щит истощился. Корабль возвращается в укрытие.");break;
            default:break;
            }
        }
    }
    if(arriving==LifeTarget::None)return;
    if(arriving==LifeTarget::Local || isCrewWaypoint(arriving))lifeTo=targetPosition(arriving);
    if(following){
        aim();
        const float angle=std::atan2(-std::sin(yaw-1.05f),-std::cos(yaw-1.05f));
        const float turn=std::remainder(angle-faceAngle,6.2831853f);
        faceAngle+=std::clamp(turn,-dt*.7f,dt*.7f);
    }
    lifeLeg=std::min(lifeLegLength,lifeLeg+dt);
    const float t=lifeLeg/lifeLegLength;
    position=lifeFrom+(lifeTo-lifeFrom)*(t*t*(3.f-2.f*t));
    moveBody(position);
    if(beat==lp::Beat::Escort && arriving!=LifeTarget::Cover)
        shipPosition=position+unit(position)*localSpan()*.94f+courseAcross*(localSpan()*.25f);
    if(t<1.f)return;
    if(arriving==LifeTarget::Beacon){
        life.arrivedAtBeacon();
        logLaunch("living-beacon-reached");
    }else if(arriving==LifeTarget::Shelter || arriving==LifeTarget::Direct){
        escortCheckpoint=position;
        if(!life.complete(true)){
            arriving=LifeTarget::None;
            return;
        }
        if(life.working()){
            rescueClock=0.f;
            if(onExpedition())logLaunch("living-expedition-open");
            else{
                updateCrewDrift();
                logLaunch("living-crew-distress");
            }
        }
        saveLiving();
        logLaunch("living-wave-cleared");
    }else if(isCrewWaypoint(arriving)){
        crewLocked=arriving==crewSignal();
        if(!crewLocked)briefHint(life.organ()==lp::Organ::Eyes?
            L"Это отражение сигнала. Ищи пульсирующую метку.":L"Здесь корабль снаружи щита. Зайди со стороны звезды.");
        logLaunch(crewLocked?"living-crew-aligned":"living-crew-wrong-side");
    }
    arriving=LifeTarget::None;
}

LaunchView currentLaunchView(uint32_t mode,bool galleryReady){
    if(mode==kGGEMode){
        if(native_menu::brandSolarLoadingTitle() || native_menu::solarOpeningCinematic())return LaunchView::Loading;
        if(native_menu::solarSetupVisible())return LaunchView::Chooser;
        if(native_menu::stageWheelOpen())return LaunchView::Wheel;
        return galleryReady?LaunchView::Gallery:LaunchView::Chooser;
    }
    if(Simulator::IsSpaceGame()){
        switch(Simulator::GetCurrentContext()){
        case SpaceContext::Planet:return spaceLaunchView(LaunchView::Surface,
            native_menu::solarOpeningCinematic(),openingFilmDone);
        case SpaceContext::SolarSystem:return LaunchView::System;
        default:return LaunchView::Loading;
        }
    }
    return Simulator::IsStageGameMode()?LaunchView::OtherStage:LaunchView::Loading;
}
}

// Spore grants these tools at the end of the first Galactic Core encounter.
static bool hasCoreReward(){
    auto* inventory=SimulatorSpaceGame.mpPlayerInventory.get();
    if(!inventory)return false;
    for(size_t i=0;i<inventory->GetItemCount();++i){
        auto* item=inventory->GetItem(i);
        if(item && item->GetType()==Simulator::cSpaceToolData::TYPE &&
           static_cast<Simulator::cSpaceToolData*>(item)->mMeaningOfLifeRewardCount>0)return true;
    }
    return false;
}

void init(const std::filesystem::path& directory){
    setSurfaceCameraGuard(true);
    if(auto* manager=GameModeManager.GetCameraManager())
        manager->PutCamera(cameraId,new FollowCamera(),u"LivingPlanetSolarFollow");
    if(!directory.empty())launchTracePath=directory/L"native-solar-launch.tsv";
    livingSaveDirectory=directory;
}
void removeSurfaceCameraGuard(){transition_frame::stop();setSurfaceCameraGuard(false);}

static transition_frame::ApproachClock approachClock;
void armStageLaunch(){
    campaignShipKey=ResourceKey{};
    handoff.cancel();
    transition_frame::start(Graphics::RenderUtils::GetDevice(),launchTracePath);
    opening.begin();
    dialogue=SteveDialogue{};
    universeOrbitSince=0;
    randomizedPage=0;
    setupAdvances=0;
    tutorialAdvances=0;
    coreStarted=loadStarted=GetTickCount64();
    surfaceSince=galaxyLoadingSince=0;
    launchedStock=galaxyLoadFailed=false;
    dispatchStatus=native_menu::WheelStatus::Ready;
    abortRequested=openingFilmDone=tutorialSkipRequested=false;
    contactState=Contact::Waiting;
    lastLaunchView=LaunchView::Wheel;
    game_window::setStageActive(true);
    logLaunch("wheel-start");
#ifdef SPORE_ENTRY_PROBE
    inspectEntry("wheel",true);
#endif
}

// Keep the selected star and wheel intact until Steve's invitation is accepted.
// Starting setup earlier lets the stock loading screen take over the dialogue.
// Spore builds setup pages asynchronously. After a click allow extra time
// for the page to disappear before looking for another button.
constexpr ULONGLONG firstSetupPollMs = 250;
constexpr ULONGLONG setupPollMs = 280;
constexpr ULONGLONG afterSetupClickMs = 650;
// Bound automatic input if the stock sequence changes or a page stalls.
constexpr unsigned maxSetupActions = 16;
constexpr unsigned maxTutorialDismissals = 4;
// A wheel that never closes suggests failed dispatch. Once setup advances,
// allow slower machines to finish creating the world.
constexpr ULONGLONG wheelDispatchTimeoutMs = 8000;

static void launchAcceptedWheel(ULONGLONG now){
    loadStarted=now;
    nextSetupAction = now + firstSetupPollMs;
#ifdef SPORE_ENTRY_PROBE
    inspectEntry("accept",true);
#endif
    dispatchStatus=native_menu::launchSpaceOnSelectedStar();
    launchedStock=dispatchStatus==native_menu::WheelStatus::Starting;
    if(!launchedStock){
        handoff.cancel();
        transition_frame::end();
        opening.fail();
        logLaunch(dispatchStatus==native_menu::WheelStatus::Locked?"wheel-space-locked":"wheel-dispatch-unavailable");
    }else logLaunch("native-boot-requested");
}
void syncOpeningUI(bool overlayAvailable){
    if(phase!=Phase::Idle || opening.beat()==OpeningBeat::Idle)return;
    if(!overlayAvailable && opening.beat()==OpeningBeat::Core){
        dialogue.visible=false;
        dialogue.captured=-1;
        transition_frame::end();
    }
    // Space may register a fresh UI layer during setup. Keep its windows alive
    // for the handoff, but hide the layer only while our replacement owns a slot.
    if(opening.coversStockUI(overlayAvailable))hideStockUI();
    else restoreStockUI();
}
bool stageLaunchPending(){return opening.beat()!=OpeningBeat::Idle;}
void cancelStageLaunch(){
    if(opening.beat()==OpeningBeat::Idle)return;
    abortRequested=false;
#ifdef SPORE_ENTRY_PROBE
    clickedStar.reset();
#endif
    logLaunch("wheel-cancelled");
    handoff.cancel();
    transition_frame::end();
    opening.clear();
    native_menu::setWheelStatus(native_menu::WheelStatus::Ready);
    releaseCaptainShip();
    restoreStockUI();
    game_window::setStageActive(false);
}

void exit(){
    restoreJumpPause();
    releaseCaptainShip();
    if(phase==Phase::Idle){
        cancelStageLaunch();
        return;
    }
    auto manager=GameModeManager.GetCameraManager();
    const bool sameSystem=inSolarSystem() && Simulator::GetActiveStar()==star.get();
    if(sameSystem && !orbitBound())moveBody(origin);
    if(lookingAtOpeningPlanet() || opening.beat()==OpeningBeat::Contact)opening.clear();
    phase=Phase::Idle;
    if(manager && manager->GetActiveCameraID()==cameraId)manager->SetActiveCameraByID(previousCamera);
    restoreStockUI();
    game_window::setStageActive(false);
    log("exit");
    fromStageWheel=false;
    planetAwake=false;
    pickPending=false;
    jumpStarted=0;
    jumpTarget=nullptr;jumpSource=nullptr;
    body=nullptr;
    destination=nullptr;
    orbitBody=nullptr;
    star=nullptr;
}

bool universeMap(){return switchSpaceView(SpaceContext::SolarSystem);}
bool universeLift(bool resumingSurface){
    if(Simulator::GetCurrentContext()!=SpaceContext::Planet)return false;
    if(ModAPI::GetGameType()==ModAPI::GameType::March2017 &&
       Simulator::GetActivePlanet() && Simulator::GetActivePlanetRecord() && Simulator::GetActiveStar()){
        // Use the full departure. Restoring a solar scene alone leaves the high-LOD planet attached.
        constexpr uintptr_t imageBase=0x400000,controllerGetter=0xfd9c50,returnToSystem=0xfdf8d0;
        auto* getter=reinterpret_cast<const unsigned char*>(baseAddress+controllerGetter-imageBase);
        auto* transition=reinterpret_cast<const unsigned char*>(baseAddress+returnToSystem-imageBase);
        constexpr unsigned char entry[]{0x83,0xec,0x40,0x56,0x57,0x8b,0xf1,0xe8,0x34,0xdb,0xb5,0xff};
        if(getter[0]==0xa1 && getter[5]==0xc3 && !std::memcmp(transition,entry,sizeof(entry))){
            auto* controller=reinterpret_cast<void*(__cdecl*)()>(getter)();
            auto* game=Simulator::cSimulatorSpaceGame::Get();
            const bool surfaceReady=!resumingSurface || (game && ensureSurfaceIndex(game->GetPlanetHighLOD()));
            if(controller && surfaceReady){
                reinterpret_cast<void(__thiscall*)(void*)>(transition)(controller);
                return true;
            }
        }
    }
    zoomSurfaceOut();
    return false;
}
bool universeLand(Simulator::cPlanet* planet){
    if(!planet || !planet->mpPlanetRecord || Simulator::GetCurrentContext()!=SpaceContext::SolarSystem ||
       ModAPI::GetGameType()!=ModAPI::GameType::March2017)return false;
    auto* star=Simulator::GetActiveStar();
    auto* record=Simulator::GetActiveStarRecord();
    if(!star || !record || !star->mpSolarSystem ||
       std::none_of(star->mpSolarSystem->mPlanets.begin(),star->mpSolarSystem->mPlanets.end(),
           [planet](const auto& member){return member.get()==planet;}))return false;
    constexpr uintptr_t imageBase=0x400000,stageController=0xfd9c50,openSurface=0xfdeab0,selectWorld=0x10218a0;
    const unsigned char surfaceEntry[]{0x55,0x8b,0xec,0x83,0xe4,0xf8,0x83,0xec,0x78,0x53,0x55,0x56};
    const unsigned char selectEntry[]{0x51,0x53,0x55,0x8b,0x6c,0x24,0x14,0x56,0x8b,0x74,0x24,0x14,0x57};
    const auto relocate=[&](uintptr_t address){return baseAddress+address-imageBase;};
    const auto matches=[&](uintptr_t address,const auto& entry){
        return std::memcmp(reinterpret_cast<const void*>(relocate(address)),entry,sizeof(entry))==0;
    };
    const auto* controllerCode=reinterpret_cast<const unsigned char*>(relocate(stageController));
    if(controllerCode[0]!=0xa1 || controllerCode[5]!=0xc3 || !matches(openSurface,surfaceEntry) ||
       !matches(selectWorld,selectEntry))return false;
    auto* controller=reinterpret_cast<void*(__cdecl*)()>(relocate(stageController))();
    if(!controller)return false;
    // Set the planet first and load its native surface without the ship's approach.
    const auto wanted=planet->mpPlanetRecord;
    reinterpret_cast<void(__cdecl*)(Simulator::cStarRecord*,Simulator::cPlanetRecord*)>(relocate(selectWorld))
        (record,wanted.get());
    if(Simulator::GetActivePlanetRecord()!=wanted.get())return false;
    reinterpret_cast<void(__thiscall*)(void*)>(relocate(openSurface))(controller);
    return true;
}
bool universeSystem(Simulator::cStarRecord* target){
    if(!target || Simulator::GetCurrentContext()!=SpaceContext::Galaxy ||
       ModAPI::GetGameType()!=ModAPI::GameType::March2017)return false;
    constexpr uintptr_t imageBase=0x400000,selectStar=0x10218a0;
    constexpr unsigned char entry[]={0x51,0x53,0x55,0x8b,0x6c,0x24,0x14,0x56,0x8b,0x74,0x24,0x14,0x57};
    const auto address=baseAddress+selectStar-imageBase;
    if(std::memcmp(reinterpret_cast<void*>(address),entry,sizeof(entry)))return false;
    auto* stars=Simulator::cStarManager::Get();
    if(!stars)return false;
    stars->RequirePlanetsForStar(target);
    if(target->GetPlanetRecords().empty())return false;
    if(Simulator::GetActiveStarRecord()!=target){
        reinterpret_cast<void(__cdecl*)(Simulator::cStarRecord*,Simulator::cPlanetRecord*)>(address)(target,nullptr);
        if(Simulator::GetActiveStarRecord()!=target)return false;
    }
    return switchSpaceView(SpaceContext::Galaxy);
}

static bool saveReturningCampaign=false;
static void returnToGalaxy(bool saveCampaign=false){
    saveReturningCampaign=saveCampaign;
    returnStarted=GetTickCount64();
    returnPoll=returnStarted+180;
    returnStep=native_menu::SolarReturnStep::None;
    game_window::cancelNativeSetup(); // Deliver Esc to Spore's own pause menu.
}

void universeQuit(bool saveCampaign){returnToGalaxy(saveCampaign);}
bool universeQuitPending(){return returnStarted!=0;}

#ifdef SPORE_CORE_PLAYTEST
#include "../tests/core_probe.inl"
#endif

void update(const bool* held,const bool* pressed,float dt,uint32_t mode,bool galleryReady,
            const std::filesystem::path& trace){
#ifdef SPORE_CORE_PLAYTEST
    observeCore(trace.parent_path(),mode);
#endif
    if(tracePath!=trace)tracePath=trace;
#ifdef SPORE_ENTRY_PROBE
    sampleMenuClick(mode);
#endif
    if(updateCrossing(pressed[VK_ESCAPE]))return;
    // A stuck movie, a missing setup page or a pending exit can all bypass
    // the normal launch timeout. Bound cancellation before any early return.
    if(abortRequested && releaseWheelControl(GetTickCount64()-abortSince,pressed[VK_ESCAPE])){
        returnStarted=0;
        logLaunch("wheel-return-control-to-spore");
        cancelStageLaunch();
        return;
    }
    if(returnStarted){
        const auto now=GetTickCount64();
        if(mode==kGGEMode){
            returnStarted=0;
            if(abortRequested)cancelStageLaunch();
            logLaunch("native-return-complete");
        }else if(now-returnStarted>=((returnStep==native_menu::SolarReturnStep::SavedCampaign ||
                   returnStep==native_menu::SolarReturnStep::SaveAcknowledged)?45000u:10000u)){
            if(abortRequested && returnStep==native_menu::SolarReturnStep::DiscardPrompt){
                // The confirmation was sent. Never toggle pause during the map load.
                returnStarted=now;
                logLaunch("wheel-waiting-for-gallery");
            }else{
                returnStarted=0;
                logLaunch(abortRequested?"wheel-return-retry":"native-return-left-to-player");
            }
        }else if(now>=returnPoll){
            returnPoll=now+250;
            const auto step=native_menu::advanceSolarReturn(returnStep,saveReturningCampaign);
            if(step!=returnStep){
                returnStep=step;
                logLaunch(step==native_menu::SolarReturnStep::OpeningMenu?"native-return-options":
                    step==native_menu::SolarReturnStep::Menu?"native-return-menu":
                    step==native_menu::SolarReturnStep::SavePrompt?"native-return-no-save":
                    step==native_menu::SolarReturnStep::SavedCampaign?"native-return-save-campaign":
                    step==native_menu::SolarReturnStep::SaveAcknowledged?"native-return-save-acknowledged":"native-return-confirmed");
            }
            traceSetup();
        }
        return;
    }
    // Keep the stock encounter in control until its cinematic ends or it returns
    // the ship to the map. Bind the pending invitation to this campaign.
    static std::optional<uint32_t> visitHome;
    static bool insideCore=false, awaitingOffer=false, sawFilm=false, metSteve=false, campaignOffer=false;
    const auto* home=mode==kGameSpace?Simulator::GetPlayerHomePlanet():nullptr;
    if(!home || visitHome!=home->mKey.internalValue){
        if(campaignOffer)cancelStageLaunch();
        insideCore=awaitingOffer=sawFilm=metSteve=campaignOffer=false;
        campaignShipKey=ResourceKey{};
        visitHome.reset();
        if(home)visitHome=home->mKey.internalValue;
    }
    if(home && phase==Phase::Idle && !stageLaunchPending() && !native_galaxy::stageActive()){
        const auto context=Simulator::GetCurrentContext();
        const auto* record=Simulator::GetActiveStarRecord();
        const bool atCore=context==SpaceContext::SolarSystem && record && record->mType==Simulator::StarType::GalacticCore;
        // Capture before the cinematic hides the UFO. Refresh on each visit
        // so changing ships between invitations also changes the portrait.
        if(context==SpaceContext::Galaxy && !awaitingOffer)rememberCampaignShip();
        if(atCore && !insideCore){
            rememberCampaignShip();
            awaitingOffer=true;
            sawFilm=false;
            metSteve=metSteve || hasCoreReward();
        }
        insideCore=atCore;
        if(awaitingOffer){
            const bool film=native_menu::solarOpeningCinematic();
            sawFilm|=film;
            if(!atCore && !sawFilm)awaitingOffer=false;
            if(awaitingOffer && !film && (sawFilm || metSteve) &&
               (context==SpaceContext::Galaxy || context==SpaceContext::SolarSystem)){
                metSteve=true;
                awaitingOffer=false;
                if(!campaignShipKey.instanceID)rememberCampaignShip();
                campaignOffer=true;
                transition_frame::start(Graphics::RenderUtils::GetDevice(),launchTracePath);
                opening.begin();
                dialogue=SteveDialogue{};
                contactState=Contact::Waiting;
                coreStarted=GetTickCount64();
                game_window::setStageActive(true);
                return;
            }
        }
    }
    if(phase==Phase::Idle){
        const auto beat=opening.beat();
        if(beat!=OpeningBeat::Idle){
            auto answer=SteveAnswer::Stay;
            if(!abortRequested && beat==OpeningBeat::Core){
                const auto mouse=game_window::takePointerInput();
                const bool pageReady=dialogue.visible && transition_frame::pageShown();
                Orbit layout;
                layout.width=float(mouse.clientWidth);
                layout.height=float(mouse.clientHeight);
                auto hit=[&](game_window::Position p){
                    if(!mouse.inside || !pageReady)return -1;
                    const auto local=season_view::solarSteveLocal(layout,{p.x,p.y});
                    return steveHit(dialogue.view.choice,local.x,local.y);
                };
                // Down and up can arrive in the same update at different positions.
                if(mouse.clicked)dialogue.pointer(hit(mouse.click),true,true,false);
                const int action=dialogue.pointer(hit(mouse.released?mouse.release:mouse.position),
                                                  false,mouse.leftDown,mouse.released);
                if(!pressed[VK_ESCAPE] && pageReady){
                    const auto previous=dialogue.page;
                    answer=dialogue.input(action,pressed[VK_RETURN] || pressed[VK_SPACE],pressed['1'],pressed['2'],pressed['3']);
                    if(previous!=dialogue.page)transition_frame::end();
                }
            }
            if(campaignOffer){
                if(answer==SteveAnswer::Accept || answer==SteveAnswer::Refuse || pressed[VK_ESCAPE]){
                    campaignOffer=false;
                    cancelStageLaunch();
                    if(answer==SteveAnswer::Accept){
                        if(!native_galaxy::beginStage())logLaunch("core-campaign-entry-unavailable");
                    }
                }
                return;
            }
            const auto now=GetTickCount64();
            if(pressed[VK_ESCAPE] || answer==SteveAnswer::Refuse){
                if(!launchedStock){
                    cancelStageLaunch();
                    return;
                }
                if(!abortRequested)abortSince=now;
                abortRequested=true;
                logLaunch("opening-escape");
            }
            if(beat==OpeningBeat::Core){
                if(handoff.acceptWheel(opening,answer,now)){
                    logLaunch("prologue-return");
                    approachClock={};
                    transition_frame::beginApproach();
                    loadStarted=now;
                }
                return;
            }
            if(!abortRequested && beat!=OpeningBeat::Loading)return;
            // Allow one visible approach frame before the synchronous Space setup.
            if(!launchedStock && beat==OpeningBeat::Loading){
                if(transition_frame::canLaunch(transition_frame::primed(),now-loadStarted))
                    launchAcceptedWheel(now);
                return;
            }
            const auto view=currentLaunchView(mode,galleryReady);
            if(mode==kGGEMode && view==LaunchView::Loading){
                if(!galaxyLoadingSince)galaxyLoadingSince=now;
            }else galaxyLoadingSince=0;
            if(view==LaunchView::Surface){
                if(!surfaceSince)surfaceSince=now;
            }else surfaceSince=0;
            if(view!=lastLaunchView){
#ifdef SPORE_ENTRY_PROBE
                if(view==LaunchView::Surface || view==LaunchView::System || view==LaunchView::Chooser)
                    inspectEntry(view==LaunchView::Surface?"surface":view==LaunchView::System?"system":"setup",false);
#endif
                switch(view){
                case LaunchView::Gallery:logLaunch("engine-gallery");break;
                case LaunchView::Wheel:logLaunch("engine-wheel");break;
                case LaunchView::Chooser:logLaunch("engine-setup");break;
                case LaunchView::Loading:logLaunch("engine-loading");break;
                case LaunchView::Surface:logLaunch("engine-surface");break;
                case LaunchView::System:logLaunch("engine-system");break;
                case LaunchView::OtherStage:logLaunch("engine-other-stage");break;
                }
                lastLaunchView=view;
            }
            if(abortRequested && mode==kGGEMode && (galaxyLoadFailed || view!=LaunchView::Loading)){
                if(wheelExit(view,false,now-abortSince)==WheelExit::Complete || galaxyLoadFailed){
                    if(view==LaunchView::Chooser)logLaunch("wheel-cancel-restored-stock-ui");
                    cancelStageLaunch();
                }else if(launchedStock && native_menu::solarSetupVisible() && now>=nextSetupAction){
                    nextSetupAction = now + afterSetupClickMs;
                    if(!native_menu::closeSolarSetup())game_window::cancelNativeSetup();
                }
                return;
            }
            const auto timeout=galleryTimeout(mode==kGGEMode,view,now-galaxyLoadingSince,abortRequested);
            if(timeout==GalleryTimeout::RestoreControls){
                logLaunch("wheel-cancel-gallery-load-stalled");
                cancelStageLaunch();
                return;
            }
            if(timeout==GalleryTimeout::ShowError){
                handoff.cancel();
                transition_frame::end();
                opening.fail();
                galaxyLoadFailed=true;
                logLaunch("native-galaxy-load-stalled");
                return;
            }
            if(now>=nextSetupAction){
                nextSetupAction = now + setupPollMs;
                if(view==LaunchView::Loading)traceSetup();
                if(view==LaunchView::Chooser && setupAdvances < maxSetupActions){
                    traceSetup();
                    const auto step=native_menu::advanceSolarSetup(randomizedPage);
                    if(step!=native_menu::SetupAction::None){
                        ++setupAdvances;
                        nextSetupAction = now + afterSetupClickMs;
                        logLaunch(step==native_menu::SetupAction::Defaults?"native-defaults-requested":"native-setup-advanced");
                    }
                }else if(view==LaunchView::Loading && Simulator::IsSpaceGame() &&
                         Simulator::GetCurrentContext()==SpaceContext::Planet &&
                         native_menu::finishSolarOpeningCinematic()){
                    nextSetupAction = now + afterSetupClickMs;
                    openingFilmDone=true;
                    logLaunch("native-start-film-confirmed");
                    return;
                }else if(view==LaunchView::Surface && tutorialAdvances < maxTutorialDismissals){
                    traceSetup();
                    if(native_menu::dismissSolarTutorial(tutorialAdvances>0)){
                        ++tutorialAdvances;
                        nextSetupAction = now + afterSetupClickMs;
                        logLaunch("native-tutorial-dismissed");
                        return;
                    }
                }
            }
            constexpr ULONGLONG introFilmGrace=15000;
            const bool readySurface=view==LaunchView::Surface &&
                (openingFilmDone || now-surfaceSince>=introFilmGrace);
            // The opening film swallows the pause command. Keep advancing it
            // behind our scene until Spore can actually open the exit menu.
            if(abortRequested){
                if(!wheelReturnDelayed(now-abortSince) && wheelExit(view,readySurface)==WheelExit::Menu)
                    returnToGalaxy();
                return;
            }
            if(view==LaunchView::Surface){
                if(!readySurface)return;
                if(!tutorialSkipRequested){
                    tutorialSkipRequested=true;
                    if(skipFlightSchool())logLaunch("native-flight-school-skipped");
                }
            }
            if(view==LaunchView::System){
                if(!universeOrbitSince)universeOrbitSince=now;
            }else universeOrbitSince=0;
            const auto action=handoff.step(now,view,false);
            if(action==LaunchAction::ZoomOut)universeLift();
            else if(action==LaunchAction::Enter && universeOrbitSince && now-universeOrbitSince>=2300 &&
                    native_galaxy::beginStage()){
                handoff.cancel();
                transition_frame::end();
                opening.clear();
                restoreStockUI();
                releaseCaptainShip();
                logLaunch("galaxy-stage-entered");
            }else if(action==LaunchAction::Cancelled || now-loadStarted >= worldCreationTimeoutMs ||
                     (view==LaunchView::Wheel && now-loadStarted >= wheelDispatchTimeoutMs && !setupAdvances)){
                handoff.cancel();
                transition_frame::end();
                opening.fail();
                native_menu::setWheelStatus(native_menu::WheelStatus::Ready);
                logLaunch("wheel-boot-failed");
            }
        }
        return;
    }
    const auto manager=GameModeManager.GetCameraManager();
    if(!inSolarSystem() || Simulator::GetActiveStar()!=star.get() || !manager){
        exit();
        return;
    }
    if(opening.beat()==OpeningBeat::Contact){
        const auto now=GetTickCount64();
        if(contactState==Contact::Waiting)restoreStockUI();
        if(pollNativeContact(now))return;
        if(contactState==Contact::Waiting && now-shotStarted>=2000){
            contactState=Contact::Unavailable;
            logLaunch("native-contact-context-unavailable");
        }
        if(contactState!=Contact::Waiting)hideStockUI();
        if(contactState==Contact::Closed && manager->GetActiveCameraID()!=cameraId)
            manager->SetActiveCameraByID(cameraId);
        if(contactState==Contact::Closed || pressed[VK_RETURN] || pressed[VK_SPACE]){
            opening.advance();
            shotStarted=now;
        }
    }
    if(manager->GetActiveCameraID()!=cameraId){
        exit();
        return;
    }
    if(planetAwake && pressed[VK_ESCAPE]){
        if(organEditorOpen && life.beat()!=lp::Beat::FirstOrgan){
            organEditorOpen=false;lifeAppearance.palette=previousPalette;pickPending=false;
            return;
        }
        if(life.beat()==lp::Beat::Chart){life.cancelChart();return;}
    }
    if(pressed[VK_ESCAPE]){
        const bool backToGalaxy=fromStageWheel;
        exit();
        if(backToGalaxy)returnToGalaxy();
        return;
    }
    if(opening.beat()==OpeningBeat::Contact)return;
    if(lookingAtOpeningPlanet()){
        const bool awaken=opening.beat()==OpeningBeat::Awakening;
        if(awaken){
            if(pressed[VK_RETURN] || pressed[VK_SPACE] || (fromStageWheel && pressed['N'])){
                opening.advance();
                if(fromStageWheel)beginLiving({});
                logLaunch("opening-complete");
            }else if(fromStageWheel && pressed['C'] && savedStory!=SavedStory::None){
                const auto saved=readLiving();
                savedStory=saved.kind;
                if(savedStory!=SavedStory::None){
                    opening.advance();
                    beginLiving(saved);
                    logLaunch("opening-complete");
                }
            }
        }else if((pressed[VK_RETURN] || pressed[VK_SPACE]) &&
                 float(GetTickCount64()-shotStarted)*.001f>=seedFallSeconds){
            opening.advance();
            savedStory=fromStageWheel?readLiving().kind:SavedStory::None;
            logLaunch("seed-landed");
        }
        game_window::takePointerInput();
        return;
    }
    if(fromStageWheel && planetAwake){
        updateLiving(held,pressed,dt,game_window::takePointerInput());
        return;
    }
    sailOpen=phase==Phase::Journey && journey.passage()==Passage::ThroughWind && held['F'];
    gravityEngaged=phase==Phase::Rescue && held['F'];
    const bool wasCruising=cruiseEngaged;
    cruiseEngaged=false;
    const auto pointer=game_window::takePointerInput();
    if(pointer.deltaX || pointer.deltaY){
        following=false;
        yaw-=pointer.deltaX*.006f;
        pitch=std::clamp(pitch+pointer.deltaY*.005f,-1.15f,1.35f);
    }
    if(pointer.wheel)zoom=std::clamp(zoom*std::pow(.83f,pointer.wheel),.65f,3.f);
    if(pressed['R']){following=true;pitch=.35f;}
    const auto target=destination->GetPosition();
    if(dt>0.f && dt<.15f){
        const auto delta=target-lastTarget;
        if(length(delta)<arrivalRadius*.2f)
            targetVelocity+=(delta/dt-targetVelocity)*(1.f-std::exp(-6.f*dt));
    }
    lastTarget=target;
    if(orbitBound()){
        origin=position=body->GetPosition();
        if(pressed[VK_SPACE]){
            if(fromStageWheel)setCourseFrom(origin);
            phase=fromStageWheel?Phase::Journey:Phase::Flight;
            logLaunch("depart");
        }
    }
    if(following && phase!=Phase::Arrived)aim();
    if(phase==Phase::Rescued && pressed[VK_RETURN]){
        phase=Phase::Chart;
        plotNearbyStars();
    }else if(phase==Phase::FreeFlight && pressed[VK_TAB]){
        phase=Phase::Chart;
        plotNearbyStars();
    }else if(phase==Phase::Chart){
        const int selected=pressed['1']?0:pressed['2']?1:-1;
        if(selected>=0 && chart[selected]){
            const auto bearing=chart[selected]->mPosition-star->mpStarRecord->mPosition;
            nextStarHeading=unit({bearing.x,bearing.y,0.f});
            nextStar=chartName(chart[selected]);
            following=true;
            phase=Phase::FreeFlight;
            logLaunch("next-star-selected");
        }else if(pressed[VK_RETURN] || pressed[VK_TAB])phase=Phase::FreeFlight;
    }
    if(phase==Phase::Journey && journey.passage()==Passage::ApproachMoon){
        if(pressed['2'] && journey.takeWideRoute()){
            logLaunch("wide-route");
        }else if(pressed['1'] && journey.captureOrbit(length(position-gravityBody()->GetPosition())/orbitRadius(),
                                                       length(velocity-targetVelocity)/orbitRadius())){
            const auto offset=position-gravityBody()->GetPosition();
            orbitAngle=std::atan2(offset.Dot(courseAcross),offset.Dot(courseAlong));
            logLaunch("gravity-captured");
        }
    }
    if(phase==Phase::Journey && journey.passage()==Passage::Orbit){
        orbitAngle=std::fmod(orbitAngle+orbitalRate*dt,6.2831853f);
        position=gravityBody()->GetPosition()+orbitRadial()*orbitRadius();
        if(pressed[VK_SPACE] && journey.releaseOrbit(releaseAlignment())){
            velocity=orbitTangent()*systemGap*.023f;
            departureBoost=32.f;
            logLaunch("gravity-release");
        }
    }else if(phase==Phase::Flight || phase==Phase::Journey || phase==Phase::Rescue || phase==Phase::FreeFlight){
        const Vector3 ahead{std::cos(yaw),std::sin(yaw),0.f};
        const auto sightline=cameraForward(yaw,pitch,cameraLead()/zoom);
        const Vector3 forward=following?unit(navigationTarget()-position):
            Vector3{sightline[0],sightline[1],sightline[2]};
        const Vector3 right{ahead.y,-ahead.x,0.f};
        const float x=float(held['D']||held[VK_RIGHT])-float(held['A']||held[VK_LEFT]);
        const float y=float(held['W']||held[VK_UP])-float(held['S']||held[VK_DOWN]);
        const float z=float(held['Q'])-float(held['E']);
        const auto direction=right*x+forward*y+Vector3{0,0,z};
        const bool onCourse=phase==Phase::Journey;
        const auto passage=journey.passage();
        const bool inWind=onCourse && passage==Passage::ThroughWind;
        const bool sailing=sailOpen;
        const bool nearDebris=onCourse && passage==Passage::Debris && length(position-navigationTarget())<systemGap*.19f;
        const bool braking=nearDebris && held['F'];
        const bool beaming=gravityEngaged;
        if(phase==Phase::Rescue)updateShip(dt);
        const auto point=onCourse?navigationTarget():target;
        const float signalRadius=systemGap*(inWind?.075f:.055f);
        const bool shift=held[VK_SHIFT];
        float throttle=(shift?2.f:1.f)*scale*.75f;
        if(onCourse){
            const auto toPoint=point-position;
            const bool aligned=y>0.f && x==0.f && z==0.f && forward.Dot(unit(toPoint))>.85f;
            const float multiplier=SolarJourney::flightMultiplier(passage,length(toPoint)/systemGap,shift,aligned,braking);
            cruiseEngaged=multiplier>SolarJourney::maneuverBoost;
            if(cruiseEngaged && !wasCruising)logLaunch("cruise-engaged");
            throttle=systemGap*journeySpeed*multiplier;
        }
        if(sailing)throttle*=2.15f;
        if(departureBoost>0.f && onCourse && passage==Passage::Debris){
            if(!nearDebris)throttle+=systemGap*.005f*std::min(1.f,departureBoost*.12f);
            departureBoost=std::max(0.f,departureBoost-dt);
        }
        if(braking)throttle*=.58f;
        if(phase==Phase::Rescue)throttle=rescueRadius*(beaming?.29f:shift?.98f:.78f);
        const auto desired=direction*(throttle/std::max(1.f,length(direction)));
        auto reference=onCourse && following?targetVelocity:Vector3{};
        if(inWind){
            const float gust=std::sin(travelClock()*.5235988f);
            reference+=courseAcross*(systemGap*(sailing?.0048f:.0031f)*gust);
            if(sailing)reference+=courseAlong*(systemGap*.0015f);
        }
        if(nearDebris && !braking){
            const float drift=journey.gateNeedsAbility()?.006f:.0045f*std::sin(travelClock()*.6283185f);
            reference+=courseAcross*(systemGap*drift);
        }
        if(beaming)reference=shipVelocity;
        const bool steering=(x!=0.f || y!=0.f || z!=0.f) && (!following || x!=0.f || z!=0.f);
        velocity+=(desired+reference-velocity)*steeringBlend(dt,steering,departureBoost>0.f && onCourse);
        position+=velocity*dt;
        const auto away=position-target;
        const float distance=length(away);
        if(phase==Phase::Flight && distance<=arrivalRadius){
            phase=Phase::Arrived;
            velocity={};
            moveBody(position);
            log("arrived");
        }else if(onCourse){
            if(passage==Passage::ApproachMoon){
                const auto awayFromMoon=position-gravityBody()->GetPosition();
                const auto minimum=orbitRadius()*.94f;
                if(length(awayFromMoon)<minimum)position=gravityBody()->GetPosition()+unit(awayFromMoon)*minimum;
            }else if(passage==Passage::Intercept){
                const float shipRange=length(interceptPoint()-position)/systemGap;
                const auto previous=distressEcho.state();
                distressEcho.update(passage,shipRange,length(echoPosition()-position)/systemGap,pressed['F']);
                const auto state=distressEcho.state();
                if(state!=previous){
                    if(state==Echo::Offered)logLaunch("distress-echo-offered");
                    if(state==Echo::Tracking){following=true;logLaunch("distress-echo-tracking");}
                    if(state==Echo::Recovered)logLaunch("distress-echo-recovered");
                    if(state==Echo::Skipped)logLaunch("distress-echo-skipped");
                }
                if(state!=Echo::Tracking && shipRange<=signalRadius/systemGap){
                    locateShip();
                    logLaunch("captain-signal");
                }
            }else if(length(position-point)<=signalRadius){
                const auto previousGate=journey.gate();
                journey.reach(true,sailing||braking);
                if(passage==Passage::ApproachWind)logLaunch("sail-unlocked");
                if(journey.gate()!=previousGate && journey.passage()==passage)
                    logLaunch(passage==Passage::ThroughWind?"wind-gate-crossed":"debris-gap-crossed");
                if(journey.passage()!=passage && passage==Passage::ThroughWind)logLaunch("wind-cleared");
                if(journey.passage()!=passage && passage==Passage::Debris)logLaunch("debris-crossed");
            }
        }else if(phase==Phase::Rescue){
            const auto offset=position-shipPosition;
            const float minimum=rescueRadius*Rendezvous::minimumRange;
            if(length(offset)<minimum)position=shipPosition+unit(offset)*(minimum*1.01f);
            const float range=length(position-shipPosition);
            rendezvous.update(range/rescueRadius,length(velocity-shipVelocity)/rescueRadius,beaming,dt,
                distressEcho.state()==Echo::Recovered);
            if(rendezvous.complete()){
                shotStarted=GetTickCount64();
                phase=Phase::Rescued;
                logLaunch("captain-rescued");
            }
        }
    }
    if(!tracePath.empty() && GetTickCount64()-lastTrace>=180){
        lastTrace=GetTickCount64();
        if(phase==Phase::Orbit)log("orbit");
        else if(phase==Phase::Flight)log("flight");
        else if(phase==Phase::Arrived)log("at-destination");
        else if(phase==Phase::Journey)log("journey");
        else if(phase==Phase::Rescue)log("rescue");
    }
}

void drawLiving(IDirect3DDevice9* device,App::cViewer* viewer,const Orbit& orbit){
    const auto beat=life.beat();
    const float elapsed=travelClock();
    const bool excursion=onExpedition();
    const auto coords=[](const Vector3& p){return terrain3d::Point{p.x,p.y,p.z};};
    const auto hud=[&](const wchar_t* title,const wchar_t* hint,const wchar_t* keys,int progress=-1,
                       season_view::SolarShot shot=season_view::SolarShot::None){
        if(GetTickCount64()<hintUntil)hint=lifeHint;
        season_view::drawSolarHud(device,orbit,title,hint,keys,false,progress,false,shot);
    };
    if(beat==lp::Beat::Crossing){
        season_view::drawSolarHud(device,orbit,L"Переход к звезде",nextStar.c_str(),
            jumpRecovering?L"Возврат в исходную систему…":L"Подготовка системы…    Esc — вернуться",true,-1,true);
        return;
    }
    const float r=radius(body.get())*.56f;
    if(viewer){
        const float blink=1.f-std::max(0.f,1.f-std::abs(std::fmod(elapsed,5.3f)-2.f)*7.f);
        const bool eyes=life.organ()==lp::Organ::Eyes || (organEditorOpen && editorChoice==1);
        const bool membrane=life.organ()==lp::Organ::Membrane || (organEditorOpen && editorChoice==2);
        terrain3d::drawLivingFace(device,*viewer,coords(position),r,faceAngle,lifeAppearance,eyes,membrane,blink);
        if(lessonFlash>0.f)terrain3d::drawSolarSignal(device,*viewer,coords(position),r*1.45f,elapsed,
            terrain3d::SolarSignal::Sail);
        const bool expeditionShield=excursion && membrane && campaign.flying() &&
            campaign.prepared() && campaign.requiredAction(false)==expedition::Action::Organ;
        const bool crewShield=life.working() && membrane && life.workProgress()>0.f;
        if(life.shield()>0.f || postShield>0.f || crewShield)terrain3d::drawSolarSignal(device,*viewer,coords(position),
            r*(crewShield && beat==lp::Beat::Transfer?2.5f:1.8f),elapsed,
            terrain3d::SolarSignal::Cruise);
        if(expeditionShield)terrain3d::drawSolarSignal(device,*viewer,coords(position),r*(campaign.evolved()?2.4f:1.8f),
            elapsed,terrain3d::SolarSignal::Cruise);
        if((life.working() && life.workProgress()>0.f) ||
           (excursion && campaign.flying() && campaign.prepared() && campaign.zoneIndex()>=3))
            terrain3d::drawGravityLink(device,*viewer,coords(position),coords(shipPosition),elapsed,life.workProgress());
        if(excursion){
            const auto hazard=expeditionMarker(1-campaign.safeLane(eyes));
            const terrain3d::SolarSignal effects[]={terrain3d::SolarSignal::Echo,terrain3d::SolarSignal::Sail,
                terrain3d::SolarSignal::Debris,terrain3d::SolarSignal::Beacon,
                terrain3d::SolarSignal::Orbit,terrain3d::SolarSignal::Wind};
            terrain3d::drawSolarSignal(device,*viewer,coords(hazard+Vector3{0,0,r*.6f}),
                r*(campaign.zoneIndex()==2?.55f:.32f),elapsed,effects[campaign.zoneIndex()]);
        }else if(beat==lp::Beat::Intercept){
            for(int i=-1;i<=1;++i)terrain3d::drawSolarSignal(device,*viewer,
                coords(shipPosition+courseAcross*(localSpan()*(2.f+.45f*i))+Vector3{0,0,localSpan()*.32f*i}),
                r*.24f,elapsed+i,terrain3d::SolarSignal::Debris);
        }
        if(beat==lp::Beat::Escort && (life.organ()==lp::Organ::Membrane || life.surveyed())){
            const float wave=life.wave();
            terrain3d::drawSolarSignal(device,*viewer,coords(escortCheckpoint+unit(escortCheckpoint)*
                (localSpan()*(wave-.47f)*3.4f)),localSpan()*(.42f+.65f*wave),elapsed,
                terrain3d::SolarSignal::Wind);
        }
        if(beat==lp::Beat::Beacon || beat==lp::Beat::Reply || beat==lp::Beat::Evolve || beat==lp::Beat::Escort ||
            life.working() || beat==lp::Beat::Adapt || beat==lp::Beat::Independence ||
            (beat==lp::Beat::Farewell && GetTickCount64()-shotStarted<6000)){
            Vector3 craft=shipPosition;
            if(retreatTime>0.f)craft+=courseAcross*(std::sin(retreatTime/1.35f*3.14159f)*r*.64f);
            if(beat==lp::Beat::Farewell)craft+=courseAlong*(float(GetTickCount64()-shotStarted)*.0007f*r);
            if(positionActor(craft,r*.32f,courseAlong,{0,0,1}))renderActors(device,*viewer,true,false);
        }
        LifeTarget targets[2]{};
        if(excursion){
            if(campaign.needsEvolution()){
                if(!organEditorOpen)targets[0]=LifeTarget::Beacon;
            }else if(!campaign.flying() ||
                    (campaign.ready() && campaign.requiredAction(eyes)==expedition::Action::Bank)){
                targets[0]=LifeTarget::LaneLeft;targets[1]=LifeTarget::LaneRight;
            }
        }else if(beat==lp::Beat::Beacon || beat==lp::Beat::Independence ||
            ((beat==lp::Beat::Evolve || beat==lp::Beat::Adapt) && !organEditorOpen))targets[0]=LifeTarget::Beacon;
        else if(life.working() && life.signalVisible()){
            targets[0]=LifeTarget::SignalA;targets[1]=LifeTarget::SignalB;
        }
        else if(beat==lp::Beat::Escort && (arriving==LifeTarget::None ||
            arriving==LifeTarget::Shelter || arriving==LifeTarget::Direct)){
            if(needsCover())targets[0]=LifeTarget::Cover;
            else {targets[0]=LifeTarget::Shelter;targets[1]=LifeTarget::Direct;}
        }else if(beat==lp::Beat::Settled || beat==lp::Beat::Farewell ||
                 (beat==lp::Beat::NewStar && (life.organ()==lp::Organ::Membrane || postSurveyed)))targets[0]=LifeTarget::Local;
        Vector3 eye{},ray{};
        const bool picking=pickPending && !organEditorOpen &&
            viewer->GetCameraToPoint(pickPoint.x,pickPoint.y,eye,ray);
        if(picking)ray=unit(ray);
        float nearest=std::numeric_limits<float>::max();
        for(const auto target:targets){
            if(target==LifeTarget::None)continue;
            const auto p=target==LifeTarget::Beacon?shipPosition:targetPosition(target);
            auto signal=terrain3d::SolarSignal::Beacon;
            if(target==LifeTarget::Direct && life.order(lp::Route::Direct)!=lp::Order::Accepted)
                signal=terrain3d::SolarSignal::Wind;
            else if(isCrewWaypoint(target) && target!=crewSignal())signal=terrain3d::SolarSignal::Orbit;
            else if(excursion && campaign.flying() && target!=LifeTarget::Beacon &&
                    unsigned(target==LifeTarget::LaneRight)!=campaign.safeLane(eyes))
                signal=terrain3d::SolarSignal::Wind;
            const float marker=std::max(r*.49f,localSpan()*.16f);
            terrain3d::drawSolarSignal(device,*viewer,coords(p),marker,elapsed,signal);
            if(picking){
                const float depth=(p-eye).Dot(ray);
                const float miss=length(p-(eye+ray*depth));
                if(depth>0.f && miss<marker*1.32f && miss<nearest){nearest=miss;picked=target;}
            }
        }
    }
    pickPending=false;
    if(excursion){
        const bool eyes=life.organ()==lp::Organ::Eyes;
        if(campaign.needsEvolution()){
            if(organEditorOpen)
                hud(eyes?L"Усилить глаза":L"Расширить мембрану",
                    eyes?L"В тени луны маяк корабля почти не виден.":L"В тени луны нужно прикрыть ещё и капсулу.",
                    L"Enter — вырастить    E — окраска    Esc — закрыть",-1,season_view::SolarShot::Refine);
            else hud(L"Корабль у луны",L"Экипаж подготовил капсулу. Усиль орган перед спуском в тень.",
                L"ЛКМ по кораблю / Enter — редактор");
            return;
        }
        const auto& zone=campaign.zone();
        const std::wstring title=std::wstring(zone.title)+L" · "+zone.sectors[campaign.sectorIndex()];
        const wchar_t* hint=L"Удерживай курс. Следующая команда появится в ходе сближения.";
        const wchar_t* keys=L"ПКМ — камера    Колесо — масштаб";
        int progress=-1;
        if(!campaign.flying()){
            hint=L"Выбери коридор. Через широкий проход проще успеть выполнить манёвр.";
            keys=L"ЛКМ / 1 — короткий    2 — широкий    ПКМ — камера";
        }else{
            progress=int(campaign.progress()*100.f);
            if(campaign.prepared())hint=L"Манёвр выполнен. Корабль следует за планетой.";
            else if(campaign.ready()){
                switch(campaign.requiredAction(eyes)){
                case expedition::Action::Bank:
                    hint=L"Рабочий коридор подсвечен бирюзовым. Переложи курс.";
                    keys=campaign.safeLane(eyes)?L"ЛКМ по метке / 2 — сменить курс":L"ЛКМ по метке / 1 — сменить курс";
                    break;
                case expedition::Action::Organ:
                    hint=eyes?L"Сигнал вышел из-за препятствия. Просканируй сейчас.":
                        L"Корабль входит в опасную область. Раскрой мембрану.";
                    keys=eyes?L"F — сканировать":L"F — защитить корабль";
                    break;
                case expedition::Action::Release:{
                    constexpr const wchar_t* commands[]={L"Пробел — выпустить маяк",L"Пробел — передать хладагент",
                        L"Пробел — снять торможение",L"Пробел — перехватить капсулу",
                        L"Пробел — закрепиться в тени",L"Пробел — передать капсулу"};
                    hint=L"Экипаж готов. Подтверди действие в этой точке.";
                    keys=commands[campaign.zoneIndex()];
                    break;
                }
                }
            }
        }
        hud(title.c_str(),hint,keys,progress);
        return;
    }
    switch(beat){
    case lp::Beat::Chart:
        season_view::drawSolarHud(device,orbit,chartName(chart[0]).c_str(),chartName(chart[1]).c_str(),
            GetTickCount64()<hintUntil?lifeHint:L"ЛКМ — выбрать маршрут    Esc — остаться",
            false,-1,false,season_view::SolarShot::StarRoutes);
        break;
    case lp::Beat::FirstOrgan:
        hud(L"Редактор живой планеты",
            L"Вырасти первый орган. Глаза находят путь, мембрана защищает экипаж.",
            L"ПКМ — вращать планету    Колесо — масштаб    E — окраска",
            editorChoice,season_view::SolarShot::Organs);
        break;
    case lp::Beat::Beacon:
        hud(L"Догони корабль экипажа",L"Ты управляешь планетой. Твоё тело на корабле. Он подал аварийный сигнал.",
            L"ЛКМ по маяку / Enter — сойти с орбиты    ПКМ — камера");break;
    case lp::Beat::Reply:
        hud(L"Экипаж ищет капитана",L"«Капитан, это вы? Дайте знак».",L"F / Enter — ответить вспышкой лесов");break;
    case lp::Beat::Evolve:
        if(organEditorOpen)hud(L"Вырастить новый орган",editorChoice==1?L"Выбраны чувствительные глаза":
            editorChoice==2?L"Выбрана атмосферная мембрана":L"Корабль потерял тягу. Выбери, как помочь экипажу.",
            L"ЛКМ / 1 / 2 — выбрать    E — окраска    Esc — закрыть",editorChoice,season_view::SolarShot::Organs);
        else hud(L"Первая эволюция",L"Экипаж ждёт. Выбери, как защитить корабль.",L"Enter / ЛКМ по маяку — редактор");
        break;
    case lp::Beat::Escort:{
        constexpr const wchar_t* titles[]={L"Пробная вспышка",L"Солнечная волна"};
        const bool eyes=life.organ()==lp::Organ::Eyes;
        const wchar_t* hint=arriving!=LifeTarget::None?L"Экипаж держится рядом с планетой.":
            eyes?(life.surveyed()?(life.order(lp::Route::Direct)==lp::Order::Accepted?
                L"Окно открыто. Можно провести корабль напрямик.":L"Дождись окна или веди корабль через укрытие."):
                L"Просканируй фронт вспышки, чтобы увидеть безопасный проход."):
            needsCover()?L"Подлети к маркеру между звездой и кораблём.":life.shield()>0.f?
                L"Мембрана раскрыта. Веди корабль, пока она держит волну.":life.recharge()>0.f?
                L"Мембрана восстанавливается. Корабль держит позицию.":L"Разверни мембрану и выбери, как вести корабль.";
        const auto keys=needsCover()?L"ЛКМ / Enter — занять позицию    ПКМ — камера":
            eyes?L"F — сканировать    1 / ЛКМ — укрытие    2 / ЛКМ — напрямик":
            L"F — щит    1 / ЛКМ — укрытие    2 / ЛКМ — напрямик";
        const int progress=eyes?(life.surveyed()?int(life.wave()*100.f):-1):
            int(std::clamp(life.shield()/(life.encounter().direct+.65f),0.f,1.f)*100.f);
        hud(titles[int(life.passage())],hint,keys,progress);
        break;
    }
    case lp::Beat::Intercept:
    case lp::Beat::Transfer:{
        const bool eyes=life.organ()==lp::Organ::Eyes;
        const bool drift=beat==lp::Beat::Intercept;
        constexpr const wchar_t* interceptTitles[]={L"Потеряли тягу",L"Ретранслятор за обломками",
            L"Корабль разворачивает",L"Связь с лунным маяком"};
        constexpr const wchar_t* transferTitles[]={L"Вход в тень",L"Капитан слышит экипаж",L"Последняя передача"};
        const auto* title=drift?interceptTitles[life.workIndex()]:transferTitles[life.workIndex()];
        const auto* hint=crewLocked?(drift?L"Удерживай связь, пока экипаж исправляет курс.":
            L"Удерживай связь, пока экипаж возвращает капитана."):
            arriving!=LifeTarget::None?L"Планета подстраивает курс под движение корабля.":
            !life.signalVisible()?L"Просканируй пространство: рядом сигнал корабля.":
            eyes?L"Выбери пульсирующую метку. Тусклое кольцо — отражение.":
            L"Выбери светлую метку. Корабль должен оказаться за планетой.";
        const auto* controls=crewLocked?L"Удерживай F    ПКМ — камера":
            !life.signalVisible()?L"F — сканировать    ПКМ — камера":
            L"ЛКМ / 1 / 2 — выбрать точку сближения    ПКМ — камера";
        hud(title,hint,controls,crewLocked?int(life.workProgress()*100.f):-1);
        break;
    }
    case lp::Beat::Adapt:
        if(organEditorOpen)hud(life.organ()==lp::Organ::Eyes?L"Усилить чувствительность":L"Расширить мембрану",
            life.organ()==lp::Organ::Eyes?L"Следи за маяком корабля в лунной тени.":L"Укрой весь корабль во время передачи.",
            L"ЛКМ / Enter — вырастить    E — окраска    Esc — закрыть",-1,season_view::SolarShot::Refine);
        else hud(L"Курс восстановлен",L"Корабль у луны. Усиль орган, чтобы помочь экипажу вернуть капитана.",
            L"ЛКМ по кораблю / Enter — редактор");
        break;
    case lp::Beat::Independence:
        hud(L"Капитан вернулся в своё тело",L"Он зовёт по связи. Ответь от имени планеты.",
            L"ЛКМ по кораблю / F — подать сигнал");
        break;
    case lp::Beat::Farewell:
        hud(L"Капитан спасён",L"Капитан остался с экипажем. Планета жива, и теперь её курс выбираешь ты.",
            L"Enter / Tab — выбрать звезду    ЛКМ — лететь по системе");break;
    case lp::Beat::NewStar:{
        const bool eyes=life.organ()==lp::Organ::Eyes;
        hud(life.targetStar()==0?L"Приют для поселения":L"Потерянный спутник",
            eyes && !postSurveyed?(life.targetStar()==0?L"Просканируй окрестности и найди тёплое место.":
                L"Просканируй окрестности и найди слабый сигнал."):
                eyes?L"Подлети к метке и подтверди её вторым сканированием.":
                L"Подлети к метке и держи мембрану, пока цель не окажется под защитой.",
            eyes?L"F — сканировать    ЛКМ / Enter — к цели    Tab — карта":
                L"ЛКМ / Enter — к цели    Удерживать F — защита    Tab — карта",
            postShield>0.f?int(std::min(postShield/2.4f,1.f)*100.f):-1);
        break;
    }
    case lp::Beat::Settled:
        hud(life.targetStar()==0?L"Поселение в безопасности":L"Спутник принят",
            L"Твоя планета освоилась в этой системе. Можно остаться или лететь дальше.",
            L"ЛКМ — перелёт    Tab — выбрать звезду");break;
    default:break;
    }
}

void draw(IDirect3DDevice9* device,App::cViewer* viewer){
    if(!device)return;
    const bool preparing=opening.beat()!=OpeningBeat::Idle;
    if(phase==Phase::Idle && !preparing)return;
    if(contactState==Contact::Visible)return;
    const auto size=game_window::clientSize();
    if(size.x<=0 || size.y<=0)return;
    Orbit orbit;
    orbit.width=size.x;
    orbit.height=size.y;
    if(preparing){
        const OpeningDepth depth(device,opening.beat()==OpeningBeat::Core || opening.beat()==OpeningBeat::Loading);
        using season_view::SolarShot;
        const auto show=[&](const wchar_t* title,const wchar_t* text,const wchar_t* controls,SolarShot shot=SolarShot::None){
            season_view::drawSolarHud(device,orbit,title,text,controls,true,-1,shot==SolarShot::None,shot);
        };
        const auto briefing=[&](const wchar_t* status){
            const bool descent=contactState==Contact::Closed;
            const float time=float(approachClock.sample(GetTickCount64()))*.001f;
            const bool scene=terrain3d::drawSolarApproach(device,orbit.width,orbit.height,time,descent);
            if(scene && viewer && placePrologueActor(*viewer,
                terrain3d::solarApproachShip(orbit.width,orbit.height,time,descent),
                orbit.width,orbit.height,false,coreComposition(orbit.width,orbit.height).shipAxisX))
                renderActors(device,*viewer,true,false);
            const auto hint=launchedStock?L"Esc — в галактику":L"Esc — к выбору этапа";
            const bool hud=season_view::drawSolarHud(device,orbit,L"",status,abortRequested?L"":hint,false,-1,!scene,SolarShot::Approach);
            if(scene && hud && (opening.beat()==OpeningBeat::Loading || abortRequested))transition_frame::capture(device);
        };
        if(abortRequested){
            briefing(wheelReturnDelayed(GetTickCount64()-abortSince)?
                L"Игра пока не подтвердила выход. Нажми Esc, чтобы вернуть управление Spore.":L"Возвращаемся в галактику…");
            return;
        }
        switch(opening.beat()){
        case OpeningBeat::Core:{
            const float time=float(GetTickCount64()-coreStarted)*.001f;
            const bool scene=terrain3d::drawSolarCore(device,orbit.width,orbit.height,time);
            const float size=std::min(orbit.width,orbit.height);
            // Let the galaxy fade in before revealing the ships and enabling dialogue.
            constexpr float shipRevealSeconds = .65f;
            const bool meeting = time >= shipRevealSeconds;
            const auto frame=coreComposition(orbit.width,orbit.height);
            const bool showShip=scene && viewer && meeting && placePrologueActor(*viewer,
                {frame.shipX,orbit.height*.43f,frame.shipRadius},orbit.width,orbit.height,false,frame.shipAxisX);
            const bool showSteve=scene && viewer && meeting && placePrologueActor(*viewer,
                {frame.steveX,orbit.height*.38f+size*.008f*std::sin(time*1.6f),frame.steveRadius},
                orbit.width,orbit.height,true);
            const bool actorsRendered=viewer && renderActors(device,*viewer,showShip,showSteve);
            if(!meeting && scene){
                transition_frame::capture(device);
                dialogue.visible=false;
                break;
            }
            constexpr const wchar_t* speeches[]{
                L"А, капитан! Помнишь, с чего ты начинал?\nКогда-то весь твой мир помещался в одной капле.",
                L"Хочешь посмотреть, как всё начнётся снова?\nТолько корабль и тело придётся оставить здесь.",
                L"",
                L"Выбери пустой океан и посели в нём клетку.\nА потом погляди, кто первым вылезет на берег!",
                L"Я за ним присмотрю. Обещаю не щекотать!\nБез тела ты сможешь летать от мира к миру."
            };
            dialogue.visible=season_view::drawSolarHud(device,orbit,L"",speeches[unsigned(dialogue.page)],L"",false,-1,!scene,
                actorsRendered && showSteve?SolarShot::Core:SolarShot::CorePortrait,dialogue.view);
            if(dialogue.visible){
                transition_frame::drawPage();
                if(scene)transition_frame::capture(device);
            }else transition_frame::end();
            break;
        }
        case OpeningBeat::Contact:
            if(contactState!=Contact::Unavailable){
                briefing(L"Открывается связь с экипажем…");
                return;
            }
            show(L"Сигнал с поверхности",
                 L"Леса на разных континентах пульсируют в одном ритме. Семя с поверхности отзывается прямо в контейнере. Снизься и проверь сигнал.",
                 L"Enter — проверить сигнал",SolarShot::Travel);break;
        case OpeningBeat::Seed:{
            const float seconds=float(GetTickCount64()-shotStarted)*.001f;
            if(viewer && body){
                const float t=std::clamp(seconds/seedFallSeconds,0.f,1.f);
                if(t<1.f){
                    const float r=radius(body.get());
                    const auto outward=openingSightline();
                    const Vector3 side{-outward.y,outward.x,0};
                    const auto center=body->GetPosition()+r*(outward*(2.04f-1.13f*t*t)+
                        side*(-.28f+.27f*t)+Vector3{0,0,.22f-.20f*t*t});
                    terrain3d::drawSeedInSpace(device,*viewer,{center.x,center.y,center.z},r*(.13f-.055f*t),seconds);
                }
            }
            const bool landed=seconds>=seedFallSeconds;
            show(landed?L"Леса откликнулись":L"Авария у поверхности",
                 landed?L"Экипаж забирает тебя из разбитого шаттла. Семя у кабины пускает корни, и ты чувствуешь весь мир.":
                     L"Вспышка сбила шаттл. Контейнер разбился, и семя падает к поверхности вместе с кабиной.",
                 landed?L"Enter — очнуться":L"Семя входит в атмосферу…",SolarShot::Fall);break;
        }
        case OpeningBeat::Awakening:
            if(viewer && body){
                const auto center=body->GetPosition();
                terrain3d::drawSolarSignal(device,*viewer,{center.x,center.y,center.z},radius(body.get())*1.5f,
                    travelClock(),terrain3d::SolarSignal::Sail);
            }
            show(L"Теперь ты управляешь планетой",
                 L"Ты чувствуешь весь мир. Экипаж увёз твоё тело на корабле. Вырасти орган, чтобы догнать корабль.",
                 !fromStageWheel?L"Enter — продолжить":
                 savedStory==SavedStory::Finished?L"Enter — новая история    C — свободный полёт из сохранения":
                 savedStory==SavedStory::InProgress?L"Enter — новая история    C — продолжить сохранение":
                 L"Enter — открыть редактор",SolarShot::Awaken);break;
        case OpeningBeat::Loading:{
            if(!tracePath.empty() && lastLaunchView==LaunchView::Surface){
                const auto directory=tracePath.parent_path();
                std::error_code ec;
                if(std::filesystem::exists(directory/L"native-surface-capture.flag",ec))
                    game_window::captureRequestedFrame(device,directory);
            }
            if(contactState==Contact::Closed)
                briefing(L"Корабль сближается с планетой…");
            else
                briefing(L"Загрузка Вселенной…");
            break;
        }
        case OpeningBeat::Failed:
            if(dispatchStatus==native_menu::WheelStatus::Locked)
                show(L"«Космос» пока закрыт",L"Сначала открой этап «Космос» в Spore.",L"Esc — к выбору этапа");
            else if(dispatchStatus==native_menu::WheelStatus::Unavailable)
                show(L"Выбор звезды недоступен",L"Открой колесо этапов заново.",L"Esc — закрыть сообщение");
            else if(galaxyLoadFailed)show(L"Spore не загрузила звёздную систему",
                L"Внутренняя загрузка игры остановилась. Закрой Spore и запусти её снова.",
                L"Esc — скрыть сообщение");
            else show(L"Не удалось выйти на орбиту",
                L"Звёздная система не подготовилась. Вернись в галактику и выбери другую звезду.",
                L"Esc — в галактику");
            break;
        default:break;
        }
        return;
    }
    if(planetAwake){drawLiving(device,viewer,orbit);return;}
    if(viewer && (phase==Phase::Journey || phase==Phase::Rescue)){
        const auto passage=journey.passage();
        const bool onCourse=phase==Phase::Journey;
        const bool gravity=onCourse && (passage==Passage::ApproachMoon || passage==Passage::Orbit);
        const bool wind=onCourse && (passage==Passage::ApproachWind || passage==Passage::ThroughWind);
        const bool quietWind=wind && passage==Passage::ThroughWind && !journey.gateNeedsAbility();
        const bool debris=onCourse && passage==Passage::Debris;
        const bool tracking=onCourse && passage==Passage::Intercept && distressEcho.state()==Echo::Tracking;
        const auto target=gravity?gravityBody()->GetPosition():navigationTarget();
        const float range=gravity?orbitRadius():onCourse?systemGap*(wind?.075f:
            tracking?DistressEcho::captureRange:.055f):rescueRadius;
        const auto signal=gravity?terrain3d::SolarSignal::Orbit:wind && !quietWind?terrain3d::SolarSignal::Wind:
            debris?terrain3d::SolarSignal::Debris:tracking?terrain3d::SolarSignal::Echo:terrain3d::SolarSignal::Beacon;
        terrain3d::drawSolarSignal(device,*viewer,{target.x,target.y,target.z},range,travelClock(),signal);
        if(onCourse && passage==Passage::Intercept && distressEcho.state()==Echo::Offered){
            const auto echo=echoPosition();
            terrain3d::drawSolarSignal(device,*viewer,{echo.x,echo.y,echo.z},
                systemGap*DistressEcho::captureRange,travelClock(),terrain3d::SolarSignal::Echo);
        }
        if(sailOpen || cruiseEngaged){
            const float atmosphericRadius=radius(body.get())*1.6f;
            terrain3d::drawSolarSignal(device,*viewer,{position.x,position.y,position.z},atmosphericRadius,
                travelClock()*2.f,cruiseEngaged?terrain3d::SolarSignal::Cruise:terrain3d::SolarSignal::Sail);
        }
        if(phase==Phase::Rescue && gravityEngaged && length(shipPosition-position)<rescueRadius*1.18f)
            terrain3d::drawGravityLink(device,*viewer,{position.x,position.y,position.z},
                {shipPosition.x,shipPosition.y,shipPosition.z},travelClock(),rendezvous.progress());
    }
    if(viewer && (phase==Phase::Rescue || phase==Phase::Rescued)){
        const float departure=phase==Phase::Rescued?float(GetTickCount64()-shotStarted)*.001f:0.f;
        constexpr float departureSeconds=6.f;
        if(departure<departureSeconds){
            const auto craft=shipPosition+(unit(shipPosition-position)+courseAcross*.5f)*
                (rescueRadius*.28f*departure*departure);
            const auto drift=rescueTime*(1.f-rendezvous.progress()*.83f);
            if(positionActor(craft,rescueRadius*.17f,
                unit(courseAlong+courseAcross*(.4f+.20f*std::sin(drift))),{0,0,1}))
                renderActors(device,*viewer,true,false);
        }
    }
    const auto& name=destination->mpPlanetRecord->mName;
    const std::wstring neighbor(name.begin(),name.end());
    switch(phase){
    case Phase::Journey:{
        const wchar_t* title=L"Корабль капитана";
        const wchar_t* hint=L"Догони аварийный маяк";
        const wchar_t* controls=L"WASD — по камере   Shift — ускорение   Q / E — высота   R — к цели";
        switch(journey.passage()){
        case Passage::ApproachWind:
            title=L"Поймать солнечный ветер";
            hint=L"Подлети к янтарному потоку, чтобы раскрыть атмосферу";
            break;
        case Passage::ThroughWind:
            title=journey.gate()==0?L"Парус в солнечном ветре":
                journey.gateNeedsAbility()?L"Восходящий поток":L"Тихий карман";
            hint=journey.gateNeedsAbility()?L"Держи F и веди планету к янтарной воронке":
                L"У голубого просвета отпусти F и сверни парус";
            controls=L"F — удерживать парус   WASD — полёт   Q / E — высота   R — к потоку";
            break;
        case Passage::ApproachMoon:
            title=orbitBody?L"Орбита луны":L"Орбита соседней планеты";
            hint=length(position-gravityBody()->GetPosition())>orbitRadius()*SolarJourney::orbitCaptureRange
                ?L"Подлети для разгона или выбери внешнюю дугу"
                :L"Захвати орбиту или выбери полёт по внешней дуге";
            controls=L"WASD — полёт   1 — захватить орбиту вблизи   2 — внешняя дуга";
            break;
        case Passage::Orbit:
            title=L"Разгон гравитацией";
            hint=releaseAlignment()>=SolarJourney::releaseAlignment
                ?L"Сейчас! Пробел — сойти с орбиты в сторону корабля"
                :L"Дождись, пока орбита вынесет планету на курс к кораблю";
            controls=L"Правая кнопка — осмотр   Колесо — масштаб   R — к кораблю";
            break;
        case Passage::WideArc:
            title=L"Внешняя дуга";
            hint=L"Обойди соседний мир через светящийся просвет";
            break;
        case Passage::Debris:
            title=journey.gate()==0?L"Вход в пояс обломков":journey.gate()==1?L"Проход на ходу":L"Выход из пояса";
            hint=journey.gateNeedsAbility()?L"У просвета погаси скорость на F и пройди между обломками":
                L"Отпусти F и пройди через смещающийся просвет";
            controls=L"F — тормоз   WASD — по камере   Shift — ускорение   R — к просвету";
            break;
        case Passage::WideExit:
            title=L"Выход из тени";
            hint=L"Пройди над плоскостью орбит и выйди на аварийный сигнал";
            break;
        case Passage::Intercept:
            if(distressEcho.state()==Echo::Offered){
                title=L"Сигнал потерянного передатчика";
                hint=L"Передатчик поможет быстрее стабилизировать корабль";
                controls=L"F — проверить сигнал   WASD — полёт   Shift — ускорение";
            }else if(distressEcho.state()==Echo::Tracking){
                title=L"Перехватить передатчик";
                hint=L"Подлети к зелёному сигналу, чтобы считать запись";
                controls=L"WASD — полёт   Shift — ускорение   F — вернуться на курс";
            }else if(distressEcho.state()==Echo::Recovered){
                title=L"Передатчик найден";
                hint=L"Запись поможет быстрее захватить корабль";
            }
            break;
        default:break;
        }
        season_view::drawSolarHud(device,orbit,title,hint,controls);
        return;
    }
    case Phase::Rescue:{
        const float range=length(position-shipPosition)/rescueRadius;
        const wchar_t* hint=range>1.f?L"R — навести камеру, W — подлететь":
            length(velocity-shipVelocity)>Rendezvous::captureSpeed*rescueRadius?L"Сбрось скорость, чтобы не проскочить корабль":
            L"Отпусти движение и держи F, чтобы стабилизировать корабль";
        season_view::drawSolarHud(device,orbit,L"Спасти капитана",hint,
            L"WASD — полёт   Q / E — высота   F — гравитационный захват   R — к кораблю",
            false,int(rendezvous.progress()*100.f));return;
    }
    case Phase::Rescued:
        season_view::drawSolarHud(device,orbit,L"Этап завершён",
            L"Капитан вернулся на корабль. Планета живёт самостоятельно и готова к свободному полёту.",
            L"Enter — открыть карту звёзд",true);return;
    case Phase::Chart:{
        std::wstring options;
        if(chart[0])options=L"1  ·  "+chartName(chart[0]);
        std::wstring second;
        if(chart[1])second=L"2  ·  "+chartName(chart[1]);
        constexpr auto controls=L"1 / 2 — выбрать звезду   Enter — свободный полёт";
        if(chart[0] && terrain3d::drawSolarChart(device,orbit.width,orbit.height,travelClock(),chart[1]?2u:1u)){
            season_view::drawSolarHud(device,orbit,options.c_str(),second.c_str(),
                chart[1]?controls:L"1 — выбрать звезду   Enter — свободный полёт",
                false,-1,false,season_view::SolarShot::Chart);
            return;
        }
        if(!second.empty())options+=L"      "+second;
        if(options.empty())options=L"Поблизости нет звёзд с известными координатами.";
        season_view::drawSolarHud(device,orbit,L"Выбрать следующую звезду",options.c_str(),
            controls,true);return;
    }
    case Phase::FreeFlight:{
        const auto course=nextStar.empty()?L"Капитан на борту":L"Следующая звезда · "+nextStar;
        season_view::drawSolarHud(device,orbit,course.c_str(),L"Свободный полёт",
            L"WASD — полёт   Q / E — высота   Tab — карта звёзд   Esc — выйти");return;
    }
    default:break;
    }
    const auto goal=phase==Phase::Orbit && fromStageWheel?L"Выйти на сигнал капитана":phase==Phase::Arrived?L"Прибытие к планете «"+neighbor+L"»":L"Курс на планету «"+neighbor+L"»";
    const auto hint=phase==Phase::Orbit?L"Пробел — сойти с орбиты":
        phase==Phase::Flight?L"WASD — полёт   Q / E — высота   Shift — ускорение":L"Перелёт завершён";
    season_view::drawSolarHud(device,orbit,goal.c_str(),hint,
        L"Правая кнопка — камера   Колесо — масштаб   R — к цели   Esc — выйти");
}
}
