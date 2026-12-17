#pragma once
#include "dependencies.h"
#include "campaign_types.h"

namespace native_galaxy::detail {
using season_view::UniverseAction;
using Simulator::SpaceContext;
using Simulator::cPlanetRecord;
using Simulator::cStar;
using Simulator::cStarRecord;
constexpr unsigned regionalSurveySize=14,diplomacyBudget=12;
constexpr int staffTScore=3;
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
    bool entered=false,wasPlaying=false;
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
    EditorRequestPtr pendingRequest;
    ULONGLONG deadline=0;
};
struct WorldChoice { uint32_t id; cPlanetRecord* record; };

extern std::filesystem::path folder,saveFile;
extern std::map<uint32_t,World> worldsByPlanetId;
extern PlanetDirectory planetDirectory;
extern std::map<Graphics::Model*,ModelPtr> hiddenSettlementModels;
extern std::optional<uint32_t> diplomacyCursor;
extern std::set<uint32_t> surveyedSystems;
extern std::set<uint32_t> queuedSystems;
struct Survey {cStarRecordPtr star;uint32_t galaxy;unsigned attemptsLeft=3;};
extern std::deque<Survey> surveys;
extern std::map<uint32_t,Math::Vector3> systemPositions;
extern std::set<std::pair<uint32_t,uint32_t>> contacts;
using galaxy_stage::Sector;
extern std::vector<Galaxy> galaxies;
extern std::map<Sector,unsigned> sectorCounts;
extern std::vector<cStarRecordPtr> galaxyRoots;
extern bool galaxyRootsReady;
extern uint32_t activeGalaxy;
extern size_t universeSelection;
extern std::optional<unsigned> pickedGalaxy,clickedGalaxy,pickedStar,clickedStar;
extern galaxy_universe::Camera universeCamera,starCamera;
extern std::vector<galaxy_universe::Star> starChart;
extern std::filesystem::path campaignFolder;
extern bool universeOpen;
extern bool terraforming;
extern std::optional<uint32_t> campaign,selected;
extern std::optional<EditorVisit> editor;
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
extern std::optional<PlanetDraft> planetDraft;
enum class InventoryTask { RestorePlants, Adapt, Relocate };
using season_view::InventoryTab;
struct WildlifeGroup {
    unsigned slot;
    species_habitat::Profile profile;
};
struct WildlifeObservation {
    uint32_t planet;
    ResourceKey key;
    std::optional<WildlifeGroup> group;
};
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
    std::optional<WildlifeGroup> wildlifeGroup;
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
extern std::vector<InventoryEntry> planetInventory;
extern InventoryTab inventoryTab;
extern std::optional<uint32_t> inventoryWorld;
extern std::optional<InventoryPreview> inventoryPreview;
extern std::wstring inventoryFeedback;
extern size_t inventoryPage;
extern std::optional<uint32_t> attachedSystem;
extern std::optional<uint32_t> appliedPlanetDesign;
extern ResourceKey species;
extern ecology::Traits traits;
extern season_view::UniverseView view;
extern SpaceContext previousContext;
extern std::wstring notice,lastNotice,regionalNotice;
extern ULONGLONG noticeExpires;
extern bool visible,open,playing,saveBlocked,separate;
enum class StageExitSave { Saved, Blocked };
extern std::optional<StageExitSave> stageExitSave;
extern season_view::UniverseOverlay overlay;
extern ULONGLONG historyDeadline;
extern bool historyReady,historyClosePressed;
extern bool openingUniverse;
extern std::optional<uint32_t> checkedHome;
extern ILayerPtr hudLease;
extern int hudFlags;
extern bool viewingColony;
extern bool borrowedSurface,resumedSurface;
extern std::optional<uint32_t> resumePlanet;
extern ULONGLONG resumePlanetDeadline,nextResumeNavigation;
struct LandingSpecies {
    cStarRecordPtr star;
    ResourceKey formerKey,temporaryKey;
    Simulator::cSpeciesProfile* formerProfile;
    Simulator::cSpeciesProfile* temporaryProfile;
};
extern std::optional<LandingSpecies> landingSpecies;

extern cPlanetRecordPtr upgradedTribePlanet;
extern eastl::vector<Simulator::cTribeData*> formerTribeSites;
extern bool leaveAfterLift;
extern bool populationView;
extern std::optional<galaxy_surface::Entry> populationUnavailable;
const wchar_t* populationFailure(galaxy_surface::Entry entry);
extern ResourceKey observedSpecies;
extern ULONGLONG surfaceReadySince;
extern std::optional<uint32_t> landingTarget;
extern ULONGLONG landingDeadline,landingSurfaceSince;
constexpr ULONGLONG landingTimeoutMs=28000;
extern ULONGLONG liftDeadline;
extern ULONGLONG nextLift;
extern ULONGLONG orbitSince;
extern std::optional<uint32_t> staffPlanet;
extern std::optional<uint32_t> staffAfterLanding;
extern std::optional<WildlifeObservation> requestedWildlife;
extern bool wildlifeDirty;
extern ULONGLONG nextWildlifeSetup;
struct NativeAppearanceUpdate {
    uint32_t planet;
    ResourceKey original,replacement;
    ULONGLONG deadline;
};
extern std::optional<NativeAppearanceUpdate> pendingNativeAppearance;
extern ULONGLONG staffStarted;
constexpr ULONGLONG staffPresentationMs=2400;
extern std::optional<uint32_t> busterConfirmation;
extern std::optional<uint32_t> busterAfterLift;
extern std::optional<galaxy_stage::SettlementRefresh> settlementAfterLift;
extern std::optional<galaxy_stage::SettlementRefresh> attemptedSettlementRefresh;
struct CityProfileRetry {
    galaxy_stage::SettlementRefresh target;
    ULONGLONG nextCheck;
};
extern std::optional<CityProfileRetry> cityProfileRetry;
struct OrbitalBlast {
    uint32_t system;
    terrain3d::Point center;
    float radius;
    ULONGLONG start;
};
extern std::optional<OrbitalBlast> orbitalBlast;
constexpr ULONGLONG surfaceLiftTimeoutMs=20000;
constexpr ULONGLONG orbitSettleMs=2300,nativeLiftRetryMs=1500,surfaceSettleMs=6500;
constexpr ULONGLONG landingOverviewRetryMs=3000;
extern std::vector<cStarRecordPtr> nearbyStars;
extern size_t starIndex;
extern bool reportedCreatureFrame;
constexpr uint32_t orbitCamera=id("GalaxySystemObserver");
constexpr uint32_t wildlifeCamera=id("GalaxyWildlifeObserver");
constexpr uint32_t freeCamera=id("GalaxySurfaceFreeCamera");
constexpr uint32_t overviewCamera=id("GalaxyPlanetOverview");
struct SurfaceFlight {
    Math::Vector3 eye,up,forward;
    float pitch=0.f,speed=25.f,radius=500.f,nearPlane=.25f;
    uint32_t previous=0;
};
extern std::optional<SurfaceFlight> surfaceFlight;
struct PlanetOverview {
    Math::Vector3 radial,screenUp;
    float radius,distance,nearPlane;
    uint32_t previous;
};
extern std::optional<PlanetOverview> planetOverview;
extern float orbitYaw,orbitPitch,orbitZoom;
extern std::optional<uint32_t> wildlifeSubject;
enum class FocusKind { Animal, Citizen, Tribe, City, Nest };
extern FocusKind focusKind;
extern std::optional<uint32_t> pickedPlanet,clickedPlanet;
extern std::vector<WorldChoice> worlds;
extern float elapsed;
extern UniverseAction pointerHeld,pointerAction;
extern std::optional<galaxy_surface::Subject> pickedSubject,clickedSubject;
extern std::optional<NativeSubject> pickedNative,clickedNative;
extern std::optional<uint32_t> observedPlanet;
extern std::optional<unsigned> observedBranch;
extern std::optional<NativeSubject> observedResident;

}
