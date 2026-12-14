#pragma once

#include <iosfwd>
#include <vector>

namespace season {

enum class PartKind { Eye, Mouth, Nose, Crest, Reservoir, BridgeRoot, Horn, Feeler, SlitEye, ClusterEye, Beak, Fangs, Count };
struct FacePart {
    PartKind kind=PartKind::Eye;
    float lon=0,lat=0,scale=1,angle=0,width=1;
    int dye=-1;
    bool operator==(const FacePart& other)const{
        return kind==other.kind && lon==other.lon && lat==other.lat && scale==other.scale && angle==other.angle && width==other.width && dye==other.dye;
    }
};
constexpr int maxFaceParts=64;
struct Appearance {
    int palette=0;
    int face=0;
    bool legacyFace=false;
    std::vector<FacePart> parts;
};

enum class Chapter { Landing, Split, Drought, Preparation, Flood, Recovery, Epilogue, Convoy, Settlement };
enum class Region { Delta, Terrace, Ridge, Basin };
enum class Organ { None, Roots, Membrane };
enum class Voyage { None, Ready, Flight, Recovery, Arrived, Rescued, FreePlay };
enum class Course { None, Shadow, Sunlit };
enum class Star { None, Cold, Warm };
inline constexpr float shadowReserve=2.f;
struct VoyageForecast { bool safe; float reserveUsed; float seconds; };
enum class Need {
    None, DeltaSupply, TerraceSupply, SharedSupply, DryPassage, PreparationShelter, FirstRefuge, RecoveryLink,
    ConvoyFord, ConvoyHighCache, ConvoyDeliver, ConvoyRidgePassage, ConvoyReturn
};
enum class Action {
    Thaw, DeltaPriority, SplitFlow, TerracePriority,
    RootsTrail, RootsSpillway, Membrane, Store, Release, Advance,
    ReturnToDelta, SettleRefuge, Resolve, MoveToRefuge, ChooseFord, ChooseRidge, FoundColony, PlantOrchard, BuildHome,
    PrepareVoyage, RescueCaptain, ContinuePlanet
};

struct View {
    Chapter chapter;
    Organ organ;
    int routing; // 0 Delta, 1 split, 2 Terrace
    float melt, delta, terrace, basin, storage, trail, phaseProgress;
    int deltaResidents, terraceResidents;
    bool flooded, organTrail, relocated;
    bool moving, previewWet, revised;
    int remaining, refugeResidents;
    float incoming, previewDelta, previewTerrace, previewBasin, previewStorage, sea;
    bool deltaWorking, terraceWorking, canRetreat;
    int recoveryPlan; // 0 undecided, 1 return to Delta, 2 settle on higher ground
    int valve; // -1 release, 0 natural flow, 1 store
    Need need;
    Region needBank;
    float needAmount;
    bool needMet;
    int convoyRoute; // 0 none, 1 ford, 2 ridge
    int convoyLeg; // 0–4 between Recovery and Epilogue, 5 after completion
    int harvests,provisions,orchards,homes,colonists;
    float convoyProgress; // fraction of current leg, not whole journey
    bool evolution;
    Voyage voyage;
    Course course;
    Star star;
    float voyageProgress;
    bool crewSheltered;
};

class Game {
public:
    static Game newEvolution();
    void inheritParts(const Appearance&);
    Chapter chapter() const;
    Organ organ() const;
    bool can(Action action) const;
    bool act(Action action);
    void update(float dt);
    View view() const;
    View afterCurrent() const;
    VoyageForecast forecast(Course) const;
    bool launch(Course);
    bool selectStar(Star);
    bool save(std::ostream&) const;
    bool load(std::istream&);

private:
    struct Pulse {
        float delta=0, terrace=0, basin=0, storage=0, sea=0;
    };
    struct Request {
        Need need=Need::None;
        Region bank=Region::Delta;
        float amount=0;
    };

    Chapter chapter_=Chapter::Landing;
    Organ organ_=Organ::None;
    bool reservoir_=false,bridgeRoot_=false;
    int routing_=0;
    int pulse_=0;
    int deltaResidents_=8, terraceResidents_=0, refugeResidents_=0;
    int deltaSupply_=0, terraceSupply_=0;
    bool organTrail_=false, moving_=false, flooded_=false, relocated_=false;
    bool revised_=false;
    int recoveryPlan_=0;
    int convoyRoute_=0;
    int harvests_=0,provisions_=4,orchards_=0,homes_=0,colonists_=0;
    int valve_=0; // -1 release, 0 normal, +1 store
    float progress_=0, duration_=1, incoming_=0;
    Pulse visible_{}, from_{}, result_{};
    float trail_=0;
    float accumulation_=0;
    bool evolution_=false;
    Voyage voyage_=Voyage::None;
    Course course_=Course::None;
    Star star_=Star::None;
    float flightTime_=0.f;
    bool crewSheltered_=false;

    float nextIncoming() const;
    Pulse predict(float incoming) const;
    Request request() const;
    bool meets(Request request,const Pulse&) const;
    bool start();
    void finish();
};

} // namespace season
