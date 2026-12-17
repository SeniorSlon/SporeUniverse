#pragma once

#include "scene.h"
#include "season.h"
#include <array>

namespace planet_flight { class Flight; }

namespace season_view {
using Point = std::array<float,3>;

enum class HitKind { None, Action, Region, IntroNext, IntroSkip, ResetView, FollowResident, Blocked, EditFace, CourseMap, Surface, Shadow, Sunlit, Impulse, Cold, Warm, SelectStar };
using Kind = HitKind;
enum class EditorAction { None, Palette0, Palette1, Palette2, Eye, Mouth, Nose, Crest, Reservoir, BridgeRoot, Left, Right, Narrow, Wide, Mirror, Remove, Undo, Begin, Horn, Feeler, Symmetry, Play, SlitEye, ClusterEye, Beak, Fangs, EyesTab, MouthsTab, ExtrasTab, PaintTab, Dye0, Dye1, Dye2, Dye3, Dye4, AutoDye, Panel };
struct Hit {
    Kind kind = Kind::None;
    season::Action action = season::Action::Advance;
    season::Region region = season::Region::Delta;
};

const wchar_t* regionName(season::Region);
Point regionPoint(const living::World&,season::Region);
Point surfacePoint(const living::World&,float lon,float lat,float height=0.f);
Point runnerPoint(const living::World&);
bool hitRegion(const living::World&,const Orbit&,ScreenPoint,season::Voyage,season::Region&);
struct CourseMap {
    bool open=false;
    season::Course course=season::Course::Shadow;
    season::Star star=season::Star::None;
    bool saveFailed=false;
    float rotation=0.f;
};
Hit hitHud(const season::Game&,const Orbit&,season::Region,int introStep,ScreenPoint,const CourseMap& = {});
bool introBounds(const Orbit&,int introStep,bool skip,ScreenPoint&);
bool regionBounds(const Orbit&,season::Region,ScreenPoint&);
bool actionBounds(const season::Game&,const Orbit&,season::Region,int introStep,season::Action,ScreenPoint&);
bool voyageBounds(const season::Game&,const Orbit&,int introStep,const CourseMap&,Hit,ScreenPoint&);
bool drawHud(IDirect3DDevice9*,const living::World&,const season::Game&,const Orbit&,season::Region,int introStep,bool show,
             ScreenPoint pointer={-1.f,-1.f},bool pointerDown=false,const CourseMap& = {},bool directFlight=false);
enum class FlightControl { None, Pulse, Roots, Membrane, Rescue, Continue, Edit, Cold, Warm };
FlightControl flightHit(const Orbit&,const planet_flight::Flight&,ScreenPoint);
bool flightBounds(const Orbit&,const planet_flight::Flight&,FlightControl,ScreenPoint&);
bool drawFlightHud(IDirect3DDevice9*,const Orbit&,const planet_flight::Flight&,ScreenPoint pointer,bool pointerDown,bool saveFailed);
enum class SolarShot { None, Contact, Fall, Awaken, Travel, Chart, Core, CorePortrait, Organs, StarRoutes, Refine,
                       UniverseTransition };
bool drawSolarHud(IDirect3DDevice9*,const Orbit&,const wchar_t* goal,const wchar_t* hint,const wchar_t* controls,
                  bool radio=false,int progress=-1,bool cover=false,SolarShot shot=SolarShot::None);
int solarOrganHit(const Orbit&,ScreenPoint);
int solarStarRouteHit(const Orbit&,ScreenPoint);
bool solarRefineHit(const Orbit&,ScreenPoint);
EditorAction editorHit(const Orbit&,ScreenPoint,int tab);
int handleHit(const Orbit&,ScreenPoint marker,ScreenPoint pointer);
bool editorBounds(const Orbit&,EditorAction,ScreenPoint&,int tab);
bool drawEditorHud(IDirect3DDevice9*,const Orbit&,const season::Appearance&,int adding,int selected,bool canUndo,bool symmetry,bool playing,int tab,ScreenPoint marker,ScreenPoint pointer,bool pointerDown,bool evolution);
inline constexpr size_t planetInventoryPageSize=6, planetLookupPageSize=6;
enum class UniverseAction { None, Toggle, Previous, Next, EditSpecies, Seed, Settlement, SowCell, Play, Observe, Scale,
    NewGalaxy, Terraform, Cool, Warm, ThinAir, ThickenAir, Drain, AddWater, StaffOfLife, FreeCamera, SaveCampaign,
    History, LeaveStage, Panel, ObserveOcean, PlanetBuster, ConfirmBuster, Summary, NewPlanet, NamePlanet, TerrainPrevious, TerrainNext, RaiseTerrain, LowerTerrain,
    SmoothTerrain, BrushSmaller, BrushLarger, BrushWeaker, BrushStronger, OrbitCloser, OrbitFarther,
    UndoBrush, CommitPlanet, PlanetInventory, InventoryEcology, InventorySpecies, InventoryJournal, InventoryCancelPreview,
    InventoryRowFirst, InventoryRowLast=InventoryRowFirst+5, InventoryFindFirst, InventoryFindLast=InventoryFindFirst+5,
    InventoryIntroduce, InventoryCreateSpecies, EditObserved, InventoryColonies, PlanetLookup,
    PlanetLookupSearch, PlanetLookupBookmarks, PlanetLookupPin,
    PlanetLookupOpenFirst, PlanetLookupOpenLast=PlanetLookupOpenFirst+planetLookupPageSize-1,
    PlanetLookupUnpinFirst, PlanetLookupUnpinLast=PlanetLookupUnpinFirst+planetLookupPageSize-1, Count };
enum class UniverseOverlay { None, Menu, ConfirmBuster, Summary, PlanetEditor, PlanetInventory, PlanetLookup };
enum class InventoryTab { Ecology, Species, Journal, Colonies, Introduce, Library };
struct UniverseView {
    std::wstring title, location, system, climate, species, wildlifeCensus, outcome, milestone, scale, observe, section, freeCamera, details;
    std::wstring sceneEvent,deathReport,cargo,actionStatus;
    std::array<std::wstring,2> communityStocks;
    unsigned cargoStep=0;
    std::array<std::wstring,3> terrain;
    std::array<std::wstring,4> planetEditor;
    struct InventoryArtwork {
        uint32_t instance=0,group=0,modelGroup=0;
        bool operator==(const InventoryArtwork& other) const {
            return instance==other.instance && group==other.group && modelGroup==other.modelGroup;
        }
    };
    struct InventoryRow {
        std::wstring name, status;
        const wchar_t* action=nullptr;
        const wchar_t* find=nullptr;
        InventoryArtwork artwork;
    };
    std::array<InventoryRow,planetInventoryPageSize> inventory;
    struct PlanetLookupRow {
        std::wstring name,system;
        bool bookmarked=false;
    };
    std::array<PlanetLookupRow,planetLookupPageSize> planetLookupRows;
    std::wstring planetQuery,planetLookupStatus,planetLookupPage,planetLookupTarget;
    bool planetLookupBookmarks=false,planetLookupTravel=false,selectedPlanetBookmarked=false;
    InventoryTab inventoryTab=InventoryTab::Species;
    UniverseAction brush=UniverseAction::None;
    bool namingPlanet=false;
    std::array<bool,size_t(UniverseAction::Count)> enabled{};
    bool open=false, playing=false, universe=false, terraforming=false, microscope=false, staffPending=false;
    int staffProgress=0;
    UniverseOverlay overlay=UniverseOverlay::None;
};
bool drawUniverse(IDirect3DDevice9*,const Orbit&,const UniverseView&);
UniverseAction universeHit(const Orbit&,ScreenPoint,const UniverseView&);
bool hasNativeSkin();
void release();
}
