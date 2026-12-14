#include "native_galaxy.h"
#include "native_menu.h"
#include "galaxy_ecology.h"
#include "galaxy_planet_design.h"
#include "galaxy_planet_native.h"
#include "galaxy_planet_preview.h"
#include "galaxy_camera.h"
#include "galaxy_evolution.h"
#include "galaxy_food_web.h"
#include "galaxy_wildlife.h"
#include "galaxy_wildlife_view.h"
#include "galaxy_selection.h"
#include "galaxy_stage.h"
#include "galaxy_surface.h"
#include "galaxy_native_herds.h"
#include "galaxy_universe.h"
#include "native_solar.h"
#include "native_solar_entry.h"
#include "game_window.h"
#include "season_view.h"
#include "terrain3d.h"
#include <cwchar>
#include <Spore/ModAPI.h>
#include <Spore/Anim/IAnimWorld.h>
#include <Spore/App/IGameModeManager.h>
#include "galaxy_camera_native.h"
#include "galaxy_expedition.h"
#include "galaxy_ocean.h"
#include "galaxy_society.h"
#include "galaxy_species_habitat.h"
#include <Spore/App/ICameraManager.h>
#include <Spore/Editors/Editor.h>
#include <Spore/Editors/EditorRequest.h>
#include <Spore/Editors/SpeciesManager.h>
#include <Spore/Pollinator/cAssetMetadata.h>
#include <Spore/Resource/Paths.h>
#include <Spore/Resource/Database.h>
#include <Spore/Resource/IKeyFilter.h>
#include <Spore/Resource/IResourceManager.h>
#include <Spore/Simulator/SubSystem/SpacePlayerData.h>
#include <Spore/Simulator/SubSystem/GameTimeManager.h>
#include <Spore/Simulator/SubSystem/StarManager.h>
#include <Spore/Simulator/SubSystem/PlanetModel.h>
#include <Spore/Simulator/SubSystem/TerraformingManager.h>
#include <Spore/Simulator/cSimulatorSpaceGame.h>
#include <Spore/Terrain/ITerrain.h>
#include <Spore/Terrain/cTerrainMapSet.h>
#include <Spore/Terrain/cTerrainStateMgr.h>
#include <Spore/Simulator/cSimulatorPlayerUFO.h>
#include <Spore/Simulator/cCreatureAnimal.h>
#include <Spore/Simulator/cCreatureCitizen.h>
#include <Spore/Simulator/cTribe.h>
#include <Spore/Simulator/cCity.h>
#include <Spore/Simulator/cVehicle.h>
namespace Simulator { using eastl::intrusive_ptr; }
#include <Spore/Simulator/SubSystem/GameNounManager.h>
#include <Spore/Graphics/IRenderer.h>
#include <Spore/Graphics/IModelWorld.h>
#include <algorithm>
#include <cstring>
#include <deque>
#include <fstream>
#ifdef SPORE_CORE_PLAYTEST
#include <sstream>
#endif
#include <iomanip>
#include <map>
#include <limits>
#include <optional>
#include <set>
#include <type_traits>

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

namespace native_galaxy {
namespace {
namespace ecology=galaxy_ecology;
namespace evolution=galaxy_evolution;
namespace food=galaxy_food_web;
namespace wildlife=galaxy_wildlife;
namespace selection=galaxy_selection;
namespace expedition=galaxy_expedition;
namespace ocean=galaxy_ocean;
namespace society=galaxy_society;
namespace species_habitat=galaxy_species_habitat;
namespace planet_design=galaxy_planet_design;
using season_view::AtlasAction;
using Simulator::SpaceContext;
using Simulator::cPlanetRecord;
using Simulator::cStar;
using Simulator::cStarRecord;
constexpr unsigned regionalSurveySize=14,diplomacyBudget=12;
constexpr size_t journalCapacity=32, wildlifeSightingCapacity=18;
constexpr size_t nativeSpeciesCapacity=32;
enum class WildlifeActivity : unsigned { Seen, Moving, Dead };
struct WildlifeHabitat {
    Math::Vector3 center{};
    wildlife::State population;
};

struct World {
    std::wstring name;
    ecology::Climate climate{.5f,.5f};
    unsigned plants=0;
    ResourceKey species;
    ecology::Population population;
    unsigned generation=0;
    int lastPopulationChange=0;
    float water=.5f;
    evolution::Lineage lineage;
    evolution::Seed cell=evolution::Seed::Ocean;
    selection::Ecosystem ecosystem;
    std::optional<unsigned> playerHerd;
    uint32_t galaxy=0;
    bool staffOfLife=false;
    bool playerFounded=false;
    bool builtAtlasTribe=false;
    bool builtAtlasCity=false;
    bool destroyed=false;
    std::optional<planet_design::Design> design;
    std::optional<food::State> foodWeb;
    std::deque<std::wstring> journal;
    std::wstring foodReport;
    std::wstring sceneEvent,deathReport;
    std::wstring oceanEvent;
    society::State society;
    std::optional<expedition::Flight> flight;
    unsigned oceanFood=ocean::initialFood;
    unsigned oceanMeal=0;
    bool landFed=false;
    std::optional<species_habitat::PlantStocks> plantStocks;
    std::array<species_habitat::Profile,wildlife::maximumSpeciesIndex+1> faunaProfiles{};
    bool provisionalWildlifeGround=false;
    std::map<ResourceKey,WildlifeActivity> wildlifeSightings;
    std::vector<ResourceKey> floraRoster,faunaRoster;
    std::optional<WildlifeHabitat> wildlifeHabitat;
    food::Changes wildlifeChanges;
    float wildlifeAdvanced=0.f;
    std::array<bool,4> wildlifeEventReported{};
};
void addJournal(World& world,std::wstring entry){
    if(!world.journal.empty() && world.journal.back()==entry)return;
    if(world.journal.size()==journalCapacity)world.journal.pop_front();
    world.journal.push_back(std::move(entry));
}
void publishEvent(World& world,std::wstring entry){
    constexpr size_t eventCharacters=125;
    if(entry.size()>eventCharacters){
        entry.resize(eventCharacters-1);
        if(entry.back()>=0xd800 && entry.back()<=0xdbff)entry.pop_back();
        entry+=L"…";
    }
    world.sceneEvent=entry;
    addJournal(world,std::move(entry));
}
void publishDeath(World& world,std::wstring entry){
    publishEvent(world,std::move(entry));
    world.deathReport=world.sceneEvent;
}
food::Conditions foodConditions(const World& world){return {world.climate,world.water};}
unsigned availableFlora(const World& world){
    constexpr unsigned biomassPerSlot=18, ecosystemSlots=9;
    return world.foodWeb?std::min(ecosystemSlots,(world.foodWeb->plants+biomassPerSlot-1)/biomassPerSlot):world.plants;
}
std::vector<ResourceKey> livingFlora(const World& world){
    if(!world.plantStocks)return world.floraRoster;
    std::vector<ResourceKey> live;
    for(size_t slot=0;slot<world.floraRoster.size();++slot)
        if((*world.plantStocks)[slot].biomass)live.push_back(world.floraRoster[slot]);
    return live;
}
std::vector<ResourceKey> planetFlora(const cPlanetRecord& record,const World* world){
    if(world && !world->floraRoster.empty())return world->floraRoster;
    return {record.mPlantSpecies.begin(),record.mPlantSpecies.end()};
}
std::vector<ResourceKey> planetFauna(const cPlanetRecord& record,const World* world){
    if(world && !world->faunaRoster.empty())return world->faunaRoster;
    return {record.mAnimalSpecies.begin(),record.mAnimalSpecies.end()};
}
void applyLivingFlora(cPlanetRecord& record,const World& world){
    const auto plants=livingFlora(world);
    if(plants.empty())record.mPlantSpecies.clear();
    else record.mPlantSpecies.assign(plants.data(),plants.data()+plants.size());
}
void applyFaunaRoster(cPlanetRecord& record,const World& world){
    if(!world.faunaRoster.empty())record.mAnimalSpecies.assign(world.faunaRoster.data(),
        world.faunaRoster.data()+world.faunaRoster.size());
}
struct NativeSubject {
    uint32_t id;
    bool citizen;
    bool operator==(const NativeSubject& other) const{return id==other.id && citizen==other.citizen;}
};
struct PlantEdit {
    size_t slot;
    ResourceKey source;
};
struct CompositionEdit {
    enum class Kind { Plant, Animal };
    Kind kind;
    species_habitat::Profile profile=species_habitat::Profile::Standard;
    std::optional<size_t> replace;
    ResourceKey original;
};
struct InventoryReturn {
    uint32_t planet;
    season_view::InventoryTab tab;
    size_t page;
};
struct EditorVisit {
    std::vector<ecology::Asset> before;
    bool entered=false;
    std::optional<uint32_t> target;
    std::optional<unsigned> branch;
    std::optional<NativeSubject> native;
    std::optional<PlantEdit> plant;
    std::optional<CompositionEdit> composition;
    std::optional<InventoryReturn> inventory;
    std::optional<uint32_t> surfaceCamera;
    eastl::string16 sourceName;
    galaxy_wildlife_view::PlantPaint paint;
    ULONGLONG paintReadySince=0;
    int paintHistoryIndex=-1;
    int previewHistoryIndex=-1;
    ULONGLONG previewAfterInput=0;
    ModelPtr buildPreview;
    std::vector<ModelPtr> buildModels;
    bool previewUsesColor=false;
    bool cell=false,returnToOcean=false,emergence=false;
    ULONGLONG deadline=0;
};
bool editsPlant(const EditorVisit& visit){
    return visit.plant || (visit.composition && visit.composition->kind==CompositionEdit::Kind::Plant);
}
struct WorldChoice { uint32_t id; cPlanetRecord* record; };

std::filesystem::path folder,saveFile;
std::map<uint32_t,World> atlas;
std::optional<uint32_t> hiddenSettlementPlanet;
std::map<Graphics::Model*,ModelPtr> hiddenSettlementModels;
std::optional<uint32_t> diplomacyCursor;
std::set<uint32_t> surveyedSystems;
std::set<uint32_t> queuedSystems;
struct Survey {cStarRecordPtr star;uint32_t galaxy;};
std::deque<Survey> surveys;
std::map<uint32_t,Math::Vector3> systemPositions;
std::set<std::pair<uint32_t,uint32_t>> contacts;
using galaxy_universe::Galaxy;
using galaxy_stage::Sector;
std::vector<Galaxy> galaxies;
std::map<Sector,unsigned> sectorCounts;
std::vector<cStarRecordPtr> galaxyRoots;
bool galaxyRootsReady=false;
uint32_t activeGalaxy=0;
size_t universeSelection=0;
std::optional<unsigned> pickedGalaxy,clickedGalaxy,pickedStar,clickedStar;
galaxy_universe::Camera universeCamera{galaxy_stage::universeTravel},starCamera;
std::vector<galaxy_universe::Star> starChart;
std::filesystem::path atlasFolder;
bool universeOpen=false;
bool terraforming=false;
constexpr unsigned galaxySaveCapacity=65536;
std::optional<uint32_t> campaign,selected;
std::optional<EditorVisit> editor;
struct PlanetDraft {
    uint32_t system;
    planet_design::Design design;
    planet_design::Tool brush=planet_design::Tool::Raise;
    float radius=.19f,strength=.60f,yaw=.55f,pitch=.22f,zoom=1.f;
    bool naming=false;
    std::vector<size_t> strokeStarts;
    std::wstring message;
    std::optional<terrain3d::Point> cursor;
    std::optional<galaxy_planet_preview::HeightMap> heights;
};
std::optional<PlanetDraft> planetDraft;
enum class InventoryTask { RestorePlants, Adapt, Relocate };
using season_view::InventoryTab;
struct InventoryEntry {
    std::wstring name,status;
    std::optional<unsigned> branch;
    ResourceKey copySource;
    std::optional<InventoryTask> task;
    ResourceKey wildlife;
    std::optional<size_t> floraSlot;
    ResourceKey artwork;
    std::optional<CompositionEdit> composition;
    ResourceKey seedChoice;
};
struct HerdTransfer {
    wildlife::State origin,destination;
    std::vector<ResourceKey> fauna;
    wildlife::HabitatProfiles profiles;
    bool provisionalDestination=false;
};
struct InventoryPreview {
    InventoryTask task;
    food::State before,after;
    std::optional<uint32_t> destination;
    food::State destinationBefore,destinationAfter;
    std::optional<HerdTransfer> herd;
    std::optional<species_habitat::PlantStocks> plants;
    bool operator==(const InventoryPreview& other) const {
        return task==other.task && before==other.before && after==other.after &&
            destination==other.destination && destinationBefore==other.destinationBefore &&
            destinationAfter==other.destinationAfter && plants==other.plants;
    }
};
std::vector<InventoryEntry> planetInventory;
InventoryTab inventoryTab=InventoryTab::Species;
std::optional<uint32_t> inventoryWorld;
std::optional<InventoryPreview> inventoryPreview;
std::wstring inventoryFeedback;
size_t inventoryPage=0;
std::optional<uint32_t> attachedSystem;
std::optional<uint32_t> appliedPlanetDesign;
ResourceKey species;
ecology::Traits traits;
season_view::AtlasView view;
SpaceContext previousContext=SpaceContext::None;
std::wstring notice,lastNotice,regionalNotice;
ULONGLONG noticeExpires=0;
bool visible=false,open=false,playing=false,saveBlocked=false,separate=false,leaving=false;
season_view::AtlasOverlay overlay=season_view::AtlasOverlay::None;
ULONGLONG historyDeadline=0;
bool historyReady=false,historyClosePressed=false;
bool openingUniverse=false;
std::optional<uint32_t> checkedHome;
ILayerPtr hudLease;
int hudFlags=0;
ModelPtr hiddenShip;
IModelWorldPtr shipModels;
bool wasVisible=false;
bool viewingColony=false;
bool borrowedSurface=false,resumedSurface=false;
std::optional<uint32_t> resumePlanet;
ULONGLONG resumePlanetDeadline=0,nextResumeNavigation=0;
struct LandingSpecies {
    cStarRecordPtr star;
    ResourceKey formerKey,temporaryKey;
    Simulator::cSpeciesProfile* formerProfile;
    Simulator::cSpeciesProfile* temporaryProfile;
};
std::optional<LandingSpecies> landingSpecies;

cPlanetRecordPtr upgradedTribePlanet;
eastl::vector<Simulator::cTribeData*> formerTribeSites;
void restoreLandingSpecies(){
    if(upgradedTribePlanet){
        if(upgradedTribePlanet->mTribeData.empty())
            upgradedTribePlanet->mTribeData.swap(formerTribeSites);
        upgradedTribePlanet=nullptr;
        formerTribeSites.clear();
    }
    if(!landingSpecies)return;
    auto& lease=*landingSpecies;
    if(lease.star->mCitizenSpeciesKey==lease.temporaryKey && lease.star->mpSpeciesProfile==lease.temporaryProfile){
        lease.star->mCitizenSpeciesKey=lease.formerKey;
        lease.star->mpSpeciesProfile=lease.formerProfile;
    }
    landingSpecies.reset();
}
bool leaveAfterLift=false;
bool populationView=false;
std::optional<galaxy_surface::Entry> populationUnavailable;
const wchar_t* populationFailure(galaxy_surface::Entry entry){
    using galaxy_surface::Entry;
    switch(entry){
    case Entry::WaitingForTerrain:
    case Entry::WaitingForHeights:
    case Entry::MissingTerrain:return L"Рельеф планеты пока недоступен для наблюдения.";
    case Entry::NoHabitat:return L"Суша не найдена. В терраформировании уменьши воду, чтобы обнажить берег.";
    case Entry::MissingScene:return L"Не удалось открыть сцену наблюдения за существами.";
    case Entry::MissingModels:return L"Не удалось показать модели наземной линии.";
    case Entry::NoVisiblePlacement:return L"Стадо не удалось разместить на выбранном участке суши.";
    case Entry::CameraUnavailable:return L"Камера наблюдения за существами недоступна.";
    default:return L"Обзор популяции недоступен.";
    }
}
ResourceKey observedSpecies;
ULONGLONG surfaceReadySince=0;
std::optional<uint32_t> landingTarget;
ULONGLONG landingDeadline=0,landingSurfaceSince=0;
constexpr ULONGLONG landingTimeoutMs=28000;
ULONGLONG liftDeadline=0;
ULONGLONG nextLift=0;
ULONGLONG orbitSince=0;
std::optional<uint32_t> staffPlanet;
std::optional<uint32_t> staffAfterLanding;
std::optional<ResourceKey> requestedWildlife;
bool wildlifeDirty=false;
ULONGLONG nextWildlifeSetup=0;
struct NativeAppearanceUpdate {
    uint32_t planet;
    ResourceKey original,replacement;
    ULONGLONG deadline;
};
std::optional<NativeAppearanceUpdate> pendingNativeAppearance;
bool refreshNativeWildSpecies(const ResourceKey&,const ResourceKey&);
ULONGLONG staffStarted=0;
constexpr ULONGLONG staffPresentationMs=2400;
std::optional<uint32_t> busterConfirmation;
std::optional<uint32_t> busterAfterLift;
std::optional<galaxy_stage::SettlementRefresh> settlementAfterLift;
std::optional<galaxy_stage::SettlementRefresh> attemptedSettlementRefresh;
struct CityProfileRetry {
    galaxy_stage::SettlementRefresh target;
    ULONGLONG nextCheck;
};
std::optional<CityProfileRetry> cityProfileRetry;
struct OrbitalBlast {
    uint32_t system;
    terrain3d::Point center;
    float radius;
    ULONGLONG start;
};
std::optional<OrbitalBlast> orbitalBlast;
constexpr ULONGLONG surfaceLiftTimeoutMs=20000;
constexpr ULONGLONG orbitSettleMs=2300,nativeLiftRetryMs=1500,surfaceSettleMs=6500;
constexpr ULONGLONG landingOverviewRetryMs=3000;
std::vector<cStarRecordPtr> nearbyStars;
size_t starIndex=0;
bool reportedCreatureFrame=false;
constexpr uint32_t orbitCamera=id("GalaxySystemObserver");
constexpr uint32_t wildlifeCamera=id("GalaxyWildlifeObserver");
constexpr uint32_t freeCamera=id("GalaxySurfaceFreeCamera");
constexpr uint32_t overviewCamera=id("GalaxyPlanetOverview");
struct SurfaceFlight {
    Math::Vector3 eye,up,forward;
    float pitch=0.f,speed=25.f,radius=500.f,nearPlane=.25f;
    uint32_t previous=0;
};
std::optional<SurfaceFlight> surfaceFlight;
struct PlanetOverview {
    Math::Vector3 radial,screenUp;
    float radius,distance,nearPlane;
    uint32_t previous;
};
std::optional<PlanetOverview> planetOverview;
uint32_t previousOrbitCamera=0;
uint32_t previousWildlifeCamera=0;
float orbitYaw=.85f,orbitPitch=.39f,orbitZoom=1.f;
float wildlifeYaw=.7f,wildlifePitch=.64f,wildlifeDistance=26.f;
Math::Vector3 wildlifeFocus{};
std::optional<uint32_t> wildlifeSubject;
enum class FocusKind { Animal, Citizen, Tribe, City, Nest };
FocusKind focusKind=FocusKind::Animal;
bool focusingCreature(){return wildlifeSubject && (focusKind==FocusKind::Animal || focusKind==FocusKind::Citizen || focusKind==FocusKind::Nest); }
ResourceKey creatureKey(ResourceKey key);
float previousWildlifeNear=0.f;
std::optional<uint32_t> pickedPlanet,clickedPlanet;
std::vector<WorldChoice> worlds;
class OrbitObserver final:public galaxy_camera::NativeCamera {
public:
    bool OnAttach(App::ICameraManager*) override{return true;}
    bool OnDeattach() override{return true;}
    void Update(int,App::cViewer* viewer) override{
        const auto* star=Simulator::GetActiveStar();
        if(!viewer || !star || !star->mpSolarSystem)return;
        const auto& system=*star->mpSolarSystem;
        const auto forEachBody=[&](auto include){
            for(const auto& sun:{system.mpStar1,system.mpStar2})
                if(sun)include(sun->mPosition,sun->mfHitSphereSize);
            for(const auto& planet:system.mPlanets){
                if(!planet || !planet->mpPlanetRecord || planet->mpPlanetRecord->IsDestroyed() ||
                   planet->mpPlanetRecord->mType==Simulator::PlanetType::AsteroidBelt)continue;
                const auto* model=planet->mpVisiblePlanet?planet->mpVisiblePlanet->GetModel():nullptr;
                const float size=model?model->GetTransform().GetScale():planet->mPlanetScale;
                include(planet->GetPosition(),size);
            }
        };
        Math::Vector3 center{};
        unsigned count=0;
        forEachBody([&](const auto& position,float){
            if(std::isfinite(position.Dot(position))){center+=position;++count;}
        });
        if(!count)return;
        center=center/float(count);
        float extent=0.f;
        forEachBody([&](const auto& position,float size){
            const float span=(position-center).Length();
            if(std::isfinite(span))extent=std::max(extent,span+(std::isfinite(size)?std::max(0.f,size):0.f));
        });
        const Math::Vector3 direction{std::cos(orbitYaw)*std::cos(orbitPitch),
            std::sin(orbitYaw)*std::cos(orbitPitch),std::sin(orbitPitch)};
        const auto eye=center+direction*galaxy_stage::systemCameraDistance(extent,orbitZoom);
        viewer->SetCameraTransform(Transform().SetOffset(eye)
            .SetRotation(Math::Matrix3::LookAt(eye,center,{0,0,1})));
    }
};
class WildlifeObserver final:public galaxy_camera::NativeCamera {
public:
    bool OnAttach(App::ICameraManager*) override{return true;}
    bool OnDeattach() override{return true;}
    void Update(int,App::cViewer* viewer) override{
        if(!viewer || !wildlifeSubject)return;
        viewer->SetNearPlane(.25f);
        const auto up=wildlifeFocus.Normalized();
        const auto side=up.Cross(std::abs(up.z)>.85f?Math::Vector3{0,1,0}:Math::Vector3{0,0,1}).Normalized();
        const auto forward=up.Cross(side);
        const auto heading=side*std::cos(wildlifeYaw)+forward*std::sin(wildlifeYaw);
        const auto target=wildlifeFocus+up*1.3f;
        const auto eye=target+(heading*std::cos(wildlifePitch)+up*std::sin(wildlifePitch))*wildlifeDistance;
        viewer->SetCameraTransform(Transform().SetOffset(eye).SetRotation(Math::Matrix3::LookAt(eye,target,up)));
    }
};
class SurfaceObserver final:public galaxy_camera::NativeCamera {
public:
    bool OnAttach(App::ICameraManager*) override{return true;}
    bool OnDeattach() override{return true;}
    void Update(int,App::cViewer* viewer) override{
        if(!viewer || !surfaceFlight)return;
        const auto& flight=*surfaceFlight;
        const auto look=galaxy_camera::look(flight.forward,flight.up,flight.pitch);
        viewer->SetNearPlane(.35f);
        viewer->SetCameraTransform(Transform().SetOffset(flight.eye)
            .SetRotation(Math::Matrix3::LookAt(flight.eye,flight.eye+look,flight.up)));
    }
};
class PlanetObserver final:public galaxy_camera::NativeCamera {
public:
    bool OnAttach(App::ICameraManager*) override{return true;}
    bool OnDeattach() override{return true;}
    void Update(int,App::cViewer* viewer) override{apply(viewer);}
    static void apply(App::cViewer* viewer){
        if(!viewer || !planetOverview)return;
        const auto& overview=*planetOverview;
        const auto eye=overview.radial*overview.distance;
        viewer->SetNearPlane(.35f);
        viewer->SetCameraTransform(Transform().SetOffset(eye)
            .SetRotation(Math::Matrix3::LookAt(eye,{},overview.screenUp)));
    }
};
ModelPtr colonyOrbiter;
float orbiterRadius=0.f;
float orbitalPhase=0.f;
bool orbiterRequested=false;
void clearColonyOrbiter(){
    if(colonyOrbiter && colonyOrbiter->GetModelWorld())
        colonyOrbiter->GetModelWorld()->SetInWorld(colonyOrbiter.get(),false);
    colonyOrbiter=nullptr;
    orbiterRequested=false;
    orbiterRadius=0.f;
    orbitalPhase=0.f;
}
void stopPlanetOverview(){
    clearColonyOrbiter();
    if(!planetOverview)return;
    if(auto* manager=GameModeManager.GetCameraManager();manager && manager->GetActiveCameraID()==overviewCamera){
        if(auto* viewer=manager->GetViewer())viewer->SetNearPlane(planetOverview->nearPlane);
        manager->SetActiveCameraByID(planetOverview->previous);
    }
    planetOverview.reset();
}
void stopSurfaceFlight(){
    if(!surfaceFlight)return;
    if(auto* manager=GameModeManager.GetCameraManager();manager && manager->GetActiveCameraID()==freeCamera){
        if(auto* viewer=manager->GetViewer())viewer->SetNearPlane(surfaceFlight->nearPlane);
        manager->SetActiveCameraByID(surfaceFlight->previous);
    }
    surfaceFlight.reset();
}
void updateSurfaceFlight(const game_window::PointerInput& input,const bool* down,float dt){
    auto& camera=*surfaceFlight;
    if(input.deltaX || input.deltaY)galaxy_camera::aim(camera.forward,camera.up,camera.pitch,input.deltaX,input.deltaY);
    camera.speed=std::clamp(camera.speed*std::pow(1.22f,input.wheel),3.f,160.f);
    const auto right=camera.forward.Cross(camera.up).Normalized();
    const auto look=galaxy_camera::look(camera.forward,camera.up,camera.pitch);
    auto movement=look*float(int(down['W'])-int(down['S']))+right*float(int(down['D'])-int(down['A']))+
        camera.up*float(int(down['E'])-int(down['Q']));
    const float magnitude=movement.Length();
    if(magnitude>1.f)movement=movement/magnitude;
    const auto eye=camera.eye+movement*(camera.speed*dt*(down[VK_SHIFT]?3.f:1.f));
    const float radius=eye.Length();
    if(radius<=1.f)return;
    const auto up=eye/radius;
    camera.forward=galaxy_camera::transported(camera.forward,camera.up,up);
    camera.up=up;
    camera.eye=up*std::clamp(radius,camera.radius*1.003f,camera.radius*2.4f);
}
void stopWildlife(){
    galaxy_wildlife_view::releaseCamera();
    if(!wildlifeSubject)return;
    if(auto* manager=GameModeManager.GetCameraManager();manager && manager->GetActiveCameraID()==wildlifeCamera){
        if(auto* viewer=manager->GetViewer())viewer->SetNearPlane(previousWildlifeNear);
        manager->SetActiveCameraByID(previousWildlifeCamera);
    }
    wildlifeSubject.reset();
    previousWildlifeCamera=0;
}
template <class Subject>
Subject* findSubject(std::optional<uint32_t> wanted,const Math::Vector3& anchor,const ResourceKey& speciesKey={}){
    Subject* best=nullptr;
    float nearest=std::numeric_limits<float>::infinity();
    for(const auto& subject:Simulator::GetData<Subject>().data){
        if(!subject || (wanted && subject->mID!=*wanted))continue;
        if constexpr(std::is_same_v<Subject,Simulator::cCreatureAnimal> || std::is_same_v<Subject,Simulator::cCreatureCitizen>){
            if(subject->mbDead || (speciesKey.instanceID && subject->mSpeciesKey.WithType(TypeIDs::crt)!=speciesKey))continue;
            const auto* model=subject->GetModel();
            if(!model)continue;
            if constexpr(std::is_same_v<Subject,Simulator::cCreatureCitizen>)
                if(hiddenSettlementModels.count(subject->GetModel()))continue;
        }
        const auto point=subject->GetPosition();
        const float radius=point.Dot(point);
        if(!std::isfinite(radius) || radius<100.f)continue;
        const auto delta=point-anchor;
        const float distance=delta.Dot(delta);
        if(distance<nearest){nearest=distance;best=subject.get();}
    }
    return best;
}
template <class Subject>
bool focusSubject(Subject* subject,FocusKind kind,float distance){
    if(!subject)return false;
    wildlifeSubject=subject->mID;
    wildlifeFocus=subject->GetPosition();
    focusKind=kind;
    wildlifeDistance=distance;
    return true;
}
Simulator::cCreatureBase* nativeCreature(NativeSubject target){
    if(target.citizen)return findSubject<Simulator::cCreatureCitizen>(target.id,{});
    return findSubject<Simulator::cCreatureAnimal>(target.id,{});
}
std::optional<NativeSubject> pickNativeCreature(float x,float y){
    if(!borrowedSurface || liftDeadline || staffPlanet || Simulator::GetCurrentContext()!=SpaceContext::Planet)return {};
    const auto* hit=galaxy_surface::pickSurfaceModel(x,y);
    if(!hit)return {};
    const auto scan=[&](const auto& objects,bool citizen)->std::optional<NativeSubject>{
        for(const auto& candidate:objects){
            if(candidate && candidate->GetModel()==hit)return NativeSubject{candidate->mID,citizen};
        }
        return {};
    };
    if(const auto result=scan(Simulator::GetData<Simulator::cCreatureAnimal>().data,false))return result;
    return scan(Simulator::GetData<Simulator::cCreatureCitizen>().data,true);
}
bool startWildlife(bool settlement=false,const ResourceKey& speciesKey={}){
    auto* camera=GameModeManager.GetCameraManager();
    auto* nouns=Simulator::cGameNounManager::Get();
    auto* viewer=camera?camera->GetViewer():nullptr;
    if(!viewer || !nouns)return false;
    const auto dims=viewer->GetViewport();
    Math::Vector3 eye{},ray{};
    if(!viewer->GetCameraToPoint(float(dims.Width)*.5f,float(dims.Height)*.5f,eye,ray))return false;
    const bool hadSubject=wildlifeSubject.has_value();
    const auto* record=Simulator::GetActivePlanetRecord();
    const bool developed=record && record->mTechLevel>=Simulator::TechLevel::City;
    const auto citizen=[&]{return focusSubject(findSubject<Simulator::cCreatureCitizen>({},eye),FocusKind::Citizen,26.f);};
    const auto nest=[&]{
        for(const auto& herd:Simulator::GetData<Simulator::cHerd>().data){
            if(!herd || herd->mbExtinction || herd->mHerd.empty())continue;
            if(speciesKey.instanceID){
                if(!galaxy_native_herds::matches(*herd,speciesKey))continue;
                for(const auto& member:herd->mHerd)
                    if(member && focusSubject(findSubject<Simulator::cCreatureAnimal>(member->mID,eye),
                                                FocusKind::Animal,26.f))return true;
            }
            if(herd->mpNest && focusSubject(herd->mpNest.get(),FocusKind::Nest,32.f))return true;
        }
        return false;
    };
    const bool found=speciesKey.instanceID?
        (nest() || focusSubject(findSubject<Simulator::cCreatureAnimal>({},eye,speciesKey),FocusKind::Animal,26.f)):
        settlement?
        (developed && focusSubject(findSubject<Simulator::cCity>({},eye),FocusKind::City,68.f)) ||
        focusSubject(findSubject<Simulator::cTribe>({},eye),FocusKind::Tribe,48.f):
        focusSubject(findSubject<Simulator::cCreatureAnimal>({},eye),FocusKind::Animal,26.f) || nest() || citizen();
    if(!found)return false;
    galaxy_wildlife_view::releaseCamera();
    stopPlanetOverview();
    stopSurfaceFlight();
    galaxy_surface::releaseCamera();
    wildlifeYaw=.7f;wildlifePitch=settlement?.95f:.64f;
    if(!hadSubject){
        previousWildlifeCamera=camera->GetActiveCameraID();
        previousWildlifeNear=viewer->GetNearPlane();
    }
    camera->SetActiveCameraByID(wildlifeCamera);
    if(camera->GetActiveCameraID()==wildlifeCamera)return true;
    stopWildlife();
    return false;
}
void updateWildlife(const game_window::PointerInput& input,float dt){
    if(!wildlifeSubject)return;
    std::optional<Math::Vector3> target;
    const auto track=[&](auto* subject){
        if(subject)target=subject->GetPosition();
    };
    switch(focusKind){
    case FocusKind::Animal:track(findSubject<Simulator::cCreatureAnimal>(wildlifeSubject,wildlifeFocus));break;
    case FocusKind::Citizen:track(findSubject<Simulator::cCreatureCitizen>(wildlifeSubject,wildlifeFocus));break;
    case FocusKind::Tribe:track(findSubject<Simulator::cTribe>(wildlifeSubject,wildlifeFocus));break;
    case FocusKind::City:track(findSubject<Simulator::cCity>(wildlifeSubject,wildlifeFocus));break;
    case FocusKind::Nest:track(findSubject<Simulator::cNest>(wildlifeSubject,wildlifeFocus));break;
    }
    if(!target){stopWildlife();notice=L"Объект ушёл из поля зрения.";return;}
    wildlifeFocus+=(*target-wildlifeFocus)*std::min(1.f,dt*6.f);
    wildlifeYaw-=input.deltaX*.006f;
    wildlifePitch=std::clamp(wildlifePitch+input.deltaY*.005f,.33f,1.32f);
    wildlifeDistance=galaxy_stage::wildlifeZoom(wildlifeDistance,input.wheel);
}
void restoreOrbitCamera(){
    auto* manager=GameModeManager.GetCameraManager();
    if(manager && manager->GetActiveCameraID()==orbitCamera && previousOrbitCamera)
        manager->SetActiveCameraByID(previousOrbitCamera);
    previousOrbitCamera=0;
}
void setOrbitCamera(){
    auto* manager=GameModeManager.GetCameraManager();
    if(manager && manager->GetActiveCameraID()!=orbitCamera){
        previousOrbitCamera=manager->GetActiveCameraID();
        manager->SetActiveCameraByID(orbitCamera);
    }
}
void restoreUfo(){
    if(hiddenShip && shipModels && wasVisible){
        shipModels->SetInWorld(hiddenShip.get(),true);
        shipModels->SetEffectsRunning(hiddenShip.get(),true,true);
    }
    hiddenShip=nullptr;shipModels=nullptr;wasVisible=false;
}
std::optional<uint32_t> pickPlanet(float x,float y){
    if(viewingColony || Simulator::GetCurrentContext()!=SpaceContext::SolarSystem)return {};
    auto* manager=GameModeManager.GetCameraManager();
    auto* viewer=manager?manager->GetViewer():nullptr;
    auto* star=Simulator::GetActiveStar();
    Math::Vector3 eye,ray;
    if(!viewer || !star || !star->mpSolarSystem || !viewer->GetCameraToPoint(x,y,eye,ray))return {};
    std::optional<uint32_t> hit;
    float nearest=std::numeric_limits<float>::max();
    for(const auto& planet:star->mpSolarSystem->mPlanets){
        if(!planet || !planet->mpPlanetRecord || !planet->mpVisiblePlanet)continue;
        const auto id=planet->mpPlanetRecord->mKey.internalValue;
        const auto delta=planet->GetPosition()-eye;
        const auto* model=planet->mpVisiblePlanet->GetModel();
        const float radius=planet->mpSolarHitSphere?planet->mpSolarHitSphere->mRadius:
            model?model->GetTransform().GetScale():planet->mPlanetScale;
        const float length=delta.Dot(ray),size=radius*1.2f;
        const auto off=delta-ray*length;
        if(length>0.f && length<nearest && off.Dot(off)<=size*size &&
           std::any_of(worlds.begin(),worlds.end(),[id](const auto& world){return world.id==id;})){
            hit=id;nearest=length;
        }
    }
    return hit;
}
float elapsed=0.f;
AtlasAction pointerHeld=AtlasAction::None,pointerAction=AtlasAction::None;
std::optional<galaxy_surface::Subject> pickedSubject,clickedSubject;
std::optional<NativeSubject> pickedNative,clickedNative;
std::optional<uint32_t> observedPlanet;
std::optional<unsigned> observedBranch;
std::optional<NativeSubject> observedResident;

void trace(const char* event){
    if(folder.empty())return;
    std::ofstream out(folder/L"galaxy-atlas.tsv",std::ios::app);
    out<<GetTickCount64()<<'\t'<<event<<'\n';
}
void stopPopulationView(){
    galaxy_surface::exit();
    populationView=false;
    populationUnavailable.reset();
    observedSpecies={};
    reportedCreatureFrame=false;
}
Terrain::ITerrain* activeTerrain(){
    const auto* planet=Simulator::cPlanetModel::Get();
    if(!planet)return nullptr;
    return planet->mpTerrain?planet->mpTerrain.get():planet->mpSphere.get();
}
bool beginSurfaceFlight(){
    auto* manager=GameModeManager.GetCameraManager();
    auto* viewer=manager?manager->GetViewer():nullptr;
    auto* terrain=activeTerrain();
    const auto* map=terrain?terrain->GetTerrainMapSet():nullptr;
    if(!viewer || !map || map->mPlanetRadius<=1.f)return false;
    const auto viewport=viewer->GetViewport();
    Math::Vector3 eye,look;
    if(!viewer->GetCameraToPoint(float(viewport.Width)*.5f,float(viewport.Height)*.5f,eye,look) ||
       !std::isfinite(eye.Length()) || eye.Length()<=1.f)return false;
    const auto up=eye.Normalized();
    auto forward=look-up*look.Dot(up);
    if(forward.Dot(forward)<.001f)forward=up.Cross(std::abs(up.z)>.85f?Math::Vector3{0,1,0}:Math::Vector3{0,0,1});
    float pitch=std::asin(std::clamp(look.Dot(up),-.99f,.99f));
    if(planetOverview){
        forward=planetOverview->screenUp;
        eye=up*std::min(eye.Length(),map->mPlanetRadius*1.18f);
        pitch=-.24f;
    }
    stopPlanetOverview();
    stopWildlife();
    galaxy_surface::releaseCamera();
    surfaceFlight=SurfaceFlight{eye,up,forward.Normalized(),pitch,
        25.f,map->mPlanetRadius,viewer->GetNearPlane(),manager->GetActiveCameraID()};
    if(manager->SetActiveCameraByID(freeCamera))return true;
    surfaceFlight.reset();
    return false;
}
bool updatePlanetOverview(const game_window::PointerInput& input,bool fromLanding=false){
    if(liftDeadline || (landingTarget && !fromLanding) || surfaceFlight || wildlifeSubject ||
       galaxy_surface::cameraActive() || galaxy_wildlife_view::cameraActive()){
        stopPlanetOverview();
        return false;
    }
    auto* manager=GameModeManager.GetCameraManager();
    auto* viewer=manager?manager->GetViewer():nullptr;
    if(!viewer)return false;
    const bool starting=!planetOverview || manager->GetActiveCameraID()!=overviewCamera;
    if(starting){
        auto* terrain=activeTerrain();
        const auto* map=terrain?terrain->GetTerrainMapSet():nullptr;
        if(!map || !std::isfinite(map->mPlanetRadius) || map->mPlanetRadius<=1.f)return false;
        const float radius=map->mPlanetRadius;
        Math::Vector3 eye=Math::Vector3{.82f,.47f,.33f}.Normalized()*(radius*2.15f);
        if(!fromLanding){
            const auto viewport=viewer->GetViewport();
            Math::Vector3 look;
            if(!viewer->GetCameraToPoint(float(viewport.Width)*.5f,float(viewport.Height)*.5f,eye,look) ||
               !std::isfinite(eye.Length()) || eye.Length()<=1.f)return false;
        }
        const auto radial=eye.Normalized();
        const Math::Vector3 pole=std::abs(radial.z)>.98f?Math::Vector3{0,1,0}:Math::Vector3{0,0,1};
        planetOverview=PlanetOverview{radial,(pole-radial*pole.Dot(radial)).Normalized(),radius,
            std::clamp(eye.Length(),radius*2.15f,radius*4.5f),viewer->GetNearPlane(),manager->GetActiveCameraID()};
        if(!manager->SetActiveCameraByID(overviewCamera)){planetOverview.reset();return false;}
        trace("atlas-planet-overview-started");
    }
    auto& overview=*planetOverview;
    if(input.deltaX || input.deltaY)
        galaxy_camera::orbit(overview.radial,overview.screenUp,input.deltaX,input.deltaY);
    if(input.wheel)
        overview.distance=std::clamp(overview.distance*std::pow(.88f,input.wheel),
            overview.radius*1.16f,overview.radius*4.5f);
    if(starting)PlanetObserver::apply(viewer);
    return starting;
}
void updateColonyOrbiter(float dt){
    const auto entry=selected?atlas.find(*selected):atlas.end();
    if(!planetOverview || entry==atlas.end() || !entry->second.population.count ||
       entry->second.destroyed || entry->second.lineage.stage!=evolution::Stage::Space){
        if(orbiterRequested)clearColonyOrbiter();
        return;
    }
    if(!shipModels)return;
    if(!orbiterRequested){
        orbiterRequested=true;
        constexpr uint32_t longTail=0xbef6797b;
        colonyOrbiter=shipModels->CreateModel(longTail,GroupIDs::UfoModels);
        if(!colonyOrbiter)return;
        shipModels->StallUntilLoaded(colonyOrbiter.get());
        const auto& bounds=shipModels->GetBoundingBox(colonyOrbiter.get());
        orbiterRadius=(bounds.upper-bounds.GetCenter()).Length();
        if(!std::isfinite(orbiterRadius) || orbiterRadius<=.001f){clearColonyOrbiter();orbiterRequested=true;return;}
        trace("atlas-colony-orbiter-loaded");
    }
    if(!colonyOrbiter)return;
    if(playing && overlay==season_view::AtlasOverlay::None)orbitalPhase+=dt*.19f;
    const float radius=planetOverview->radius;
    const Math::Vector3 radial{std::cos(orbitalPhase),.8f*std::sin(orbitalPhase),.6f*std::sin(orbitalPhase)};
    const auto position=radial*(radius*1.25f);
    colonyOrbiter->SetTransform(Transform().SetOffset(position).SetScale(radius*.048f/orbiterRadius));
    shipModels->SetInWorld(colonyOrbiter.get(),true);
}
void releasePresentation(){
    if(hudLease){
        constexpr int layer=int(Graphics::LayerIndices::UI);
        if(!Renderer.Layer(layer))Renderer.RegisterLayer(hudLease.get(),layer,hudFlags);
        hudLease=nullptr;
    }
    restoreUfo();
}
void takePresentation(){
    constexpr int layer=int(Graphics::LayerIndices::UI);
    if(auto current=Renderer.Layer(layer)){
        hudLease=current;hudFlags=0;
        for(int i=0;i<Renderer.NumLayers();++i){
            const auto& slot=Renderer.LayerInfoAtIndex(i);
            if(slot.mIndex==layer){hudFlags=slot.mFlags;break;}
        }
        Renderer.UnregisterLayer(layer);
    }
    auto* ufo=Simulator::cSimulatorPlayerUFO::Get();
    auto* ship=ufo?ufo->GetUFO():nullptr;
    auto* model=ship?ship->GetModel():nullptr;
    if(model && model!=hiddenShip.get()){
        restoreUfo();
        hiddenShip=model;shipModels=ship->GetModelWorld();wasVisible=model->IsVisible();
        if(shipModels)shipModels->SetEffectsRunning(model,false,true);
    }
    if(hiddenShip && shipModels && hiddenShip->IsVisible()){
        shipModels->SetEffectsRunning(hiddenShip.get(),false,true);
        shipModels->SetInWorld(hiddenShip.get(),false);
    }
}
void closeHistory(){
    takePresentation();
    native_menu::closeHistory();
    historyReady=historyClosePressed=false;
    historyDeadline=0;
    overlay=season_view::AtlasOverlay::None;
    trace("atlas-native-history-closed");
}
std::wstring wide(const eastl::string16& value){return {value.begin(),value.end()};}
std::string utf8(const std::wstring& value){
    if(value.empty())return {};
    const int size=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,value.data(),int(value.size()),nullptr,0,nullptr,nullptr);
    std::string result(size,'\0');
    if(size)WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,value.data(),int(value.size()),result.data(),size,nullptr,nullptr);
    return result;
}
std::wstring fromUtf8(const std::string& value){
    if(value.empty())return {};
    const int size=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,value.data(),int(value.size()),nullptr,0);
    std::wstring result(size,L'\0');
    if(size)MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,value.data(),int(value.size()),result.data(),size);
    return result;
}
bool load(){
    std::error_code error;
    const bool exists=std::filesystem::exists(saveFile,error);
    if(error || !exists)return !error;
    std::ifstream in(saveFile);
    std::map<uint32_t,World> loaded;
    std::string format;
    unsigned count;
    if(!(in>>format>>count))return false;
    using galaxy_stage::AtlasSchema;
    const auto version=galaxy_stage::readAtlasSchema(format);
    if(version==AtlasSchema::Invalid)return false;
    const bool extended=version>=AtlasSchema::Lineages,cosmic=version>=AtlasSchema::Galaxies;
    const bool diverse=version>=AtlasSchema::Ecosystems,hasStaff=version>=AtlasSchema::StaffOfLife;
    const bool spatial=version>=AtlasSchema::Sectors,hasFounder=version>=AtlasSchema::PlayerFounders;
    std::set<std::pair<uint32_t,uint32_t>> loadedContacts;
    std::vector<Galaxy> loadedGalaxies;
    std::set<uint32_t> loadedRoots;
    for(unsigned i=0;i<count;++i){
        uint32_t id;
        World world;
        std::string name;
        auto& p=world.population;
        if(!(in>>id>>std::quoted(name)>>world.climate.temperature>>world.climate.atmosphere>>
             world.plants>>world.species.instanceID>>world.species.typeID>>world.species.groupID>>
             p.count>>p.adaptations>>p.traits.temperature>>p.traits.mobility>>p.stress>>world.generation) ||
           name.size()>512 || !ecology::normalized(world.climate.temperature) ||
           !ecology::normalized(world.climate.atmosphere) || !ecology::valid(p,selection::maximumPopulation) ||
           (world.species.instanceID && world.species.typeID!=TypeIDs::crt) ||
           (!world.species.instanceID && (p.count || world.generation)))return false;
        if(extended){
            unsigned stage,cell;
            auto& line=world.lineage;
            if(!(in>>world.water>>stage>>line.progress>>line.turns>>line.fromCell>>line.founder>>
                    line.exchanges>>line.settlements>>cell) ||
               !ecology::normalized(world.water) || cell>unsigned(evolution::Seed::Thermal))return false;
            line.stage=evolution::Stage(stage);
            if(!evolution::valid(line))return false;
            world.cell=evolution::Seed(cell);
        }else world.lineage.founder=id;
        if(cosmic && !(in>>world.galaxy))return false;
        if(diverse){
            auto& ecosystem=world.ecosystem;
            if(!(in>>ecosystem.random))return false;
            const bool edits=version>=AtlasSchema::EditedBranches;
            if(edits){
                unsigned branches;
                if(!(in>>branches) || branches<selection::founderCount || branches>selection::maximumBranches)return false;
                ecosystem.branches.resize(branches);
            }
            for(auto& branch:ecosystem.branches){
                unsigned stage;
                if(!(in>>branch.count>>branch.temperature>>branch.cooperation>>stage>>branch.progress))return false;
                branch.stage=evolution::Stage(stage);
                if(edits){
                    unsigned seed;
                    auto& a=branch.cellModel;
                    auto& b=branch.landModel;
                    if(!(in>>seed>>branch.speed>>branch.attack>>a.instance>>a.type>>a.group>>b.instance>>b.type>>b.group) ||
                       seed>unsigned(evolution::Seed::Thermal) ||
                       (a.instance && a.type!=TypeIDs::cll) || (b.instance && b.type!=TypeIDs::crt))return false;
                    branch.seed=evolution::Seed(seed);
                    if(version>=AtlasSchema::Habitats &&
                       (!(in>>branch.color) || (branch.color && (branch.color>>24)!=0xff)))return false;
                }
            }
            if(!selection::valid(ecosystem) ||
                (world.lineage.fromCell?selection::population(ecosystem)!=p.count:ecosystem.random!=0))return false;
            if(version>=AtlasSchema::PlayerHerd){
                unsigned slot;
                if(!(in>>slot) || slot>ecosystem.branches.size())return false;
                if(slot){
                    if(!world.lineage.fromCell || !ecosystem.branches[slot-1].count)return false;
                    world.playerHerd=slot-1;
                }
            }
            if(const auto lead=world.playerHerd?world.playerHerd:selection::leader(ecosystem);lead &&
               (ecosystem.branches[*lead].seed!=world.cell || ecosystem.branches[*lead].stage!=world.lineage.stage ||
                ecosystem.branches[*lead].progress!=world.lineage.progress))return false;
        }else if(world.lineage.fromCell){
            world.ecosystem.random=id?id:1;
            world.ecosystem.branches[unsigned(world.cell)]={p.count,p.traits.temperature,.5f,
                world.lineage.stage,world.lineage.progress,world.cell};
        }
        if(hasStaff && !(in>>world.staffOfLife))return false;
        if(hasFounder){
            if(!(in>>world.playerFounded))return false;
        }else world.playerFounded=world.lineage.fromCell && world.lineage.founder==id;
        if(version>=AtlasSchema::Habitats && !(in>>world.builtAtlasTribe))return false;
        if(version>=AtlasSchema::Settlements && !(in>>world.builtAtlasCity))return false;
        if(version>=AtlasSchema::DestroyedWorlds && !(in>>world.destroyed))return false;
        if(version>=AtlasSchema::CreatedWorlds){
            bool created;
            if(!(in>>created))return false;
            if(created){
                world.design.emplace();
                if(!planet_design::read(in,*world.design))return false;
            }
        }
        if(version>=AtlasSchema::FoodWebs){
            bool enabled;
            if(!(in>>enabled))return false;
            if(enabled){
                auto& web=world.foodWeb.emplace();
                if(!(in>>web.plants>>web.herbivores>>web.predators>>web.adaptation>>web.supplies) || !food::valid(web))
                    return false;
            }
            unsigned entries;
            std::string report;
            if(!(in>>std::quoted(report)>>entries) || report.size()>512 || entries>journalCapacity)return false;
            world.foodReport=fromUtf8(report);
            for(unsigned j=0;j<entries;++j){
                std::string event;
                if(!(in>>std::quoted(event)) || event.empty() || event.size()>512)return false;
                auto decoded=fromUtf8(event);
                if(decoded.empty())return false;
                world.journal.push_back(std::move(decoded));
            }
            if(!(in>>entries) || entries>wildlifeSightingCapacity)return false;
            for(unsigned j=0;j<entries;++j){
                ResourceKey key;
                unsigned activity;
                if(!(in>>key.instanceID>>key.typeID>>key.groupID>>activity) || !key.instanceID || key.typeID!=TypeIDs::crt ||
                   activity>unsigned(WildlifeActivity::Dead) ||
                   !world.wildlifeSightings.emplace(key,WildlifeActivity(activity)).second)return false;
            }
        }else if(world.staffOfLife)world.foodWeb=food::initial(world.plants,world.plants);
        if(version>=AtlasSchema::WildlifeRoster){
            for(auto* roster:{&world.floraRoster,&world.faunaRoster}){
                unsigned entries;
                if(!(in>>entries) || entries>nativeSpeciesCapacity)return false;
                roster->resize(entries);
                for(auto& key:*roster)
                    if(!(in>>key.instanceID>>key.typeID>>key.groupID))return false;
            }
        }
        if(version>=AtlasSchema::WildlifeIndividuals){
            bool managed;
            if(!(in>>managed))return false;
            if(managed){
                if(!world.foodWeb || world.faunaRoster.empty())return false;
                auto& habitat=world.wildlifeHabitat.emplace();
                auto& center=habitat.center;
                if(!(in>>center.x>>center.y>>center.z) || !std::isfinite(center.Dot(center)) ||
                   std::abs(center.Dot(center)-1.f)>.01f || !wildlife::read(in,habitat.population) ||
                   !wildlife::matches(habitat.population,*world.foodWeb))return false;
                for(const auto& actor:habitat.population.animals)
                    if(actor.species>=world.faunaRoster.size() || !world.faunaRoster[actor.species].instanceID)return false;
            }
        }
        if(version>=AtlasSchema::ObservedEvents){
            std::string sceneEvent,deathReport;
            auto& society=world.society;
            auto& cargo=society.shipment;
            unsigned kind;
            bool flying;
            if(!(in>>std::quoted(sceneEvent)>>std::quoted(deathReport)>>world.oceanFood>>world.oceanMeal>>
               world.landFed>>society.founded) || sceneEvent.size()>512 || deathReport.size()>512 ||
               world.oceanFood>ocean::maximumFood || world.oceanMeal>ocean::maximumFood)return false;
            for(auto& community:society.communities)
                if(!(in>>community.food>>community.materials))return false;
            if(!(in>>kind>>cargo.from>>cargo.amount>>society.foodDeliveries>>society.materialDeliveries>>flying) ||
               kind>unsigned(society::Cargo::Materials))return false;
            cargo.cargo=society::Cargo(kind);
            if(!society::valid(society))return false;
            if(flying){
                auto& flight=world.flight.emplace();
                flight.origin=id;
                if(!(in>>flight.destination>>flight.elapsed) || !expedition::valid(flight))return false;
            }
            bool customPlants;
            if(!(in>>world.provisionalWildlifeGround>>customPlants) ||
               (world.provisionalWildlifeGround && !world.wildlifeHabitat))return false;
            if(customPlants){
                if(!world.foodWeb || world.floraRoster.size()>species_habitat::maximumPlantSpecies)return false;
                auto& stocks=world.plantStocks.emplace();
                for(size_t slot=0;slot<world.floraRoster.size();++slot){
                    auto& stock=stocks[slot];
                    unsigned profile;
                    if(!(in>>profile>>stock.biomass) || profile>unsigned(species_habitat::Profile::Synthetic) ||
                       (stock.biomass && !world.floraRoster[slot].instanceID))return false;
                    stock.profile=species_habitat::Profile(profile);
                }
                if(!species_habitat::valid(stocks) || species_habitat::biomass(stocks)!=world.foodWeb->plants)return false;
            }
            for(size_t slot=0;slot<world.faunaRoster.size();++slot){
                unsigned profile;
                if(!(in>>profile) || profile>unsigned(species_habitat::Profile::Synthetic))return false;
                world.faunaProfiles[slot]=species_habitat::Profile(profile);
            }
            world.sceneEvent=fromUtf8(sceneEvent);
            world.deathReport=fromUtf8(deathReport);
        }
        if(!world.lineage.fromCell && p.count>selection::habitatCapacity)return false;
        if(version<AtlasSchema::EditedBranches && world.lineage.fromCell && world.lineage.stage!=evolution::Stage::Cell){
            if(const auto lead=selection::leader(world.ecosystem);lead && world.species.instanceID){
                auto& branch=world.ecosystem.branches[*lead];
                if(world.species!=galaxy_surface::landModel(branch))
                    branch.landModel={world.species.instanceID,world.species.typeID,world.species.groupID};
            }
        }
        world.name=fromUtf8(name);
        if(world.name.empty())return false;
        if(world.design)world.design->name=world.name;
        if(!loaded.emplace(id,std::move(world)).second)return false;
    }
    if(extended){
        unsigned relations;
        if(!(in>>relations))return false;
        for(unsigned i=0;i<relations;++i){
            uint32_t a,b;
            if(!(in>>a>>b) || a>=b || !loaded.count(a) || !loaded.count(b) ||
               !loadedContacts.emplace(a,b).second)return false;
        }
    }
    if(cosmic){
        unsigned count;
        if(!(in>>count) || !count || count>galaxySaveCapacity)return false;
        for(unsigned i=0;i<count;++i){
            Galaxy galaxy;
            std::string name;
            if(!(in>>galaxy.root>>std::quoted(name)) || name.size()>240 || !loadedRoots.insert(galaxy.root).second)return false;
            if(spatial && (!(in>>galaxy.sector.x>>galaxy.sector.y) ||
               galaxy.sector.x<-10001 || galaxy.sector.x>10001 || galaxy.sector.y<-10001 || galaxy.sector.y>10001))return false;
            galaxy.name=fromUtf8(name);
            if(galaxy.name.empty())return false;
            loadedGalaxies.push_back(std::move(galaxy));
        }
        for(const auto& [id,world]:loaded)
            if(!loadedRoots.count(world.galaxy))return false;
    }
    if(in>>format)return false;
    std::set<uint32_t> destinations;
    for(const auto& [id,world]:loaded)
        if(world.flight && (!loaded.count(world.flight->destination) || !destinations.insert(world.flight->destination).second))
            return false;
    atlas=std::move(loaded);
    contacts=std::move(loadedContacts);
    galaxies=std::move(loadedGalaxies);
    return true;
}
bool save(){
    if(saveBlocked || saveFile.empty())return false;
    auto temporary=saveFile;
    temporary+=L".tmp";
    std::ofstream out(temporary,std::ios::trunc);
    out<<galaxy_stage::atlasMagic<<unsigned(galaxy_stage::currentAtlasSchema)<<' '<<atlas.size()<<'\n'<<std::setprecision(9);
    for(const auto& [id,world]:atlas){
        const auto& p=world.population;
        out<<id<<' '<<std::quoted(utf8(world.name))<<' '<<world.climate.temperature<<' '<<world.climate.atmosphere<<' '
           <<world.plants<<' '<<world.species.instanceID<<' '<<world.species.typeID<<' '<<world.species.groupID
           <<' '<<p.count<<' '<<p.adaptations<<' '<<p.traits.temperature<<' '<<p.traits.mobility<<' '
           <<p.stress<<' '<<world.generation<<' '<<world.water<<' '<<unsigned(world.lineage.stage)
           <<' '<<world.lineage.progress<<' '<<world.lineage.turns<<' '<<world.lineage.fromCell<<' '<<world.lineage.founder
           <<' '<<world.lineage.exchanges<<' '<<world.lineage.settlements<<' '<<unsigned(world.cell)<<' '<<world.galaxy
           <<' '<<world.ecosystem.random<<' '<<world.ecosystem.branches.size();
        for(const auto& branch:world.ecosystem.branches){
            out<<' '<<branch.count<<' '<<branch.temperature<<' '<<branch.cooperation
               <<' '<<unsigned(branch.stage)<<' '<<branch.progress<<' '<<unsigned(branch.seed)
               <<' '<<branch.speed<<' '<<branch.attack;
            for(const auto& asset:{branch.cellModel,branch.landModel})out<<' '<<asset.instance<<' '<<asset.type<<' '<<asset.group;
            out<<' '<<branch.color;
        }
        out<<' '<<(world.playerHerd?*world.playerHerd+1:0);
        out<<' '<<world.staffOfLife<<' '<<world.playerFounded<<' '<<world.builtAtlasTribe<<' '<<world.builtAtlasCity
           <<' '<<world.destroyed<<' '<<world.design.has_value();
        if(world.design)planet_design::write(out,*world.design);
        out<<' '<<world.foodWeb.has_value();
        if(world.foodWeb){
            const auto& web=*world.foodWeb;
            out<<' '<<web.plants<<' '<<web.herbivores<<' '<<web.predators<<' '<<web.adaptation<<' '<<web.supplies;
        }
        out<<' '<<std::quoted(utf8(world.foodReport))<<' '<<world.journal.size();
        for(const auto& event:world.journal)out<<' '<<std::quoted(utf8(event));
        out<<' '<<world.wildlifeSightings.size();
        for(const auto& [key,activity]:world.wildlifeSightings)
            out<<' '<<key.instanceID<<' '<<key.typeID<<' '<<key.groupID<<' '<<unsigned(activity);
        for(const auto* roster:{&world.floraRoster,&world.faunaRoster}){
            out<<' '<<roster->size();
            for(const auto& key:*roster)out<<' '<<key.instanceID<<' '<<key.typeID<<' '<<key.groupID;
        }
        out<<' '<<world.wildlifeHabitat.has_value();
        if(world.wildlifeHabitat){
            const auto& habitat=*world.wildlifeHabitat;
            out<<' '<<habitat.center.x<<' '<<habitat.center.y<<' '<<habitat.center.z<<' ';
            if(!world.foodWeb || !wildlife::matches(habitat.population,*world.foodWeb) ||
               std::any_of(habitat.population.animals.begin(),habitat.population.animals.end(),[&](const auto& actor){
                   return actor.species>=world.faunaRoster.size() || !world.faunaRoster[actor.species].instanceID;
               }) || !wildlife::write(out,habitat.population))out.setstate(std::ios::failbit);
        }
        const auto& society=world.society;
        const auto& cargo=society.shipment;
        out<<' '<<std::quoted(utf8(world.sceneEvent))<<' '<<std::quoted(utf8(world.deathReport))<<' '<<world.oceanFood
           <<' '<<world.oceanMeal<<' '<<world.landFed<<' '<<society.founded;
        for(const auto& community:society.communities)out<<' '<<community.food<<' '<<community.materials;
        out<<' '<<unsigned(cargo.cargo)<<' '<<cargo.from<<' '<<cargo.amount<<' '<<society.foodDeliveries
           <<' '<<society.materialDeliveries<<' '<<world.flight.has_value();
        if(world.flight)out<<' '<<world.flight->destination<<' '<<world.flight->elapsed;
        out<<' '<<world.provisionalWildlifeGround<<' '<<world.plantStocks.has_value();
        if(world.plantStocks){
            if(world.floraRoster.size()>world.plantStocks->size() || !world.foodWeb ||
               species_habitat::biomass(*world.plantStocks)!=world.foodWeb->plants)out.setstate(std::ios::failbit);
            else for(size_t slot=0;slot<world.floraRoster.size();++slot){
                const auto& stock=(*world.plantStocks)[slot];
                out<<' '<<unsigned(stock.profile)<<' '<<stock.biomass;
            }
        }
        for(size_t slot=0;slot<world.faunaRoster.size();++slot)out<<' '<<unsigned(world.faunaProfiles[slot]);
        out<<'\n';
    }
    out<<contacts.size()<<'\n';
    for(const auto& [a,b]:contacts)out<<a<<' '<<b<<'\n';
    out<<galaxies.size()<<'\n';
    for(const auto& galaxy:galaxies)
        out<<galaxy.root<<' '<<std::quoted(utf8(galaxy.name))<<' '<<galaxy.sector.x<<' '<<galaxy.sector.y<<'\n';
    out.close();
    if(out && MoveFileExW(temporary.c_str(),saveFile.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)){
        wildlifeDirty=false;
        return true;
    }
    notice=L"Не удалось сохранить Атлас.";
    playing=false;
    trace("atlas-save-failed");
    return false;
}
bool rocky(const cPlanetRecord& record){
    using Simulator::PlanetType;
    const auto world=atlas.find(record.mKey.internalValue);
    return record.mType>=PlanetType::T0 && record.mType<=PlanetType::T3 && !record.IsDestroyed() &&
        (world==atlas.end() || !world->second.destroyed);
}
void markNativeDestroyed(cPlanetRecord& record){
    // Spore still uses a home record to resume the native save behind this stage.
    if(record.mbHomeWorld)return;
    const auto* home=Simulator::GetPlayerHomePlanet();
    if(!home || record.mKey!=home->mKey)record.mFlags|=Simulator::kPlanetFlagIsDestroyed;
}
bool observedRocky(cPlanetRecord& record){
    const auto world=atlas.find(record.mKey.internalValue);
    if(world!=atlas.end() && world->second.destroyed)markNativeDestroyed(record);
    return rocky(record);
}
std::wstring worldName(const cPlanetRecord& record){
    return record.mName.empty()?L"Безымянный мир":wide(record.mName);
}
float nativeScore(float value){return ecology::normalized(value)?value:.5f;}
World snapshot(const cPlanetRecord& record){
    World world;
    world.name=worldName(record);
    world.climate={nativeScore(record.mTemperatureScore),nativeScore(record.mAtmosphereScore)};
    world.plants=unsigned(record.mPlantSpecies.size());
    world.water=nativeScore(record.mWaterScore);
    world.galaxy=activeGalaxy;
    return world;
}
void destroyOrbitalPlanet(uint32_t target){
    auto* star=Simulator::GetActiveStar();
    auto* system=Simulator::GetActiveStarRecord();
    if(saveBlocked || Simulator::GetCurrentContext()!=SpaceContext::SolarSystem ||
       !system || !star || !star->mpSolarSystem){
        notice=L"Уничтожение отменено. Откройте систему выбранной планеты.";
        return;
    }
    for(const auto& planet:star->mpSolarSystem->mPlanets){
        if(!planet || !planet->mpPlanetRecord || planet->mpPlanetRecord->mKey.internalValue!=target)continue;
        auto& record=*planet->mpPlanetRecord;
        if(!rocky(record))break;

        auto [entry,inserted]=atlas.try_emplace(target,snapshot(record));
        auto previous=entry->second;
        auto& world=entry->second;
        if(world.population.count || (world.foodWeb && (world.foodWeb->herbivores || world.foodWeb->predators)))
            publishDeath(world,L"Жизнь погибла при уничтожении планеты.");
        world.destroyed=true;
        world.population={};
        world.playerHerd.reset();
        world.ecosystem={};
        world.society={};
        world.foodWeb.reset();
        world.wildlifeHabitat.reset();
        world.plantStocks.reset();
        world.provisionalWildlifeGround=false;
        world.staffOfLife=false;
        if(!save()){
            if(inserted)atlas.erase(entry);
            else world=std::move(previous);
            return;
        }

        const auto position=planet->GetPosition();
        const float radius=planet->mpSolarHitSphere?planet->mpSolarHitSphere->mRadius:planet->mPlanetScale;
        orbitalBlast=OrbitalBlast{system->mKey.internalValue,{position.x,position.y,position.z},
            std::max(.05f,radius),GetTickCount64()};
        markNativeDestroyed(record);
        planet->SetRepresentationMode(Simulator::PlanetRepresentationMode::Nothing);
        terraforming=false;
        notice=L"Планета «"+world.name+L"» уничтожена.";
        trace("atlas-planet-destroyed");
        return;
    }
    notice=L"Уничтожение отменено. Выбранная планета недоступна.";
}
void findWorlds(SpaceContext context){
    worlds.clear();
    if(borrowedSurface && context==SpaceContext::Planet){
        if(auto* record=Simulator::GetActivePlanetRecord();record && observedRocky(*record))
            worlds.push_back({record->mKey.internalValue,record});
    }else if(context==SpaceContext::Galaxy){
        return;
    }else if(auto* star=Simulator::GetActiveStar();star && star->mpSolarSystem){
        for(const auto& planet:star->mpSolarSystem->mPlanets){
            if(!planet || !planet->mpPlanetRecord)continue;
            auto* record=planet->mpPlanetRecord.get();
            if(observedRocky(*record) || (record->mType==Simulator::PlanetType::GasGiant && !record->IsDestroyed()))
                worlds.push_back({record->mKey.internalValue,record});
            else if(const auto world=atlas.find(record->mKey.internalValue);
                world!=atlas.end() && world->second.destroyed &&
                planet->mGraphicRepresentationMode!=Simulator::PlanetRepresentationMode::Nothing)
                planet->SetRepresentationMode(Simulator::PlanetRepresentationMode::Nothing);
        }
    }

    if(!viewingColony && std::none_of(worlds.begin(),worlds.end(),[](const auto& choice){return selected==choice.id;}))
        selected=worlds.empty()?std::nullopt:std::optional<uint32_t>{worlds.front().id};
    previousContext=context;
}
cPlanetRecord* selectedRecord(){
    for(const auto& choice:worlds)if(selected==choice.id)return choice.record;
    return nullptr;
}
const World* selectedWorld(){
    if(!selected)return nullptr;
    const auto item=atlas.find(*selected);
    return item==atlas.end()?nullptr:&item->second;
}
World* editWorld(){
    if(!selected || saveBlocked)return nullptr;
    const auto item=atlas.find(*selected);
    if(item!=atlas.end())return &item->second;
    auto* record=selectedRecord();
    if(!record || !rocky(*record))return nullptr;
    return &atlas.emplace(*selected,snapshot(*record)).first->second;
}
std::wstring assetName(const ResourceKey& key,const wchar_t* unnamed=L"Вид из редактора"){
    cAssetMetadataPtr metadata;
    if(Pollinator::GetMetadata(key.instanceID,key.groupID,metadata) && metadata && !metadata->mName.empty())
        return wide(metadata->mName);
    return unnamed;
}
ResourceKey creatureKey(ResourceKey key){
    if(!key.instanceID)return {};
    key.typeID=TypeIDs::crt;
    if(ResourceManager.GetResource(key))return key;
    const auto model=key.WithType(TypeIDs::bem);
    return key.groupID==GroupIDs::CreatureModels && ResourceManager.GetResource(model)?key:ResourceKey{};
}
const wchar_t* dietLabel(const ResourceKey& key){
    auto* species=Editors::cSpeciesManager::Get();
    const auto* profile=species?species->GetSpeciesProfile(key):nullptr;
    const auto role=galaxy_native_herds::diet(profile);
    if(!role)return L"Рацион неизвестен";
    if(profile->mMouthCarnivorous && profile->mMouthHerbivorous)return L"Всеядное";
    return *role==food::Animal::Herbivore?L"Травоядное":L"Хищник";
}
std::wstring recentWildlife(const World& world,ResourceKey key){
    key.typeID=TypeIDs::crt;
    if(world.wildlifeHabitat){
        unsigned count=0;
        for(const auto& animal:world.wildlifeHabitat->population.animals){
            const auto& model=world.faunaRoster[animal.species];
            if(model.instanceID==key.instanceID && model.groupID==key.groupID)++count;
        }
        return std::to_wstring(count)+L" особей в пищевой сети";
    }
    const auto entry=world.wildlifeSightings.find(key);
    if(entry==world.wildlifeSightings.end())return {};
    switch(entry->second){
    case WildlifeActivity::Seen:return L"видели на поверхности";
    case WildlifeActivity::Moving:return L"видели в движении";
    case WildlifeActivity::Dead:return L"наблюдали гибель особи";
    }
    return {};
}
evolution::Stage nativeStage(const cPlanetRecord& record){
    using Simulator::TechLevel;
    if(record.mTechLevel==TechLevel::Empire)return evolution::Stage::Space;
    if(record.mTechLevel>=TechLevel::City)return evolution::Stage::Civilization;
    return record.mTechLevel==TechLevel::Tribe?evolution::Stage::Tribe:evolution::Stage::Creature;
}
ResourceKey nativeSpecies(cPlanetRecord& record){
    if(record.mTechLevel>=Simulator::TechLevel::Tribe)
        if(const auto resident=creatureKey(record.GetCitizenSpeciesKey());resident.instanceID)return resident;
    for(const auto& animal:record.mAnimalSpecies)
        if(const auto resident=creatureKey(animal);resident.instanceID)return resident;
    return {};
}
bool abandonedSettlement(const World& world,const cPlanetRecord& record){
    using evolution::Stage;
    if(record.mbHomeWorld)return false;
    const auto stage=nativeStage(record);
    const bool city=stage>=Stage::Civilization;
    const bool owned=city?(world.builtAtlasCity || world.builtAtlasTribe):stage==Stage::Tribe && world.builtAtlasTribe;
    return galaxy_stage::settlementAbandoned(owned,world.population.count,world.lineage.stage,
        city?Stage::Civilization:Stage::Tribe);
}
void updateSettlementVisibility(bool restore=false){
    const auto* record=Simulator::GetCurrentContext()==SpaceContext::Planet?Simulator::GetActivePlanetRecord():nullptr;
    const auto planet=record?std::optional<uint32_t>{record->mKey.internalValue}:std::nullopt;
    if(planet!=hiddenSettlementPlanet){
        hiddenSettlementModels.clear();
        hiddenSettlementPlanet=planet;
    }
    if(!record)return;
    const auto world=atlas.find(*planet);
    const bool hide=!restore && world!=atlas.end() && abandonedSettlement(world->second,*record);
    if(!hide && hiddenSettlementModels.empty())return;
    const bool city=nativeStage(*record)>=evolution::Stage::Civilization;
    std::set<Graphics::Model*> hiddenThisFrame;
    const auto updateModel=[&](auto& actor,bool resident){
        auto* model=actor.GetModel();
        auto* modelWorld=model?model->GetModelWorld():nullptr;
        if(!modelWorld)return;
        if(hide && resident){
            if(model->IsVisible() && modelWorld->SetInWorld(model,false))
                hiddenSettlementModels.try_emplace(model,model);
            if(hiddenSettlementModels.count(model))hiddenThisFrame.insert(model);
        }else if((!hide || !resident) && hiddenSettlementModels.erase(model)){
            modelWorld->SetInWorld(model,true);
        }
    };
    for(const auto& citizen:Simulator::GetData<Simulator::cCreatureCitizen>().data)
        if(citizen)updateModel(*citizen,city?bool(citizen->mpOwnerCity):bool(citizen->mpOwnerTribe));
    if(city || !hide)
        for(const auto& vehicle:Simulator::GetData<Simulator::cVehicle>().data)
            if(vehicle)updateModel(*vehicle,city && vehicle->mpNearestCity &&
                vehicle->GetGameDataOwner()==vehicle->mpNearestCity.get());
    for(auto it=hiddenSettlementModels.begin();it!=hiddenSettlementModels.end();){
        if(!hiddenThisFrame.count(it->first))it=hiddenSettlementModels.erase(it);
        else ++it;
    }
}
ResourceKey nativeLandResident(const World& world,cPlanetRecord& record){
    if(nativeStage(record)<evolution::Stage::Tribe || abandonedSettlement(world,record))return {};
    return nativeSpecies(record);
}
bool needsPopulationView(const World& world,cPlanetRecord& record){
    const auto stage=nativeStage(record);
    if(stage>=evolution::Stage::Tribe && world.lineage.fromCell){
        const auto exclusion=nativeLandResident(world,record);
        return std::any_of(world.ecosystem.branches.begin(),world.ecosystem.branches.end(),[&](const selection::Branch& branch){
            const auto model=galaxy_surface::landModel(branch);
            return branch.count && branch.stage!=evolution::Stage::Cell && model.instanceID && model!=exclusion;
        });
    }
    return galaxy_stage::needsPopulationView(world.lineage.stage,stage,world.population.count,world.species==nativeSpecies(record));
}
std::optional<unsigned> findLivingWildlifeSpecies(const World& world,const ResourceKey& key){
    for(unsigned i=0;i<world.faunaRoster.size();++i){
        const auto& candidate=world.faunaRoster[i];
        if(candidate.instanceID==key.instanceID && candidate.groupID==key.groupID &&
           std::any_of(world.wildlifeHabitat->population.animals.begin(),world.wildlifeHabitat->population.animals.end(),
               [i](const auto& animal){return animal.species==i;}))return i;
    }
    return {};
}
bool focusManagedWildlife(const World& world,const ResourceKey& key={}){
    if(!world.wildlifeHabitat)return false;
    const auto slot=key.instanceID?findLivingWildlifeSpecies(world,key):std::optional<unsigned>{};
    if(key.instanceID && !slot)return false;
    const auto& actors=world.wildlifeHabitat->population.animals;
    if(std::none_of(actors.begin(),actors.end(),[&](const auto& actor){return !slot || actor.species==*slot;}) ||
       !galaxy_wildlife_view::canFocus(key))return false;
    stopWildlife();
    stopPlanetOverview();
    stopSurfaceFlight();
    galaxy_surface::releaseCamera();
    return galaxy_wildlife_view::focus(slot);
}
std::optional<Math::Vector3> wildlifeGround(const Terrain::cTerrainMapSet& map){
    const float water=map.GetWaterHeight();
    if(!std::isfinite(water) || !std::isfinite(map.mPlanetRadius) || map.mPlanetRadius<=1.f)return {};
    if(auto* ship=Simulator::GetPlayerUFO()){
        const auto position=ship->GetPosition();
        const auto radius=position.Length();
        if(std::isfinite(radius) && radius>1.f){
            const auto direction=position/radius;
            if(map.GetHeight(direction)>water+5.f)return direction;
        }
    }
    constexpr unsigned samples=72;
    for(unsigned i=0;i<samples;++i){
        const float z=1.f-(float(i)+.5f)*2.f/float(samples);
        const float ring=std::sqrt(1.f-z*z),angle=float(i)*2.3999632f;
        const Math::Vector3 direction{ring*std::cos(angle),ring*std::sin(angle),z};
        if(map.GetHeight(direction)>water+5.f)return direction;
    }
    return {};
}
bool assignHabitatSpecies(const World& world,wildlife::State& population){
    std::vector<unsigned> herbivores,predators,usable;
    auto* species=Editors::cSpeciesManager::Get();
    for(unsigned i=0;i<world.faunaRoster.size();++i){
        const auto key=creatureKey(world.faunaRoster[i]);
        if(!key.instanceID)continue;
        usable.push_back(i);
        if(const auto role=galaxy_native_herds::diet(species?species->GetSpeciesProfile(key):nullptr))
            (*role==food::Animal::Herbivore?herbivores:predators).push_back(i);
    }
    if(usable.empty())return false;
    std::array<unsigned,2> cursor{};
    for(auto& actor:population.animals){
        const auto& matching=actor.animal==food::Animal::Herbivore?herbivores:predators;
        const auto& slots=matching.empty()?usable:matching;
        actor.species=slots[cursor[unsigned(actor.animal)]++%slots.size()];
    }
    return true;
}
bool establishManagedWildlife(World& world,cPlanetRecord& record,const Math::Vector3& center){
    if(world.wildlifeHabitat || !world.foodWeb)return false;
    if(world.faunaRoster.empty())
        for(const auto& key:record.mAnimalSpecies)
            if(key.instanceID && world.faunaRoster.size()<nativeSpeciesCapacity)
                world.faunaRoster.push_back(key);
    if(world.faunaRoster.empty() && world.species.instanceID)world.faunaRoster.push_back(world.species);
    if(world.faunaRoster.empty())return false;
    if(world.floraRoster.empty())
        for(const auto& key:record.mPlantSpecies)
            if(key.instanceID && world.floraRoster.size()<nativeSpeciesCapacity)
                world.floraRoster.push_back(key);
    auto population=wildlife::initial(*world.foodWeb,record.mKey.internalValue);
    if(!assignHabitatSpecies(world,population))return false;
    world.wildlifeHabitat=WildlifeHabitat{center,std::move(population)};
    return true;
}
void syncManagedWildlife(World& world){
    if(!world.wildlifeHabitat || !world.foodWeb)return;
    auto& population=world.wildlifeHabitat->population;
    if(wildlife::matches(population,*world.foodWeb))return;
    std::array<std::optional<unsigned>,2> species;
    for(const auto& animal:population.animals)
        species[unsigned(animal.animal)]=animal.species;
    const auto first=std::find_if(world.faunaRoster.begin(),world.faunaRoster.end(),
        [](const auto& key){return key.instanceID!=0;});
    if(first==world.faunaRoster.end())return;
    const auto fallback=unsigned(first-world.faunaRoster.begin());
    auto* manager=Editors::cSpeciesManager::Get();
    for(unsigned i=0;manager && i<world.faunaRoster.size();++i)
        if(const auto role=galaxy_native_herds::diet(manager->GetSpeciesProfile(world.faunaRoster[i])))
            if(!species[unsigned(*role)])species[unsigned(*role)]=i;
    const auto firstNew=population.nextId;
    wildlife::reconcile(population,*world.foodWeb);
    for(auto& animal:population.animals)
        if(animal.id>=firstNew)animal.species=species[unsigned(animal.animal)].value_or(fallback);
}
void advanceManagedWildlife(World& world,float dt){
    auto& population=world.wildlifeHabitat->population;
    const auto before=*world.foodWeb;
    const auto result=wildlife::advance(population,*world.foodWeb,foodConditions(world),dt,
        world.faunaProfiles,!world.plantStocks);
    if(world.plantStocks)species_habitat::graze(*world.plantStocks,result.changes.grazed);
    auto& turn=world.wildlifeChanges;
    turn.grazed+=result.changes.grazed;
    turn.hunted+=result.changes.hunted;
    turn.herbivoreBirths+=result.changes.herbivoreBirths;
    turn.predatorBirths+=result.changes.predatorBirths;
    turn.herbivoreDeaths+=result.changes.herbivoreDeaths;
    turn.predatorDeaths+=result.changes.predatorDeaths;
    wildlifeDirty=true;
    for(const auto& event:result.events){
        auto& reported=world.wildlifeEventReported[unsigned(event.kind)];
        if(reported && event.kind!=wildlife::EventKind::Death)continue;
        reported=true;
        const std::wstring role=event.animal==food::Animal::Herbivore?L"травоядное":L"хищник";
        switch(event.kind){
        case wildlife::EventKind::Feed:
            publishEvent(world,L"Травоядное нашло корм.");
            trace("atlas-individual-fed");break;
        case wildlife::EventKind::Hunt:
            publishEvent(world,L"Хищник поймал травоядное.");
            trace("atlas-individual-hunt");break;
        case wildlife::EventKind::Death:{
            using wildlife::DeathCause;
            std::wstring cause;
            switch(event.cause){
            case DeathCause::Starvation:cause=L"голод";break;
            case DeathCause::Habitat:cause=L"непригодная среда";break;
            case DeathCause::StarvationAndHabitat:cause=L"голод и непригодная среда";break;
            case DeathCause::Predation:cause=L"нападение хищника";break;
            case DeathCause::Age:cause=L"старость";break;
            case DeathCause::None:cause=L"причина не определена";break;
            }
            publishDeath(world,L"На суше погибло животное ("+role+L"). Причина — "+cause+L".");
            trace("atlas-individual-death");break;
        }
        case wildlife::EventKind::Birth:
            publishEvent(world,L"На суше появился детёныш ("+role+L").");
            trace("atlas-individual-birth");break;
        }
    }
    const auto& after=*world.foodWeb;
    if(before.herbivores && !after.herbivores)addJournal(world,L"Травоядные исчезли из пищевой сети.");
    if(before.predators && !after.predators)addJournal(world,L"Хищники исчезли из пищевой сети.");
    if(before.plants && !after.plants)addJournal(world,L"Запас растительности исчерпан.");
}
food::Changes forecastWildlife(const World& world,food::State& forecast,const wildlife::State* planned=nullptr,
                               const wildlife::HabitatProfiles* profiles=nullptr,const species_habitat::PlantStocks* plants=nullptr){
    food::Changes changes;
    if(world.wildlifeHabitat || planned){
        auto model=planned?*planned:world.wildlifeHabitat->population;
        wildlife::reconcile(model,forecast);
        changes=wildlife::advance(model,forecast,foodConditions(world),evolution::generationSeconds,
            profiles?*profiles:world.faunaProfiles,!world.plantStocks).changes;
    }else changes=food::advance(forecast,foodConditions(world),!world.plantStocks);
    if(world.plantStocks){
        auto stocks=plants?*plants:*world.plantStocks;
        species_habitat::graze(stocks,changes.grazed);
        const auto growth=species_habitat::advance(stocks,foodConditions(world));
        forecast.plants=species_habitat::biomass(stocks);
        changes.plantGrowth=growth.growth;
        changes.plantDeaths=growth.deaths;
    }
    return changes;
}
void prepareNativeHerds(const cPlanetRecord& record,const World* world,const Terrain::cTerrainMapSet& map){
    if(world && world->playerHerd && !galaxy_surface::climateAppliedTo(map))return;
    auto fauna=planetFauna(record,world);
    if(world && world->playerHerd){
        const auto& branch=world->ecosystem.branches[*world->playerHerd];
        if(branch.count && branch.stage==evolution::Stage::Creature)
            fauna.insert(fauna.begin(),galaxy_surface::landModel(branch));
    }
    galaxy_native_herds::place(record.mKey.internalValue,fauna,map,trace);
}
void presentManagedWildlife(cPlanetRecord& record,float dt){
    if(saveBlocked)return;
    const auto entry=atlas.find(record.mKey.internalValue);
    auto* terrain=activeTerrain();
    const auto* map=terrain?terrain->GetTerrainMapSet():nullptr;
    if(!map || !map->mMaps[size_t(Terrain::TerrainMapIndex::HeightMap)])return;
    const auto* current=entry==atlas.end()?nullptr:&entry->second;
    // A seeded herd must be placed against the same shoreline the player will see.
    if(current && current->playerHerd && !galaxy_surface::climateAppliedTo(*map))return;
    if(!current || !current->foodWeb){
        const auto flora=planetFlora(record,current);
        auto* ship=Simulator::GetPlayerUFO();
        galaxy_wildlife_view::update(terrain,ship?ship->GetPosition():Math::Vector3{0.f,0.f,1.f},
            {},{},flora,0.f,food::maximumPlants);
        if(pendingNativeAppearance && pendingNativeAppearance->planet==record.mKey.internalValue){
            const auto& edit=*pendingNativeAppearance;
            if(!refreshNativeWildSpecies(edit.original,edit.replacement) && GetTickCount64()<edit.deadline)return;
            pendingNativeAppearance.reset();
        }
        prepareNativeHerds(record,current,*map);
        return;
    }
    auto& world=entry->second;
    if(world.wildlifeHabitat || world.playerHerd){
        std::vector<ResourceKey> residents;
        for(const auto& branch:world.ecosystem.branches)
            if(branch.count && branch.stage==evolution::Stage::Creature)
                residents.push_back(galaxy_surface::landModel(branch));
        std::array<bool,nativeSpeciesCapacity> present{};
        if(world.wildlifeHabitat)
            for(const auto& animal:world.wildlifeHabitat->population.animals)present[animal.species]=true;
        for(size_t slot=0;slot<world.faunaRoster.size();++slot)
            if(present[slot])residents.push_back(world.faunaRoster[slot]);
        galaxy_native_herds::place(record.mKey.internalValue,residents,*map,trace);
    }
    if((!world.wildlifeHabitat || world.provisionalWildlifeGround) && GetTickCount64()>=nextWildlifeSetup){
        nextWildlifeSetup=GetTickCount64()+2000;
        if(const auto center=wildlifeGround(*map)){
            if(world.provisionalWildlifeGround){
                world.wildlifeHabitat->center=*center;
                world.provisionalWildlifeGround=false;
                wildlifeDirty=true;
            }else if(establishManagedWildlife(world,record,*center) && save())
                trace("atlas-individual-wildlife-established");
        }
    }
    if(!world.wildlifeHabitat || world.provisionalWildlifeGround){
        if(world.plantStocks){
            const wildlife::State noAnimals;
            galaxy_wildlife_view::update(terrain,{0.f,0.f,1.f},noAnimals,world.faunaRoster,livingFlora(world),
                0.f,world.foodWeb->plants);
        }
        return;
    }
    const bool running=playing && overlay==season_view::AtlasOverlay::None;
    if(running){
        advanceManagedWildlife(world,dt);
        world.wildlifeAdvanced+=dt;
    }
    const auto& habitat=*world.wildlifeHabitat;
    const auto custom=world.plantStocks?std::optional{livingFlora(world)}:std::nullopt;
    std::vector<Math::Vector3> nests(world.faunaRoster.size(),Math::Vector3{});
    for(size_t slot=0;slot<nests.size();++slot){
        if(const auto* site=galaxy_native_herds::find(creatureKey(world.faunaRoster[slot])))nests[slot]=site->point;
    }
    galaxy_wildlife_view::update(terrain,habitat.center,habitat.population,world.faunaRoster,custom?*custom:world.floraRoster,
        running?dt:0.f,world.foodWeb->plants,&nests);
}
void updatePopulationView(const game_window::PointerInput& input,float dt){
    auto* record=selectedRecord();
    const auto* world=selectedWorld();
    auto* planet=Simulator::cPlanetModel::Get();
    if(!record || !world || liftDeadline)return;
    const auto native=snapshot(*record);
    if(world->staffOfLife && world->water==0.f && native.water>0.f && !saveBlocked){
        // Older builds saved the initial water score while Genesis was still running.
        auto& stored=atlas.at(record->mKey.internalValue);
        stored.water=native.water;
        if(save())trace("atlas-staff-water-reconciled");
    }
    const bool needed=needsPopulationView(*world,*record);
    if(populationView && (!needed || (!world->lineage.fromCell && world->species!=observedSpecies)))stopPopulationView();
    auto* terrain=activeTerrain();
#ifdef SPORE_CORE_PLAYTEST
    if(std::filesystem::exists(folder/"lineage-hold-terrain.flag"))terrain=nullptr;
    galaxy_surface::holdFlatHeightSamples(std::filesystem::exists(folder/"lineage-flat-heights.flag"));
#endif
    if(!galaxy_surface::prepareNative(terrain)){
        if(needed && !populationUnavailable && GetTickCount64()-surfaceReadySince>=11000){
            populationUnavailable=galaxy_surface::Entry::WaitingForTerrain;
            trace(!planet?"atlas-native-planet-missing":!terrain?"atlas-native-terrain-missing":"atlas-native-heightmap-unavailable");
        }
        return;
    }
    if(!galaxy_surface::applyClimate(world->climate,world->water)){
        if(needed && (!populationUnavailable || populationUnavailable==galaxy_surface::Entry::WaitingForTerrain)
            && GetTickCount64()-surfaceReadySince>=11000){
            populationUnavailable=galaxy_surface::Entry::WaitingForHeights;
            trace("atlas-native-height-samples-pending");
        }
        return;
    }
    if(!needed)return;
    if(populationUnavailable==galaxy_surface::Entry::WaitingForTerrain ||
       populationUnavailable==galaxy_surface::Entry::WaitingForHeights)populationUnavailable.reset();
    if(populationUnavailable)return;
    if(!populationView){
        if(surfaceFlight || wildlifeSubject)return;
        const bool focusOnEntry=resumedSurface && !planetOverview && nativeStage(*record)<evolution::Stage::Tribe;
        const auto entry=galaxy_surface::enter(world->species,world->population.count,world->lineage.stage,
            world->lineage.fromCell?&world->ecosystem:nullptr,focusOnEntry,nativeLandResident(*world,*record));
        if(entry!=galaxy_surface::Entry::Ready){
            populationUnavailable=entry;
            trace("atlas-population-view-unavailable");
            trace(utf8(populationFailure(entry)).c_str());
            galaxy_surface::exit();
            return;
        }
        observedSpecies=world->species;
        populationView=true;
        reportedCreatureFrame=false;
        trace("atlas-population-view-ready");
    }
    if(world->lineage.fromCell)galaxy_surface::setLandPopulation(world->ecosystem,nativeLandResident(*world,*record));
    galaxy_surface::setLandForaging(world->landFed);
    const bool running=playing && overlay==season_view::AtlasOverlay::None;
    galaxy_surface::update(running?dt:0.f,input.deltaX,input.deltaY,input.wheel,world->population.count);
}
bool catalogueWorld(cPlanetRecord& record,uint32_t galaxy){
    const auto key=record.mKey.internalValue;
    if(atlas.count(key))return false;
    const auto resident=nativeSpecies(record);
    auto world=snapshot(record);
    world.galaxy=galaxy;
    if(resident.instanceID){
        world.species=resident;
        world.lineage.founder=key;
        world.lineage.stage=nativeStage(record);
        ecology::found(world.population,{world.climate.temperature,2});
        world.population.count=unsigned(world.lineage.stage)*12u+24u;
        trace("atlas-native-residents-discovered");
    }
    atlas.emplace(key,std::move(world));
    return true;
}
void discoverResidents(){
    const auto* star=Simulator::GetActiveStarRecord();
    if(saveBlocked || !star || worlds.empty() ||
       !surveyedSystems.emplace(star->mKey.internalValue).second)return;
    for(const auto& choice:worlds)
        if(rocky(*choice.record))catalogueWorld(*choice.record,activeGalaxy);
}
constexpr int staffTScore=3;
constexpr size_t staffFoodWebSlots=9;
size_t occupiedSlots(const eastl::vector<ResourceKey>& slots){
    return std::count_if(slots.begin(),slots.end(),[](const auto& key){return key.instanceID!=0;});
}
bool staffHabitatReady(const cPlanetRecord& record,Simulator::cTerraformingManager& terra){
    return terra.GetTScore(&record)>=staffTScore && occupiedSlots(record.mPlantSpecies)>=staffFoodWebSlots &&
        occupiedSlots(record.mAnimalSpecies)>=staffFoodWebSlots;
}
void completeFoodWeb(eastl::vector<ResourceKey>& slots,const eastl::vector<ResourceKey>& defaults){
    if(slots.size()<staffFoodWebSlots)slots.resize(staffFoodWebSlots);
    for(const auto& key:defaults){
        if(!key.instanceID || eastl::find(slots.begin(),slots.end(),key)!=slots.end())continue;
        const auto vacancy=eastl::find_if(slots.begin(),slots.end(),[](const auto& slot){return !slot.instanceID;});
        if(vacancy==slots.end())break;
        *vacancy=key;
    }
}
void rememberStaffSpecies(const cPlanetRecord& record,World& world){
    if(!world.plantStocks && record.mPlantSpecies.size()<=nativeSpeciesCapacity)
        world.floraRoster.assign(record.mPlantSpecies.begin(),record.mPlantSpecies.end());
    if(!world.wildlifeHabitat && record.mAnimalSpecies.size()<=nativeSpeciesCapacity)
        world.faunaRoster.assign(record.mAnimalSpecies.begin(),record.mAnimalSpecies.end());
}
struct StaffRecord {
    Simulator::PlanetType type;
    float temperature,atmosphere,water;
    eastl::vector<ResourceKey> plants,animals;
};
StaffRecord captureStaffRecord(const cPlanetRecord& record){
    return {record.mType,record.mTemperatureScore,record.mAtmosphereScore,record.mWaterScore,
        record.mPlantSpecies,record.mAnimalSpecies};
}
void applyStaffRecord(cPlanetRecord& record,StaffRecord state){
    record.mType=state.type;
    record.mTemperatureScore=state.temperature;
    record.mAtmosphereScore=state.atmosphere;
    record.mWaterScore=state.water;
    record.mPlantSpecies=std::move(state.plants);
    record.mAnimalSpecies=std::move(state.animals);
}
void updateStaffSurfaceMaterial(const cPlanetRecord& record,float previousWater){
    if(Simulator::GetCurrentContext()!=SpaceContext::Planet || Simulator::GetActivePlanetRecord()!=&record)return;
    if(auto* terrain=activeTerrain()){
        const auto waterDelta=(record.mWaterScore-nativeScore(previousWater))*.20f;
        if(auto* map=terrain->GetTerrainMapSet())
            map->mWaterLevel=std::clamp(map->mWaterLevel+waterDelta,-1.f,1.f);
        if(auto* state=terrain->GetTerrainStateManager()){
            state->mMaterial.mTemperatureScore=record.mTemperatureScore;
            state->mMaterial.mAtmosphereReciprocalScore=1.f-record.mAtmosphereScore;
            state->mWaterLevel=std::clamp(state->mWaterLevel+waterDelta,-1.f,1.f);
        }
    }
    if(auto* model=Simulator::cPlanetModel::Get();model && model->mpSphere)
        model->mpSphere->PrepareShaderData();
}
bool restoreStaffHabitat(cPlanetRecord& record,World& world){
    auto* terra=Simulator::cTerraformingManager::Get();
    auto* stars=Simulator::cStarManager::Get();
    if(!terra || !stars)return false;
    auto before=captureStaffRecord(record);
    auto prepared=before;
    constexpr float temperate=.5f;
    prepared.water=world.staffOfLife?world.water:std::max(temperate,nativeScore(record.mWaterScore));
    if(terra->GetTScore(&record)<staffTScore){
        if(galaxy_planet_native::terrascore(temperate,temperate)<staffTScore)return false;
        prepared.temperature=prepared.atmosphere=temperate;
    }
    prepared.type=Simulator::PlanetType::T3;
    if(!world.floraRoster.empty()){
        prepared.plants.assign(world.floraRoster.data(),world.floraRoster.data()+world.floraRoster.size());
    }
    if(!world.faunaRoster.empty())
        prepared.animals.assign(world.faunaRoster.data(),world.faunaRoster.data()+world.faunaRoster.size());
    // The launcher does not export these two StarManager bindings from this SDK revision.
    constexpr uintptr_t imageBase=0x400000;
    using Slots=eastl::vector<ResourceKey>;
    if(occupiedSlots(prepared.plants)<staffFoodWebSlots){
        const auto pickFlora=baseAddress+ModAPI::ChooseAddress(0xBABFF0,0xBAD210)-imageBase;
        Slots available;
        CALL(pickFlora,void,Args(Simulator::cStarManager*,const ResourceKey&,Slots&),
            Args(stars,record.GetTerrainScriptSource(),available));
        completeFoodWeb(prepared.plants,available);
    }
    if(occupiedSlots(prepared.animals)<staffFoodWebSlots){
        const auto pickFauna=baseAddress+ModAPI::ChooseAddress(0xBABC40,0xBACE60)-imageBase;
        const Slots source;
        Slots available;
        CALL(pickFauna,void,Args(Simulator::cStarManager*,const Slots&,int,int,int,int,Slots&),
            Args(stars,source,staffTScore,staffTScore,0,0,available));
        completeFoodWeb(prepared.animals,available);
    }
    if(occupiedSlots(prepared.plants)<staffFoodWebSlots || occupiedSlots(prepared.animals)<staffFoodWebSlots)return false;
    applyStaffRecord(record,std::move(prepared));
    if(!staffHabitatReady(record,*terra)){
        applyStaffRecord(record,std::move(before));
        return false;
    }
    if(world.floraRoster.empty() || world.faunaRoster.empty())rememberStaffSpecies(record,world);
    return true;
}
void mergeStaffRoster(std::vector<ResourceKey>& roster,const eastl::vector<ResourceKey>& generated,size_t limit){
    for(const auto& key:generated){
        if(!key.instanceID || std::find(roster.begin(),roster.end(),key)!=roster.end())continue;
        const auto vacancy=std::find_if(roster.begin(),roster.end(),[](const auto& entry){return !entry.instanceID;});
        if(vacancy!=roster.end())*vacancy=key;
        else if(roster.size()<limit)roster.push_back(key);
    }
}
void registerStaffHabitat(cPlanetRecord& record,World& world){
    const auto actual=snapshot(record);
    world.staffOfLife=true;
    world.climate=actual.climate;
    world.water=actual.water;
    world.plants=actual.plants;
    world.foodWeb=food::initial(occupiedSlots(record.mPlantSpecies),occupiedSlots(record.mAnimalSpecies));
    if(world.plantStocks){
        mergeStaffRoster(world.floraRoster,record.mPlantSpecies,species_habitat::maximumPlantSpecies);
        std::array<bool,species_habitat::maximumPlantSpecies> present{};
        for(size_t slot=0;slot<world.floraRoster.size();++slot){
            present[slot]=world.floraRoster[slot].instanceID!=0;
        }
        species_habitat::restoreStaffPlants(*world.plantStocks,present);
        world.foodWeb->plants=species_habitat::biomass(*world.plantStocks);
        applyLivingFlora(record,world);
    }
    if(!world.wildlifeHabitat)rememberStaffSpecies(record,world);
    else mergeStaffRoster(world.faunaRoster,record.mAnimalSpecies,nativeSpeciesCapacity);
    syncManagedWildlife(world);
    if(world.wildlifeHabitat)assignHabitatSpecies(world,world.wildlifeHabitat->population);
    world.foodReport.clear();
    publishEvent(world,L"Посох Жизни восстановил пищевую сеть. Планета достигла T3.");
    if(world.population.count || nativeStage(record)>=evolution::Stage::Tribe)return;
    const auto species=nativeSpecies(record);
    if(!species.instanceID)return;
    world.species=species;
    world.lineage={evolution::Stage::Creature,0,0,false,record.mKey.internalValue,0,0};
    world.playerHerd.reset();
    world.ecosystem={};
    world.playerFounded=false;
    world.generation=0;
    ecology::found(world.population,{world.climate.temperature,2});
}
bool surfaceToolPending(){return staffPlanet.has_value();}
void queueRegionalSurvey(){
    if(saveBlocked)return;
    const auto count=std::min(nearbyStars.size(),size_t(regionalSurveySize));
    for(size_t i=0;i<count;++i){
        const auto& star=nearbyStars[i];
        const auto key=star->mKey.internalValue;
        if(!surveyedSystems.count(key) && queuedSystems.insert(key).second)
            surveys.push_back({star,activeGalaxy});
    }
}
bool surveyNextSystem(){
    if(surveys.empty() ||
       Simulator::GetCurrentContext()==SpaceContext::Planet)return false;
    auto* manager=Simulator::cStarManager::Get();
    if(!manager)return false;
    auto survey=std::move(surveys.front());
    surveys.pop_front();
    const auto key=survey.star->mKey.internalValue;
    queuedSystems.erase(key);
    if(surveyedSystems.count(key))return false;
    manager->RequirePlanetsForStar(survey.star.get());
    const auto& planets=survey.star->GetPlanetRecords();
    if(planets.empty()){
        return false;
    }
    systemPositions.try_emplace(key,survey.star->mPosition);
    bool changed=false;
    for(const auto& record:planets){
        if(record && rocky(*record))changed=catalogueWorld(*record,survey.galaxy) || changed;
    }
    surveyedSystems.insert(key);
    if(changed)trace("atlas-background-system-surveyed");
    return changed;
}
ResourceKey plantAsset(ResourceKey key){
    if(!key.instanceID)return {};
    key.typeID=TypeIDs::flr;
    const ResourceKey model{key.instanceID,TypeIDs::bem,key.groupID};
    return ResourceManager.FindRecord(key) || ResourceManager.FindRecord(model)?key:ResourceKey{};
}
bool samePlant(const ResourceKey& left,const ResourceKey& right){
    return left.instanceID==right.instanceID && left.groupID==right.groupID;
}
std::vector<ecology::Asset> creations(const EditorVisit& visit){
    // The catalogue exposes typed assets, while the editor writes their models as .bem records.
    const auto group=editsPlant(visit)?GroupIDs::FloraModels:visit.cell?GroupIDs::CellModels:GroupIDs::CreatureModels;
    const auto area=editsPlant(visit)?Resource::SaveAreaID::Plants:visit.cell?Resource::SaveAreaID::Cells:Resource::SaveAreaID::Creatures;
    Resource::StandardFileFilter filter(ResourceKey::kWildcardID,group,TypeIDs::bem);
    eastl::vector<ResourceKey> keys;
    if(auto* database=Resource::Paths::GetSaveArea(area))
        database->GetKeyList(keys,&filter);
    std::vector<ecology::Asset> values;
    values.reserve(keys.size());
    for(auto& key:keys)values.push_back({key.instanceID,key.typeID,key.groupID});
    return values;
}
ecology::Traits creatureTraits(ResourceKey key){
    ecology::Traits result;
    Editors::cCreatureDataResource* raw=nullptr;
    if(!Editors::cEditor::LoadCreatureData(&key,&raw) || !raw)return result;
    eastl::intrusive_ptr<Editors::cCreatureDataResource> data(raw,false);
    for(const auto& part:data->mRigblocks){
        if(part.mFlags & Editors::cCreatureDataResource::kFlagIsFoot)result.mobility=2;
    }
    for(const auto& flag:data->mCapabilityIDs)
        if(std::equal(flag.chars,flag.chars+4,"wing"))result.mobility=3;
    return result;
}
std::pair<unsigned,unsigned> individualTraits(ResourceKey key,bool cell,uint32_t* inheritedColor=nullptr){
    Editors::cCreatureDataResource* raw=nullptr;
    if(!Editors::cEditor::LoadCreatureData(&key,&raw) || !raw)return {};
    eastl::intrusive_ptr<Editors::cCreatureDataResource> data(raw,false);
    unsigned speed=0,attack=0;
    if(cell){
        const auto& color=data->mProperties.mSkinColor1;
        if(inheritedColor && ecology::normalized(color.r) && ecology::normalized(color.g) && ecology::normalized(color.b)){
            const auto byte=[](float component){return uint32_t(std::lround(component*255.f));};
            *inheritedColor=0xff000000u|(byte(color.r)<<16)|(byte(color.g)<<8)|byte(color.b);
        }
        constexpr uint32_t flagella[]{id("cl_movement_flagella_01"),id("cl_movement_flagella_02"),
            id("cl_movement_flagella_03"),id("cl_movement_flagella_04"),
            id("ce_cell_movement_flagella_01"),id("ce_cell_movement_flagella_02"),
            id("ce_cell_movement_flagella_03"),id("ce_cell_movement_flagella_04")};
        for(const auto& part:data->mRigblocks){
            speed+=unsigned(std::find(std::begin(flagella),std::end(flagella),part.mInstanceID)!=std::end(flagella));
            attack+=unsigned((part.mFlags&Editors::cCreatureDataResource::kFlagIsWeapon)!=0);
        }
    }
    for(size_t i=0;i<data->mCapabilityIDs.size() && i<data->mCapabilityLevels.size();++i){
        const std::string_view name(data->mCapabilityIDs[i].chars,4);
        const unsigned level=unsigned(std::max(0,int(data->mCapabilityLevels[i])));
        if(name=="wing" || name=="glid" || name=="sprt" || name=="flge")speed=std::max(speed,level);
        if(name=="bite" || name=="strk" || name=="spit" || name=="chrg")attack=std::max(attack,level);
    }
    return {std::min(speed,selection::maximumTrait),std::min(attack,selection::maximumTrait)};
}
void syncLeader(World& world){
    if(world.playerHerd && !world.ecosystem.branches[*world.playerHerd].count)world.playerHerd.reset();
    const auto lead=world.playerHerd?world.playerHerd:selection::leader(world.ecosystem);
    if(!lead)return;
    const auto& branch=world.ecosystem.branches[*lead];
    world.cell=branch.seed;
    world.population.traits=selection::traits(branch);
    world.lineage.stage=branch.stage;
    world.lineage.progress=branch.progress;
    if(branch.stage!=evolution::Stage::Cell)world.species=galaxy_surface::landModel(branch);
}
void openOcean(const World& world);
void closePlanetInventory();
void restoreInventory(const InventoryReturn&,const std::wstring& feedback);
constexpr uint32_t atlasFloraEditor=id("AtlasFloraEditor");
void resumeCellEditor(bool cell){
    if(!cell)return;
    if(const auto* world=selectedWorld())openOcean(*world);
}
bool canEditComposition(const CompositionEdit& edit){
    const auto context=Simulator::GetCurrentContext();
    return context==SpaceContext::SolarSystem || (context==SpaceContext::Planet && borrowedSurface && !liftDeadline &&
        edit.kind==CompositionEdit::Kind::Animal && edit.replace);
}
bool canEditPlant(const cPlanetRecord& record){
    const auto context=Simulator::GetCurrentContext();
    return !saveBlocked && rocky(record) && (context==SpaceContext::SolarSystem ||
        (context==SpaceContext::Planet && borrowedSurface && !liftDeadline && !surfaceToolPending() &&
         Simulator::GetActivePlanetRecord()==&record));
}
void restorePlantEditorCamera(const EditorVisit& visit){
    const auto* record=Simulator::GetActivePlanetRecord();
    auto* camera=GameModeManager.GetCameraManager();
    if(visit.surfaceCamera && record && visit.target==record->mKey.internalValue && camera &&
       camera->GetActiveCameraID()!=*visit.surfaceCamera)
        camera->SetActiveCameraByID(*visit.surfaceCamera);
}
void openEditor(std::optional<unsigned> branchIndex={},std::optional<NativeSubject> native={},ResourceKey copySource={},
                std::optional<size_t> floraSlot={},std::optional<CompositionEdit> composition={}){
    EditorVisit visit;
    visit.deadline=GetTickCount64()+6000;
    const auto* world=selectedWorld();
    ResourceKey source=copySource;
    bool convertEditedCell=false;
    if(overlay==season_view::AtlasOverlay::PlanetInventory && inventoryWorld)
        visit.inventory=InventoryReturn{*inventoryWorld,inventoryTab,inventoryPage};
    const auto reject=[&](const wchar_t* reason){
        notice=reason;
        if(visit.inventory)inventoryFeedback=notice;
    };
    if(!Resource::Paths::GetSaveArea(Resource::SaveAreaID::Pictures)){
        reject(L"Редактору недоступна папка снимков творений. Проверь путь к папке творений Spore.");
        trace("atlas-editor-pictures-unavailable");
        return;
    }
    if(composition){
        auto* record=selectedRecord();
        const bool plant=composition->kind==CompositionEdit::Kind::Plant;
        if(!record || !rocky(*record) || saveBlocked || !canEditComposition(*composition)){
            reject(L"Состав жизни можно менять с орбиты.");
            return;
        }
        if(plant && !ResourceManager.FindRecord({atlasFloraEditor,TypeIDs::prop,GroupIDs::EditorSetup})){
            reject(L"Редактор растений недоступен в этой установке.");
            return;
        }
        visit.target=record->mKey.internalValue;
        visit.composition=composition;
        source=composition->replace?composition->original:ResourceKey{};
        if(plant && !source.instanceID){
            for(const auto& key:record->mPlantSpecies){
                source=plantAsset(key);
                if(source.instanceID)break;
            }
        }
        playing=false;
    }else if(floraSlot){
        const auto* record=selectedRecord();
        if(!record || !canEditPlant(*record)){
            reject(L"Редактирование растений доступно на поверхности этой планеты или на её орбите.");
            return;
        }
        const auto slot=*floraSlot;
        const ResourceKey* original=nullptr;
        if(world && !world->floraRoster.empty()){
            if(slot<world->floraRoster.size())original=&world->floraRoster[slot];
        }else if(slot<record->mPlantSpecies.size())original=&record->mPlantSpecies[slot];
        if(!original || !samePlant(*original,source) || !plantAsset(source).instanceID ||
           !ResourceManager.FindRecord({atlasFloraEditor,TypeIDs::prop,GroupIDs::EditorSetup})){
            reject(L"Игра не нашла этот вид или штатный редактор растений.");
            return;
        }
        visit.plant=PlantEdit{slot,source};
        visit.target=record->mKey.internalValue;
        if(Simulator::GetCurrentContext()==SpaceContext::Planet)
            if(auto* camera=GameModeManager.GetCameraManager())visit.surfaceCamera=camera->GetActiveCameraID();
        playing=false;
    }else if(native){
        const auto* planet=Simulator::GetActivePlanetRecord();
        auto* actor=nativeCreature(*native);
        if(!planet || !actor || saveBlocked)return;
        source=creatureKey(actor->GetModelKey());
        if(!source.instanceID)source=creatureKey(actor->mSpeciesKey);
        if(!source.instanceID){notice=L"Для этого жителя не найдена модель редактора.";return;}
        if(native->citizen)visit.native=native;
        else{
            auto* animal=findSubject<Simulator::cCreatureAnimal>(native->id,{});
            const auto fauna=planetFauna(*planet,world);
            const auto speciesKey=creatureKey(actor->mSpeciesKey);
            const auto slot=std::find_if(fauna.begin(),fauna.end(),[&](const auto& candidate){
                const auto key=creatureKey(candidate);
                if(!key.instanceID)return false;
                if(key==speciesKey)return true;
                const auto* site=galaxy_native_herds::find(key);
                return animal && animal->mHerd && site && site->id==animal->mHerd->mID;
            });
            if(slot==fauna.end() || size_t(slot-fauna.begin())>=nativeSpeciesCapacity){
                reject(L"Этот зверь не входит в состав планеты. Выбери вид во вкладке «Виды».");
                return;
            }
            const auto index=size_t(slot-fauna.begin());
            source=creatureKey(*slot);
            visit.composition=CompositionEdit{CompositionEdit::Kind::Animal,
                world?world->faunaProfiles[index]:species_habitat::Profile::Standard,index,source};
        }
        visit.target=planet->mKey.internalValue;
        playing=false;
    }else if(branchIndex){
        if(!world || !world->lineage.fromCell || *branchIndex>=world->ecosystem.branches.size() || saveBlocked)return;
        const auto& branch=world->ecosystem.branches[*branchIndex];
        if(!branch.count)return;
        visit.target=selected;
        visit.branch=branchIndex;
        visit.cell=branch.stage==evolution::Stage::Cell;
        visit.emergence=branch.stage==evolution::Stage::Creature && !branch.landModel.instance;
        visit.returnToOcean=visit.cell && viewingColony;
        // Built-in seeds have separate cell and land templates. Open the same land
        // model that the herd uses on cancel. Player-edited cells keep their own body.
        convertEditedCell=visit.emergence && branch.cellModel.instance!=0;
        source=visit.cell || convertEditedCell?galaxy_surface::cellModel(branch):galaxy_surface::landModel(branch);
        playing=false;
    }
    visit.before=creations(visit);
    EditorRequestPtr request=new Editors::EditorRequest();
    const bool plant=editsPlant(visit);
    request->mEditorName=plant?atlasFloraEditor:visit.cell?id("CellEditorLevel4"):id("CreatureEditorExtraLarge");
    if(convertEditedCell)request->mEditorName=id("CellToCreatureEditorInGame");
    request->mModelKey=source;
    request->mShowSaveButton=true;
    request->mShowExitButton=false;
    request->mbAllowSporepedia=true;
    request->mbIsFirstTimeInEditor=request->mModelKey.instanceID!=0;
    request->field_6C=request->mbIsFirstTimeInEditor;
    cAssetMetadataPtr metadata;
    if(source.instanceID && Pollinator::GetMetadata(source.instanceID,source.groupID,metadata) && metadata)
        visit.sourceName=metadata->mName;
    request->SetDefaultValidation();
    const bool returnToOcean=visit.returnToOcean;
    const auto returnInventory=visit.inventory;
    if(returnToOcean || (visit.emergence && viewingColony)){
        galaxy_surface::exit();
        viewingColony=false;
    }
    if(visit.cell || visit.emergence || plant || visit.native || visit.composition || returnInventory)request->mCallingGameModeID=kGameSpace;
    if(returnInventory)closePlanetInventory();
    editor=std::move(visit);
    releasePresentation();
    restoreOrbitCamera();
    game_window::setStageActive(false);
    if(Editors::EditorRequest::Submit(request.get()))trace(plant?"atlas-flora-editor-requested":"atlas-editor-requested");
    else{
        editor.reset();
        game_window::setStageActive(true);
        resumeCellEditor(returnToOcean);
        notice=L"Редактор не открылся. Попробуй ещё раз.";
        if(returnInventory)restoreInventory(*returnInventory,notice);
        trace("atlas-editor-rejected");
    }
}
void applyPlantEdit(const PlantEdit& plant,std::optional<uint32_t> target,const ResourceKey& key){
    const bool surface=Simulator::GetCurrentContext()==SpaceContext::Planet;
    auto* record=surface?Simulator::GetActivePlanetRecord():selectedRecord();
    if(!target || !record || record->mKey.internalValue!=*target || !canEditPlant(*record)){
        notice=L"Копия сохранена в Споропедии. Исходная планета недоступна.";
        trace("atlas-flora-edit-stale");
        return;
    }
    const auto previous=atlas.find(*target);
    auto plants=planetFlora(*record,previous==atlas.end()?nullptr:&previous->second);
    if(plant.slot>=plants.size() || plants.size()>nativeSpeciesCapacity || !samePlant(plant.source,plants[plant.slot])){
        notice=L"Копия сохранена в Споропедии. Состав растений изменился, пока редактор был открыт.";
        trace("atlas-flora-edit-stale");
        return;
    }
    World proposed=previous==atlas.end()?snapshot(*record):previous->second;
    plants[plant.slot]=key;
    proposed.floraRoster=std::move(plants);
    addJournal(proposed,L"Заменено растение «"+assetName(key,L"Без названия")+L"».");
    if(previous==atlas.end())atlas.emplace(*target,std::move(proposed));
    else std::swap(previous->second,proposed);
    if(!save()){
        if(previous==atlas.end())atlas.erase(*target);
        else std::swap(previous->second,proposed);
        notice=L"Копия сохранена в Споропедии. Атлас не удалось сохранить.";
        trace("atlas-flora-edit-save-rejected");
        return;
    }
    applyLivingFlora(*record,atlas.at(*target));
    if(surface)galaxy_wildlife_view::replacePlant(plant.source,key);
    notice=surface?L"Растение заменено. Модель обновится после загрузки.":
        L"Растение заменено. Модель появится при следующей посадке.";
    trace("atlas-flora-edited");
}
const wchar_t* profileName(species_habitat::Profile profile){
    switch(profile){
    case species_habitat::Profile::Standard:return L"обычный";
    case species_habitat::Profile::Hardy:return L"выносливый";
    case species_habitat::Profile::Synthetic:return L"минеральный · T0";
    }
    return L"обычный";
}
bool changeFlora(World& world,const cPlanetRecord& record,ResourceKey key,species_habitat::Profile profile){
    using namespace species_habitat;
    unsigned unassigned=0;
    if(!world.plantStocks){
        if(world.floraRoster.empty())
            world.floraRoster.assign(record.mPlantSpecies.begin(),record.mPlantSpecies.end());
        if(world.floraRoster.size()>maximumPlantSpecies)return false;
        auto& stocks=world.plantStocks.emplace();
        auto remaining=unsigned(std::count_if(world.floraRoster.begin(),world.floraRoster.end(),
            [](const auto& item){return item.instanceID!=0;}));
        auto available=world.foodWeb->plants;
        for(size_t slot=0;slot<world.floraRoster.size();++slot){
            if(!world.floraRoster[slot].instanceID)continue;
            const auto amount=(available+remaining-1)/remaining;
            stocks[slot].biomass=amount;
            available-=amount;
            --remaining;
        }
        unassigned=available;
    }
    const auto existing=std::find_if(world.floraRoster.begin(),world.floraRoster.end(),
        [&](const auto& other){return samePlant(key,other);});
    auto slot=size_t(existing-world.floraRoster.begin());
    if(existing==world.floraRoster.end()){
        for(size_t i=0;i<world.floraRoster.size();++i)
            if(!world.floraRoster[i].instanceID){slot=i;break;}
        if(slot==maximumPlantSpecies){
            for(size_t i=0;i<world.floraRoster.size();++i)
                if(!(*world.plantStocks)[i].biomass){slot=i;break;}
        }
        if(slot==maximumPlantSpecies)return false;
        if(slot==world.floraRoster.size())world.floraRoster.push_back(key);
        else world.floraRoster[slot]=key;
    }
    auto& stock=(*world.plantStocks)[slot];
    stock.biomass+=unassigned;
    const auto available=food::excess(food::maximumPlants,biomass(*world.plantStocks));
    const auto addition=std::min(available,food::excess(introducedPlantBiomass,stock.biomass));
    if(!addition && !stock.biomass)return false;
    stock.profile=profile;
    stock.biomass+=addition;
    world.foodWeb->plants=biomass(*world.plantStocks);
    return true;
}
bool changeFauna(World& world,cPlanetRecord& record,ResourceKey key,const CompositionEdit& edit,std::wstring& feedback){
    if(world.faunaRoster.empty()){
        if(record.mAnimalSpecies.size()>nativeSpeciesCapacity)return false;
        world.faunaRoster.assign(record.mAnimalSpecies.begin(),record.mAnimalSpecies.end());
    }
    auto* manager=Editors::cSpeciesManager::Get();
    const auto role=galaxy_native_herds::diet(manager?manager->GetSpeciesProfile(key):nullptr);
    if(edit.replace){
        const auto slot=*edit.replace;
        if(slot>=world.faunaRoster.size() || creatureKey(world.faunaRoster[slot])!=edit.original)return false;
        if(role && world.wildlifeHabitat){
            const auto& animals=world.wildlifeHabitat->population.animals;
            if(std::any_of(animals.begin(),animals.end(),[&](const auto& animal){
                return animal.species==slot && animal.animal!=*role;
            })){
                feedback=L"У сохранённой копии другой рацион. Добавь её отдельным видом.";
                return false;
            }
        }
        world.faunaRoster[slot]=key;
        return true;
    }
    std::optional<unsigned> existing;
    for(unsigned i=0;i<world.faunaRoster.size();++i)
        if(creatureKey(world.faunaRoster[i])==key && world.faunaProfiles[i]==edit.profile){existing=i;break;}
    auto slot=existing.value_or(unsigned(world.faunaRoster.size()));
    if(!existing){
        for(unsigned i=0;i<world.faunaRoster.size();++i)
            if(!world.faunaRoster[i].instanceID){slot=i;break;}
        if(slot>=nativeSpeciesCapacity)return false;
        if(slot==world.faunaRoster.size())world.faunaRoster.push_back(key);
        else world.faunaRoster[slot]=key;
    }
    if(!world.wildlifeHabitat){
        if(!establishManagedWildlife(world,record,{0.f,0.f,1.f}))return false;
        world.provisionalWildlifeGround=true;
    }
    world.faunaProfiles[slot]=edit.profile;
    if(!role)feedback=L"Рацион не определён. Группа добавлена как травоядная.";
    constexpr unsigned foundingGroup=4;
    return wildlife::introduce(world.wildlifeHabitat->population,*world.foodWeb,
        role.value_or(food::Animal::Herbivore),slot,foundingGroup);
}
bool replaceActorAppearance(Simulator::cCreatureBase& actor,const ResourceKey& key){
    auto* model=actor.GetModel();
    auto* world=actor.GetModelWorld();
    auto* animations=actor.mpAnimatedCreature?actor.mpAnimatedCreature->GetAnimWorld():nullptr;
    if(!model || !world || !animations)return false;
    AnimatedCreaturePtr replacement=animations->LoadCreature(key);
    auto* edited=replacement?replacement->GetModel():nullptr;
    if(!edited || edited==model)return edited!=nullptr;
    world->StallUntilLoaded(edited);
    const auto bounds=world->GetBoundingBox(edited);
    const auto size=bounds.upper-bounds.lower;
    if(!std::isfinite(size.Dot(size)) || size.Dot(size)<=.0001f)return false;
    edited->SetTransform(model->GetTransform());
    const bool shown=model->IsVisible();
    world->SetInWorld(model,false);
    actor.SetModelKey(key);
    actor.SetModel(edited,world);
    actor.mpAnimatedCreature=replacement;
    world->SetInWorld(edited,shown);
    return true;
}
bool refreshNativeWildSpecies(const ResourceKey& original,const ResourceKey& key){
    auto* manager=Editors::cSpeciesManager::Get();
    auto* profile=manager?manager->GetSpeciesProfile(key):nullptr;
    const auto* previous=galaxy_native_herds::find(original);
    bool complete=true;
    for(const auto& animal:Simulator::GetData<Simulator::cCreatureAnimal>().data){
        if(!animal || animal->mbDead || samePlant(animal->mSpeciesKey,key))continue;
        if(!samePlant(animal->mSpeciesKey,original) && (!previous || !animal->mHerd ||
            previous->id!=animal->mHerd->mID))continue;
        if(!replaceActorAppearance(*animal,key)){complete=false;continue;}
        animal->mSpeciesKey=key;
        if(profile)animal->mpSpeciesProfile=profile;
    }
    if(!complete)return false;
    for(const auto& herd:Simulator::GetData<Simulator::cHerd>().data){
        if(!herd || (!samePlant(herd->mOwnerSpeciesKey,original) &&
           (!previous || previous->id!=herd->mID)))continue;
        herd->mOwnerSpeciesKey=key;
        if(profile)herd->mpSpeciesProfile=profile;
    }
    galaxy_native_herds::replaceSpecies(original,key);
    return true;
}
bool applyCompositionEdit(const CompositionEdit& edit,std::optional<uint32_t> target,const ResourceKey& key){
    if(!target || !key.instanceID || saveBlocked || !canEditComposition(edit)){
        notice=L"Изменение состава не применено. Вернись на орбиту выбранной планеты.";
        return false;
    }
    auto* star=Simulator::GetActiveStar();
    if(!star || !star->mpSolarSystem){
        notice=L"Изменение состава отменено. Система недоступна.";
        return false;
    }
    for(const auto& planet:star->mpSolarSystem->mPlanets){
        auto* record=planet?planet->mpPlanetRecord.get():nullptr;
        if(!record || record->mKey.internalValue!=*target || !rocky(*record))continue;
        const auto previous=atlas.find(*target);
        World proposed=previous==atlas.end()?snapshot(*record):previous->second;
        if(proposed.destroyed)break;
        if(!proposed.foodWeb && !edit.replace)
            proposed.foodWeb=food::initial(occupiedSlots(record->mPlantSpecies),occupiedSlots(record->mAnimalSpecies));
        const bool plant=edit.kind==CompositionEdit::Kind::Plant;
        std::wstring feedback;
        const bool changed=plant?changeFlora(proposed,*record,key,edit.profile):changeFauna(proposed,*record,key,edit,feedback);
        if(!changed){
            notice=feedback.empty()?L"Вид не добавлен. Проверь свободные места или исходный вид планеты.":feedback;
            return false;
        }
        const auto description=(edit.replace?L"Заменён вид «":L"Добавлен вид «")+assetName(key)+L"» · "+
            profileName(edit.profile)+L".";
        publishEvent(proposed,description);
        if(previous==atlas.end())atlas.emplace(*target,std::move(proposed));
        else std::swap(previous->second,proposed);
        if(!save()){
            if(previous==atlas.end())atlas.erase(*target);
            else std::swap(previous->second,proposed);
            notice=L"Изменение состава отменено. Атлас не удалось сохранить.";
            return false;
        }
        const auto& world=atlas.at(*target);
        if(plant)applyLivingFlora(*record,world);
        else if(edit.replace){
            if(!world.wildlifeHabitat)applyFaunaRoster(*record,world);
            if(Simulator::GetCurrentContext()==SpaceContext::Planet && !world.wildlifeHabitat){
                constexpr ULONGLONG modelReloadMs=2500;
                pendingNativeAppearance=NativeAppearanceUpdate{*target,edit.original,key,GetTickCount64()+modelReloadMs};
            }
        }
        notice=feedback.empty()?description:std::move(feedback);
        trace(plant?"atlas-plant-introduced":edit.replace?"atlas-fauna-edited":"atlas-fauna-introduced");
        return true;
    }
    notice=L"Изменение состава отменено. Планета недоступна.";
    return false;
}
void applyEditorResult(const EditorVisit& visit,const ResourceKey& key){
    const auto target=visit.target;
    const auto branch=visit.branch;
    const auto native=visit.native;
    const auto plant=visit.plant;
    const bool cell=visit.cell,returnToOcean=visit.returnToOcean;
    if(plant){
        if(key.instanceID)applyPlantEdit(*plant,target,key);
        else{
            notice=L"Новая копия растения не сохранена.";
            trace("atlas-flora-editor-return-no-copy");
        }
        return;
    }
    if(!key.instanceID){
        resumeCellEditor(returnToOcean);
        notice=L"Новый вид не выбран. Сохрани новую копию в редакторе.";
        trace("atlas-editor-return-no-new-creature");
        return;
    }
    if(native){
        const auto* planet=Simulator::GetActivePlanetRecord();
        auto* actor=planet && target==planet->mKey.internalValue?nativeCreature(*native):nullptr;
        if(actor && replaceActorAppearance(*actor,key)){
            notice=L"Облик выбранного жителя изменён.";
            trace("atlas-native-resident-edited");
            return;
        }
        notice=L"Копия сохранена в Споропедии. Житель недоступен для замены облика.";
        return;
    }
    if(target && branch){
        if(const auto entry=atlas.find(*target);entry!=atlas.end()){
            auto& world=entry->second;
            auto previous=world;
            uint32_t color=0;
            const auto [speed,attack]=individualTraits(key,cell,&color);
            if((visit.emergence || world.playerHerd==branch) && *branch<world.ecosystem.branches.size() && key.typeID==TypeIDs::crt){
                auto& descendant=world.ecosystem.branches[*branch];
                descendant.landModel={key.instanceID,key.typeID,key.groupID};
                descendant.speed=speed;
                descendant.attack=attack;
                if(world.playerFounded)world.playerHerd=branch;
                syncLeader(world);
                if(!save()){world=std::move(previous);return;}
                stopPopulationView();
                notice=L"Наземный облик сохранён для всей линии.";
                trace("atlas-emergence-appearance-saved");
                return;
            }
            if(selection::edit(world.ecosystem,*branch,{key.instanceID,key.typeID,key.groupID},speed,attack,color)){
                syncLeader(world);
                notice=L"Новая ветвь · Скорость "+std::to_wstring(speed)+L" · Атака "+std::to_wstring(attack);
                if(save()){
                    if(!cell)stopPopulationView();
                    else{
                        auto confirmation=std::move(notice);
                        resumeCellEditor(returnToOcean);
                        if(viewingColony)notice=std::move(confirmation);
                    }
                    trace("atlas-individual-edited");
                }else{
                    world=std::move(previous);
                    auto failure=std::move(notice);
                    resumeCellEditor(returnToOcean);
                    notice=std::move(failure);
                }
                return;
            }
        }
        resumeCellEditor(returnToOcean);
        notice=L"Не удалось применить правку к особи.";
        return;
    }
    if(visit.inventory && visit.inventory->tab==InventoryTab::Species){
        notice=L"Копия сохранена в Споропедии. Состав планеты сохранён без изменений.";
        trace("atlas-species-copy-saved");
        return;
    }
    species=key;
    traits=creatureTraits(key);
    notice=L"Вид готов. Выбери мир и нажми «Заселить».";
    trace("atlas-editor-return-creature");
}
void finishEditor(){
    if(editor->surfaceCamera && !Simulator::GetActivePlanetRecord() && GetTickCount64()<editor->deadline)return;
    const auto saved=ecology::uniqueSavedAsset(editor->before,creations(*editor),editor->entered);
    const auto key=editsPlant(*editor)?plantAsset({saved.instance,saved.type,saved.group}):
        editor->cell?ResourceKey(saved.instance,TypeIDs::cll,saved.group):
        creatureKey({saved.instance,saved.type,saved.group});
    if(!key.instanceID && GetTickCount64()<editor->deadline)return;
    auto visit=std::move(*editor);
    editor.reset();
    if(editsPlant(visit) && key.instanceID && !visit.paint.pixels.empty())
        if(galaxy_wildlife_view::savePlantPaint(key,visit.paint))trace("atlas-flora-paint-captured");
    if(visit.composition){
        if(!key.instanceID)notice=L"Состав планеты сохранён без изменений. Чтобы добавить вид, сохрани его копию в редакторе.";
        else if(applyCompositionEdit(*visit.composition,visit.target,key) && visit.inventory &&
                visit.inventory->tab==InventoryTab::Introduce){
            visit.inventory->tab=InventoryTab::Species;
            visit.inventory->page=0;
        }
    }else applyEditorResult(visit,key);
    restorePlantEditorCamera(visit);
    if(visit.inventory)restoreInventory(*visit.inventory,notice);
}
void captureFloraPaint(EditorVisit& visit,Editors::cEditor& active){
    auto* model=active.GetEditorModel();
    if(!model || model->mSkinNeedsUpdating || visit.paintHistoryIndex!=active.mEditHistoryIndex){
        visit.paint={};
        visit.paintReadySince=0;
        visit.paintHistoryIndex=active.mEditHistoryIndex;
    }
    auto* skin=active.GetSkin();
    if(!active.IsMode(Editors::Mode::PaintMode) || !skin || !model)return;
    if(skin->IsPainting()){
        visit.paint={};
        visit.paintReadySince=0;
        return;
    }
    auto* mesh=skin->mpMeshHQ;
    auto* raster=mesh && mesh->mDiffuseTexture?mesh->mDiffuseTexture->GetRaster():nullptr;
    if(!raster || raster->format!=D3DFMT_A8R8G8B8 || !raster->pTexture ||
       raster->width<128 || raster->height<128 || raster->width>2048 || raster->height>2048)return;
    const auto now=GetTickCount64();
    if(!visit.paintReadySince){visit.paintReadySince=now;return;}
    if(now-visit.paintReadySince<600 || !visit.paint.pixels.empty())return;
    D3DLOCKED_RECT bits{};
    if(FAILED(raster->pTexture->LockRect(0,&bits,nullptr,D3DLOCK_READONLY)))return;
    visit.paint.width=raster->width;
    visit.paint.height=raster->height;
    visit.paint.pixels.resize(size_t(raster->width)*raster->height);
    for(unsigned y=0;y<raster->height;++y)
        std::memcpy(visit.paint.pixels.data()+y*raster->width,
            static_cast<const char*>(bits.pBits)+y*bits.Pitch,raster->width*sizeof(uint32_t));
    raster->pTexture->UnlockRect(0);
}
void clearFloraBuildPreview(EditorVisit& visit){
    if(!visit.buildPreview)return;
    auto* preview=visit.buildPreview.get();
    if(auto* world=preview->GetModelWorld())world->SetInWorld(preview,false);
    if(visit.previewUsesColor)preview->mFlags|=Graphics::kModelFlagUseColor;
    for(const auto& part:visit.buildModels)
        if(auto* world=part->GetModelWorld())world->SetInWorld(part.get(),true);
    visit.buildPreview=nullptr;
    visit.buildModels.clear();
}
void previewFloraBuild(EditorVisit& visit,Editors::cEditor& active){
    auto* model=active.GetEditorModel();
    auto* skin=active.GetSkin();
    if(!active.IsMode(Editors::Mode::BuildMode) || !model || !skin || !model->mbAllBlocksLoaded){
        clearFloraBuildPreview(visit);
        return;
    }
    if((GetAsyncKeyState(VK_LBUTTON)&0x8000) || GetTickCount64()<visit.previewAfterInput ||
       model->mSkinNeedsUpdating || visit.previewHistoryIndex!=active.mEditHistoryIndex){
        clearFloraBuildPreview(visit);
        if((GetAsyncKeyState(VK_LBUTTON)&0x8000) || GetTickCount64()<visit.previewAfterInput)return;
        if(visit.previewHistoryIndex!=active.mEditHistoryIndex || !skin->mpMeshHQ){
            visit.previewHistoryIndex=active.mEditHistoryIndex;
            skin->PaintSkin(model);
            visit.previewAfterInput=GetTickCount64()+800;
            return;
        }
    }
    if(visit.buildPreview || skin->IsPainting())return;
    auto* mesh=skin->mpMeshHQ;
    auto* preview=mesh?mesh->mpModel.get():nullptr;
    auto* raster=mesh && mesh->mDiffuseTexture?mesh->mDiffuseTexture->GetRaster():nullptr;
    if(!preview || !raster || raster->width<128 || !preview->GetModelWorld())return;
    if(!galaxy_wildlife_view::applyPlantPaint(model->mKey,mesh->mDiffuseTexture.get()))return;
    for(const auto& block:model->mRigblocks){
        auto* part=block?block->mpModel.get():nullptr;
        if(!part || part==preview || !part->IsVisible())continue;
        if(auto* world=part->GetModelWorld()){
            visit.buildModels.emplace_back(part);
            world->SetInWorld(part,false);
        }
    }
    visit.buildPreview=preview;
    visit.previewUsesColor=(preview->mFlags&Graphics::kModelFlagUseColor)!=0;
    preview->mFlags&=~Graphics::kModelFlagUseColor;
    preview->GetModelWorld()->SetInWorld(preview,true);
    trace("atlas-flora-build-preview");
}
cStarRecord* starById(uint32_t root){
    auto* manager=Simulator::cStarManager::Get();
    if(!manager)return nullptr;
    for(const auto& sector:manager->mStarRecordGrid)
        for(const auto& star:sector)
            if(star && star->mKey.internalValue==root)return star.get();
    return nullptr;
}
void prepareGalaxyRoots(){
    if(galaxyRootsReady || !campaign)return;
    auto* manager=Simulator::cStarManager::Get();
    if(!manager)return;
    std::set<uint32_t> seen;
    for(const auto& galaxy:galaxies)seen.insert(galaxy.root);
    for(const auto& sector:manager->mStarRecordGrid){
        for(const auto& star:sector){
            if(!star || star->mName.empty() || star->mType<Simulator::StarType::StarG ||
                star->mType>Simulator::StarType::StarM)continue;
            if(seen.insert(star->mKey.internalValue).second)galaxyRoots.push_back(star);
        }
    }
    const auto rank=[](const cStarRecordPtr& star){
        return galaxy_stage::mixSeed(star->mKey.internalValue ^ *campaign);
    };
    std::sort(galaxyRoots.begin(),galaxyRoots.end(),[&](const auto& a,const auto& b){return rank(a)<rank(b);});
    galaxyRootsReady=!galaxyRoots.empty();
}
bool generateGalaxy(Sector sector){
    if(galaxies.size()>=galaxySaveCapacity || galaxyRoots.empty())return false;
    const auto star=galaxyRoots.back();
    galaxyRoots.pop_back();
    const auto place=galaxy_stage::galaxyPlace(*campaign,sector,sectorCounts[sector]++);
    galaxies.push_back({star->mKey.internalValue,wide(star->mName),sector,place});
    return true;
}
void streamGalaxies(){
    if(saveBlocked || !campaign)return;
    prepareGalaxyRoots();
    if(galaxyRoots.empty())return;
    const float reach=.68f/universeCamera.zoom;
    const auto first=galaxy_stage::sectorAt(universeCamera.x-reach,universeCamera.y-reach);
    const auto last=galaxy_stage::sectorAt(universeCamera.x+reach,universeCamera.y+reach);
    const auto before=galaxies.size();
    for(int y=first.y;y<=last.y;++y)
        for(int x=first.x;x<=last.x;++x){
            const Sector sector{x,y};
            const auto count=galaxy_stage::sectorGalaxyCount(*campaign,sector);
            while(sectorCounts[sector]<count && generateGalaxy(sector)){}
        }
    if(galaxies.size()!=before && save())trace("atlas-galaxies-generated");
}
void createGalaxy(){
    auto sector=galaxy_stage::sectorAt(universeCamera.x,universeCamera.y);
    while(sectorCounts[sector]>=8)++sector.x;
    if(!generateGalaxy(sector)){notice=L"Свободная область не найдена.";return;}
    universeSelection=galaxies.size()-1;
    universeCamera.x=galaxies.back().place.x;
    universeCamera.y=galaxies.back().place.y;
    notice=L"Новая галактика готова. Открой её первую систему.";
    save();
    trace("atlas-galaxy-created");
}
void collectStars(cStarRecord* current=nullptr){
    nearbyStars.clear();starChart.clear();starIndex=0;
    starCamera={};
    if(!current)current=Simulator::GetActiveStarRecord();
    auto* stars=Simulator::cStarManager::Get();
    if(!current || !stars)return;
    nearbyStars.emplace_back(current);
    struct Neighbor { cStarRecordPtr star; float distance; };
    std::vector<Neighbor> nearby;
    for(const auto& sector:stars->mStarRecordGrid){
        for(const auto& candidate:sector){
            if(!candidate || candidate.get()==current || candidate->mName.empty() ||
               candidate->mType<Simulator::StarType::StarG || candidate->mType>Simulator::StarType::BinaryMM)continue;
            const auto d=candidate->mPosition-current->mPosition;
            nearby.push_back({candidate,d.Dot(d)});
        }
    }
    const size_t count=std::min(nearby.size(),size_t(47));
    std::partial_sort(nearby.begin(),nearby.begin()+count,nearby.end(),
        [](const auto& a,const auto& b){return a.distance<b.distance;});
    for(size_t i=0;i<count;++i)nearbyStars.push_back(nearby[i].star);
    const float extent=count?std::max(1.f,std::sqrt(nearby[count-1].distance))/.43f:1.f;
    for(const auto& star:nearbyStars){
        const auto delta=star->mPosition-current->mPosition;
        using Simulator::StarType;
        const uint32_t color=star->mType==StarType::StarO?0x83b9ff:star->mType==StarType::StarM?0xff9874:0xffdc9e;
        starChart.push_back({delta.x/extent,(delta.y*.94f+delta.z*.34f)/extent,color});
    }
}
void openOcean(const World& world){
    if(!selection::leader(world.ecosystem,true))return;
    const auto result=galaxy_surface::enterCells(world.climate.temperature,world.water,world.ecosystem,world.oceanFood);
    if(result==galaxy_surface::Entry::Ready){
        viewingColony=true;
        reportedCreatureFrame=false;
        notice.clear();
        trace("atlas-cells-open");
    }else{
        galaxy_surface::exit();
        notice=result==galaxy_surface::Entry::NoHabitat?
            L"Для наблюдения за клетками нужно больше воды.":L"Не удалось загрузить модели клеток.";
        trace(result==galaxy_surface::Entry::NoHabitat?"atlas-cell-no-habitat":"atlas-cell-unavailable");
    }
}
Simulator::TechLevel settlementTarget(cPlanetRecord& record,const World& world){
    using Simulator::TechLevel;
    using evolution::Stage;
    if(record.mbHomeWorld || !world.population.count || world.lineage.stage<Stage::Tribe ||
       record.mTechLevel==TechLevel::Empire ||
       (world.lineage.stage!=Stage::Space && (!record.mCivData.empty() || record.mTechLevel>=TechLevel::City)))return TechLevel::None;
    const bool existingTribe=!record.mTribeData.empty() || record.mTechLevel>=TechLevel::Tribe;
    if(existingTribe && !world.builtAtlasTribe){
        if(world.lineage.stage<Stage::Civilization || !world.species.instanceID ||
           world.lineage.founder!=record.mKey.internalValue)return TechLevel::None;
        // A catalogued native population is anchored to this planet. Spore may choose
        // a different citizen model when reconstructing its tribe on a later visit.
        if((world.playerFounded || world.lineage.fromCell) && world.species!=nativeSpecies(record))
            return TechLevel::None;
    }
    const auto desired=world.lineage.stage==Stage::Space?TechLevel::Empire:
        world.lineage.stage==Stage::Tribe?TechLevel::Tribe:TechLevel::Civilization;
    return record.mTechLevel<desired?desired:TechLevel::None;
}
bool prepareLandingSpecies(cStarRecord& star,const World* world,bool atlasCity){
    auto* manager=Editors::cSpeciesManager::Get();
    if(!manager)return false;
    if(!atlasCity){
        if(star.mCitizenSpeciesKey.instanceID)
            if(auto* profile=manager->GetSpeciesProfile(star.mCitizenSpeciesKey)){
                star.mpSpeciesProfile=profile;
                return true;
            }
        if(star.mTechLevel>=Simulator::TechLevel::Tribe && ModAPI::GetGameType()==ModAPI::GameType::March2017){
            constexpr uintptr_t imageBase=0x400000,resolveStarSpecies=0xbba670;
            constexpr unsigned char entry[]{0x56,0x8b,0xf1,0x8b,0x4e,0x74,0x8d,0x46,0x74};
            const auto address=baseAddress+resolveStarSpecies-imageBase;
            if(!std::memcmp(reinterpret_cast<const void*>(address),entry,sizeof(entry))){
                using Resolve=Simulator::cSpeciesProfile*(__thiscall*)(cStarRecord*);
                if(reinterpret_cast<Resolve>(address)(&star))return true;
            }
        }
    }
    if(!world || !world->species.instanceID)return false;
    auto* profile=manager->GetSpeciesProfile(world->species);
    if(!profile || !profile->mCreatureKey.instanceID)return false;
    if(star.mCitizenSpeciesKey==profile->mCreatureKey && star.mpSpeciesProfile==profile)return true;
    landingSpecies.emplace(LandingSpecies{cStarRecordPtr(&star),star.mCitizenSpeciesKey,
        profile->mCreatureKey,star.mpSpeciesProfile,profile});
    star.mCitizenSpeciesKey=landingSpecies->temporaryKey;
    star.mpSpeciesProfile=profile;
    return true;
}
bool hasUsableCity(const cPlanetRecord& record){
    return !record.mCivData.empty() && std::all_of(record.mCivData.begin(),record.mCivData.end(),
        [](const auto* civ){return civ && !civ->mCities.empty() && civ->mCities.front();});
}
bool hasUsableTribe(const cPlanetRecord& record){
    return !record.mTribeData.empty() &&
        std::all_of(record.mTribeData.begin(),record.mTribeData.end(),[](const auto* tribe){return tribe!=nullptr;});
}
void prepareColonySites(cPlanetRecord& record){
    unsigned index=0;
    size_t total=0;
    for(const auto* civ:record.mCivData)if(civ)total+=civ->mCities.size();
    for(auto* civ:record.mCivData){
        if(!civ)continue;
        for(auto* city:civ->mCities){
            if(!city)continue;
            const float length=city->mPosition.Length();
            if(!std::isfinite(length) || length<.001f){
                Math::Vector3 site{};
                if(index<record.mTribeData.size() && record.mTribeData[index])
                    site=record.mTribeData[index]->mPosition;
                const float priorLength=site.Length();
                if(!std::isfinite(priorLength) || priorLength<.001f){
                    constexpr float planetRadius=500.f;
                    const float angle=2.f*3.14159265f*index/float(total);
                    site=Math::Vector3{.8f*std::cos(angle),std::sin(angle),.6f*std::cos(angle)}*planetRadius;
                }
                city->mPosition=site;
            }
            ++index;
        }
    }
    if(!record.mTribeData.empty() && !upgradedTribePlanet){
        upgradedTribePlanet=&record;
        formerTribeSites.swap(record.mTribeData);
    }
}
bool realizeSettlement(cPlanetRecord& record,World& world,Simulator::TechLevel desired){
    using Simulator::TechLevel;
    using galaxy_stage::SettlementBuild;
    const bool tribe=desired==TechLevel::Tribe;
    if(desired==TechLevel::Empire){
        auto* star=Simulator::GetActiveStarRecord();
        if(!star || !StarManager.GetEmpireForStar(star)){
            notice=L"У звезды пока нет космического правительства.";
            return false;
        }
    }
    // Commit attribution before handing the record to the native generator.
    const auto result=galaxy_stage::buildAtlasSettlement(tribe?world.builtAtlasTribe:world.builtAtlasCity,save,[&]{
        const auto previous=record.mTechLevel;
        cPlanetRecord::FillPlanetDataForTechLevel(&record,desired);
        const bool built=tribe?hasUsableTribe(record):hasUsableCity(record);
        if(!built){
            if(record.mTribeData.empty() && record.mCivData.empty())record.mTechLevel=previous;
            return false;
        }
        record.mTechLevel=desired;
        return true;
    });
    if(result==SettlementBuild::SaveRejected){
        notice=L"Поселение не создано: Атлас не удалось сохранить.";
        trace("atlas-native-settlement-save-rejected");
        return false;
    }
    if(result==SettlementBuild::Unavailable){
        notice=L"Spore не подготовила данные поселения. Спуск остановлен.";
        trace("atlas-native-settlement-unavailable");
        return false;
    }
    if(!tribe){
        const auto former=record.GetCitizenSpeciesKey();
        if(former.instanceID && world.species.instanceID)
            for(auto* civ:record.mCivData)
                if(civ)for(auto& asset:civ->mModelKeys)
                    if(asset==former)asset=world.species;
    }
    trace(desired==TechLevel::Empire?"atlas-native-space-colony-created":tribe?"atlas-native-tribe-created":"atlas-native-city-created");
    return true;
}
bool focusRenderedPlant(const ResourceKey& key){
    if(!galaxy_wildlife_view::canFocus(key))return false;
    stopWildlife();
    stopPlanetOverview();
    stopSurfaceFlight();
    galaxy_surface::releaseCamera();
    return galaxy_wildlife_view::focusPlant(key);
}
void navigate(bool approach,bool toolsLanding=false){
    if(surfaceToolPending())return;
    const auto context=viewingColony?SpaceContext::Planet:Simulator::GetCurrentContext();
    if(!borrowedSurface && context==SpaceContext::Planet && !landingTarget && !viewingColony &&
       Simulator::GetActivePlanetRecord()){
        borrowedSurface=true;
        surfaceReadySince=GetTickCount64();
    }
    if(borrowedSurface){
        if(approach && context==SpaceContext::Planet && !liftDeadline){
            notice.clear();
            if(galaxy_wildlife_view::cameraActive()){
                galaxy_wildlife_view::releaseCamera();
            }else if(focusingCreature()){
                stopWildlife();
                trace("atlas-wildlife-overview");
            }else if(populationView && galaxy_surface::cameraActive()){
                galaxy_surface::releaseCamera();
                trace("atlas-population-overview");
            }else if(const auto* world=selectedWorld();world && world->lineage.fromCell &&
                     world->lineage.stage==evolution::Stage::Creature){
                const auto model=world->playerHerd?galaxy_surface::landModel(world->ecosystem.branches[*world->playerHerd]):creatureKey(world->species);
                if(model.instanceID && startWildlife(false,model)){
                    trace("atlas-lineage-herd-focused");
                }else if(populationView && galaxy_surface::shownStage()){
                    stopSurfaceFlight();
                    stopPlanetOverview();
                    if(galaxy_surface::focus())trace("atlas-population-camera-focused");
                    else notice=L"Камера существ пока недоступна.";
                }else if(populationUnavailable)notice=populationFailure(*populationUnavailable);
                else notice=L"Потомков выбранной линии пока не видно.";
            }else if(const auto* world=selectedWorld();world && world->wildlifeHabitat &&
                     (!populationView || !world->wildlifeHabitat->population.animals.empty())){
                if(focusManagedWildlife(*world))trace("atlas-individual-wildlife-focused");
                else notice=world->wildlifeHabitat->population.animals.empty()?
                    L"Животных нет. Открой «Терраформирование» → «Посох Жизни».":
                    L"Животных пока не видно в этой области.";
            }else if(const auto* world=selectedWorld();world && world->staffOfLife && startWildlife()){
                trace(focusKind==FocusKind::Citizen?"atlas-citizen-focused":"atlas-wildlife-focused");
            }else if(populationView){
                stopSurfaceFlight();
                stopPlanetOverview();
                if(!galaxy_surface::focus())notice=L"Камера существ пока недоступна.";
                else if(galaxy_surface::shownStage())trace("atlas-population-camera-focused");
            }else if(startWildlife())trace(focusKind==FocusKind::Citizen?"atlas-citizen-focused":"atlas-wildlife-focused");
            else{
                notice=populationUnavailable?populationFailure(*populationUnavailable):L"Поблизости пока нет существ, которых можно рассмотреть.";
                trace("atlas-wildlife-unavailable");
            }
            return;
        }
        if(!approach && context==SpaceContext::Planet && !liftDeadline){
            if(wildlifeDirty)save();
            galaxy_wildlife_view::clear();
            stopSurfaceFlight();
            stopPlanetOverview();
            stopWildlife();
            stopPopulationView();
            terraforming=false;
            const auto now=GetTickCount64();
            liftDeadline=now+surfaceLiftTimeoutMs;
            nextLift=resumedSurface?now:std::max(now,surfaceReadySince+surfaceSettleMs);
            orbitSince=0;
            trace("atlas-stock-surface-zoom-out");
        }
        return;
    }
    if(universeOpen){
        if(approach){universeOpen=false;notice.clear();return;}
        if(universeSelection<galaxies.size()){
            const auto root=galaxies[universeSelection].root;
            if(auto* star=starById(root)){
                collectStars(star);
                activeGalaxy=root;
                regionalNotice.clear();
                queueRegionalSurvey();
                selected.reset();
                universeOpen=false;
                notice.clear();
                trace("atlas-galaxy-entered");
            }else notice=L"Не удалось открыть эту галактику.";
        }
        return;
    }
    if(context==SpaceContext::Galaxy && approach){
        universeOpen=true;
        universeSelection=0;
        for(size_t i=0;i<galaxies.size();++i)if(galaxies[i].root==activeGalaxy)universeSelection=i;
        notice.clear();
        trace("atlas-universe-open");
        return;
    }
    using galaxy_stage::View;
    using galaxy_stage::Destination;
    const auto from=context==SpaceContext::Planet?View::Surface:
        context==SpaceContext::Galaxy?View::Galaxy:View::System;
    const auto* world=selectedWorld();
    const auto destination=galaxy_stage::navigation(from,approach,selected.has_value(),true);
    notice.clear();
    if(destination==Destination::Surface){
        if(!toolsLanding && world && world->population.count && world->lineage.stage==evolution::Stage::Cell){
            openOcean(*world);
            return;
        }
        if(auto* record=selectedRecord();!record || !rocky(*record))return;
        auto* star=Simulator::GetActiveStar();
        if(star && star->mpSolarSystem){
            for(const auto& planet:star->mpSolarSystem->mPlanets){
                if(!planet || !planet->mpPlanetRecord || selected!=planet->mpPlanetRecord->mKey.internalValue)continue;
                if(toolsLanding || !world || world->lineage.stage!=evolution::Stage::Cell || !world->population.count){
                    using Simulator::TechLevel;
                    using galaxy_stage::CityLanding;
                    auto& record=*planet->mpPlanetRecord;
                    auto* system=Simulator::GetActiveStarRecord();
                    const auto entry=atlas.find(*selected);
                    auto* stored=entry!=atlas.end()?&entry->second:nullptr;
                    const auto desired=stored && !saveBlocked?settlementTarget(record,*stored):TechLevel::None;
                    const bool hasCity=!record.mCivData.empty();
                    if(stored && stored->builtAtlasTribe && record.mTechLevel<TechLevel::City &&
                       !record.mTribeData.empty() && !hasUsableTribe(record)){
                        notice=L"Данные племени неполные. Спуск остановлен.";
                        trace("atlas-tribe-data-unavailable");
                        return;
                    }
                    if(stored && stored->builtAtlasCity && hasCity && !hasUsableCity(record)){
                        notice=L"Данные города неполные. Спуск остановлен.";
                        trace("atlas-city-data-unavailable");
                        return;
                    }
                    const bool wantsCity=desired>=TechLevel::City;
                    const bool atlasCity=wantsCity || (stored && stored->builtAtlasCity);
                    const bool profileReady=(hasCity || wantsCity) && system &&
                        prepareLandingSpecies(*system,stored,atlasCity);
                    const auto landing=galaxy_stage::cityLanding(hasCity,wantsCity,profileReady);
                    if(landing==CityLanding::Unavailable){
                        notice=L"Spore не смогла загрузить профиль жителей этого города.";
                        trace("atlas-city-profile-unavailable");
                        return;
                    }
                    if(stored && !saveBlocked){
                        if(stored->staffOfLife)restoreStaffHabitat(record,*stored);
                        if(!stored->floraRoster.empty() || stored->plantStocks)applyLivingFlora(record,*stored);
                        if(!stored->wildlifeHabitat)applyFaunaRoster(record,*stored);
                        if(desired==TechLevel::Tribe || (wantsCity && landing==CityLanding::City)){
                            if(!realizeSettlement(record,*stored,desired)){
                                restoreLandingSpecies();
                                return;
                            }
                        }else if(wantsCity)trace("atlas-city-deferred-no-profile");
                        if(stored->builtAtlasCity && record.mTechLevel>=TechLevel::City && hasUsableCity(record))
                            prepareColonySites(record);
                    }
                    restoreOrbitCamera();
                    if(native_solar::atlasLand(planet.get())){
                        takePresentation();
                        cancelPointer();
                        landingTarget=selected;
                        landingDeadline=GetTickCount64()+landingTimeoutMs;
                        trace("atlas-stock-landing-requested");
                    }else{
                        restoreLandingSpecies();
                        notice=L"Не удалось начать спуск на эту планету.";
                        trace("atlas-stock-landing-rejected");
                    }
                    return;
                }
                openOcean(*world);
                return;
            }
        }
    }else if(destination==Destination::Galaxy){
        collectStars();
        queueRegionalSurvey();
        restoreOrbitCamera();
        if(native_solar::atlasMap()){
            trace("atlas-map-entered");
        }
        else notice=L"Не удалось открыть обзор звёзд.";
    }else if(destination==Destination::System && from==View::Surface){
        galaxy_surface::exit();
        viewingColony=false;
        trace("atlas-orbit-restored");
    }else if(destination==Destination::System && starIndex<nearbyStars.size()){
        if(native_solar::atlasSystem(nearbyStars[starIndex].get())){
            selected.reset();
            orbitYaw=.85f;
            orbitPitch=.39f;
            orbitZoom=1.f;
            setOrbitCamera();
            trace("atlas-system-entered");
        }else notice=L"Не удалось открыть систему.";
    }
}
bool focusSurfaceSpecies(const ResourceKey& key){
    const auto* world=selectedWorld();
    if(key.typeID!=TypeIDs::flr){
        if(world && world->wildlifeHabitat)return focusManagedWildlife(*world,key);
        return startWildlife(false,{key.instanceID,TypeIDs::crt,key.groupID});
    }
    return focusRenderedPlant(key);
}
bool observeWildlifeSpecies(const ResourceKey& key){
    const auto context=Simulator::GetCurrentContext();
    if(context==SpaceContext::Planet && borrowedSurface && !liftDeadline){
        if(focusSurfaceSpecies(key))return true;
        notice=L"Модель этого вида пока недоступна на поверхности.";
        return false;
    }
    if(context!=SpaceContext::SolarSystem || !selected || surfaceToolPending()){
        notice=L"Поиск вида доступен с орбиты или на поверхности.";
        return false;
    }
    const auto planet=*selected;
    requestedWildlife=key;
    navigate(true,true);
    if(landingTarget==planet)return true;
    requestedWildlife.reset();
    if(notice.empty())notice=L"Посадка для поиска вида недоступна.";
    return false;
}
bool refreshNativeSettlement(){
    if(saveBlocked || !borrowedSurface || viewingColony || landingTarget || liftDeadline || surfaceToolPending() ||
       staffAfterLanding || requestedWildlife || surfaceFlight || wildlifeSubject || galaxy_wildlife_view::cameraActive() ||
       galaxy_surface::cameraActive() || terraforming || openingUniverse || overlay!=season_view::AtlasOverlay::None ||
       GetTickCount64()-surfaceReadySince<surfaceSettleMs || Simulator::GetCurrentContext()!=SpaceContext::Planet)return false;
    auto* record=Simulator::GetActivePlanetRecord();
    const auto* world=selectedWorld();
    if(!record || !world || selected!=record->mKey.internalValue)return false;
    const auto desired=settlementTarget(*record,*world);
    if(desired==Simulator::TechLevel::None)return false;
    const galaxy_stage::SettlementRefresh request{*selected,
        desired==Simulator::TechLevel::Empire?evolution::Stage::Space:
        desired==Simulator::TechLevel::Tribe?evolution::Stage::Tribe:evolution::Stage::Civilization};
    if(!galaxy_stage::needsSettlementRefresh(request,record->mKey.internalValue,attemptedSettlementRefresh))return false;
    if(desired>=Simulator::TechLevel::City){
        const auto now=GetTickCount64();
        const bool alreadyReported=cityProfileRetry &&
            !galaxy_stage::needsSettlementRefresh(request,record->mKey.internalValue,cityProfileRetry->target);
        if(alreadyReported && now<cityProfileRetry->nextCheck)return false;
        auto* manager=Editors::cSpeciesManager::Get();
        const auto* profile=manager && world->species.instanceID?manager->GetSpeciesProfile(world->species):nullptr;
        if(!profile || !profile->mCreatureKey.instanceID){
            constexpr ULONGLONG cityProfileRetryMs=2000;
            cityProfileRetry=CityProfileRetry{request,now+cityProfileRetryMs};
            if(alreadyReported)return false;
            notice=L"Город появится, когда Spore сможет загрузить профиль жителей.";
            trace("atlas-settlement-refresh-no-profile");
            return true;
        }
    }
    cityProfileRetry.reset();
    navigate(false);
    if(!liftDeadline)return false;
    attemptedSettlementRefresh=request;
    settlementAfterLift=request;
    trace("atlas-settlement-refresh-requested");
    return true;
}
void updateSurfaceTools(SpaceContext context){
    if(!staffPlanet)return;
    using galaxy_stage::StaffPhase;
    auto* record=context==SpaceContext::Planet?Simulator::GetActivePlanetRecord():nullptr;
    const auto planet=*staffPlanet;
    const auto phase=galaxy_stage::staffPhase(planet,record?record->mKey.internalValue:0,
        GetTickCount64(),staffStarted+staffPresentationMs);
    if(phase==StaffPhase::Preparing)return;
    staffPlanet.reset();
    if(phase==StaffPhase::Interrupted){
        notice=L"Посох Жизни прерван: поверхность выбранной планеты закрылась.";
        trace("atlas-staff-interrupted");
        return;
    }
    const auto entry=atlas.find(planet);
    auto world=entry==atlas.end()?snapshot(*record):entry->second;
    auto previousRecord=captureStaffRecord(*record);
    world.staffOfLife=false;
    if(!restoreStaffHabitat(*record,world)){
        notice=L"Посох Жизни не применён: не удалось подготовить климат и полный набор видов T3.";
        trace("atlas-staff-preparation-failed");
        return;
    }
    registerStaffHabitat(*record,world);
    auto* terra=Simulator::cTerraformingManager::Get();
    if(!terra || !staffHabitatReady(*record,*terra)){
        applyStaffRecord(*record,std::move(previousRecord));
        notice=L"Посох Жизни не применён: итоговая экосистема не подтвердила T3.";
        trace("atlas-staff-final-check-failed");
        return;
    }
    if(entry==atlas.end())atlas.emplace(planet,std::move(world));
    else std::swap(entry->second,world);
    if(!save()){
        if(entry==atlas.end())atlas.erase(planet);
        else std::swap(entry->second,world);
        applyStaffRecord(*record,std::move(previousRecord));
        notice=L"Посох Жизни отменён: Атлас не удалось сохранить.";
        trace("atlas-staff-save-rolled-back");
        return;
    }
    updateStaffSurfaceMaterial(*record,previousRecord.water);
    populationUnavailable.reset();
    notice=L"Посох Жизни применён · T3. Пищевая сеть восстановлена.";
    trace("atlas-staff-of-life-t3");
}
const wchar_t* stageName(evolution::Stage stage){
    constexpr const wchar_t* names[]{L"Клетка",L"Существо",L"Племя",L"Цивилизация",L"Космос"};
    return names[unsigned(stage)];
}
ResourceKey founderCreature(evolution::Seed seed){
    selection::Branch branch;
    branch.seed=seed;
    return galaxy_surface::landModel(branch);
}
constexpr uint32_t systemID(uint32_t planet){return planet&0x00ffffff;}
const Math::Vector3* systemPosition(uint32_t id){
    const auto key=systemID(id);
    if(const auto it=systemPositions.find(key);it!=systemPositions.end())return &it->second;
    const auto* star=starById(key);
    return star?&systemPositions.try_emplace(key,star->mPosition).first->second:nullptr;
}
float systemDistanceSquared(uint32_t first,uint32_t second){
    const auto* a=systemPosition(first);
    const auto* b=systemPosition(second);
    if(!a || !b)return std::numeric_limits<float>::infinity();
    const auto delta=*a-*b;
    return delta.Dot(delta);
}
unsigned leadingPopulation(const World& world){
    const auto lead=world.playerHerd?world.playerHerd:selection::leader(world.ecosystem);
    return world.lineage.fromCell && lead?world.ecosystem.branches[*lead].count:world.population.count;
}
void populationEvent(World& world,std::wstring subject,unsigned gained,unsigned lost,const wchar_t* cause){
    if(lost)publishDeath(world,subject+L" · погибло "+std::to_wstring(lost)+L" · "+cause+L".");
    if(gained)publishEvent(world,subject+L" · прирост +"+std::to_wstring(gained)+L".");
}
const wchar_t* branchLoss(selection::LossCause cause){
    switch(cause){
    case selection::LossCause::ResourceCompetition:return L"конкуренция за ресурсы среды";
    case selection::LossCause::Climate:return L"непригодный климат";
    case selection::LossCause::OceanLoss:return L"нехватка воды";
    }
    return L"причина неизвестна";
}
const wchar_t* cargoName(society::Cargo cargo){
    return cargo==society::Cargo::Food?L"продовольствие":L"материалы";
}
void feedSeededCreatures(World& world){
    world.landFed=false;
    if(!world.foodWeb || (!world.playerFounded && !world.lineage.fromCell))return;
    using evolution::Stage;
    unsigned creatures=0;
    if(world.lineage.fromCell){
        for(const auto& branch:world.ecosystem.branches)
            if(branch.stage==Stage::Creature)creatures+=branch.count;
    }else if(world.lineage.stage==Stage::Creature)creatures=world.population.count;
    if(!creatures)return;
    const auto foraging=food::forage(world.foodWeb->plants,creatures);
    if(world.plantStocks)species_habitat::graze(*world.plantStocks,foraging.eaten);
    world.landFed=foraging.eaten!=0;
    if(world.landFed)publishEvent(world,L"Наземные существа съели корма: "+std::to_wstring(foraging.eaten)+L".");
    if(!foraging.deaths)return;
    if(world.lineage.fromCell){
        unsigned seen=0,assigned=0;
        for(auto& branch:world.ecosystem.branches){
            if(branch.stage!=Stage::Creature)continue;
            seen+=branch.count;
            const auto losses=foraging.deaths*seen/creatures;
            branch.count-=losses-assigned;
            assigned=losses;
        }
    }
    world.population.count-=foraging.deaths;
    populationEvent(world,L"Наземные существа",0,foraging.deaths,L"голод");
}
void syncObservedFlora(uint32_t planet,const World& world){
    if(!world.plantStocks || !borrowedSurface || selected!=planet)return;
    auto* record=Simulator::GetActivePlanetRecord();
    if(!record || record->mKey.internalValue!=planet)return;
    const auto plants=livingFlora(world);
    if(plants.size()==record->mPlantSpecies.size() &&
       std::equal(plants.begin(),plants.end(),record->mPlantSpecies.begin()))return;
    if(plants.empty())record->mPlantSpecies.clear();
    else record->mPlantSpecies.assign(plants.data(),plants.data()+plants.size());
}
struct CivicPopulation {
    evolution::Stage stage=evolution::Stage::Cell;
    unsigned count=0;
    std::optional<unsigned> branch;
};
CivicPopulation civicPopulation(const World& world){
    using evolution::Stage;
    if(!world.lineage.fromCell)return {world.lineage.stage,world.population.count,{}};
    if(world.playerHerd){
        const auto& branch=world.ecosystem.branches[*world.playerHerd];
        return {branch.stage,branch.count,world.playerHerd};
    }
    CivicPopulation result;
    for(unsigned slot=0;slot<world.ecosystem.branches.size();++slot){
        const auto& branch=world.ecosystem.branches[slot];
        if(branch.count && (branch.stage==Stage::Tribe || branch.stage==Stage::Civilization) &&
           std::pair{branch.stage,branch.count}>std::pair{result.stage,result.count})
            result={branch.stage,branch.count,slot};
    }
    return result;
}
bool usesLogistics(CivicPopulation population){
    return population.count && (population.stage==evolution::Stage::Tribe || population.stage==evolution::Stage::Civilization);
}
void cancelIdleShipment(World& world){
    if(world.society.shipment.cargo==society::Cargo::None || usesLogistics(civicPopulation(world)))return;
    world.society.shipment={};
    publishEvent(world,L"Доставка отменена: снабжение поселений завершилось.");
}
void advance(){
    const bool discovered=surveyNextSystem();
    if(std::none_of(atlas.begin(),atlas.end(),[](const auto& entry){
        const auto& world=entry.second;
        return world.flight || (!world.destroyed && (world.population.count || world.foodWeb ||
            world.society.shipment.cargo!=society::Cargo::None ||
            (world.lineage.fromCell && ((world.water>0.f && world.oceanFood<ocean::maximumFood) ||
                                       (world.water<=0.f && world.oceanFood)))));
    })){
        if(discovered)save();
        return;
    }
    std::wstring event;
    std::optional<unsigned> visualEvolution;
    bool emergedInView=false,extinctInView=false,returnedToOcean=false;
    for(auto& [key,world]:atlas){
        if(world.destroyed)continue;
        world.oceanEvent.clear();
        if(world.foodWeb){
            auto& web=*world.foodWeb;
            const auto before=web;
            food::Changes changes;
            if(world.wildlifeHabitat){
                const float elapsed=world.wildlifeAdvanced-evolution::generationSeconds;
                if(elapsed<0.f)advanceManagedWildlife(world,-elapsed);
                world.wildlifeAdvanced=std::max(0.f,elapsed);
                changes=std::exchange(world.wildlifeChanges,{});
                world.wildlifeEventReported.fill(false);
            }else{
                changes=food::advance(web,foodConditions(world),!world.plantStocks);
                if(world.plantStocks)species_habitat::graze(*world.plantStocks,changes.grazed);
            }
            if(world.plantStocks){
                std::array<species_habitat::PlantChanges,species_habitat::maximumPlantSpecies> plants{};
                const auto total=species_habitat::advance(*world.plantStocks,foodConditions(world),&plants);
                changes.plantGrowth+=total.growth;
                changes.plantDeaths+=total.deaths;
                for(size_t slot=0;slot<world.floraRoster.size();++slot){
                    const auto& change=plants[slot];
                    if(!change.deaths && !change.growth)continue;
                    const auto name=L"«"+assetName(world.floraRoster[slot],L"Растение")+L"»";
                    if(change.deaths)
                        publishDeath(world,name+L" · потеря биомассы "+std::to_wstring(change.deaths)+L" · условия ограничили рост.");
                    if(change.growth)
                        publishEvent(world,name+L" · прирост биомассы "+std::to_wstring(change.growth)+L".");
                }
                web.plants=species_habitat::biomass(*world.plantStocks);
            }
            world.foodReport=L"Съедено растений: "+std::to_wstring(changes.grazed)+L" · добыча: "+
                std::to_wstring(changes.hunted)+L" · родилось: "+
                std::to_wstring(changes.herbivoreBirths+changes.predatorBirths)+L" · погибло: "+
                std::to_wstring(changes.herbivoreDeaths+changes.predatorDeaths+changes.hunted);
            if(!world.wildlifeHabitat){
                if(!world.plantStocks)
                    populationEvent(world,L"Растения",changes.plantGrowth,changes.plantDeaths,L"условия ограничивают растительность");
                populationEvent(world,L"Травоядные",changes.herbivoreBirths,changes.herbivoreDeaths,
                    !changes.herbivoreHabitatLoss?L"нехватка корма":changes.herbivoreDeaths==changes.herbivoreHabitatLoss?
                    L"предел вместимости среды":L"предел вместимости среды и нехватка корма");
                populationEvent(world,L"Травоядные",0,changes.hunted,L"охота хищников");
                populationEvent(world,L"Хищники",changes.predatorBirths,changes.predatorDeaths,
                    !changes.predatorHabitatLoss?L"нехватка добычи":changes.predatorDeaths==changes.predatorHabitatLoss?
                    L"предел вместимости среды":L"предел вместимости среды и нехватка добычи");
                if(before.herbivores && !web.herbivores)addJournal(world,L"Травоядные исчезли из пищевой сети.");
                if(before.predators && !web.predators)addJournal(world,L"Хищники исчезли из пищевой сети.");
                if(before.plants && !web.plants)addJournal(world,L"Запас растительности исчерпан.");
            }
        }
        const auto aquatic=world.lineage.fromCell?selection::population(world.ecosystem,true):0u;
        world.oceanMeal=world.lineage.fromCell?ocean::advance(world.oceanFood,aquatic,world.water,world.climate.temperature):0u;
        if(world.oceanMeal)publishEvent(world,L"Клетки поглотили питательных веществ: "+std::to_wstring(world.oceanMeal)+L".");
        cancelIdleShipment(world);
        auto& p=world.population;
        const auto previousPopulation=p.count;
        const auto previousStage=world.lineage.stage;
        const auto previousProgress=world.lineage.progress;
        feedSeededCreatures(world);
        syncObservedFlora(key,world);
        if(!previousPopulation)continue;
        const auto social=civicPopulation(world);
        const auto civic=society::advance(world.society,social.stage,social.count,
            availableFlora(world),world.water,world.climate.atmosphere);
        if(civic.founded)publishEvent(world,L"Появились два поселения. Началось снабжение.");
        if(civic.dispatched.cargo!=society::Cargo::None)
            publishEvent(world,std::wstring(L"Отправлен груз · ")+cargoName(civic.dispatched.cargo)+
                L" +"+std::to_wstring(civic.dispatched.amount)+L".");
        if(civic.delivered.cargo!=society::Cargo::None)
            publishEvent(world,std::wstring(L"Поселение получило ")+cargoName(civic.delivered.cargo)+
                L" +"+std::to_wstring(civic.delivered.amount)+L".");
        if(civic.populationLoss){
            if(social.branch)world.ecosystem.branches[*social.branch].count-=civic.populationLoss;
            p.count-=civic.populationLoss;
            populationEvent(world,stageName(social.stage),0,civic.populationLoss,L"голод в поселении");
        }
        const bool progressReady=!usesLogistics(social) || civic.progressReady;
        bool evolved;
        if(world.lineage.fromCell){
            if(world.playerHerd && world.landFed){
                auto& herd=world.ecosystem.branches[*world.playerHerd];
                herd.temperature+=std::clamp(world.climate.temperature-herd.temperature,-.025f,.025f);
            }
            const auto changes=selection::advance(world.ecosystem,world.climate,availableFlora(world),world.water,
                ocean::selectionFood(world.oceanFood,world.water),world.playerHerd);
            for(unsigned i=0;i<world.ecosystem.branches.size();++i){
                const auto& change=changes.branches[i];
                if(!change.births && !change.deaths)continue;
                const auto& branch=world.ecosystem.branches[i];
                const bool cell=branch.stage==evolution::Stage::Cell;
                const auto model=cell?galaxy_surface::cellModel(branch):galaxy_surface::landModel(branch);
                populationEvent(world,assetName(model,cell?L"Клетки":L"Наземные существа"),
                    change.births,change.deaths,branchLoss(change.cause));
                if(cell && selected==key && viewingColony){
                    const auto watched=observedPlanet==key && observedBranch?observedBranch:selection::leader(world.ecosystem,true);
                    if(watched==i)world.oceanEvent=world.sceneEvent;
                }
            }
            const bool tribeReady=!civic.populationLoss && world.society.foodDeliveries>0 &&
                world.water>=.18f && world.climate.atmosphere>=.36f;
            const bool industryReady=social.stage==evolution::Stage::Civilization && civic.progressReady;
            const bool emerged=selection::develop(world.ecosystem,world.climate,availableFlora(world),world.water,
                world.lineage.exchanges,tribeReady,industryReady);
            if(emerged){
                if(!world.foodWeb)world.foodWeb=food::initial(world.plants,1);
                publishEvent(world,L"Клеточная линия вышла на сушу.");
            }
            emergedInView=emergedInView || (emerged && viewingColony && selected==key);
            p.count=selection::population(world.ecosystem);
            if(world.playerHerd && !world.ecosystem.branches[*world.playerHerd].count)world.playerHerd.reset();
            const auto leader=world.playerHerd?world.playerHerd:selection::leader(world.ecosystem);
            if(!leader){
                world.lastPopulationChange=-int(previousPopulation);
                world.lineage.progress=0;
                if(viewingColony && selected==key){
                    extinctInView=true;
                    event=world.name+L" · Все линии вымерли.";
                }
                ++world.generation;
                cancelIdleShipment(world);
                continue;
            }
            const auto& branch=world.ecosystem.branches[*leader];
            if(world.playerFounded && !world.playerHerd && branch.stage!=evolution::Stage::Cell)
                world.playerHerd=leader;
            syncLeader(world);
            ++world.lineage.turns;
            returnedToOcean=returnedToOcean || (borrowedSurface && selected==key &&
                previousStage!=evolution::Stage::Cell && branch.stage==evolution::Stage::Cell);
            evolved=previousStage<branch.stage;
            if(selected==key && world.playerHerd && !viewingColony &&
               (borrowedSurface || Simulator::GetCurrentContext()==SpaceContext::SolarSystem) &&
               (evolved || (previousStage==evolution::Stage::Creature &&
                branch.progress>=evolution::stageProgress[unsigned(evolution::Stage::Creature)]/2 &&
                previousProgress<evolution::stageProgress[unsigned(evolution::Stage::Creature)]/2)))visualEvolution=leader;
        }else{
            evolution::GenerationChanges changes;
            evolved=evolution::advance(world.lineage,p,world.climate,availableFlora(world),world.water,
                progressReady?evolution::SettlementProgress::Ready:evolution::SettlementProgress::Blocked,&changes);
            const auto& change=changes.population;
            populationEvent(world,stageName(previousStage),change.births,change.deaths,
                change.loss==ecology::LossCause::HabitatStress?L"неподходящие условия среды":L"предел вместимости среды");
            populationEvent(world,stageName(previousStage),0,changes.waterDeaths,L"нехватка воды");
        }
        world.lastPopulationChange=int(p.count)-int(previousPopulation);
        ++world.generation;
        if(evolved){
            publishEvent(world,std::wstring(L"В Атласе достигнут этап «")+stageName(world.lineage.stage)+L"».");
            if(selected==key)event=world.name+L" · "+stageName(world.lineage.stage);
            else if(world.galaxy==activeGalaxy)regionalNotice=world.name+L" · "+stageName(world.lineage.stage);
            if(world.lineage.stage==evolution::Stage::Creature){
                trace("atlas-cell-evolved-to-creature");
            }else if(world.lineage.stage==evolution::Stage::Tribe)trace("atlas-tribe-emerged");
            else if(world.lineage.stage==evolution::Stage::Civilization)trace("atlas-civilization-emerged");
            else trace("atlas-space-emerged");
        }
        cancelIdleShipment(world);
    }
    std::set<uint32_t> incoming;
    for(auto& [origin,first]:atlas){
        if(!first.flight)continue;
        const auto id=first.flight->destination;
        const auto target=atlas.find(id);
        std::optional<ecology::Climate> landingClimate;
        const bool originAvailable=!first.destroyed && first.lineage.stage==evolution::Stage::Space &&
            leadingPopulation(first)>=evolution::settlementPopulation;
        if(target!=atlas.end() && originAvailable){
            const auto& world=target->second;
            if(!world.destroyed && !world.species.instanceID && !world.population.count && first.galaxy==world.galaxy)
                landingClimate=evolution::settlementPlan(first.lineage,leadingPopulation(first),
                    first.population.traits,world.climate,availableFlora(world),first.playerFounded);
        }
        const auto step=expedition::advance(*first.flight,true,landingClimate.has_value());
        if(step==expedition::Step::Travelling){
            incoming.insert(id);
            continue;
        }
        first.flight.reset();
        if(step==expedition::Step::Aborted){
            const auto cancelled=!originAvailable?L"Экспедиция отменена · отправитель больше не может её поддерживать.":
                target==atlas.end()?L"Экспедиция отменена · цель недоступна.":
                L"Экспедиция отменена · условия на "+target->second.name+L" изменились.";
            publishEvent(first,cancelled);
            if(target!=atlas.end())publishEvent(target->second,cancelled);
            if(first.galaxy==activeGalaxy)regionalNotice=cancelled;
            trace("atlas-expedition-aborted");
            continue;
        }
        auto& world=target->second;
        const bool prepared=landingClimate->atmosphere>world.climate.atmosphere;
        ++first.lineage.settlements;
        world.climate=*landingClimate;
        world.lineage=first.lineage;
        world.lineage.turns=world.lineage.progress=world.lineage.settlements=0;
        world.playerFounded=false;
        world.cell=first.cell;
        world.species=first.species;
        world.society={};
        ecology::found(world.population,first.population.traits);
        if(world.lineage.fromCell){
            world.ecosystem.random=id?id:1;
            auto& branch=world.ecosystem.branches[unsigned(world.cell)];
            branch=first.ecosystem.branches[*selection::leader(first.ecosystem)];
            branch.count=world.population.count;
            branch.progress=0;
        }
        const auto expansion=L"Экспедиция из "+first.name+
            (prepared?L" подготовила атмосферу и заселила ":L" заселила ")+world.name+L".";
        publishEvent(first,expansion);
        publishEvent(world,expansion);
        if(first.galaxy==activeGalaxy)regionalNotice=expansion;
        if(selected==origin || selected==id)event=expansion;
        if(prepared)trace("atlas-expedition-atmosphere-prepared");
        const auto founder=atlas.find(first.lineage.founder);
        if(founder!=atlas.end() && founder->second.playerFounded)trace("atlas-player-lineage-expanded");
        trace("atlas-autonomous-colony");
    }
    auto a=diplomacyCursor?atlas.upper_bound(*diplomacyCursor):atlas.begin();
    size_t remaining=atlas.size();
    unsigned processed=0;
    for(;remaining && processed<diplomacyBudget;--remaining,++a){
        if(a==atlas.end())a=atlas.begin();
        diplomacyCursor=a->first;
        auto& first=a->second;
        if(first.destroyed || first.lineage.stage!=evolution::Stage::Space || !first.population.count)continue;
        ++processed;
        auto closest=atlas.end();
        float distance=std::numeric_limits<float>::infinity();
        for(auto b=atlas.begin();b!=atlas.end();++b){
            auto& second=b->second;
            if(second.destroyed || !evolution::localContact(first.lineage,second.lineage,leadingPopulation(first),leadingPopulation(second),
                systemID(a->first),systemID(b->first),first.galaxy==second.galaxy))continue;
            const auto pair=std::minmax(first.lineage.founder,second.lineage.founder);
            if(contacts.count({pair.first,pair.second}))continue;
            const auto candidate=systemDistanceSquared(a->first,b->first);
            if(candidate<distance){distance=candidate;closest=b;}
        }
        if(closest!=atlas.end()){
            auto& second=closest->second;
            const auto pair=std::minmax(first.lineage.founder,second.lineage.founder);
            contacts.emplace(pair.first,pair.second);
            ++first.lineage.exchanges;++second.lineage.exchanges;
            const auto exchange=first.name+L" и "+second.name+L" обменялись исследованиями.";
            publishEvent(first,exchange);
            publishEvent(second,exchange);
            if(first.galaxy==activeGalaxy)regionalNotice=exchange;
            trace("atlas-local-contact");
        }
        const auto expeditionPopulation=leadingPopulation(first);
        if(first.flight || first.lineage.settlements || expeditionPopulation<evolution::settlementPopulation)continue;
        auto destination=atlas.end();
        bool prepareAtmosphere=false;
        distance=std::numeric_limits<float>::infinity();
        for(auto candidate=atlas.begin();candidate!=atlas.end();++candidate){
            const auto& [id,world]=*candidate;
            if(world.destroyed || world.species.instanceID || world.population.count || incoming.count(id) ||
               world.galaxy!=first.galaxy || systemID(id)==systemID(a->first))continue;
            const auto plan=evolution::settlementPlan(first.lineage,expeditionPopulation,
                first.population.traits,world.climate,availableFlora(world),first.playerFounded);
            if(!plan)continue;
            const bool prepares=plan->atmosphere>world.climate.atmosphere;
            const float separation=systemDistanceSquared(a->first,id);
            if(!std::isfinite(separation) || (destination!=atlas.end() &&
               std::pair{prepares,separation}>=std::pair{prepareAtmosphere,distance}))continue;
            destination=candidate;
            distance=separation;
            prepareAtmosphere=prepares;
        }
        if(destination!=atlas.end()){
            auto& [id,world]=*destination;
            first.flight=expedition::Flight{a->first,id,0};
            incoming.insert(id);
            const auto departure=L"Экспедиция из "+first.name+L" направилась к "+world.name+L".";
            publishEvent(first,departure);
            publishEvent(world,departure);
            if(first.galaxy==activeGalaxy)regionalNotice=departure;
            trace("atlas-expedition-launched");
        }
    }
    const auto* viewed=viewingColony?selectedWorld():nullptr;
    const bool oceanEmpty=viewed && !selection::leader(viewed->ecosystem,true);
    if(oceanEmpty || extinctInView){
        if(viewed && !viewed->population.count)event=viewed->name+L" · Океанские линии вымерли.";
    }else if(emergedInView){
        event=L"Одна из океанских линий вышла на сушу.";
    }else if(returnedToOcean)navigate(false);
    if(!event.empty())notice=std::move(event);
    trace("atlas-generation");
    if(!save())return;
    if(visualEvolution){openEditor(*visualEvolution);return;}
    if(emergedInView && viewed){
        const auto lead=viewed->playerHerd?viewed->playerHerd:selection::leader(viewed->ecosystem);
        if(lead && viewed->ecosystem.branches[*lead].stage==evolution::Stage::Creature &&
           !viewed->ecosystem.branches[*lead].landModel.instance)openEditor(*lead);
    }
}
void startStageExit(){
    updateSettlementVisibility(true);
    leaveAfterLift=false;
    stopSurfaceFlight();
    stopPlanetOverview();
    stopWildlife();
    stopPopulationView();
    restoreOrbitCamera();
    const bool hasCreated=std::any_of(atlas.begin(),atlas.end(),[](const auto& item){return item.second.design.has_value();});
    const auto context=Simulator::GetCurrentContext();
    if(context!=SpaceContext::Planet)restoreLandingSpecies();
    bool canCheckpoint=!hasCreated || context!=SpaceContext::Planet;
    if(hasCreated && canCheckpoint){
        if(context==SpaceContext::SolarSystem)
            if(const auto* record=Simulator::GetActivePlanetRecord()){
                const auto entry=atlas.find(record->mKey.internalValue);
                if(entry!=atlas.end() && entry->second.design)canCheckpoint=native_solar::atlasMap();
            }
        if(canCheckpoint)galaxy_planet_native::detachAll();
    }
    releasePresentation();
    leaving=true;
    native_solar::atlasQuit(canCheckpoint && !saveBlocked);
    trace("atlas-stage-exiting");
}
bool canIntroduce(const World& world,bool aquatic){
    if(aquatic && !galaxy_stage::canObserveCells(world.water,1))return false;
    return world.lineage.fromCell?selection::canIntroduce(world.ecosystem,aquatic):
        aquatic || world.population.count<=selection::habitatCapacity;
}
void prepareEcosystem(World& world,uint32_t planet){
    if(!world.lineage.fromCell){
        world.playerHerd.reset();
        world.ecosystem={};
        world.ecosystem.random=planet?planet:1;
        auto& resident=world.ecosystem.branches[unsigned(world.cell)];
        resident.count=world.population.count;
        resident.temperature=world.population.traits.temperature;
        resident.stage=world.lineage.stage;
        resident.progress=world.lineage.progress;
        resident.landModel={world.species.instanceID,world.species.typeID,world.species.groupID};
        world.lineage.fromCell=true;
    }
}
bool introduce(World& world,selection::Branch branch,uint32_t planet){
    prepareEcosystem(world,planet);
    if(!selection::introduce(world.ecosystem,branch))return false;
    world.population.count=selection::population(world.ecosystem);
    syncLeader(world);
    return true;
}
Orbit layout(float width,float height);
void updateDraftHeightMap(PlanetDraft& draft){
    draft.heights.emplace();
    if(!galaxy_planet_native::sampleBaseTerrain(draft.design,*draft.heights))draft.heights.reset();
}
void openPlanetDraft(){
    const auto* system=Simulator::GetActiveStarRecord();
    if(!system || saveBlocked || Simulator::GetCurrentContext()!=SpaceContext::SolarSystem)return;
    planetDraft.emplace();
    planetDraft->system=system->mKey.internalValue;
    planetDraft->design.name=L"Новый мир "+std::to_wstring(unsigned(system->mPlanetCount)+1);
    overlay=season_view::AtlasOverlay::PlanetEditor;
    updateDraftHeightMap(*planetDraft);
    trace("atlas-planet-editor-open");
}
void commitPlanetDraft(){
    auto& draft=*planetDraft;
    auto* system=Simulator::GetActiveStarRecord();
    auto* star=Simulator::GetActiveStar();
    if(!system || !star || !star->mpSolarSystem || draft.system!=system->mKey.internalValue ||
       Simulator::GetCurrentContext()!=SpaceContext::SolarSystem || saveBlocked){
        draft.message=L"Вернись на орбиту выбранной системы.";
        return;
    }
    const auto target=galaxy_planet_native::nextId(*system);
    if(!target || atlas.count(*target)){
        draft.message=L"В этой системе нет свободной орбиты для новой планеты.";
        return;
    }
    const auto& design=draft.design;
    if(design.name.find_first_not_of(L" \t")==std::wstring::npos || !planet_design::valid(design)){
        draft.message=L"Задай имя и проверь параметры планеты.";
        return;
    }
    World created;
    created.name=design.name;
    created.climate={design.temperature,design.atmosphere};
    created.water=design.water;
    created.galaxy=activeGalaxy;
    created.lineage.founder=*target;
    created.design=design;
    auto [entry,inserted]=atlas.emplace(*target,std::move(created));
    if(!inserted)return;
    if(!galaxy_planet_native::attach(*system,*star->mpSolarSystem,*target,design)){
        atlas.erase(entry);
        draft.message=L"Spore не смогла сформировать эту планету.";
        return;
    }
    if(!save()){
        galaxy_planet_native::detach(*system,*star->mpSolarSystem,*target);
        atlas.erase(entry);
        draft.message=L"Не удалось записать кампанию. Черновик остался открыт.";
        return;
    }
    selected=target;
    surveyedSystems.erase(system->mKey.internalValue);
    terraforming=false;
    notice=L"Планета «"+design.name+L"» создана.";
    planetDraft.reset();
    overlay=season_view::AtlasOverlay::None;
    trace("atlas-planet-created");
}
void editPlanetDraft(AtlasAction action){
    using planet_design::Terrain;
    using planet_design::Tool;
    auto& draft=*planetDraft;
    auto& design=draft.design;
    if(action==AtlasAction::Toggle){
        planetDraft.reset();
        overlay=season_view::AtlasOverlay::None;
        trace("atlas-planet-editor-cancelled");
        return;
    }
    if(action==AtlasAction::NamePlanet){
        draft.naming=!draft.naming;
        return;
    }
    draft.naming=false;
    draft.message.clear();
    switch(action){
    case AtlasAction::CommitPlanet:commitPlanetDraft();return;
    case AtlasAction::TerrainPrevious:case AtlasAction::TerrainNext:{
        constexpr unsigned count=unsigned(Terrain::Desert)+1;
        const unsigned offset=action==AtlasAction::TerrainNext?1:count-1;
        design.terrain=Terrain((unsigned(design.terrain)+offset)%count);
        updateDraftHeightMap(draft);
        return;
    }
    case AtlasAction::Cool:case AtlasAction::Warm:
        design.temperature=galaxy_stage::terraformStep(design.temperature,action==AtlasAction::Warm);return;
    case AtlasAction::ThinAir:case AtlasAction::ThickenAir:
        design.atmosphere=galaxy_stage::terraformStep(design.atmosphere,action==AtlasAction::ThickenAir);return;
    case AtlasAction::Drain:case AtlasAction::AddWater:
        design.water=galaxy_stage::terraformStep(design.water,action==AtlasAction::AddWater);return;
    case AtlasAction::OrbitCloser:case AtlasAction::OrbitFarther:
        design.orbit=std::clamp(design.orbit+(action==AtlasAction::OrbitFarther?.125f:-.125f),0.f,1.f);return;
    case AtlasAction::RaiseTerrain:draft.brush=Tool::Raise;return;
    case AtlasAction::LowerTerrain:draft.brush=Tool::Lower;return;
    case AtlasAction::SmoothTerrain:draft.brush=Tool::Smooth;return;
    case AtlasAction::BrushSmaller:case AtlasAction::BrushLarger:
        draft.radius=std::clamp(draft.radius+(action==AtlasAction::BrushLarger?.045f:-.045f),
            planet_design::minBrushRadius,planet_design::maxBrushRadius);
        return;
    case AtlasAction::BrushWeaker:case AtlasAction::BrushStronger:
        draft.strength=std::clamp(draft.strength+(action==AtlasAction::BrushStronger?.1f:-.1f),.1f,1.f);return;
    case AtlasAction::UndoBrush:
        if(!draft.strokeStarts.empty()){
            design.brushes.resize(draft.strokeStarts.back());
            draft.strokeStarts.pop_back();
        }
        return;
    default:return;
    }
}
void updatePlanetDraft(const game_window::PointerInput& input,bool finishNaming){
    auto& draft=*planetDraft;
    if(finishNaming)draft.naming=false;
    draft.yaw=std::remainder(draft.yaw-input.deltaX*.008f,6.2831853f);
    draft.pitch=std::clamp(draft.pitch+input.deltaY*.008f,-1.5f,1.5f);
    const auto p=input.position;
    if(input.wheel && season_view::atlasHit(layout(float(input.clientWidth),float(input.clientHeight)),
        {input.wheelPosition.x,input.wheelPosition.y},view)==AtlasAction::None)
        draft.zoom=std::clamp(draft.zoom*std::pow(1.12f,input.wheel),galaxy_planet_preview::minimumZoom,galaxy_planet_preview::maximumZoom);
    const auto pick=[&](const auto& point){
        if(season_view::atlasHit(layout(float(input.clientWidth),float(input.clientHeight)),
            {point.x,point.y},view)!=AtlasAction::None)return std::optional<terrain3d::Point>{};
        return galaxy_planet_preview::hit(point.x,point.y,input.clientWidth,input.clientHeight,
            draft.design,draft.yaw,draft.pitch,draft.zoom,draft.heights?&*draft.heights:nullptr);
    };
    draft.cursor=input.inside?pick(p):std::nullopt;
    if(!input.clicked && (!input.leftDown || draft.strokeStarts.empty()))return;
    const auto hit=input.clicked?pick(input.click):draft.cursor;
    if(!hit || input.dragging)return;
    auto& marks=draft.design.brushes;
    if(!input.clicked && !marks.empty()){
        const auto& last=marks.back();
        if(last.x*(*hit)[0]+last.y*(*hit)[1]+last.z*(*hit)[2]>std::cos(draft.radius*.62f))return;
    }
    const size_t start=marks.size();
    if(!planet_design::addBrush(draft.design,{(*hit)[0],(*hit)[1],(*hit)[2],draft.radius,draft.strength,draft.brush})){
        draft.message=L"Лимит мазков достигнут. Можно отменить последний.";
        return;
    }
    draft.naming=false;
    draft.message.clear();
    if(input.clicked)draft.strokeStarts.push_back(start);
}
void restoreCreatedPlanets(SpaceContext context){
    if(context!=SpaceContext::SolarSystem){attachedSystem.reset();return;}
    auto* system=Simulator::GetActiveStarRecord();
    auto* star=Simulator::GetActiveStar();
    if(!system || !star || !star->mpSolarSystem || attachedSystem==system->mKey.internalValue)return;
    attachedSystem=system->mKey.internalValue;
    for(auto& [id,world]:atlas){
        if(Simulator::PlanetID(id).GetStarID()!=system->mKey || world.destroyed)continue;
        if(world.staffOfLife && !world.design && !saveBlocked){
            const auto& records=system->GetPlanetRecords();
            const auto index=id>>24;
            if(index==records.size()){
                planet_design::Design restored;
                restored.name=world.name;
                restored.temperature=world.climate.temperature;
                restored.atmosphere=world.climate.atmosphere;
                restored.water=world.water;
                if(galaxy_planet_native::attach(*system,*star->mpSolarSystem,id,restored))
                    trace("atlas-staff-orbit-restored");
            }
            if(index<records.size() && records[index] && records[index]->mKey.internalValue==id &&
               !records[index]->IsDestroyed() && !records[index]->mbHomeWorld)
                restoreStaffHabitat(*records[index],world);
        }
        if(!world.design)continue;
        if(!galaxy_planet_native::attach(*system,*star->mpSolarSystem,id,*world.design)){
            notice=L"Не удалось восстановить созданную планету «"+world.name+L"».";
            trace("atlas-created-planet-restore-failed");
            continue;
        }
        trace("atlas-created-planet-restored");
    }
}
bool canManageFoodWeb(const cPlanetRecord& record,const World& world){
    return !saveBlocked && rocky(record) && !world.destroyed && world.foodWeb &&
        Simulator::GetCurrentContext()==SpaceContext::SolarSystem;
}
std::optional<HerdTransfer> planHerdTransfer(const World& origin,const World& destination,unsigned count){
    HerdTransfer move{origin.wildlifeHabitat->population,destination.wildlifeHabitat->population,
        destination.faunaRoster,destination.faunaProfiles};
    const auto speciesAtDestination=[&](unsigned index)->std::optional<unsigned>{
        if(index>=origin.faunaRoster.size() || !origin.faunaRoster[index].instanceID)return {};
        const auto& key=origin.faunaRoster[index];
        const auto profile=origin.faunaProfiles[index];
        for(unsigned slot=0;slot<move.fauna.size();++slot)
            if(move.fauna[slot]==key && move.profiles[slot]==profile)return slot;
        if(move.fauna.size()>=nativeSpeciesCapacity)return {};
        move.profiles[move.fauna.size()]=profile;
        move.fauna.push_back(key);
        return unsigned(move.fauna.size()-1);
    };
    if(!wildlife::transplantHerbivores(move.origin,move.destination,count,speciesAtDestination))return {};
    return move;
}
std::optional<InventoryPreview> planInventoryTask(cPlanetRecord& record,const World& world,InventoryTask task){
    if(!canManageFoodWeb(record,world))return {};
    InventoryPreview planned{task,*world.foodWeb,*world.foodWeb,{},{},{},{}};
    if(task!=InventoryTask::Relocate){
        const auto intervention=task==InventoryTask::RestorePlants?food::Intervention::RestorePlants:food::Intervention::Adapt;
        if(!food::intervene(planned.after,intervention))return {};
        if(task==InventoryTask::RestorePlants && world.plantStocks){
            planned.plants=world.plantStocks;
            auto remaining=planned.after.plants-planned.before.plants;
            for(auto& stock:*planned.plants){
                if(!stock.biomass)continue;
                const auto increase=std::min(remaining,food::excess(species_habitat::maximumPlantBiomass,stock.biomass));
                stock.biomass+=increase;
                remaining-=increase;
            }
            planned.after.plants-=remaining;
            if(planned.after.plants==planned.before.plants)return {};
        }
        const auto conditions=foodConditions(world);
        if(task==InventoryTask::Adapt && food::suitability(conditions,planned.before.adaptation)>=
            food::suitability(conditions,planned.after.adaptation))return {};
        return planned;
    }
    float bestHabitat=-1.f;
    for(const auto& choice:worlds){
        if(choice.id==record.mKey.internalValue || !choice.record || !rocky(*choice.record))continue;
        const auto candidate=atlas.find(choice.id);
        if(candidate==atlas.end() || candidate->second.destroyed || candidate->second.galaxy!=world.galaxy || !candidate->second.foodWeb)continue;
        const auto conditions=foodConditions(candidate->second);
        const auto& target=*candidate->second.foodWeb;
        const float habitat=food::suitability(conditions,target.adaptation);
        if(habitat<=bestHabitat)continue;
        auto origin=planned.before,destination=target;
        const auto moved=food::relocate(origin,destination,conditions);
        if(!moved)continue;
        std::optional<HerdTransfer> herd;
        if(world.wildlifeHabitat){
            if(candidate->second.wildlifeHabitat)herd=planHerdTransfer(world,candidate->second,moved);
            else{
                auto modeled=candidate->second;
                if(!target.herbivores && !target.predators)modeled.wildlifeHabitat.emplace();
                else if(!establishManagedWildlife(modeled,*choice.record,{0.f,0.f,1.f}))continue;
                herd=planHerdTransfer(world,modeled,moved);
                if(herd)herd->provisionalDestination=true;
            }
            if(!herd)continue;
        }
        planned.herd=std::move(herd);
        planned.after=origin;
        planned.destination=choice.id;
        planned.destinationBefore=target;
        planned.destinationAfter=destination;
        bestHabitat=habitat;
    }
    return planned.destination?std::optional<InventoryPreview>{planned}:std::nullopt;
}
std::wstring foodOutcome(unsigned current,unsigned projected){
    return std::to_wstring(current)+L" → "+std::to_wstring(projected);
}
void fillFoodInventory(cPlanetRecord& record,const World* world){
    if(!world || !world->foodWeb){
        planetInventory.push_back({L"Пищевая цепь пока отсутствует",
            rocky(record)?L"Посох Жизни создаст её после посадки.":L"",{},{}});
        return;
    }
    const auto& state=*world->foodWeb;
    const auto conditions=foodConditions(*world);
    auto forecast=state;
    const auto changes=forecastWildlife(*world,forecast);
    auto previewForecast=inventoryPreview?inventoryPreview->after:forecast;
    if(inventoryPreview)forecastWildlife(*world,previewForecast,inventoryPreview->herd?&inventoryPreview->herd->origin:nullptr,
        nullptr,inventoryPreview->plants?&*inventoryPreview->plants:nullptr);
    const auto text=[&](unsigned current,unsigned next,unsigned proposed,const std::wstring& reason){
        return inventoryPreview?L"Прогноз с действием · "+foodOutcome(next,proposed):
            L"За поколение · "+foodOutcome(current,next)+L" · "+reason;
    };
    const auto restore=planInventoryTask(record,*world,InventoryTask::RestorePlants);
    auto plants=text(state.plants,forecast.plants,previewForecast.plants,L"съедят "+std::to_wstring(changes.grazed)+L" ед.");
    if(restore)plants+=L" · "+std::to_wstring(food::cost(food::Intervention::RestorePlants))+L" запаса";
    else if(world->plantStocks && !state.plants)plants+=L" · добавь растение во вкладке «Виды»";
    else if(state.plants==food::maximumPlants)plants+=L" · запас корма полон";
    else if(state.supplies<food::cost(food::Intervention::RestorePlants))plants+=L" · мало запасов";
    planetInventory.push_back({L"Кормовые растения · "+std::to_wstring(state.plants)+L" ед.",std::move(plants),{},{},
        restore?std::optional{InventoryTask::RestorePlants}:std::nullopt});
    planetInventory.push_back({L"Травоядные · "+std::to_wstring(state.herbivores),
        text(state.herbivores,forecast.herbivores,previewForecast.herbivores,
            L"накормлено "+std::to_wstring(changes.fedHerbivores)+L" из "+std::to_wstring(state.herbivores)),{},{}});
    planetInventory.push_back({L"Хищники · "+std::to_wstring(state.predators),
        text(state.predators,forecast.predators,previewForecast.predators,
            L"добыча "+std::to_wstring(changes.hunted)),{},{}});
    const auto adapt=planInventoryTask(record,*world,InventoryTask::Adapt);
    const auto quality=[&](const food::State& population){
        return unsigned(std::lround(food::suitability(conditions,population.adaptation)*100.f));
    };
    auto adaptationText=std::wstring(L"Устойчивость к температуре · ")+
        std::to_wstring(food::cost(food::Intervention::Adapt))+L" запаса";
    if(inventoryPreview && inventoryPreview->task==InventoryTask::Adapt)
        adaptationText+=L" · пригодность "+foodOutcome(quality(state),quality(inventoryPreview->after))+L"%";
    else if(state.adaptation==food::maximumAdaptation)adaptationText=L"Достигнут предел адаптации.";
    else if(state.supplies<food::cost(food::Intervention::Adapt))
        adaptationText=L"Нужно "+std::to_wstring(food::cost(food::Intervention::Adapt))+L" запаса.";
    else if(!state.herbivores && !state.predators)adaptationText=L"Животные пока отсутствуют.";
    else if(food::suitability(conditions,state.adaptation)>=food::suitability(conditions,state.adaptation+1))
        adaptationText=L"Дальнейшая адаптация к температуре здесь не изменит прогноз.";
    planetInventory.push_back({L"Адаптация · "+std::to_wstring(state.adaptation)+L"/"+std::to_wstring(food::maximumAdaptation),
        std::move(adaptationText),{},{},
        adapt?std::optional{InventoryTask::Adapt}:std::nullopt});
    const auto relocation=planInventoryTask(record,*world,InventoryTask::Relocate);
    const auto transfer=relocation && relocation->destination?atlas.find(*relocation->destination):atlas.end();
    auto transferText=std::wstring(L"В этой системе нет подходящей цели с кормом и свободным местом.");
    if(transfer!=atlas.end()){
        const auto count=relocation->before.herbivores-relocation->after.herbivores;
        transferText=transfer->second.name+L" · особей "+std::to_wstring(count)+L" · "+
            std::to_wstring(food::relocationCost)+L" запаса";
        if(inventoryPreview && inventoryPreview->task==InventoryTask::Relocate){
            auto before=relocation->destinationBefore,after=relocation->destinationAfter;
            forecastWildlife(transfer->second,before);
            forecastWildlife(transfer->second,after,inventoryPreview->herd?&inventoryPreview->herd->destination:nullptr,
                inventoryPreview->herd?&inventoryPreview->herd->profiles:nullptr);
            transferText=transfer->second.name+L" · в следующем поколении "+foodOutcome(before.herbivores,after.herbivores)+L" травоядных";
        }
    }else if(state.supplies<food::relocationCost)transferText=L"Нужно "+std::to_wstring(food::relocationCost)+L" запаса.";
    if(Simulator::GetCurrentContext()!=SpaceContext::SolarSystem)transferText=L"Переселение доступно с орбиты.";
    planetInventory.push_back({L"Переселение травоядных",std::move(transferText),{},{},
        relocation?std::optional{InventoryTask::Relocate}:std::nullopt});
    planetInventory.push_back({L"Последнее поколение",
        world->foodReport.empty()?L"Данные появятся после хода симуляции.":world->foodReport,{},{}});
}
void fillPlanetInventory(cPlanetRecord& record){
    planetInventory.clear();
    const auto* world=selectedWorld();
    if(inventoryTab==InventoryTab::Library){
        std::set<uint32_t> listed;
        const auto add=[&](ResourceKey resource){
            const auto key=creatureKey(resource);
            if(!key.instanceID || !listed.insert(key.instanceID).second)return;
            InventoryEntry row{};
            row.name=assetName(key);
            row.status=key==species?L"Выбран для заселения":dietLabel(key);
            row.copySource=row.seedChoice=row.artwork=key;
            planetInventory.push_back(std::move(row));
        };
        add(species);
        if(world){
            add(world->species);
            for(const auto& key:world->faunaRoster)add(key);
        }
        for(const auto& key:record.mAnimalSpecies)add(key);
        for(const auto& saved:creations(EditorVisit{}))add({saved.instance,saved.type,saved.group});
        std::stable_sort(planetInventory.begin(),planetInventory.end(),[](const auto& first,const auto& second){
            return first.name<second.name;
        });
        return;
    }
    if(inventoryTab==InventoryTab::Ecology){
        fillFoodInventory(record,world);
        return;
    }
    if(inventoryTab==InventoryTab::Journal){
        if(world)for(auto event=world->journal.rbegin();event!=world->journal.rend();++event)
            planetInventory.push_back({*event,L"",{},{}});
        return;
    }
    if(inventoryTab==InventoryTab::Colonies){
        if(world && world->lineage.founder){
            for(const auto& [id,colony]:atlas){
                if(id==world->lineage.founder || colony.lineage.founder!=world->lineage.founder)continue;
                const auto* star=starById(systemID(id));
                auto status=star && !star->mName.empty()?L"Система «"+wide(star->mName)+L"» · ":std::wstring{};
                status+=colony.destroyed?L"уничтожена":colony.population.count?
                    std::to_wstring(colony.population.count)+L" особей":L"нет жителей";
                if(id==record.mKey.internalValue)status+=L" · текущий мир";
                planetInventory.push_back({colony.name,std::move(status),{},{}});
            }
            std::sort(planetInventory.begin(),planetInventory.end(),[](const auto& a,const auto& b){return a.name<b.name;});
        }
        return;
    }
    const bool compositionEditable=!saveBlocked && Simulator::GetCurrentContext()==SpaceContext::SolarSystem && rocky(record);
    if(inventoryTab==InventoryTab::Introduce){
        if(!compositionEditable)return;
        using Kind=CompositionEdit::Kind;
        using Profile=species_habitat::Profile;
        for(const auto kind:{Kind::Plant,Kind::Animal})
            for(const auto profile:{Profile::Standard,Profile::Hardy,Profile::Synthetic}){
                InventoryEntry entry{};
                entry.name=kind==Kind::Plant?L"Добавить растение":L"Добавить животное";
                entry.status=profileName(profile);
                entry.composition=CompositionEdit{kind,profile,{},{}};
                planetInventory.push_back(std::move(entry));
            }
        return;
    }
    if(world && world->lineage.fromCell){
        const auto& branches=world->ecosystem.branches;
        for(size_t i=0;i<branches.size();++i){
            const auto& branch=branches[i];
            if(!branch.count)continue;
            const bool cell=branch.stage==evolution::Stage::Cell;
            const auto key=cell?galaxy_surface::cellModel(branch):galaxy_surface::landModel(branch);
            planetInventory.push_back({assetName(key,cell?L"Клеточная линия":L"Наземная линия"),
                std::wstring(stageName(branch.stage))+L" · "+std::to_wstring(branch.count)+L" особей · скорость "+
                std::to_wstring(branch.speed)+L" · атака "+std::to_wstring(branch.attack),unsigned(i),{},{},{},{},key});
        }
    }else if(world && world->population.count && world->species.instanceID){
        const auto key=creatureKey(world->species);
        planetInventory.push_back({assetName(world->species),std::wstring(stageName(world->lineage.stage))+
            L" · "+std::to_wstring(world->population.count)+L" особей в Атласе"+
            (world->population.adaptations?L" · приспособились":L" · развивается"),{},key,{},{},{},world->species});
    }
    size_t plants=0;
    const auto flora=planetFlora(record,world);
    const bool plantEditing=canEditPlant(record);
    for(size_t slot=0;slot<flora.size();++slot){
        auto key=flora[slot];
        if(!key.instanceID)continue;
        key.typeID=TypeIDs::flr;
        const auto source=plantEditing?plantAsset(key):ResourceKey{};
        ++plants;
        const auto fallback=L"Растение "+std::to_wstring(plants);
        auto description=std::wstring(L"Кормовое растение");
        if(world && world->plantStocks){
            const auto& stock=(*world->plantStocks)[slot];
            description=std::wstring(profileName(stock.profile))+L" · биомасса "+std::to_wstring(stock.biomass);
        }
        const auto observable=world && world->plantStocks && !(*world->plantStocks)[slot].biomass?ResourceKey{}:key;
        planetInventory.push_back({assetName(key,fallback.c_str()),std::move(description),
            {},source,{},observable,source.instanceID?std::optional<size_t>{slot}:std::nullopt,key});
    }
    size_t animals=0;
    const auto fauna=planetFauna(record,world);
    for(size_t slot=0;slot<fauna.size();++slot){
        const auto& key=fauna[slot];
        if(!key.instanceID)continue;
        ++animals;
        const auto fallback=L"Животное "+std::to_wstring(animals);
        auto description=std::wstring(dietLabel(key));
        if(world){
            const auto sighting=recentWildlife(*world,key);
            if(!sighting.empty())description+=L" · "+sighting;
            if(slot<world->faunaProfiles.size())
                description+=std::wstring(L" · ")+profileName(world->faunaProfiles[slot]);
        }
        const ResourceKey artwork{key.instanceID,TypeIDs::crt,key.groupID};
        const auto source=creatureKey(key);
        const auto observable=world && world->wildlifeHabitat && !findLivingWildlifeSpecies(*world,key)?ResourceKey{}:key;
        InventoryEntry entry{assetName(key,fallback.c_str()),std::move(description),{},source,{},observable,{},artwork};
        const CompositionEdit replacement{CompositionEdit::Kind::Animal,
            world?world->faunaProfiles[slot]:species_habitat::Profile::Standard,slot,source};
        if(!saveBlocked && source.instanceID && slot<nativeSpeciesCapacity && canEditComposition(replacement))
            entry.composition=replacement;
        planetInventory.push_back(std::move(entry));
    }
    size_t cities=0;
    for(const auto* civ:record.mCivData)if(civ)cities+=civ->mCities.size();
    if(cities || !record.mTribeData.empty()){
        const auto residents=nativeSpecies(record);
        if(residents.instanceID)
            planetInventory.push_back({assetName(residents),L"Жители поселений Spore",{},residents,{},{},{},residents});
        planetInventory.push_back({L"Поселения",L"Племён: "+std::to_wstring(record.mTribeData.size())+
            L" · городов: "+std::to_wstring(cities),{},{}});
    }
}
void openPlanetInventory(cPlanetRecord& record){
    if(!saveBlocked && Simulator::GetCurrentContext()==SpaceContext::SolarSystem){
        const auto entry=atlas.find(record.mKey.internalValue);
        if(entry!=atlas.end()){
            auto& stored=entry->second;
            if(stored.staffOfLife && (stored.floraRoster.empty() || stored.faunaRoster.empty()) &&
               restoreStaffHabitat(record,stored))
                save();
        }
    }
    const auto* world=selectedWorld();
    inventoryTab=world && world->foodWeb?InventoryTab::Ecology:InventoryTab::Species;
    inventoryWorld=record.mKey.internalValue;
    inventoryPage=0;
    inventoryPreview.reset();
    inventoryFeedback.clear();
    fillPlanetInventory(record);
    overlay=season_view::AtlasOverlay::PlanetInventory;
    trace("atlas-planet-inventory-open");
}
void closePlanetInventory(){
    overlay=season_view::AtlasOverlay::None;
    planetInventory.clear();
    inventoryWorld.reset();
    inventoryPreview.reset();
    inventoryFeedback.clear();
}
void restoreInventory(const InventoryReturn& state,const std::wstring& feedback){
    auto* record=selectedRecord();
    if(!record || record->mKey.internalValue!=state.planet)return;
    inventoryWorld=state.planet;
    inventoryTab=state.tab;
    inventoryPreview.reset();
    inventoryFeedback=feedback;
    fillPlanetInventory(*record);
    constexpr auto pageSize=season_view::planetInventoryPageSize;
    const auto pages=std::max(size_t(1),(planetInventory.size()+pageSize-1)/pageSize);
    inventoryPage=std::min(state.page,pages-1);
    overlay=season_view::AtlasOverlay::PlanetInventory;
}
void applyInventoryTask(cPlanetRecord& record,InventoryTask task){
    auto* world=editWorld();
    if(!world)return;
    auto planned=planInventoryTask(record,*world,task);
    if(!planned){
        inventoryPreview.reset();
        inventoryFeedback=L"Действие больше недоступно. Проверьте условия и запасы.";
    }else if(!inventoryPreview || !(planned.value()==*inventoryPreview)){
        inventoryPreview=planned;
        inventoryFeedback=L"Сравните прогнозы. Примените действие или сбросьте выбор.";
        trace("atlas-ecology-preview-open");
    }else{
        auto* destination=planned->destination?&atlas.at(*planned->destination):nullptr;
        auto before=*world;
        auto destinationBefore=destination?std::optional{*destination}:std::nullopt;
        std::wstring message;
        if(destination){
            const auto moved=planned->before.herbivores-planned->after.herbivores;
            message=L"Переселено "+std::to_wstring(moved)+L" травоядных · "+destination->name;
            publishEvent(*destination,L"Травоядные прибыли с "+world->name+L" · "+std::to_wstring(moved));
            destination->foodWeb=planned->destinationAfter;
            if(planned->herd){
                auto& movedHerd=*planned->herd;
                world->wildlifeHabitat->population=std::move(movedHerd.origin);
                if(movedHerd.provisionalDestination){
                    destination->wildlifeHabitat.emplace();
                    destination->wildlifeHabitat->center={0.f,0.f,1.f};
                    destination->provisionalWildlifeGround=true;
                }
                destination->wildlifeHabitat->population=std::move(movedHerd.destination);
                destination->faunaRoster=std::move(movedHerd.fauna);
                destination->faunaProfiles=movedHerd.profiles;
            }else syncManagedWildlife(*destination);
        }else if(task==InventoryTask::RestorePlants){
            message=L"Кормовые растения восстановлены · +"+std::to_wstring(planned->after.plants-planned->before.plants)+L" ед.";
        }else message=L"Температурная устойчивость повышена · уровень "+std::to_wstring(planned->after.adaptation);
        publishEvent(*world,message);
        world->foodWeb=planned->after;
        if(planned->plants)world->plantStocks=std::move(planned->plants);
        syncManagedWildlife(*world);
        if(save()){
            trace(destination?"atlas-herd-relocated":task==InventoryTask::RestorePlants?"atlas-food-restored":"atlas-wildlife-adapted");
            inventoryFeedback=std::move(message);
        }else{
            *world=std::move(before);
            if(destination)*destination=std::move(*destinationBefore);
            inventoryFeedback=L"Изменение отменено. Атлас не удалось сохранить.";
        }
        inventoryPreview.reset();
    }
    fillPlanetInventory(record);
}
void startStaffOnSurface(){
    staffAfterLanding.reset();
    if(surfaceToolPending() || !selectedRecord() || selectedRecord()!=Simulator::GetActivePlanetRecord())return;
    auto* terrain=activeTerrain();
    const auto* map=terrain?terrain->GetTerrainMapSet():nullptr;
    if(!map || !(map->mPlanetRadius>1.f)){
        notice=L"Посох Жизни пока недоступен: поверхность загружается.";
        trace("atlas-staff-no-terrain");
        return;
    }
    stopSurfaceFlight();
    stopWildlife();
    stopPopulationView();
    staffPlanet=selected;
    staffStarted=GetTickCount64();
    notice.clear();
    cancelPointer();
    trace("atlas-staff-of-life-started");
}
bool editableObservedBranch(){
    const auto* world=selectedWorld();
    if(!observedBranch || !world || *observedBranch>=world->ecosystem.branches.size())return false;
    const auto& branch=world->ecosystem.branches[*observedBranch];
    return branch.count && (viewingColony?branch.stage==evolution::Stage::Cell:
        borrowedSurface && populationView && branch.stage!=evolution::Stage::Cell);
}
void perform(AtlasAction action){
    if(action==AtlasAction::None || action==AtlasAction::Panel)return;
    if(overlay==season_view::AtlasOverlay::PlanetEditor && planetDraft){
        editPlanetDraft(action);
        return;
    }
    if(overlay==season_view::AtlasOverlay::ConfirmBuster){
        const auto target=busterConfirmation;
        overlay=season_view::AtlasOverlay::None;
        busterConfirmation.reset();
        if(action!=AtlasAction::ConfirmBuster)return;
        const auto* record=selectedRecord();
        if(surfaceToolPending() || saveBlocked || liftDeadline || !target || selected!=target ||
           !record || !rocky(*record)){
            notice=L"Уничтожение отменено. Выбранная планета недоступна.";
            return;
        }
        if(borrowedSurface && record==Simulator::GetActivePlanetRecord() &&
           Simulator::GetCurrentContext()==SpaceContext::Planet){
            busterAfterLift=target;
            navigate(false);
        }else destroyOrbitalPlanet(*target);
        return;
    }
    if(overlay==season_view::AtlasOverlay::Summary){
        if(action==AtlasAction::Toggle)overlay=season_view::AtlasOverlay::None;
        return;
    }
    if(overlay==season_view::AtlasOverlay::PlanetInventory){
        constexpr auto pageSize=season_view::planetInventoryPageSize;
        auto* record=selectedRecord();
        if(action==AtlasAction::Toggle || !record || inventoryWorld!=record->mKey.internalValue){
            closePlanetInventory();
            return;
        }
        if(action==AtlasAction::InventoryCreateSpecies && inventoryTab==InventoryTab::Library &&
           view.enabled[size_t(action)]){
            openEditor();
            return;
        }
        if(action==AtlasAction::InventoryEcology || action==AtlasAction::InventorySpecies ||
           action==AtlasAction::InventoryJournal || action==AtlasAction::InventoryColonies || action==AtlasAction::InventoryIntroduce){
            if(inventoryTab==InventoryTab::Library ||
               (action==AtlasAction::InventoryIntroduce && !view.enabled[size_t(action)]))return;
            const auto tab=action==AtlasAction::InventoryEcology?InventoryTab::Ecology:
                action==AtlasAction::InventorySpecies?InventoryTab::Species:
                action==AtlasAction::InventoryColonies?InventoryTab::Colonies:
                action==AtlasAction::InventoryIntroduce?InventoryTab::Introduce:InventoryTab::Journal;
            if(tab==inventoryTab)return;
            inventoryTab=tab;
            inventoryPage=0;
            inventoryPreview.reset();
            inventoryFeedback.clear();
            fillPlanetInventory(*record);
        }else if(action==AtlasAction::InventoryCancelPreview){
            inventoryPreview.reset();
            inventoryFeedback.clear();
            fillPlanetInventory(*record);
            trace("atlas-ecology-preview-cancelled");
        }else if(action==AtlasAction::Next && (inventoryPage+1)*pageSize<planetInventory.size())++inventoryPage;
        else if(action==AtlasAction::Previous && inventoryPage)--inventoryPage;
        else if(!saveBlocked){
            const bool apply=action>=AtlasAction::InventoryRowFirst && action<=AtlasAction::InventoryRowLast;
            const bool find=action>=AtlasAction::InventoryFindFirst && action<=AtlasAction::InventoryFindLast;
            if(!apply && !find)return;
            const auto first=find?AtlasAction::InventoryFindFirst:AtlasAction::InventoryRowFirst;
            const auto index=inventoryPage*pageSize+size_t(action)-size_t(first);
            if(index>=planetInventory.size())return;
            const auto entry=planetInventory[index];
            if(inventoryTab==InventoryTab::Library && entry.seedChoice.instanceID){
                if(find)openEditor({},{},entry.seedChoice);
                else{
                    species=entry.seedChoice;
                    traits=creatureTraits(species);
                    closePlanetInventory();
                    notice=L"Выбран «"+assetName(species)+L"». Нажми «Заселить», чтобы добавить вид.";
                    trace("atlas-seed-species-chosen");
                }
            }else if(find){
                if(!entry.wildlife.instanceID)return;
                if(observeWildlifeSpecies(entry.wildlife))closePlanetInventory();
                else inventoryFeedback=notice;
            }else if(entry.task)applyInventoryTask(*record,*entry.task);
            else if(entry.branch || entry.copySource.instanceID || entry.composition){
                openEditor(entry.branch,{},entry.copySource,entry.floraSlot,entry.composition);
            }
        }
        return;
    }
    if(surfaceToolPending())return;
    if(action==AtlasAction::PlanetInventory && view.enabled[size_t(action)]){
        if(auto* record=selectedRecord())openPlanetInventory(*record);
        return;
    }
    if(action==AtlasAction::Toggle){
        overlay=overlay==season_view::AtlasOverlay::None?season_view::AtlasOverlay::Menu:season_view::AtlasOverlay::None;
        trace(overlay==season_view::AtlasOverlay::Menu?"atlas-menu-open":"atlas-menu-closed");
        return;
    }
    if(action==AtlasAction::History){
        if(native_menu::openHistory()){
            historyDeadline=GetTickCount64()+1800;
            trace("atlas-history-requested");
        }else{
            overlay=season_view::AtlasOverlay::None;
            notice=L"Штатная история пока недоступна.";
            trace("atlas-history-unavailable");
        }
        return;
    }
    if(action==AtlasAction::LeaveStage){
        if(!saveBlocked && !save()){
            notice=L"Вселенную не удалось сохранить. Попробуйте выйти снова.";
            overlay=season_view::AtlasOverlay::None;
            trace("atlas-stage-exit-save-failed");
            return;
        }
        if(Simulator::GetCurrentContext()==SpaceContext::Planet && !saveBlocked){
            leaveAfterLift=true;
            overlay=season_view::AtlasOverlay::None;
            navigate(false);
            trace("atlas-stage-exit-lifting");
        }else startStageExit();
        return;
    }
    if(!open || !view.enabled[size_t(action)])return;
    switch(action){
    case AtlasAction::Summary:overlay=season_view::AtlasOverlay::Summary;return;
    case AtlasAction::Previous:case AtlasAction::Next:{
        if(universeOpen && !galaxies.empty()){
            const size_t step=action==AtlasAction::Next?1:galaxies.size()-1;
            universeSelection=(universeSelection+step)%galaxies.size();
            universeCamera.x=galaxies[universeSelection].place.x;
            universeCamera.y=galaxies[universeSelection].place.y;
            notice.clear();
            return;
        }
        if(previousContext==SpaceContext::Galaxy && !nearbyStars.empty()){
            const size_t step=action==AtlasAction::Next?1:nearbyStars.size()-1;
            starIndex=(starIndex+step)%nearbyStars.size();
            if(starIndex<starChart.size()){
                starCamera.x=starChart[starIndex].x;
                starCamera.y=starChart[starIndex].y;
            }
            return;
        }
        for(size_t index=0;index<worlds.size();++index)if(selected==worlds[index].id){
            const size_t step=action==AtlasAction::Next?1:worlds.size()-1;
            selected=worlds[(index+step)%worlds.size()].id;
            break;
        }
        notice.clear();
        trace("atlas-world-selected");
        return;
    }
    case AtlasAction::NewGalaxy:createGalaxy();return;
    case AtlasAction::NewPlanet:openPlanetDraft();return;
    case AtlasAction::SaveAtlas:
        if(save()){notice=L"Вселенная сохранена.";trace("atlas-manual-save");}
        else notice=L"Не удалось сохранить Вселенную.";
        return;
    case AtlasAction::EditSpecies:
        if(const auto* record=selectedRecord()){
            restoreInventory({record->mKey.internalValue,InventoryTab::Library,0},{});
            trace("atlas-seed-library-open");
        }
        return;
    case AtlasAction::EditObserved:
        if(observedPlanet==selected){
            if(editableObservedBranch())openEditor(observedBranch);
            else if(observedResident)openEditor({},observedResident);
        }
        return;
    case AtlasAction::Terraform:terraforming=!terraforming;notice.clear();return;
    case AtlasAction::FreeCamera:
        if(surfaceFlight){stopSurfaceFlight();notice.clear();trace("atlas-free-camera-stopped");}
        else if(beginSurfaceFlight()){notice.clear();trace("atlas-free-camera-started");}
        else notice=L"Поверхность ещё готовится.";
        return;
    case AtlasAction::StaffOfLife:
        if(!borrowedSurface){
            navigate(true,true);
            if(landingTarget && landingTarget==selected){
                staffAfterLanding=landingTarget;
                notice=L"Посох Жизни сработает после посадки.";
            }
        }else startStaffOnSurface();
        return;
    case AtlasAction::PlanetBuster:
        busterConfirmation=selected;
        overlay=season_view::AtlasOverlay::ConfirmBuster;
        return;
    case AtlasAction::Observe:
        if(viewingColony){
            galaxy_surface::exit();
            viewingColony=false;
        }
        if(Simulator::GetCurrentContext()==SpaceContext::SolarSystem)attemptedSettlementRefresh.reset();
        navigate(true);
        return;
    case AtlasAction::ObserveOcean:
        if(const auto* world=selectedWorld();world && !viewingColony &&
           Simulator::GetCurrentContext()==SpaceContext::SolarSystem)openOcean(*world);
        return;
    case AtlasAction::Settlement:
        if(startWildlife(true)){
            notice.clear();
            trace(focusKind==FocusKind::Tribe?"atlas-tribe-focused":"atlas-city-focused");
        }else{
            notice=L"Поблизости нет доступного поселения.";
            trace("atlas-settlement-unavailable");
        }
        return;
    case AtlasAction::Scale:
        if(borrowedSurface)attemptedSettlementRefresh.reset();
        navigate(false);
        return;
    case AtlasAction::Play:playing=!playing;notice.clear();return;
    default:break;
    }
    auto* world=editWorld();
    if(!world)return;
    std::optional<World> beforeIntroduction;
    const bool climateEdited=action>=AtlasAction::Cool && action<=AtlasAction::AddWater;
    if(climateEdited){
        float* score=nullptr;
        switch(action){
        case AtlasAction::Cool:case AtlasAction::Warm:score=&world->climate.temperature;break;
        case AtlasAction::ThinAir:case AtlasAction::ThickenAir:score=&world->climate.atmosphere;break;
        case AtlasAction::Drain:case AtlasAction::AddWater:score=&world->water;break;
        default:return;
        }
        beforeIntroduction=*world;
        const bool raise=action==AtlasAction::Warm || action==AtlasAction::ThickenAir || action==AtlasAction::AddWater;
        *score=galaxy_stage::terraformStep(*score,raise);
        if(world->water<=0.f ||
           galaxy_planet_native::terrascore(world->climate.atmosphere,world->climate.temperature)<staffTScore)
            world->staffOfLife=false;
        addJournal(*world,L"Изменена среда · температура "+
            std::to_wstring(int(std::lround(world->climate.temperature*100)))+L"% · воздух "+
            std::to_wstring(int(std::lround(world->climate.atmosphere*100)))+L"% · вода "+
            std::to_wstring(int(std::lround(world->water*100)))+L"%.");
        notice=L"Среда изменена. Следующие поколения отреагируют на новые условия.";
    }else if(action==AtlasAction::SowCell){
        if(!canIntroduce(*world,true))return;
        beforeIntroduction=*world;
        const auto recipe=evolution::seedForClimate(world->climate.temperature);
        if(world->population.count){
            prepareEcosystem(*world,*selected);
            if(!selection::introduceOcean(world->ecosystem,recipe)){*world=std::move(*beforeIntroduction);return;}
            world->population.count=selection::population(world->ecosystem);
            syncLeader(*world);
        }else{
            world->species=founderCreature(recipe);
            world->society={};
            evolution::found(world->lineage,world->population,recipe,*selected);
            world->playerHerd.reset();
            world->ecosystem=selection::found(recipe,*selected^uint32_t(GetTickCount64()),world->population.count);
            world->cell=recipe;
            world->generation=0;
            world->playerFounded=true;
        }
        notice=L"Клетки посеяны в океане.";
        addJournal(*world,L"В океане посеяна новая клеточная линия.");
        trace("atlas-cell-seeded");
    }else if(action==AtlasAction::Seed){
        if(!canIntroduce(*world,false) || !species.instanceID)return;
        beforeIntroduction=*world;
        if(world->population.count){
            selection::Branch newcomer;
            newcomer.seed=evolution::seedForClimate(traits.temperature);
            newcomer.temperature=traits.temperature;
            newcomer.stage=evolution::Stage::Creature;
            newcomer.landModel={species.instanceID,species.typeID,species.groupID};
            const auto [speed,attack]=individualTraits(species,false);
            newcomer.speed=speed;
            newcomer.attack=attack;
            if(!introduce(*world,newcomer,*selected)){*world=std::move(*beforeIntroduction);return;}
            notice=L"Новый вид подселён. Местные виды остаются на планете.";
        }else{
            world->lineage={evolution::Stage::Creature,0,0,false,*selected,0,0};
            world->playerHerd.reset();
            world->ecosystem={};
            world->society={};
            world->species=species;
            ecology::found(world->population,traits);
            world->generation=0;
            world->playerFounded=true;
            notice.clear();
        }
        trace("atlas-world-seeded");
        if(!world->foodWeb)world->foodWeb=food::initial(world->plants,1);
        addJournal(*world,L"Игрок поселил на планете наземный вид.");
    }
    if(!save()){
        if(beforeIntroduction)*world=std::move(*beforeIntroduction);
    }else if(climateEdited){
        if(populationView && world->water!=beforeIntroduction->water)stopPopulationView();
        populationUnavailable.reset();
        trace("atlas-terraformed");
    }else if(action==AtlasAction::SowCell){
        const auto change=std::move(notice);
        openOcean(*world);
        if(viewingColony)notice=change;
    }
}
std::optional<std::pair<uint32_t,uint32_t>> regionalContact(uint32_t galaxy){
    for(const auto& [a,b]:contacts){
        const auto first=atlas.find(a),second=atlas.find(b);
        if(first!=atlas.end() && second!=atlas.end() && !first->second.destroyed && !second->second.destroyed &&
           first->second.galaxy==galaxy && second->second.galaxy==galaxy)
            return std::pair{a,b};
    }
    return {};
}
std::wstring mapSummary(uint32_t galaxy,const cStarRecord* star){
    unsigned surveyed=0,inhabited=0,space=0,listed=0,playerColonies=0;
    std::set<uint32_t> surveyedStarIDs;
    std::wstring inhabitants,colonyRoute;
    std::set<uint32_t> lineages;
    for(const auto& [key,world]:atlas){
        if(world.destroyed || world.galaxy!=galaxy || (star && systemID(key)!=star->mKey.internalValue))continue;
        ++surveyed;
        surveyedStarIDs.insert(systemID(key));
        if(!world.population.count)continue;
        ++inhabited;
        space+=world.lineage.stage==evolution::Stage::Space;
        lineages.insert(world.lineage.founder);
        if(const auto origin=atlas.find(world.lineage.founder);
           key!=world.lineage.founder && origin!=atlas.end() && origin->second.playerFounded){
            if(!playerColonies)colonyRoute=origin->second.name+L" → "+world.name;
            ++playerColonies;
        }
        if(star && listed<4){
            ++listed;
            inhabitants+=L"\n"+world.name+L" · "+assetName(world.species)+L" · "+stageName(world.lineage.stage);
        }
    }
    std::wstring result=star?L"Каменистых миров в Атласе: ":L"Обследованных систем: "+std::to_wstring(surveyedStarIDs.size())+
        L"\nКаменистых миров в Атласе: ";
    result+=std::to_wstring(surveyed)+L" · населено: "+std::to_wstring(inhabited)+L" · освоили космос: "+std::to_wstring(space);
    if(playerColonies)
        result+=L"\nКолонии твоих линий: "+std::to_wstring(playerColonies)+L" · "+colonyRoute;
    if(star){
        if(auto* manager=Simulator::cStarManager::Get()){
            const auto empire=manager->mEmpires.find(star->mEmpireID);
            if(empire!=manager->mEmpires.end() && empire->second){
                unsigned settled=0;
                for(const auto& system:empire->second->mStars)
                    if(system)for(const auto& planet:system->mPlanets)
                        if(planet && !planet->IsDestroyed() && planet->mTechLevel==Simulator::TechLevel::Empire)++settled;
                result+=L"\nДержава Spore: "+wide(empire->second->mEmpireName)+L" · систем: "+
                    std::to_wstring(empire->second->mStars.size())+L" · известных колоний: "+std::to_wstring(settled);
            }
        }
        if(!surveyed)result+=L"\nОткрой систему, чтобы узнать её обитателей.";
        result+=inhabitants;
        if(inhabited>listed)result+=L"\nИ ещё "+std::to_wstring(inhabited-listed)+L" населённых миров.";
    }
    const World* first=nullptr;
    const World* second=nullptr;
    const World* galaxyFirst=nullptr;
    const World* galaxySecond=nullptr;
    unsigned links=0,galaxyLinks=0;
    for(const auto& [a,b]:contacts){
        const auto& left=atlas.at(a);
        const auto& right=atlas.at(b);
        if(left.destroyed || right.destroyed || left.galaxy!=galaxy || right.galaxy!=galaxy)continue;
        ++galaxyLinks;
        if(!galaxyFirst){galaxyFirst=&left;galaxySecond=&right;}
        if(star && !lineages.count(a) && !lineages.count(b))continue;
        ++links;
        if(!first){first=&left;second=&right;}
    }
    result+=L"\nЗафиксированных обменов исследованиями: "+std::to_wstring(links);
    if(!first && galaxyFirst){
        result+=L" · в галактике: "+std::to_wstring(galaxyLinks);
        first=galaxyFirst;
        second=galaxySecond;
    }
    if(!first)return result;
    result+=L"\n\nРадиосводка первого контакта линий";
    result+=L"\n"+first->name+L"  «Принимаете сигнал? Мы передаём результаты исследований.»";
    result+=L"\n"+second->name+L"  «Получили. Отправляем наши данные в ответ.»";
    return result+L"\nЭффект в симуляции — бонус к развитию. Торговые сделки не учитываются.";
}
std::wstring census(const World& world){
    auto value=std::to_wstring(world.population.count)+L" особей";
    const int change=world.generation || !world.population.count?world.lastPopulationChange:0;
    if(change)value+=L" ("+std::wstring(change>0?L"+":L"")+std::to_wstring(change)+L")";
    return value;
}
std::wstring planetGoal(const World& world){
    using evolution::Stage;
    using evolution::Requirement;
    const auto& lineage=world.lineage;
    const auto& p=world.population;
    if(world.flight){
        const auto target=atlas.find(world.flight->destination);
        const auto progress=unsigned(expedition::progress(*world.flight,elapsed/evolution::generationSeconds)*100.f);
        return L"Экспедиция · "+(target==atlas.end()?std::wstring(L"другая система"):target->second.name)+
            L" · в пути "+std::to_wstring(progress)+L"%";
    }
    if(lineage.settlements && p.count){
        if(world.playerFounded){
            const auto descendant=std::find_if(atlas.begin(),atlas.end(),[&](const auto& entry){
                const auto& [id,candidate]=entry;
                return id!=lineage.founder && candidate.lineage.founder==lineage.founder &&
                    !candidate.destroyed && candidate.population.count;
            });
            if(descendant!=atlas.end())return L"Колония твоей линии · "+descendant->second.name+L".";
        }
        return L"Потомки основали колонию в другой системе.";
    }
    if(!p.count)return canIntroduce(world,true)?L"Атлас · Посей клетки или подсели наземный вид.":
        L"Атлас · Добавь воды для клеток или подсели наземный вид.";
    auto conditions=world.climate;
    if(lineage.stage==Stage::Cell)conditions.atmosphere=std::max(conditions.atmosphere,.56f);
    const auto bonus=lineage.fromCell && lineage.stage<Stage::Civilization?0u:std::min(4u,lineage.exchanges);
    const auto flora=availableFlora(world);
    const auto suitability=ecology::habitat(conditions,p.traits,flora+bonus);
    switch(evolution::habitatRequirement(lineage.stage,world.water,world.climate.atmosphere,flora,suitability)){
    case Requirement::Water:return L"Для развития нужно больше воды.";
    case Requirement::Atmosphere:return L"Для развития нужна более плотная атмосфера.";
    case Requirement::Flora:return L"Для развития нужны растения или более подходящий климат.";
    case Requirement::Met:break;
    }
    if(lineage.stage==Stage::Tribe || lineage.stage==Stage::Civilization){
        if(world.water<.18f)return L"Снабжение остановлено · для урожая нужна вода.";
        if(world.climate.atmosphere<.36f)return L"Снабжение остановлено · нужна более плотная атмосфера.";
        if(lineage.stage==Stage::Tribe && !world.society.foodDeliveries)
            return L"Следующий этап откроется после доставки продовольствия.";
        if(lineage.stage==Stage::Civilization && !world.society.materialDeliveries)
            return L"Выход в космос начнётся после доставки материалов.";
    }
    if(suitability<evolution::viableHabitat)return L"Для роста популяции подбери температуру и атмосферу.";
    if(lineage.stage==Stage::Space){
        if(leadingPopulation(world)<evolution::settlementPopulation)
            return L"Экспедиция · Нужно "+std::to_wstring(evolution::settlementPopulation)+L" особей в ведущей линии.";
        if(world.playerFounded && lineage.progress<evolution::expeditionReadiness)
            return L"Экспедиция · Подготовка "+std::to_wstring(lineage.progress)+L"%. Продолжи разведку.";
        return world.playerFounded?L"Экспедиция · Ищет мир, где сможет подготовить атмосферу.":
            L"Экспедиция · Ищет пригодный мир в разведанных системах.";
    }
    const auto minimum=evolution::stagePopulation[unsigned(lineage.stage)];
    if(leadingPopulation(world)<minimum)
        return L"Для развития нужно "+std::to_wstring(minimum)+L" особей в ведущей линии.";
    const auto next=Stage(unsigned(lineage.stage)+1);
    return std::wstring(L"Следующий этап · ")+stageName(next)+L" "+std::to_wstring(
        evolution::progressPercent(lineage.stage,lineage.progress))+L"%";
}
void refresh(SpaceContext context){
    view={};
    view.overlay=overlay;
    view.open=open;
    view.microscope=viewingColony;
    view.playing=playing;
    view.universe=universeOpen;
    view.section=universeOpen?L"КАРТА ВСЕЛЕННОЙ":L"ЗАРОЖДЕНИЕ ЖИЗНИ";
    view.enabled[size_t(AtlasAction::Toggle)]=true;
    if(!open)return;
    const auto allow=[](AtlasAction action,bool enabled){view.enabled[size_t(action)]=enabled;};
    auto* record=selectedRecord();
    const World* stored=selectedWorld();
    const bool map=context==SpaceContext::Galaxy;
    const World local=record && !stored?snapshot(*record):World{};
    const World* world=stored?stored:(record?&local:nullptr);
    previousContext=context;
    if(!map && world){
        view.sceneEvent=viewingColony?world->oceanEvent:world->sceneEvent;
        if(usesLogistics(civicPopulation(*world)) && world->society.founded && !viewingColony){
            const auto& state=world->society;
            constexpr const wchar_t* names[]{L"Хранилище",L"Мастерская"};
            for(unsigned i=0;i<state.communities.size();++i){
                const auto& site=state.communities[i];
                view.communityStocks[i]=std::wstring(names[i])+L"\nЕда "+std::to_wstring(site.food)+
                    L" · материалы "+std::to_wstring(site.materials);
            }
            if(state.shipment.cargo!=society::Cargo::None){
                view.cargo=std::wstring(cargoName(state.shipment.cargo))+L" · "+std::to_wstring(state.shipment.amount);
                constexpr unsigned routeSteps=16;
                const auto phase=unsigned(std::clamp(elapsed/evolution::generationSeconds,0.f,1.f)*routeSteps);
                view.cargoStep=state.shipment.from==society::granary?phase:routeSteps-phase;
            }
        }
    }
    if(planetDraft){
        const auto& draft=*planetDraft;
        const auto& design=draft.design;
        constexpr const wchar_t* terrains[]{L"Континенты",L"Архипелаг",L"Горный мир",L"Пустыня"};
        const auto percent=[](float value){return std::to_wstring(int(std::lround(value*100.f)))+L"%";};
        view.title=design.name.empty()?L"Имя планеты":design.name;
        if(draft.naming)view.title+=L"│";
        view.namingPlanet=draft.naming;
        view.terrain={L"Температура "+percent(design.temperature),L"Атмосфера "+percent(design.atmosphere),
            L"Вода "+percent(design.water)};
        view.planetEditor={terrains[unsigned(design.terrain)],L"Внешняя орбита "+percent(design.orbit),
            L"Радиус "+std::to_wstring(int(std::lround(draft.radius*57.29578f)))+L"°",L"Сила "+percent(draft.strength)};
        view.location=L"Мазки  "+std::to_wstring(design.brushes.size())+L" / "+std::to_wstring(planet_design::maxBrushes);
        view.outcome=draft.message;
        constexpr AtlasAction tools[]{AtlasAction::RaiseTerrain,AtlasAction::LowerTerrain,AtlasAction::SmoothTerrain};
        view.brush=tools[unsigned(draft.brush)];
        for(const auto action:{AtlasAction::NamePlanet,AtlasAction::TerrainPrevious,AtlasAction::TerrainNext,
            AtlasAction::RaiseTerrain,AtlasAction::LowerTerrain,AtlasAction::SmoothTerrain,
            AtlasAction::Cool,AtlasAction::Warm,AtlasAction::ThinAir,AtlasAction::ThickenAir,
            AtlasAction::Drain,AtlasAction::AddWater,AtlasAction::BrushSmaller,AtlasAction::BrushLarger,
            AtlasAction::BrushWeaker,AtlasAction::BrushStronger,AtlasAction::OrbitCloser,AtlasAction::OrbitFarther})
            allow(action,true);
        allow(AtlasAction::CommitPlanet,design.name.find_first_not_of(L" \t")!=std::wstring::npos);
        allow(AtlasAction::UndoBrush,!draft.strokeStarts.empty());
        return;
    }
    const bool surface=context==SpaceContext::Planet;
    if(surface)view.section.clear();
    if(!map){
        if(const auto* system=Simulator::GetActiveStarRecord();system && !system->mName.empty())
            view.system=wide(system->mName);
    }
    if(landingTarget){
        view.location=L"Спуск на поверхность";
        view.title=world?world->name:L"Выбранная планета";
        view.outcome=L"Spore загружает выбранную планету…";
        view.enabled[size_t(AtlasAction::Toggle)]=false;
        return;
    }
    if(surfaceToolPending()){
        view.location=L"Терраформирование до T3";
        view.title=world?world->name:L"Выбранная планета";
        view.staffPending=true;
        view.staffProgress=int(galaxy_stage::staffProgress(GetTickCount64(),staffStarted,staffStarted+staffPresentationMs));
        view.enabled[size_t(AtlasAction::Toggle)]=false;
        return;
    }
    view.location=map?L"Звёздная карта":surface && world && world->lineage.stage==evolution::Stage::Cell?
        L"Жизнь в океане":surface?L"Наблюдение на поверхности":L"Миры звёздной системы";
    view.title=map?(starIndex<nearbyStars.size()?wide(nearbyStars[starIndex]->mName):L"Обзор звёзд"):
        (world?world->name:L"Нет доступных миров");
    if(universeOpen){
        view.location=L"Открыто галактик: "+std::to_wstring(galaxies.size());
        view.title=universeSelection<galaxies.size()?galaxies[universeSelection].name:L"Вселенная";
    }
    const bool multiple=universeOpen?galaxies.size()>1:!surface &&
        (map?nearbyStars.size()>1:worlds.size()>1);
    allow(AtlasAction::Previous,multiple);
    allow(AtlasAction::Next,multiple);
    const bool landable=record && rocky(*record);
    const bool canEdit=!map && !surface && world && landable && !saveBlocked;
    const bool canTerraform=!map && (!surface || borrowedSurface) && world && landable && !saveBlocked &&
        !liftDeadline;
    if(!canTerraform)terraforming=false;
    view.terraforming=terraforming;
    allow(AtlasAction::PlanetInventory,!map && !viewingColony && record && !liftDeadline);
    allow(AtlasAction::Terraform,canTerraform);
    allow(AtlasAction::FreeCamera,borrowedSurface && surface && !terraforming && !liftDeadline);
    view.freeCamera=surfaceFlight?L"Обзор планеты":L"Свободная камера";
    allow(AtlasAction::StaffOfLife,canTerraform && terraforming);
    allow(AtlasAction::PlanetBuster,canTerraform && terraforming);
    allow(AtlasAction::NewPlanet,context==SpaceContext::SolarSystem && !viewingColony && !saveBlocked && !liftDeadline);
    if(terraforming){
        const auto percent=[](float value){return std::to_wstring(int(std::lround(value*100.f)))+L"%";};
        view.terrain={L"Температура  "+percent(world->climate.temperature),
            L"Атмосфера  "+percent(world->climate.atmosphere),L"Вода  "+percent(world->water)};
        allow(AtlasAction::Cool,world->climate.temperature>0.f);allow(AtlasAction::Warm,world->climate.temperature<1.f);
        allow(AtlasAction::ThinAir,world->climate.atmosphere>0.f);allow(AtlasAction::ThickenAir,world->climate.atmosphere<1.f);
        allow(AtlasAction::Drain,world->water>0.f);allow(AtlasAction::AddWater,world->water<1.f);
    }
    allow(AtlasAction::Observe,map || (!surface && landable));
    view.observe=universeOpen?L"Назад к звёздам":map?L"Во Вселенную":landable?L"К поверхности":L"";
    allow(AtlasAction::Summary,map);
    if(viewingColony)view.observe.clear();
    else if(!map && !surface && world && world->population.count && world->lineage.stage==evolution::Stage::Cell){
        allow(AtlasAction::Observe,true);
        view.observe=L"Рассмотреть клетки";
    }
    if(borrowedSurface && surface){
        allow(AtlasAction::Observe,!liftDeadline);
        view.observe=(focusingCreature() || galaxy_wildlife_view::cameraActive() ||
            (populationView && galaxy_surface::cameraActive()))?L"Общий вид":L"К существам";
        allow(AtlasAction::Settlement,!terraforming && !liftDeadline &&
            record && record->mTechLevel>=Simulator::TechLevel::Tribe);
    }
    allow(AtlasAction::NewGalaxy,universeOpen && !saveBlocked && !galaxyRoots.empty() && galaxies.size()<galaxySaveCapacity);
    allow(AtlasAction::SaveAtlas,!saveBlocked && !landingTarget && !liftDeadline);
    allow(AtlasAction::SowCell,canEdit && !terraforming && canIntroduce(*world,true));
    allow(AtlasAction::Scale,!liftDeadline && (universeOpen || !map || starIndex<nearbyStars.size()));
    view.scale=universeOpen?L"Открыть галактику":surface?L"На орбиту":map?L"Открыть систему":L"К звёздам";
    allow(AtlasAction::EditSpecies,canEdit && !terraforming && canIntroduce(*world,false));
    allow(AtlasAction::Seed,canEdit && !terraforming && species.instanceID && canIntroduce(*world,false));
    allow(AtlasAction::ObserveOcean,!map && !surface && !terraforming && world &&
        world->lineage.stage!=evolution::Stage::Cell && selection::leader(world->ecosystem,true));
    unsigned space=0;
    const World* selfSufficient=nullptr;
    for(const auto& [key,catalogued]:atlas){
        space+=unsigned(catalogued.population.count && catalogued.lineage.stage==evolution::Stage::Space);
        if(evolution::independentColony(catalogued.lineage,catalogued.playerFounded))selfSufficient=&catalogued;
    }
    allow(AtlasAction::Play,!saveBlocked);
    if(!map && world && world->foodWeb && !terraforming){
        const auto& web=*world->foodWeb;
        view.wildlifeCensus=L"Корм: "+std::to_wstring(web.plants)+L" · Травоядные: "+
            std::to_wstring(web.herbivores)+L" · Хищники: "+std::to_wstring(web.predators);
    }
    if(!map && world){
        const auto& climate=world->climate;
        if(world->population.count && world->water<.25f)view.climate=L"Мало воды";
        if(world->species.instanceID){
            if(world->lineage.fromCell){
                view.species=world->population.count?L"Океан: "+std::to_wstring(selection::population(world->ecosystem,true))+
                    L" · Суша: "+std::to_wstring(selection::population(world->ecosystem,false)):L"Линии вымерли";
            }else view.species=assetName(world->species);
            if(!viewingColony && species.instanceID && species!=world->species)view.species+=L"   ·   Выбран другой вид";
        }else if(species.instanceID)view.species=L"Готов к заселению: "+assetName(species);
        const auto& p=world->population;
        if(!world->species.instanceID && world->foodWeb)view.outcome=L"Дикая экосистема · см. состав планеты в меню";
        else if(!world->species.instanceID)view.outcome=surface?L"Местные виды пока не обнаружены.":
            L"Жизнь ещё не появилась. Можно посеять её в этом мире.";
        else if(!p.count)view.outcome=L"Популяция исчезла · "+census(*world);
        else{
            const auto quality=ecology::habitat(climate,p.traits,world->plants);
            const auto shown=galaxy_surface::shownStage();
            const bool waiting=borrowedSurface && record && needsPopulationView(*world,*record) && !shown;
            view.outcome=waiting?(populationUnavailable?populationFailure(*populationUnavailable):
                populationView?L"Существа пока вне поля зрения.":L"Ищем место обитания…"):
                std::wstring(stageName(world->lineage.stage))+L" · "+census(*world)+
                L" · Поколение "+std::to_wstring(world->generation)+L"\n"+
                (world->lineage.stage==evolution::Stage::Cell && world->water<.25f?L"Мало воды для развития":
                quality<.28f?L"Среда губительна":p.adaptations?L"Потомки приспособились":L"Популяция развивается");
        }
    }else view.outcome=map?L"Выбери звезду на карте и приблизь её колёсиком.":L"В этой системе пока нет доступных миров.";
    if(surface && borrowedSurface && record){
        if(populationView && galaxy_surface::shownStage() &&
           (galaxy_surface::cameraActive() || nativeStage(*record)<evolution::Stage::Tribe)){
            view.outcome=L"На поверхности: посеянные существа";
        }else if(!world || nativeStage(*record)>=evolution::Stage::Tribe || !needsPopulationView(*world,*record)){
            auto resident=nativeSpecies(*record);
            if(focusingCreature()){
                if(auto* animal=nativeCreature({*wildlifeSubject,focusKind==FocusKind::Citizen})){
                    resident=creatureKey(animal->GetModelKey());
                    if(!resident.instanceID)resident=creatureKey(animal->mSpeciesKey);
                }
            }
            const auto displayed=world && world->population.count && !focusingCreature()?world->species:resident;
            view.species=displayed.instanceID?assetName(displayed):L"Жители пока не обнаружены";
            view.outcome=world && world->population.count?L"":std::wstring(L"Этап местных жителей: ")+stageName(nativeStage(*record));
        }
        if(world && world->population.count)
            view.outcome+=(view.outcome.empty()?std::wstring():std::wstring(L"\n"))+L"Этап популяции: "+stageName(world->lineage.stage)+L" · "+
                census(*world);
        else if(world && world->species.instanceID)
            view.outcome+=L"\nАтлас: популяция исчезла · "+census(*world);
        if(world && abandonedSettlement(*world,*record))
            view.outcome=std::wstring(nativeStage(*record)>=evolution::Stage::Civilization?
                L"Заброшенный город":L"Заброшенное поселение")+
                (world->population.count?L"\nНа планете остались другие формы жизни.":L"\nПопуляция вымерла.");
    }
    if(surface && galaxy_surface::active())view.climate=viewingColony?
        L"ПКМ — сдвиг   ·   Колесо — масштаб":L"ПКМ — осмотр   ·   Колесо — масштаб";
    if(populationView && galaxy_surface::cameraActive())view.location=L"Наблюдение за популяцией";
    if(const auto plant=galaxy_wildlife_view::focusedPlant();plant.instanceID){
        view.location=L"Наблюдение за растением";
        view.species=assetName(plant,L"Растение");
        view.climate=L"ПКМ — осмотр   ·   Колесо — масштаб";
    }else if(const auto focused=galaxy_wildlife_view::focusedAnimal();focused && world && world->wildlifeHabitat){
        const auto& actors=world->wildlifeHabitat->population.animals;
        const auto animal=std::find_if(actors.begin(),actors.end(),[&](const auto& actor){return actor.id==*focused;});
        if(animal!=actors.end()){
            constexpr const wchar_t* activities[]{L"бродит",L"ищет корм",L"питается",L"охотится",L"убегает",L"ищет пару"};
            view.location=std::wstring(L"Поведение: ")+activities[unsigned(animal->behavior)];
            view.species=assetName(world->faunaRoster[animal->species]);
        }
    }else if(wildlifeSubject){
        constexpr const wchar_t* names[]{L"Дикие существа",L"Житель поселения",L"Племя",L"Город",L"Гнездо стада"};
        view.location=focusKind==FocusKind::City && record && record->mTechLevel==Simulator::TechLevel::Empire?
            L"Космическая колония":names[unsigned(focusKind)];
        if(world && record && abandonedSettlement(*world,*record)){
            if(focusKind==FocusKind::City)view.location=L"Заброшенный город";
            if(focusKind==FocusKind::Tribe)view.location=L"Заброшенное поселение";
        }
        view.climate=L"ПКМ — осмотр   ·   Колесо — масштаб";
    }
    if(planetOverview){
        view.location=L"Обзор планеты";
        view.climate=L"Удерживай ПКМ для вращения\nКолесо — масштаб";
    }
    if(surfaceFlight){
        view.location=L"Свободный полёт над планетой";
        view.climate=L"ПКМ — взгляд · WASD — полёт\nE/Q — высота · Колесо — скорость";
    }
    if(canEdit && !terraforming && species.instanceID){
        if(!view.species.empty())view.species+=L"\n";
        view.species+=L"К заселению: "+assetName(species);
    }
    if(surface && borrowedSurface && !terraforming && !planetOverview && !surfaceFlight)
        view.climate+=L"\nЛКМ по жителю — выбор";
    if(liftDeadline)view.outcome=leaveAfterLift?L"Выходим на орбиту перед сохранением…":L"Возвращаемся на орбиту…";
    if(map)view.climate=L"WASD или ПКМ — обзор · Колесо — масштаб";
    if(universeOpen)view.outcome=L"Приблизь галактику колёсиком или выбери её и нажми Enter.";
    else if(map && !regionalNotice.empty())view.outcome=regionalNotice;
    else if(map)
        if(const auto link=regionalContact(activeGalaxy))
            view.outcome=L"Обмен исследованиями · "+atlas.at(link->first).name+L" и "+atlas.at(link->second).name+L".";
    if(!map && landable && world)view.milestone=planetGoal(*world);
    else if(!record || map)view.milestone=selfSufficient?L"Самостоятельная жизнь. Потомки с "+
        selfSufficient->name+L" основали колонию.":L"Посей жизнь и помоги её потомкам заселить другой мир.";
    if(universeOpen)view.species=L"Космических миров: "+std::to_wstring(space);
    if(record && !surface && record->mType==Simulator::PlanetType::GasGiant){
        view.climate=L"Газовый гигант";
        view.species.clear();
        view.outcome=L"Доступен для осмотра с орбиты.";
    }else if(record && !surface && record==Simulator::GetPlayerHomePlanet())
        view.climate=L"Родная планета капитана";
    if(viewingColony && world){
        const auto aquatic=selection::population(world->ecosystem,true);
        const auto land=selection::population(world->ecosystem,false);
        const auto* surfaceRecord=selectedRecord();
        allow(AtlasAction::Observe,surfaceRecord && rocky(*surfaceRecord) && land>0);
        view.outcome=L"Клетки: "+std::to_wstring(aquatic)+L" · "+std::to_wstring(selection::living(world->ecosystem,true))+
            L" линий\nПитательные вещества: "+std::to_wstring(world->oceanFood)+
            L" · съедено "+std::to_wstring(world->oceanMeal);
        const auto leader=world->playerHerd?world->playerHerd:selection::leader(world->ecosystem);
        view.species=land && leader?std::wstring(L"На суше: ")+stageName(world->ecosystem.branches[*leader].stage)+
            L" · "+std::to_wstring(land)+L" особей":L"Потомки клеток пока в океане";
        if(const auto leader=selection::leader(world->ecosystem,true)){
            const auto& branch=world->ecosystem.branches[unsigned(*leader)];
            view.milestone=L"Выход на сушу: "+std::to_wstring(std::min(100u,
                branch.progress*100u/evolution::emergenceProgress))+L"%";
            if(world->water<evolution::emergenceWater)view.milestone+=L" · Мало воды";
            else if(world->climate.atmosphere<evolution::emergenceAtmosphere)view.milestone+=L" · Мало воздуха";
            else if(land>=selection::habitatCapacity)view.milestone+=L" · Конкуренция";
            else if(branch.progress==0 && branch.count<evolution::emergencePopulation)
                view.milestone+=L" · Мало особей";
        }
    }
    if(!saveBlocked && observedPlanet && observedPlanet==selected && !terraforming && !liftDeadline){
        const bool resident=observedResident && surface && borrowedSurface && nativeCreature(*observedResident);
        allow(AtlasAction::EditObserved,editableObservedBranch() || resident);
    }
    if(world && world->staffOfLife &&
       galaxy_planet_native::terrascore(world->climate.atmosphere,world->climate.temperature)>=staffTScore)
        view.location+=L" · T3";
    const auto now=GetTickCount64();
    if(lastNotice!=notice){
        lastNotice=notice;
        constexpr ULONGLONG noticeDurationMs=6000;
        noticeExpires=now+noticeDurationMs;
    }
    if(now>=noticeExpires){notice.clear();lastNotice.clear();}
    if(saveBlocked)view.outcome=L"Атлас недоступен: файл сохранения не удалось прочитать.";
    else if(!notice.empty()){
        if(viewingColony){
            if(notice==L"Одна из океанских линий вышла на сушу.")view.milestone=notice;
            else view.actionStatus=notice;
        }else if(surface && borrowedSurface && !liftDeadline)view.milestone=notice;
        else if(!liftDeadline)view.outcome=notice;
    }
    if(terraforming && record && !surface && notice.empty())
        view.milestone=L"Посох Жизни применится после посадки. Уничтожение — с орбиты.";
    if(overlay==season_view::AtlasOverlay::PlanetInventory && record && inventoryWorld==record->mKey.internalValue){
        constexpr auto pageSize=season_view::planetInventoryPageSize;
        const size_t pages=std::max(size_t(1),(planetInventory.size()+pageSize-1)/pageSize);
        const bool library=inventoryTab==InventoryTab::Library;
        const auto planetName=world?world->name:worldName(*record);
        view.title=library?L"Выбрать вид":planetName;
        view.location=library?L"Наземные виды · "+planetName:
            view.system.empty()?L"Состав планеты":L"Система «"+view.system+L"» · Состав планеты";
        view.inventoryTab=inventoryTab;
        view.milestone=inventoryFeedback;
        if(view.milestone.empty() && inventoryTab==InventoryTab::Species)
            view.milestone=surface?L"Чтобы добавить новый вид, поднимись на орбиту.":
                L"Здесь показаны виды планеты. Чтобы добавить вид, открой вкладку «Добавить».";
        if(view.milestone.empty() && inventoryTab==InventoryTab::Introduce)
            view.milestone=L"Выбери устойчивость и сохрани копию вида в редакторе.";
        if(view.milestone.empty() && library)
            view.milestone=L"Выбор подготовит вид. Чтобы заселить планету, нажми «Заселить» на орбите.";
        const auto percent=[](float value){return std::to_wstring(int(std::lround(value*100.f)))+L"%";};
        if(world)view.details=L"Температура "+percent(world->climate.temperature)+L" · атмосфера "+
            percent(world->climate.atmosphere)+L" · вода "+percent(world->water);
        if(world && world->foodWeb && inventoryTab==InventoryTab::Ecology)
            view.details+=L" · запасы "+std::to_wstring(world->foodWeb->supplies)+L"/"+std::to_wstring(food::maximumSupplies);
        if(inventoryTab==InventoryTab::Colonies){
            const auto founder=world?atlas.find(world->lineage.founder):atlas.end();
            view.details=founder==atlas.end()?L"Исходный мир неизвестен":L"Исходный мир: "+founder->second.name;
            view.milestone=L"Ветви показывают колонии одной линии.";
        }
        if(planetInventory.empty())view.inventory.front().name=library?L"Нет доступных видов. Можно создать свой.":
            inventoryTab==InventoryTab::Colonies?L"В Атласе пока нет колоний этой линии.":
            inventoryTab==InventoryTab::Journal?
            L"В журнале этого мира пока нет событий.":L"Зарегистрированных видов и поселений нет.";
        for(size_t row=0;row<pageSize && inventoryPage*pageSize+row<planetInventory.size();++row){
            const auto& entry=planetInventory[inventoryPage*pageSize+row];
            auto& shown=view.inventory[row];
            shown={entry.name,entry.status,nullptr};
            if(entry.artwork.instanceID){
                const auto group=entry.artwork.typeID==TypeIDs::flr?GroupIDs::FloraModels:
                    entry.artwork.typeID==TypeIDs::cll?GroupIDs::CellModels:GroupIDs::CreatureModels;
                shown.artwork={entry.artwork.instanceID,entry.artwork.groupID,group};
            }
            if(saveBlocked)continue;
            if(library && entry.seedChoice.instanceID){
                shown.action=L"Выбрать";
                shown.find=L"Изменить";
            }else if(entry.task){
                const bool confirming=inventoryPreview && inventoryPreview->task==*entry.task;
                shown.action=confirming?L"Применить":*entry.task==InventoryTask::RestorePlants?L"Пополнить":
                    *entry.task==InventoryTask::Adapt?L"Адаптировать":L"Переселить";
            }else if(entry.composition)shown.action=entry.composition->replace?L"Изменить":L"Добавить";
            else if(entry.floraSlot)shown.action=L"Редактировать";
            else if(entry.branch)shown.action=L"Изменить";
            else if(entry.copySource.instanceID)shown.action=L"Создать копию";
            if(entry.wildlife.instanceID)shown.find=entry.wildlife.typeID==TypeIDs::flr?L"Найти растение":L"Найти стадо";
        }
        view.outcome=pages>1?std::to_wstring(inventoryPage+1)+L" / "+std::to_wstring(pages):L"";
        allow(AtlasAction::Previous,inventoryPage>0);
        allow(AtlasAction::Next,inventoryPage+1<pages);
        allow(AtlasAction::InventoryCancelPreview,inventoryPreview.has_value());
        allow(AtlasAction::InventoryIntroduce,!library && !saveBlocked && context==SpaceContext::SolarSystem && rocky(*record));
        allow(AtlasAction::InventoryCreateSpecies,library && !saveBlocked);
    }
    if(overlay==season_view::AtlasOverlay::Summary){
        const auto id=universeOpen && universeSelection<galaxies.size()?galaxies[universeSelection].root:activeGalaxy;
        const auto* star=!universeOpen && starIndex<nearbyStars.size()?nearbyStars[starIndex].get():nullptr;
        view.details=mapSummary(id,star);
    }
}
Orbit layout(float width,float height){
    Orbit orbit;
    orbit.width=width;orbit.height=height;
    return orbit;
}
}
void init(const std::filesystem::path& directory){
    folder=directory;
    atlasFolder=directory;
    if(GetEnvironmentVariableW(L"SPORE_ATLAS_CLEAN_RUN",nullptr,0) &&
       std::filesystem::exists(directory/L"e2e.flag")){
        atlasFolder=directory/L"atlas-clean-run";
        std::error_code error;
        std::filesystem::create_directories(atlasFolder,error);
    }
    galaxy_wildlife_view::setPlantPaintDirectory(atlasFolder/L"plant-paints");
    galaxy_surface::init();
    if(auto* manager=GameModeManager.GetCameraManager()){
        manager->PutCamera(orbitCamera,new OrbitObserver(),u"Galaxy System Observer");
        manager->PutCamera(wildlifeCamera,new WildlifeObserver(),u"Galaxy Wildlife Observer");
        manager->PutCamera(freeCamera,new SurfaceObserver(),u"Galaxy Surface Free Camera");
        manager->PutCamera(overviewCamera,new PlanetObserver(),u"Galaxy Planet Overview");
    }
}
#ifdef SPORE_CORE_PLAYTEST
void observeLineage(const std::filesystem::path& directory){
    const auto* world=selectedWorld();
    static std::string previous;
    if(!stageActive()){previous.clear();return;}
    // A private surface checkpoint may belong to a different star from the slot's home.
    const auto destination=directory/"lineage-replay-system.request";
    if(previousContext==SpaceContext::Galaxy && !universeOpen && std::filesystem::exists(destination)){
        uint32_t target=0;
        if(std::ifstream(destination)>>target){
            if(auto* star=starById(systemID(target));star && atlas.count(target)){
                collectStars(star);
                std::filesystem::remove(destination);
            }
        }
    }
    // Observe an off-screen lineage without opening the live campaign file
    // while Spore atomically replaces it on Windows.
    static uint32_t watched=0;
    static std::string lastWatch;
    if(!watched)std::ifstream(directory/"lineage-watch.request")>>watched;
    if(watched){
        const auto found=atlas.find(watched);
        if(found!=atlas.end()){
            const auto& target=found->second;
            const auto slot=target.playerHerd;
            const auto model=slot?galaxy_surface::landModel(target.ecosystem.branches[*slot]):ResourceKey{};
            std::ostringstream snapshot;
            snapshot<<watched<<' '<<target.lineage.founder<<' '<<(slot?int(*slot):-1)<<' '
                    <<model.instanceID<<' '<<model.groupID<<' '<<int(target.lineage.stage)<<' '
                    <<target.population.count;
            if(lastWatch!=snapshot.str()){
                lastWatch=snapshot.str();
                std::ofstream(directory/"lineage-watched.tsv",std::ios::app)<<lastWatch<<'\n';
            }
        }
    }
    std::ostringstream row;
    const auto shown=galaxy_surface::shownStage();
    unsigned nestMembers=0;
    bool nativeVisible=false;
    auto* manager=GameModeManager.GetCameraManager();
    auto* viewer=manager?manager->GetViewer():nullptr;
    if(world && world->playerHerd && borrowedSurface && viewer){
        const auto key=galaxy_surface::landModel(world->ecosystem.branches[*world->playerHerd]);
        for(const auto& herd:Simulator::GetData<Simulator::cHerd>().data){
            if(!herd || !herd->mpNest || herd->mbExtinction)continue;
            if(!galaxy_native_herds::matches(*herd,key))continue;
            for(const auto& animal:herd->mHerd)
                if(animal && !animal->mbDead && animal->GetModel())++nestMembers;
            if(!nestMembers || manager->GetActiveCameraID()!=wildlifeCamera)continue;
            const auto viewport=viewer->GetViewport();
            for(int dy=-2;dy<=2 && !nativeVisible;++dy)for(int dx=-2;dx<=2 && !nativeVisible;++dx){
                auto* hit=galaxy_surface::pickSurfaceModel(viewport.Width*(.5f+dx*.018f),
                                                           viewport.Height*(.5f+dy*.025f));
                if(hit)nativeVisible=std::any_of(herd->mHerd.begin(),herd->mHerd.end(),
                    [hit](const auto& animal){return animal && !animal->mbDead && animal->GetModel()==hit;});
            }
        }
    }
    bool branchVisible=false;
    if(world && world->playerHerd && viewer && galaxy_surface::cameraActive()){
        const auto viewport=viewer->GetViewport();
        for(int y=2;y<=8 && !branchVisible;++y)for(int x=2;x<=10 && !branchVisible;++x){
            const auto picked=galaxy_surface::pick(viewport.Width*x/16.f,viewport.Height*y/10.f);
            branchVisible=picked && !picked->cell && picked->branch==*world->playerHerd;
        }
    }
    static const Terrain::cTerrainMapSet* coverageMap=nullptr;
    static float lastTide=0.f,coverage=-1.f;
    auto* current=borrowedSurface?activeTerrain():nullptr;
    const auto* map=current?current->GetTerrainMapSet():nullptr;
    if(!map || !map->mMaps[int(Terrain::TerrainMapIndex::HeightMap)]){coverageMap=nullptr;coverage=-1.f;}
    else if(map!=coverageMap || map->GetWaterHeight()!=lastTide){
        coverageMap=map;
        lastTide=map->GetWaterHeight();
        unsigned wet=0;
        for(unsigned i=0;i<1024;++i){
            const float z=(float(i)+.5f)/512.f-1.f;
            const float r=std::sqrt(1.f-z*z),angle=float(i)*2.39996323f+.73f;
            if(map->GetHeight({r*std::cos(angle),r*std::sin(angle),z})<lastTide)++wet;
        }
        coverage=float(wet)/1024.f;
    }
    row<<selected.value_or(0)<<' '<<view.playing<<' '<<view.microscope<<' '
       <<view.enabled[size_t(AtlasAction::SowCell)]<<' '<<view.terraforming<<' '
       <<(world?world->population.count:0)<<' '<<(world?int(world->lineage.stage):-1)<<' '
       <<(world?world->climate.temperature:0.f)<<' '<<(world?world->climate.atmosphere:0.f)<<' '
       <<(world?world->water:0.f)<<' '<<(world?availableFlora(*world):0)<<' '
       <<(shown?int(*shown):-1)<<' '<<galaxy_surface::cameraActive()<<' '
       <<(world && world->playerHerd?int(*world->playerHerd):-1)<<' '<<nestMembers<<' '<<nativeVisible<<' '<<coverage<<' '<<branchVisible;
    if(previous!=row.str()){
        previous=row.str();
        std::ofstream(directory/"lineage-state.tsv",std::ios::app)<<previous<<'\n';
    }
}
#endif
bool stageActive(){return separate;}
std::filesystem::path campaignFile(uint32_t home){
    return atlasFolder/("galaxy-stage-"+std::to_string(home)+".sav");
}
bool hasCampaign(uint32_t home){
    std::error_code error;
    return !atlasFolder.empty() && std::filesystem::is_regular_file(campaignFile(home),error);
}
bool beginStage(bool onSurface){
    const auto expected=onSurface?SpaceContext::Planet:SpaceContext::SolarSystem;
    const auto context=Simulator::GetCurrentContext();
    if(folder.empty() || !Simulator::GetPlayerHomePlanet())return false;
    if(context!=expected && (onSurface || context!=SpaceContext::Galaxy))return false;
    if(onSurface && !Simulator::GetActivePlanetRecord())return false;
    separate=open=true;
    openingUniverse=true;
    borrowedSurface=onSurface;
    surfaceReadySince=GetTickCount64();
    game_window::setStageActive(true);
    trace("atlas-stage-started");
    if(borrowedSurface)trace("atlas-stock-surface-open");
    return true;
}
void exit(){
    if(wildlifeDirty && !saveBlocked)save();
    galaxy_wildlife_view::clear();
    updateSettlementVisibility(true);
    if(historyReady || historyDeadline)closeHistory();
    closePlanetInventory();
    stopSurfaceFlight();
    stopPlanetOverview();
    stopWildlife();
    stopPopulationView();
    restoreOrbitCamera();
    releasePresentation();
    galaxy_universe::release();
    restoreLandingSpecies();
    if(separate)game_window::setStageActive(false);
    visible=open=playing=separate=leaving=false;
    openingUniverse=false;
    overlay=season_view::AtlasOverlay::None;
    viewingColony=false;
    borrowedSurface=resumedSurface=false;
    resumePlanet.reset();
    resumePlanetDeadline=nextResumeNavigation=0;
    leaveAfterLift=false;
    landingTarget.reset();
    landingDeadline=landingSurfaceSince=0;
    liftDeadline=nextLift=orbitSince=0;
    staffPlanet.reset();
    staffAfterLanding.reset();
    requestedWildlife.reset();
    wildlifeDirty=false;
    nextWildlifeSetup=0;
    galaxy_native_herds::reset();
    pendingNativeAppearance.reset();
    staffStarted=0;
    observedPlanet.reset();
    observedBranch.reset();
    observedResident.reset();
    busterConfirmation.reset();
    busterAfterLift.reset();
    settlementAfterLift.reset();
    attemptedSettlementRefresh.reset();
    cityProfileRetry.reset();
    orbitalBlast.reset();
    planetDraft.reset();
    attachedSystem.reset();
    appliedPlanetDesign.reset();
    nearbyStars.clear();starIndex=0;
    editor.reset();campaign.reset();selected.reset();
    species={};traits={};notice.clear();lastNotice.clear();noticeExpires=0;regionalNotice.clear();saveFile.clear();
    atlas.clear();diplomacyCursor.reset();surveyedSystems.clear();contacts.clear();worlds.clear();view={};
    surveys.clear();queuedSystems.clear();systemPositions.clear();
    galaxies.clear();activeGalaxy=0;universeOpen=terraforming=false;universeSelection=0;
    universeCamera=galaxy_universe::Camera{galaxy_stage::universeTravel};starCamera={};starChart.clear();
    sectorCounts.clear();galaxyRoots.clear();galaxyRootsReady=false;
    previousContext=SpaceContext::None;
    cancelPointer();
}
void update(const bool* down,const bool* pressed,float dt,uint32_t mode,bool otherStage){
    if(mode!=kGameSpace)checkedHome.reset();
    if(otherStage){visible=false;return;}
    if(!separate){
        if(mode!=kGameSpace || atlasFolder.empty())return;
        const auto* home=Simulator::GetPlayerHomePlanet();
        const auto context=Simulator::GetCurrentContext();
        if(!home || context==SpaceContext::None || checkedHome==home->mKey.internalValue)return;
        checkedHome=home->mKey.internalValue;
        if(!hasCampaign(*checkedHome))return;
        separate=open=true;
        resumedSurface=Simulator::GetCurrentContext()==SpaceContext::Planet && Simulator::GetActivePlanetRecord();
        borrowedSurface=resumedSurface;
        openingUniverse=!resumedSurface;
        if(resumedSurface)surfaceReadySince=GetTickCount64();
        game_window::setStageActive(true);
        trace(resumedSurface?"atlas-stage-resumed-on-surface":"atlas-stage-resumed");
    }
    if(leaving){
        if(mode!=kGameSpace){exit();return;}
        if(native_solar::atlasQuitPending())return;
        leaving=false;
        overlay=season_view::AtlasOverlay::None;
        notice=L"Выход прервался. Вселенная сохранена.";
        trace("atlas-stage-exit-interrupted");
    }
    if(editor){
        visible=false;
        if(mode==kEditorMode){
            if(!editor->entered)trace(editsPlant(*editor)?"atlas-flora-editor-open":"atlas-editor-open");
            editor->entered=true;
            editor->deadline=0;
            if(editsPlant(*editor))if(auto* active=Editors::GetEditor();active && active->IsActive()){
                previewFloraBuild(*editor,*active);
                captureFloraPaint(*editor,*active);
            }
            if(!editor->sourceName.empty()){
                auto* active=Editors::GetEditor();
                auto* model=active && active->IsActive()?active->GetEditorModel():nullptr;
                if(model && model->mbAllBlocksLoaded){
                    model->SetName(editor->sourceName.c_str());
                    editor->sourceName.clear();
                    trace("atlas-editor-original-name-restored");
                }
            }
            return;
        }
        clearFloraBuildPreview(*editor);
        if(mode!=kGameSpace){
            if(!editor->deadline)editor->deadline=GetTickCount64()+8000;
            if(GetTickCount64()>=editor->deadline){trace("atlas-editor-left-campaign");exit();}
            return;
        }
        if(editor->entered){
            if(!editor->deadline)editor->deadline=GetTickCount64()+1200;
            finishEditor();
            if(editor)return;
        }
        else if(GetTickCount64()<editor->deadline)return;
        else{
            const bool returnToOcean=editor->returnToOcean;
            const auto returnInventory=editor->inventory;
            editor.reset();
            resumeCellEditor(returnToOcean);
            notice=L"Редактор не открылся. Попробуй ещё раз.";
            if(returnInventory)restoreInventory(*returnInventory,notice);
            trace("atlas-editor-timeout");
        }
    }
    if(mode!=kGameSpace){if(campaign)exit();return;}
    const bool handlingHistory=historyReady || historyDeadline;
    if(handlingHistory){
        visible=false;
        constexpr int layer=int(Graphics::LayerIndices::UI);
        if(hudLease && !Renderer.Layer(layer))Renderer.RegisterLayer(hudLease.get(),layer,hudFlags);
        if(native_menu::acknowledgeStockSave()){
            pointerAction=AtlasAction::None;
            historyClosePressed=false;
            trace("atlas-history-save-acknowledged");
            return;
        }
        if(historyUsesNativeInput()){
            pointerAction=AtlasAction::None;
            historyClosePressed=false;
            return;
        }
        if(pressed[VK_ESCAPE] || (historyReady && pointerAction==AtlasAction::Toggle)){
            pointerAction=AtlasAction::None;
            closeHistory();
        }else if(native_menu::decorateHistory()){
            if(!historyReady)trace("atlas-native-history-open");
            historyReady=true;
            historyDeadline=0;
            return;
        }else if(historyReady || GetTickCount64()>=historyDeadline){
            const bool failed=!historyReady;
            closeHistory();
            if(failed)notice=L"Штатная история не открылась.";
        }else return;
    }
    // A hidden save confirmation pauses Spore's planets and effects while the Atlas keeps running.
    if(auto* time=Simulator::cGameTimeManager::Get();time &&
       time->GetPauseCount(Simulator::TimeManagerPause::ModalDialog)>0){
        static ULONGLONG nextCheck=0;
        const auto now=GetTickCount64();
        if(now>=nextCheck){
            nextCheck=now+250;
            if(native_menu::acknowledgeStockSave())trace("atlas-hidden-save-acknowledged");
        }
    }
    takePresentation();
    const auto* home=Simulator::GetPlayerHomePlanet();
    const auto context=Simulator::GetCurrentContext();
    if(folder.empty())return;
    if(home && campaign && campaign!=home->mKey.internalValue){exit();return;}
    if(landingTarget){
        const auto* arrived=context==SpaceContext::Planet?Simulator::GetActivePlanetRecord():nullptr;
        const auto surface=arrived?arrived->mKey.internalValue:0;
        using galaxy_stage::LandingOverview;
        using galaxy_stage::LandingResult;
        const auto now=GetTickCount64();
        auto overview=LandingOverview::Pending;
        if(surface==*landingTarget && arrived){
            if(!landingSurfaceSince){
                landingSurfaceSince=now;
                landingDeadline=now+surfaceSettleMs+landingOverviewRetryMs;
                trace("atlas-stock-landing-arrived");
            }
            if(!saveBlocked && now-landingSurfaceSince>=1200){
                const auto stored=atlas.find(surface);
                const auto* world=stored==atlas.end()?nullptr:&stored->second;
                auto* terrain=activeTerrain();
                const auto* map=terrain?terrain->GetTerrainMapSet():nullptr;
                if((!world || !world->foodWeb) && map && map->mMaps[size_t(Terrain::TerrainMapIndex::HeightMap)])
                    prepareNativeHerds(*arrived,world,*map);
            }
            if(now-landingSurfaceSince>=surfaceSettleMs && updatePlanetOverview({},true))
                overview=LandingOverview::Ready;
        }
        const auto state=galaxy_stage::landingResult(*landingTarget,surface,now>=landingDeadline,overview);
        if(state!=LandingResult::Waiting && state!=LandingResult::Preparing){
            const auto requested=*landingTarget;
            const auto surfaceSince=landingSurfaceSince?landingSurfaceSince:now;
            landingTarget.reset();
            landingDeadline=landingSurfaceSince=0;
            const bool reachedTarget=state==LandingResult::Arrived || state==LandingResult::OverviewUnavailable;
            if(!reachedTarget){
                requestedWildlife.reset();
                staffAfterLanding.reset();
            }
            if(reachedTarget || state==LandingResult::WrongWorld){
                borrowedSurface=true;
                surfaceReadySince=state==LandingResult::WrongWorld?now:surfaceSince;
                if(reachedTarget){
                    selected=requested;
                    if(staffAfterLanding!=requested)notice.clear();
                    if(state==LandingResult::OverviewUnavailable){
                        notice=L"Планета открыта. Камера общего обзора ещё недоступна.";
                        trace("atlas-planet-overview-timeout");
                    }
                }else{
                    liftDeadline=GetTickCount64()+surfaceLiftTimeoutMs;
                    nextLift=surfaceReadySince+surfaceSettleMs;
                    orbitSince=0;
                    notice=L"Spore открыла другую планету. Возвращаемся на орбиту.";
                    trace("atlas-stock-landing-wrong-world");
                }
            }else{
                restoreLandingSpecies();
                notice=L"Спуск не завершился. Можно выбрать другую планету.";
                trace("atlas-stock-landing-timeout");
            }
        }
    }
    updateSurfaceTools(home?context:SpaceContext::None);
    if(!home || context==SpaceContext::None)return;
    updateSettlementVisibility();
    if(borrowedSurface){
        const auto now=GetTickCount64();
        if(context==SpaceContext::SolarSystem){
            stopSurfaceFlight();
            stopPlanetOverview();
            if(liftDeadline && now<liftDeadline){
                if(!orbitSince)orbitSince=now;
                if(now-orbitSince<orbitSettleMs)return;
            }
            stopWildlife();
            stopPopulationView();
            borrowedSurface=resumedSurface=false;
            galaxy_wildlife_view::clear();
            requestedWildlife.reset();
            staffAfterLanding.reset();
            nextWildlifeSetup=0;
            galaxy_native_herds::reset();
            pendingNativeAppearance.reset();
            restoreLandingSpecies();
            liftDeadline=nextLift=orbitSince=0;
            orbitZoom=1.f;
            surveyedSystems.clear();
            trace("atlas-stock-surface-orbit-restored");
            const auto target=busterAfterLift;
            busterAfterLift.reset();
            const auto settlement=std::exchange(settlementAfterLift,std::nullopt);
            if(leaveAfterLift){startStageExit();return;}
            if(target)destroyOrbitalPlanet(*target);
            else if(settlement){
                findWorlds(context);
                const auto choice=std::find_if(worlds.begin(),worlds.end(),
                    [&](const auto& world){return world.id==settlement->planet;});
                const auto entry=atlas.find(settlement->planet);
                const auto desired=choice!=worlds.end() && choice->record && entry!=atlas.end() && !saveBlocked?
                    settlementTarget(*choice->record,entry->second):Simulator::TechLevel::None;
                const auto stage=desired==Simulator::TechLevel::Empire?evolution::Stage::Space:
                    desired==Simulator::TechLevel::Civilization?evolution::Stage::Civilization:
                    desired==Simulator::TechLevel::Tribe?evolution::Stage::Tribe:evolution::Stage::Creature;
                if(galaxy_stage::canResumeSettlementRefresh(*settlement,{settlement->planet,stage})){
                    selected=settlement->planet;
                    navigate(true);
                    if(landingTarget)return;
                }else{
                    notice=L"Повторный спуск отменён: мир больше не готов к этому переходу.";
                    trace("atlas-settlement-refresh-stale");
                }
            }
        }else if(liftDeadline){
            orbitSince=0;
            if(now>=liftDeadline){
                liftDeadline=nextLift=0;
                notice=busterAfterLift?L"Уничтожение отменено. Выход на орбиту не завершился.":
                    L"Выход на орбиту не завершился.";
                busterAfterLift.reset();
                settlementAfterLift.reset();
                trace("atlas-stock-surface-zoom-timeout");
                if(leaveAfterLift){startStageExit();return;}
            }else if(context==SpaceContext::Planet && now>=nextLift){
                nextLift=now+native_solar::surfaceZoomIntervalMs;
                if(native_solar::atlasLift(openingUniverse || resumedSurface)){
                    nextLift=now+nativeLiftRetryMs;
                    trace("atlas-native-lift-dispatched");
                    return;
                }
            }
        }
    }
    const bool openingAtlas=!campaign;
    if(openingAtlas){
        campaign=home->mKey.internalValue;
        saveFile=campaignFile(*campaign);
        saveBlocked=!load();
        if(galaxies.empty()){
            auto* star=Simulator::GetActiveStarRecord();
            galaxies.push_back({star?star->mKey.internalValue:*campaign&0x00ffffff,
                star && !star->mName.empty()?wide(star->mName):L"Первая галактика"});
            for(auto& [id,world]:atlas)world.galaxy=galaxies.front().root;
        }
        activeGalaxy=galaxies.front().root;
        for(auto& galaxy:galaxies)
            galaxy.place=galaxy_stage::galaxyPlace(*campaign,galaxy.sector,sectorCounts[galaxy.sector]++);
        wchar_t resumeValue[16]{};
        const auto resumeLength=GetEnvironmentVariableW(L"SPORE_ATLAS_RESUME_PLANET",resumeValue,std::size(resumeValue));
        if(!saveBlocked && resumeLength && resumeLength<std::size(resumeValue) &&
           std::all_of(resumeValue,resumeValue+resumeLength,[](wchar_t c){return c>=L'0' && c<=L'9';})){
            wchar_t* end=nullptr;
            const auto target=std::wcstoull(resumeValue,&end,10);
            if(target<=UINT32_MAX){
                const auto world=atlas.find(static_cast<uint32_t>(target));
                if(world!=atlas.end() && !world->second.destroyed){
                    resumePlanet=world->first;
                    activeGalaxy=world->second.galaxy;
                    resumePlanetDeadline=GetTickCount64()+20000;
                }
            }
        }
        if(!resumePlanet)streamGalaxies();
        playing=!saveBlocked && !resumePlanet;
        elapsed=0.f;
        trace(saveBlocked?"atlas-load-failed":"atlas-available");
    }
    visible=true;
    game_window::setStageActive(true);
    const auto input=game_window::takePointerInput();
    if(borrowedSurface && context==SpaceContext::Planet){
        if(surfaceFlight)updateSurfaceFlight(input,down,dt);
        else updateWildlife(input,dt);
    }
    restoreCreatedPlanets(context);
    findWorlds(context);
    if(resumePlanet){
        const auto now=GetTickCount64();
        const auto planet=*resumePlanet;
        const auto* star=Simulator::GetActiveStarRecord();
        if(now>=resumePlanetDeadline){
            resumePlanet.reset();
            notice=L"Не удалось вернуться к сохранённой планете.";
            trace("atlas-resume-planet-timeout");
        }else if(context==SpaceContext::Planet && borrowedSurface && selected==planet){
            openingUniverse=universeOpen=false;
            resumePlanet.reset();
            trace("atlas-resume-planet-already-open");
        }else if(now>=nextResumeNavigation){
            nextResumeNavigation=now+400;
            if(context==SpaceContext::SolarSystem && star && star->mKey.internalValue==systemID(planet)){
                openingUniverse=universeOpen=false;
                selected=planet;
                navigate(true);
                if(viewingColony || landingTarget==planet){
                    resumePlanet.reset();
                    trace("atlas-resume-planet-requested");
                }
            }else if(context==SpaceContext::Galaxy){
                if(auto* target=starById(systemID(planet)))native_solar::atlasSystem(target);
            }else if(context==SpaceContext::SolarSystem){
                native_solar::atlasMap();
            }else if(context==SpaceContext::Planet && borrowedSurface && !liftDeadline){
                navigate(false);
            }
        }
        if(resumePlanet || landingTarget)return;
    }
    if(context==SpaceContext::Planet && borrowedSurface && GetTickCount64()-surfaceReadySince>=1200){
        auto* record=Simulator::GetActivePlanetRecord();
        if(record && appliedPlanetDesign!=record->mKey.internalValue){
            const auto world=atlas.find(record->mKey.internalValue);
            if(world!=atlas.end() && world->second.design &&
               galaxy_planet_native::applyTerrain(*record,*world->second.design)){
                appliedPlanetDesign=record->mKey.internalValue;
                trace("atlas-created-planet-terrain");
            }
        }
    }else appliedPlanetDesign.reset();
    if(staffAfterLanding && borrowedSurface && context==SpaceContext::Planet){
        const auto* record=Simulator::GetActivePlanetRecord();
        const auto sinceLanding=GetTickCount64()-surfaceReadySince;
        if(liftDeadline || !record || selected!=staffAfterLanding ||
           record->mKey.internalValue!=*staffAfterLanding){
            staffAfterLanding.reset();
            trace("atlas-staff-landing-cancelled");
        }else if(sinceLanding>=surfaceSettleMs && overlay==season_view::AtlasOverlay::None){
            const auto* world=selectedWorld();
            if(!world || !world->design || appliedPlanetDesign==staffAfterLanding)startStaffOnSurface();
            else if(sinceLanding>=surfaceSettleMs+landingTimeoutMs){
                staffAfterLanding.reset();
                notice=L"Посох Жизни отменён. Поверхность не загрузилась.";
                trace("atlas-staff-landing-unready");
            }
        }
    }
    if(planetDraft){
        const bool escapeCancels=pressed[VK_ESCAPE] && !planetDraft->naming;
        updatePlanetDraft(input,pressed[VK_RETURN] || pressed[VK_ESCAPE]);
        const auto action=escapeCancels?AtlasAction::Toggle:pointerAction;
        pointerAction=AtlasAction::None;
        perform(action);
        refresh(context);
        return;
    }
    if(context==SpaceContext::SolarSystem || borrowedSurface)discoverResidents();
    if(borrowedSurface && context==SpaceContext::Planet && !surfaceToolPending() &&
       GetTickCount64()-surfaceReadySince>=1200){
        updatePopulationView(input,dt);
        if(auto* record=Simulator::GetActivePlanetRecord();record && !liftDeadline)
            presentManagedWildlife(*record,dt);
        galaxy_wildlife_view::updateCamera(input.deltaX,input.deltaY,input.wheel);
    }
    const bool overviewOpened=borrowedSurface && context==SpaceContext::Planet && !openingUniverse &&
        GetTickCount64()-surfaceReadySince>=surfaceSettleMs && updatePlanetOverview(input);
    updateColonyOrbiter(dt);
    if(requestedWildlife && borrowedSurface && context==SpaceContext::Planet && !liftDeadline &&
       GetTickCount64()-surfaceReadySince>=surfaceSettleMs){
        if(focusSurfaceSpecies(*requestedWildlife))trace("atlas-requested-wildlife-focused");
        else notice=L"Модель этого вида пока недоступна на поверхности.";
        requestedWildlife.reset();
    }
    if(openingUniverse){
        if(context==SpaceContext::Planet && !borrowedSurface){
            borrowedSurface=true;
            surfaceReadySince=GetTickCount64();
            navigate(false);
        }else if(context==SpaceContext::Galaxy || (context==SpaceContext::SolarSystem && native_solar::atlasMap())){
            collectStars();
            queueRegionalSurvey();
            universeOpen=true;
            openingUniverse=false;
            universeSelection=0;
            refresh(SpaceContext::Galaxy);
            trace("atlas-universe-open");
        }
        return;
    }
    if(!viewingColony && !landingTarget && context==SpaceContext::SolarSystem){
        if(clickedPlanet){
            selected=clickedPlanet;
            notice.clear();
            trace("atlas-world-selected");
        }
        orbitYaw-=input.deltaX*.005f;
        orbitPitch=std::clamp(orbitPitch+input.deltaY*.004f,-1.25f,1.25f);
        orbitZoom=std::clamp(orbitZoom*std::pow(.86f,input.wheel),.42f,3.5f);
        if(!borrowedSurface)setOrbitCamera();
    }
    bool zoomNavigation=false,zoomOutToUniverse=false;
    if(context==SpaceContext::Galaxy && !viewingColony){
        auto& camera=universeOpen?universeCamera:starCamera;
        const float height=std::max(1.f,float(input.clientHeight));
        camera.move(input.deltaX/height+.52f*dt*(int(down['A'])-int(down['D'])),
            input.deltaY/height+.52f*dt*(int(down['W'])-int(down['S'])));
        if(universeOpen && clickedGalaxy && *clickedGalaxy<galaxies.size()){
            universeSelection=*clickedGalaxy;
            notice.clear();
            trace("atlas-galaxy-selected");
        }else if(!universeOpen && clickedStar && *clickedStar<nearbyStars.size()){
            starIndex=*clickedStar;
            notice.clear();
            trace("atlas-star-selected");
        }
        if(input.wheel!=0.f && input.clientWidth>0 && input.clientHeight>0 &&
           season_view::atlasHit(layout(float(input.clientWidth),height),{input.wheelPosition.x,input.wheelPosition.y},view)==AtlasAction::None){
            const auto point=input.wheelPosition;
            const float width=float(input.clientWidth);
            const auto hit=universeOpen?galaxy_universe::pick(camera,point.x,point.y,width,height,galaxies):
                galaxy_universe::pickStar(camera,point.x,point.y,width,height,starChart,28.f);
            galaxy_stage::MapPoint anchor{(point.x-width*.36f)/height,(point.y-height*.5f)/height};
            if(!universeOpen && hit && input.wheel>0.f)
                anchor=camera.project(starChart[*hit].x,starChart[*hit].y);
            camera.zoomAt(anchor.x,anchor.y,std::pow(1.26f,input.wheel));
            if(hit && input.wheel>0.f){
                if(universeOpen)universeSelection=*hit;else starIndex=*hit;
                zoomNavigation=camera.zoom>=(universeOpen?2.35f:2.6f);
            }else if(!universeOpen && input.wheel<0.f && camera.zoom==galaxy_stage::MapCamera::minimumZoom)
                zoomOutToUniverse=true;
        }
        if(universeOpen && overlay==season_view::AtlasOverlay::None)streamGalaxies();
    }
    clickedGalaxy.reset();clickedStar.reset();
    clickedPlanet.reset();
    if(viewingColony){
        if(const auto* colony=selectedWorld()){
            galaxy_surface::setCellPopulation(colony->ecosystem,colony->oceanFood);
            const bool running=playing && overlay==season_view::AtlasOverlay::None;
            galaxy_surface::update(running?dt:0.f,input.deltaX,input.deltaY,input.wheel,colony->population.count);
        }
    }
    refresh(viewingColony?SpaceContext::Planet:context);
    if(clickedNative){
        const auto subject=clickedNative;
        clickedNative.reset();
        if(overlay==season_view::AtlasOverlay::None && borrowedSurface && !terraforming && !liftDeadline &&
           !surfaceToolPending() && nativeCreature(*subject)){
            observedPlanet=selected;
            observedBranch.reset();
            observedResident=subject;
            notice=L"Житель выбран. «Редактировать» откроет его в редакторе.";
            refresh(context);
        }
    }
    if(clickedSubject){
        const auto subject=clickedSubject;
        clickedSubject.reset();
        if(overlay==season_view::AtlasOverlay::None && (viewingColony || populationView) && !surfaceToolPending()){
            observedPlanet=selected;
            observedResident.reset();
            observedBranch=subject->branch;
            if(selected){
                const auto it=atlas.find(*selected);
                if(it!=atlas.end())it->second.oceanEvent.clear();
            }
            notice=L"Особь выбрана. «Редактировать» откроет её в редакторе.";
            refresh(SpaceContext::Planet);
        }
    }
    auto action=pointerAction;
    if(context==SpaceContext::Galaxy && (zoomNavigation || pressed[VK_RETURN]))action=AtlasAction::Scale;
    if(zoomOutToUniverse)action=AtlasAction::Observe;
    if(overlay!=season_view::AtlasOverlay::None)action=pointerAction;
    if(pressed[VK_ESCAPE] && !handlingHistory){
        using galaxy_stage::EscapeAction;
        const auto escape=galaxy_stage::escapeAction(landingTarget || liftDeadline || surfaceToolPending(),
            overlay!=season_view::AtlasOverlay::None,universeOpen);
        switch(escape){
        case EscapeAction::OpenMenu:case EscapeAction::CloseMenu:action=AtlasAction::Toggle;break;
        case EscapeAction::Back:action=previousContext==SpaceContext::Galaxy?
            AtlasAction::Observe:AtlasAction::Scale;break;
        case EscapeAction::None:action=AtlasAction::None;break;
        }
    }
    if(landingTarget || leaveAfterLift)action=AtlasAction::None;
    pointerAction=AtlasAction::None;
    perform(action);
    if(editor || leaving){visible=false;return;}
    if(playing && overlay==season_view::AtlasOverlay::None && !surfaceToolPending()){
        elapsed+=dt;
        if(evolution::simulationDue(playing,elapsed)){
            elapsed-=evolution::generationSeconds;
            advance();
            updateSettlementVisibility();
        }
    }
    const bool settlementRefresh=action==AtlasAction::None && refreshNativeSettlement();
    if(action!=AtlasAction::None || playing || overviewOpened || settlementRefresh)
        refresh(viewingColony?SpaceContext::Planet:Simulator::GetCurrentContext());
}
void drawSettlementShipment(IDirect3DDevice9* device,App::cViewer& viewer,const World& world){
    const auto& shipment=world.society.shipment;
    if(shipment.cargo==society::Cargo::None)return;
    auto* terrain=activeTerrain();
    const auto* map=terrain?terrain->GetTerrainMapSet():nullptr;
    if(!map || !std::isfinite(map->mPlanetRadius) || map->mPlanetRadius<=1.f)return;
    std::array<std::pair<uint32_t,Math::Vector3>,2> sites{};
    const auto collect=[&](const auto& residents){
        for(const auto& resident:residents){
            if(!resident || !resident->mID)continue;
            const auto position=resident->GetPosition();
            const auto radius=position.Length();
            if(!std::isfinite(radius) || radius<10.f)continue;
            if(!sites[0].first || resident->mID<sites[0].first){
                sites[1]=sites[0];
                sites[0]={resident->mID,position/radius};
            }else if(resident->mID!=sites[0].first && (!sites[1].first || resident->mID<sites[1].first))
                sites[1]={resident->mID,position/radius};
        }
    };
    if(world.lineage.stage>=evolution::Stage::Civilization)
        collect(Simulator::GetData<Simulator::cCity>().data);
    else collect(Simulator::GetData<Simulator::cTribe>().data);
    if(!sites[0].first)return;
    if(!sites[1].first){
        const auto up=sites[0].second;
        const auto east=up.Cross(std::abs(up.z)>.85f?Math::Vector3{0,1,0}:Math::Vector3{0,0,1}).Normalized();
        const auto north=up.Cross(east);
        const auto step=std::clamp(48.f/map->mPlanetRadius,.01f,.22f);
        sites[1].second=(up+east*step).Normalized();
        for(const auto& tangent:{east,north,east*-1.f,north*-1.f}){
            const auto candidate=(up+tangent*step).Normalized();
            if(map->GetHeight(candidate)>map->GetWaterHeight()+.5f){
                sites[1].second=candidate;
                break;
            }
        }
    }
    const auto t=std::clamp(elapsed/evolution::generationSeconds,0.f,1.f);
    const auto path=sites[shipment.from].second*(1.f-t)+sites[1-shipment.from].second*t;
    if(path.Dot(path)<=.001f)return;
    const auto up=path.Normalized();
    const auto height=std::max(map->GetHeight(up),map->GetWaterHeight());
    if(!std::isfinite(height) || height<=1.f)return;
    const auto marker=up*(height+3.f);
    terrain3d::drawSolarSignal(device,viewer,{marker.x,marker.y,marker.z},2.8f,elapsed,
        shipment.cargo==society::Cargo::Materials?terrain3d::SolarSignal::Cruise:terrain3d::SolarSignal::Sail);
}
void draw(IDirect3DDevice9* device,App::cViewer* viewer){
    const auto size=game_window::clientSize();
    if(landingTarget){
        const auto world=atlas.find(*landingTarget);
        season_view::drawSolarHud(device,layout(size.x,size.y),
            world==atlas.end()?L"Спуск на поверхность":world->second.name.c_str(),
            L"Готовим обзор планеты…",L"",false,-1,true,season_view::SolarShot::UniverseTransition);
        return;
    }
    if(leaving || openingUniverse){
        season_view::drawSolarHud(device,layout(size.x,size.y),leaving?L"Выход в главное меню":L"Вселенная",
            leaving?L"Закрываем Вселенную…":L"Открываем обзор Вселенной…",L"",false,-1,true,
            season_view::SolarShot::UniverseTransition);
        return;
    }
    if(!visible)return;
    if(universeOpen){
        galaxy_universe::draw(device,universeCamera,galaxies,unsigned(universeSelection));
    }else if(previousContext==SpaceContext::Galaxy){
        std::optional<galaxy_universe::Contact> signal;
        const auto find=[](uint32_t id){
            return std::find_if(nearbyStars.begin(),nearbyStars.end(),[&](const auto& star){
                return star->mKey.internalValue==systemID(id);
            });
        };
        if(const auto link=regionalContact(activeGalaxy)){
            const auto from=find(link->first),to=find(link->second);
            if(from!=nearbyStars.end() && to!=nearbyStars.end())
                signal.emplace(unsigned(from-nearbyStars.begin()),unsigned(to-nearbyStars.begin()));
        }
        std::vector<galaxy_universe::Expedition> flights;
        for(const auto& [id,world]:atlas){
            if(!world.flight || world.galaxy!=activeGalaxy)continue;
            const auto from=find(id),to=find(world.flight->destination);
            if(from!=nearbyStars.end() && to!=nearbyStars.end())
                flights.push_back({unsigned(from-nearbyStars.begin()),unsigned(to-nearbyStars.begin()),
                    expedition::progress(*world.flight,elapsed/evolution::generationSeconds)});
        }
        galaxy_universe::drawStars(device,starCamera,starChart,unsigned(starIndex),signal,flights);
    }
    if(planetDraft){
        const auto& draft=*planetDraft;
        galaxy_planet_preview::draw(device,int(size.x),int(size.y),draft.design,
            draft.yaw,draft.pitch,draft.zoom,draft.cursor,draft.radius,draft.heights?&*draft.heights:nullptr);
        season_view::drawAtlas(device,layout(size.x,size.y),view);
        return;
    }
    galaxy_wildlife_view::draw(device,viewer);
#ifdef SPORE_CORE_PLAYTEST
    const auto request=folder/"lineage-layer.request";
    const bool compare=populationView && galaxy_surface::cameraActive() &&
        std::filesystem::exists(request) && game_window::captureTestLayer(device,folder/"lineage-before.bmp");
#endif
    const bool drewPopulation=galaxy_surface::draw(device,viewer);
#ifdef SPORE_CORE_PLAYTEST
    if(compare && drewPopulation && game_window::captureTestLayer(device,folder/"lineage-after.bmp"))
        std::filesystem::remove(request);
#endif
    if(drewPopulation && !reportedCreatureFrame){
        reportedCreatureFrame=true;
        trace("atlas-colony-rendered");
    }
    if(viewer && borrowedSurface && previousContext==SpaceContext::Planet && !liftDeadline)
        if(const auto* world=selectedWorld())drawSettlementShipment(device,*viewer,*world);
    if(view.staffPending && viewer)
        if(auto* terrain=activeTerrain())
            if(const auto* map=terrain->GetTerrainMapSet();map && std::isfinite(map->mPlanetRadius) && map->mPlanetRadius>1.f)
                terrain3d::drawSolarSignal(device,*viewer,{0.f,0.f,0.f},map->mPlanetRadius*1.08f,
                    float(GetTickCount64()-staffStarted)*.001f,terrain3d::SolarSignal::Wind);
    if(open && orbitalBlast && viewer && previousContext==SpaceContext::SolarSystem){
        const auto* system=Simulator::GetActiveStarRecord();
        const float seconds=float(GetTickCount64()-orbitalBlast->start)*.001f;
        if(system && system->mKey.internalValue==orbitalBlast->system && seconds<2.f)
            terrain3d::drawSolarSignal(device,*viewer,orbitalBlast->center,orbitalBlast->radius,
                seconds,terrain3d::SolarSignal::Blast);
    }
    if(open && selected && viewer && previousContext==SpaceContext::SolarSystem){
        auto* star=Simulator::GetActiveStar();
        if(star && star->mpSolarSystem){
            for(const auto& planet:star->mpSolarSystem->mPlanets){
                if(!planet || !planet->mpPlanetRecord || !planet->mpVisiblePlanet ||
                   selected!=planet->mpPlanetRecord->mKey.internalValue)continue;
                const auto p=planet->GetPosition();
                const auto* world=selectedWorld();
                const auto signal=world && world->population.count?terrain3d::SolarSignal::Sail:terrain3d::SolarSignal::Beacon;
                const float radius=planet->mpSolarHitSphere?planet->mpSolarHitSphere->mRadius:planet->mPlanetScale;
                terrain3d::drawSolarSignal(device,*viewer,{p.x,p.y,p.z},std::max(.05f,radius)*1.3f,
                    float(GetTickCount64()%100000)*.001f,signal);
                break;
            }
        }
    }
    season_view::drawAtlas(device,layout(size.x,size.y),view);
#ifdef SPORE_CORE_PLAYTEST
    const auto hudRequest=folder/"lineage-hud.request";
    if(const auto* world=selectedWorld();world && selected && view.title==world->name &&
       view.outcome.find(stageName(world->lineage.stage))==0 && std::filesystem::exists(hudRequest)){
        uint32_t planet=0;
        unsigned stage=0;
        if((std::ifstream(hudRequest)>>planet>>stage) && *selected==planet &&
           stage==unsigned(world->lineage.stage) && game_window::captureTestLayer(device,folder/"lineage-hud.bmp")){
            std::filesystem::remove(hudRequest);
        }
    }
#endif
}
bool historyUsesNativeInput(){
    return (historyReady || historyDeadline) && native_menu::stockDialogOpen();
}
bool pointerDown(float x,float y,int width,int height){
    if(landingTarget)return true;
    if(historyReady || historyDeadline){
        historyClosePressed=historyReady && native_menu::historyCloseHit(x,y);
        return true;
    }
    if(!visible)return false;
    pointerHeld=season_view::atlasHit(layout(float(width),float(height)),{x,y},view);
    if(planetDraft)return pointerHeld!=AtlasAction::None;
    if(pointerHeld==AtlasAction::None){
        if(viewingColony || populationView){
            const auto* world=selectedWorld();
            if(world && world->lineage.fromCell && !saveBlocked)pickedSubject=galaxy_surface::pick(x,y);
            if(!pickedSubject && !viewingColony && !terraforming && !saveBlocked)pickedNative=pickNativeCreature(x,y);
        }else if(borrowedSurface){
            if(!terraforming && !saveBlocked)pickedNative=pickNativeCreature(x,y);
        }else if(universeOpen)pickedGalaxy=galaxy_universe::pick(universeCamera,x,y,float(width),float(height),galaxies);
        else if(previousContext==SpaceContext::Galaxy)
            pickedStar=galaxy_universe::pickStar(starCamera,x,y,float(width),float(height),starChart);
        else pickedPlanet=pickPlanet(x,y);
    }
    return pointerHeld!=AtlasAction::None || pickedSubject || pickedNative || pickedPlanet || pickedGalaxy || pickedStar;
}
bool pointerUp(float x,float y,int width,int height){
    if(landingTarget)return true;
    if(historyReady || historyDeadline){
        if(historyClosePressed && native_menu::historyCloseHit(x,y))pointerAction=AtlasAction::Toggle;
        historyClosePressed=false;
        return true;
    }
    if(pickedSubject){
        const auto hit=galaxy_surface::pick(x,y);
        if(visible && hit && *hit==*pickedSubject)clickedSubject=hit;
        pickedSubject.reset();
        return true;
    }
    if(pickedNative){
        const auto hit=pickNativeCreature(x,y);
        if(visible && hit && *hit==*pickedNative)clickedNative=hit;
        pickedNative.reset();
        return true;
    }
    if(pickedGalaxy){
        if(visible && universeOpen && galaxy_universe::pick(universeCamera,x,y,float(width),float(height),galaxies)==pickedGalaxy)
            clickedGalaxy=pickedGalaxy;
        pickedGalaxy.reset();
        return true;
    }
    if(pickedStar){
        if(visible && !universeOpen && previousContext==SpaceContext::Galaxy &&
           galaxy_universe::pickStar(starCamera,x,y,float(width),float(height),starChart)==pickedStar)
            clickedStar=pickedStar;
        pickedStar.reset();
        return true;
    }
    if(pickedPlanet){
        if(visible && pickPlanet(x,y)==pickedPlanet)clickedPlanet=pickedPlanet;
        pickedPlanet.reset();
        return true;
    }
    if(pointerHeld==AtlasAction::None)return false;
    if(visible && season_view::atlasHit(layout(float(width),float(height)),{x,y},view)==pointerHeld)
        pointerAction=pointerHeld;
    pointerHeld=AtlasAction::None;
    return true;
}
void textInput(wchar_t character){
    if(!planetDraft || !planetDraft->naming)return;
    auto& name=planetDraft->design.name;
    if(character==L'\b'){
        if(!name.empty())name.pop_back();
    }else if(character>=L' ' && character!=127 && (character<0xd800 || character>0xdfff) && name.size()<36)
        name.push_back(character);
}
void restoreFloraBuildInput(){
    if(!editor || !editsPlant(*editor))return;
    clearFloraBuildPreview(*editor);
    editor->previewAfterInput=GetTickCount64()+220;
}
void cancelPointer(){
    historyClosePressed=false;
    pointerHeld=pointerAction=AtlasAction::None;
    clickedPlanet.reset();pickedPlanet.reset();
    clickedGalaxy.reset();pickedGalaxy.reset();
    clickedStar.reset();pickedStar.reset();
    clickedSubject.reset();pickedSubject.reset();
    clickedNative.reset();pickedNative.reset();
}
}
