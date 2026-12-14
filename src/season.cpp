#include "season.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <istream>
#include <limits>
#include <ostream>
#include <string>

namespace season {
namespace {

constexpr int startingPopulation=8;
constexpr int terraceParty=4;
constexpr float membraneCapacity=3.f;
constexpr float deltaSafety=3.f;
constexpr float step=1.f;
constexpr float resolveAfter=8.f;

bool deltaWet(float flow) { return flow>deltaSafety+.001f; }
bool deltaWorks(float flow) { return flow>=2.f && !deltaWet(flow); }
bool terraceWorks(float flow) { return flow>=1.f; }
float mix(float a,float b,float progress) { return a+(b-a)*progress; }

int windows(Chapter chapter,bool evolution=false) {
    if(evolution){
        if(chapter==Chapter::Drought || chapter==Chapter::Flood)return 2;
        if(chapter==Chapter::Preparation)return 3;
    }
    switch(chapter) {
    case Chapter::Landing: return 1;
    case Chapter::Split: return 2;
    case Chapter::Drought: return 4;
    case Chapter::Preparation: return 6;
    case Chapter::Flood: return 3;
    case Chapter::Recovery: return 2;
    case Chapter::Epilogue: return 0;
    case Chapter::Settlement: return 4;
    case Chapter::Convoy: return 5;
    }
    return 0;
}

float windowTime(Chapter chapter,int leg) {
    constexpr std::array<float,5> journey{54.f,55.f,54.f,55.f,55.f};
    switch(chapter) {
    case Chapter::Landing: return 12.f;
    case Chapter::Split: return 30.f;
    case Chapter::Drought: return 32.f;
    case Chapter::Preparation: return 34.f;
    case Chapter::Flood: return 40.f;
    case Chapter::Recovery: return 36.f;
    case Chapter::Epilogue: return 12.f;
    case Chapter::Settlement: return 26.f;
    case Chapter::Convoy: return journey[leg];
    }
    return 1.f;
}

bool shapeAction(Action action) {
    return action==Action::RootsTrail || action==Action::RootsSpillway || action==Action::Membrane;
}

} // namespace

Game Game::newEvolution(){
    Game game;
    game.evolution_=true;
    return game;
}

void Game::inheritParts(const Appearance& body){
    if(evolution_)return;
    reservoir_=bridgeRoot_=false;
    for(const auto& part:body.parts){
        reservoir_|=part.kind==PartKind::Reservoir;
        bridgeRoot_|=part.kind==PartKind::BridgeRoot;
    }
}
Chapter Game::chapter() const { return chapter_; }
Organ Game::organ() const { return organ_; }

float Game::nextIncoming() const {
    constexpr std::array<float,4> drought{4.f,2.f,3.f,2.f};
    constexpr std::array<float,6> preparation{4.f,5.f,2.f,3.f,4.f,6.f};
    constexpr std::array<float,3> flood{7.f,8.f,6.f};
    constexpr std::array<float,5> ford{3.f,4.f,3.f,4.f,5.f};
    constexpr std::array<float,5> ridge{3.f,3.f,4.f,4.f,3.f};
    if(chapter_==Chapter::Split && deltaSupply_ && terraceSupply_) return 3.f;
    if(chapter_==Chapter::Drought) return drought[pulse_];
    if(chapter_==Chapter::Preparation) return preparation[pulse_];
    if(chapter_==Chapter::Flood) return flood[pulse_];
    constexpr float seasons[]={5.f,2.f,4.f,8.f};
    if(chapter_==Chapter::Settlement)return seasons[pulse_];
    if(chapter_==Chapter::Convoy) return (convoyRoute_==2?ridge:ford)[pulse_];
    return 4.f;
}

Game::Pulse Game::predict(float incoming) const {
    const Pulse& last=moving_?result_:visible_;
    Pulse water{};
    water.storage=last.storage;
    float available=incoming;
    if((reservoir_ || organ_==Organ::Membrane) && valve_==-1) {
        const float released=std::min(water.storage,2.f);
        water.storage-=released;
        available+=released;
    }
    const auto pour=[&](float capacity,float& amount) {
        const float sent=std::min(capacity,available);
        amount+=sent;
        available-=sent;
    };
    // Keep one surplus unit in a planned refill window if both banks can still
    // meet their minimum. Storm storage below takes only actual overflow.
    if((reservoir_ || organ_==Organ::Membrane) && valve_==1 && available>3.f && available<=5.f) {
        pour(std::min(1.f,membraneCapacity-water.storage),water.storage);
    }
    if(chapter_==Chapter::Landing) {
        pour(deltaSafety,water.delta);
    } else if(routing_==0) {
        pour(deltaSafety,water.delta);
        pour(2.f,water.terrace);
    } else if(routing_==1) {
        pour(2.f,water.delta);
        pour(2.f,water.terrace);
    } else {
        pour(2.f,water.terrace);
        pour(deltaSafety,water.delta);
    }
    if(organ_==Organ::Roots && !organTrail_) pour(3.f,water.basin);
    pour(1.f,water.sea);
    if((reservoir_ || organ_==Organ::Membrane) && valve_==1)
        pour(membraneCapacity-water.storage,water.storage);
    // The old low channel still leads to the Delta after the bypass is full.
    // Always account for the water, including in the unprotected flood path.
    pour(available,water.delta);
    return water;
}

Game::Request Game::request() const {
    constexpr Request drought[]{
        {Need::DeltaSupply,Region::Delta,3.f},
        {Need::TerraceSupply,Region::Terrace,2.f},
        {Need::SharedSupply,Region::Terrace,1.f},
        {Need::DeltaSupply,Region::Delta,2.f},
    };
    constexpr Request preparation[]{
        {Need::SharedSupply,Region::Terrace,2.f},
        {Need::PreparationShelter,Region::Delta,3.f},
        {Need::TerraceSupply,Region::Terrace,2.f},
        {Need::DeltaSupply,Region::Delta,3.f},
        {Need::SharedSupply,Region::Terrace,1.f},
        {Need::DryPassage,Region::Delta,3.f},
    };
    constexpr Request ford[]{
        {Need::ConvoyFord,Region::Delta,2.f},
        {Need::ConvoyDeliver,Region::Delta,3.f},
        {Need::ConvoyFord,Region::Delta,1.f},
        {Need::ConvoyRidgePassage,Region::Terrace,2.f},
        {Need::ConvoyDeliver,Region::Delta,3.f},
    };
    constexpr Request ridge[]{
        {Need::ConvoyHighCache,Region::Terrace,2.f},
        {Need::SharedSupply,Region::Terrace,1.f},
        {Need::ConvoyDeliver,Region::Delta,3.f},
        {Need::ConvoyRidgePassage,Region::Terrace,2.f},
        {Need::ConvoyReturn,Region::Delta,2.f},
    };
    switch(chapter_) {
    case Chapter::Landing: return {Need::DeltaSupply,Region::Delta,2.f};
    case Chapter::Split: return {Need::SharedSupply,Region::Terrace,1.f};
    case Chapter::Drought: return drought[pulse_];
    case Chapter::Preparation: return preparation[pulse_];
    case Chapter::Flood: return {Need::FirstRefuge,Region::Delta,3.f};
    case Chapter::Recovery: return {Need::RecoveryLink,Region::Delta,2.f};
    case Chapter::Settlement:
    case Chapter::Epilogue: return {};
    case Chapter::Convoy:
        if(convoyRoute_==0) return {};
        if(convoyRoute_==1) return ford[pulse_];
        // The high-side cache is already moored when the body has a root trail.
        if(organTrail_ && pulse_==0) return {Need::ConvoyHighCache,Region::Terrace,1.f};
        return ridge[pulse_];
    }
    return {};
}

bool Game::meets(Request request,const Pulse& water) const {
    switch(request.need) {
    case Need::None: return true;
    case Need::DeltaSupply: return water.delta>=request.amount && !deltaWet(water.delta);
    case Need::TerraceSupply: return water.terrace>=request.amount;
    case Need::SharedSupply: return deltaWorks(water.delta) && water.terrace>=request.amount;
    case Need::DryPassage: return deltaWorks(water.delta) && water.terrace>=2.f;
    case Need::PreparationShelter: return water.delta==request.amount && terraceWorks(water.terrace);
    case Need::FirstRefuge: return !deltaWet(water.delta) || deltaResidents_==0;
    case Need::RecoveryLink:
        return deltaWorks(water.delta) && terraceWorks(water.terrace) &&
               (refugeResidents_==0 || recoveryPlan_!=0);
    case Need::ConvoyFord: return water.delta>=1.f && water.delta<=request.amount && terraceWorks(water.terrace);
    case Need::ConvoyHighCache: return water.delta>=1.f && !deltaWet(water.delta) && water.terrace>=request.amount;
    case Need::ConvoyDeliver: return water.delta==3.f && terraceWorks(water.terrace);
    case Need::ConvoyRidgePassage: return deltaWorks(water.delta) && water.terrace>=2.f;
    case Need::ConvoyReturn: return deltaWorks(water.delta) && terraceWorks(water.terrace);
    }
    return false;
}

bool Game::can(Action action) const {
    if(action==Action::PrepareVoyage){
        if(voyage_==Voyage::Recovery)return !moving_;
        if(voyage_!=Voyage::Ready)return false;
        return organ_==Organ::Membrane?visible_.storage<shadowReserve && visible_.delta>0.f:!crewSheltered_;
    }
    if(action==Action::RescueCaptain)return voyage_==Voyage::Arrived;
    if(action==Action::ContinuePlanet)return voyage_==Voyage::Rescued;
    if(action==Action::FoundColony)return chapter_==Chapter::Epilogue && !evolution_;
    if(chapter_==Chapter::Epilogue)return false;
    if(action==Action::PlantOrchard)return chapter_==Chapter::Settlement && !moving_ && provisions_>=2 && orchards_<6;
    if(action==Action::BuildHome)return chapter_==Chapter::Settlement && !moving_ && provisions_>=3 && homes_<6;
    if(action==Action::Resolve) return moving_ && progress_+accumulation_>=resolveAfter;
    if(action==Action::Thaw) return chapter_==Chapter::Landing && !moving_;
    if(chapter_==Chapter::Landing) return false;
    if(action==Action::Advance) {
        if(moving_ || (chapter_==Chapter::Drought && organ_==Organ::None)) return false;
        if(chapter_==Chapter::Convoy && convoyRoute_==0)return false;
        if(chapter_==Chapter::Drought || chapter_==Chapter::Preparation ||
           chapter_==Chapter::Recovery || chapter_==Chapter::Convoy)
            return meets(request(),predict(nextIncoming()));
        return true;
    }
    if(action==Action::MoveToRefuge)
        return (chapter_==Chapter::Preparation || chapter_==Chapter::Flood || (bridgeRoot_ && chapter_==Chapter::Drought)) && !moving_ &&
               deltaResidents_>0 && (bridgeRoot_ || organTrail_ || trail_>=.84f);
    if(action==Action::ChooseFord || action==Action::ChooseRidge){
        const bool fitsOrgan=action==Action::ChooseFord?organ_==Organ::Membrane:organTrail_;
        return chapter_==Chapter::Convoy && !moving_ && pulse_==0 && (!evolution_ || fitsOrgan);
    }
    if(action==Action::DeltaPriority || action==Action::SplitFlow || action==Action::TerracePriority) return true;
    if(action==Action::Store || action==Action::Release) return reservoir_ || organ_==Organ::Membrane;
    if(action==Action::ReturnToDelta || action==Action::SettleRefuge)
        return chapter_==Chapter::Recovery && !moving_ && refugeResidents_>0 &&
               (action==Action::ReturnToDelta || bridgeRoot_ || organTrail_ || trail_>=.84f);
    if(!shapeAction(action) || moving_) return false;
    if(evolution_ && (action==Action::RootsSpillway || chapter_!=Chapter::Drought))return false;
    if(chapter_==Chapter::Drought) return organ_==Organ::None;
    if(chapter_!=Chapter::Preparation || revised_) return false;
    if(action==Action::Membrane) return organ_!=Organ::Membrane;
    if(organ_==Organ::Membrane) return visible_.storage==0.f;
    return organ_!=Organ::Roots || organTrail_!=(action==Action::RootsTrail);
}

bool Game::act(Action action) {
    if(!can(action)) return false;
    if(action==Action::PrepareVoyage){
        if(voyage_==Voyage::Recovery)return start();
        if(organ_==Organ::Membrane){
            const float stored=std::min(shadowReserve-visible_.storage,visible_.delta);
            visible_.storage+=stored;
            visible_.delta-=stored;
        }else{
            terraceResidents_+=deltaResidents_+refugeResidents_;
            deltaResidents_=refugeResidents_=0;
            crewSheltered_=true;
        }
        return true;
    }
    if(action==Action::RescueCaptain){voyage_=Voyage::Rescued;return true;}
    if(action==Action::ContinuePlanet){voyage_=Voyage::FreePlay;chapter_=Chapter::Settlement;return true;}
    if(action==Action::FoundColony){chapter_=Chapter::Settlement;return true;}
    if(action==Action::PlantOrchard){provisions_-=2;++orchards_;return true;}
    if(action==Action::BuildHome){provisions_-=3;++homes_;return true;}
    if(action==Action::ChooseFord || action==Action::ChooseRidge) {
        convoyRoute_=action==Action::ChooseFord?1:2;
        return true;
    }
    if(action==Action::Resolve) {
        update(duration_-progress_);
        return true;
    }
    if(action==Action::MoveToRefuge) {
        refugeResidents_+=deltaResidents_;
        deltaResidents_=0;
        return true;
    }
    if(action==Action::Thaw || action==Action::Advance) return start();
    if(shapeAction(action)) {
        if(chapter_==Chapter::Preparation) revised_=true;
        organ_=action==Action::Membrane?Organ::Membrane:Organ::Roots;
        organTrail_=action==Action::RootsTrail;
        valve_=0;
    } else if(action==Action::Store || action==Action::Release) {
        const int choice=action==Action::Store?1:-1;
        valve_=valve_==choice?0:choice;
    } else if(action==Action::ReturnToDelta || action==Action::SettleRefuge) {
        const int choice=action==Action::ReturnToDelta?1:2;
        if(recoveryPlan_!=choice) {
            recoveryPlan_=choice;
            deltaSupply_=terraceSupply_=0;
        }
    } else {
        routing_=static_cast<int>(action)-static_cast<int>(Action::DeltaPriority);
    }
    return true;
}

bool Game::start() {
    from_=visible_;
    incoming_=nextIncoming();
    result_=predict(incoming_);
    valve_=0;
    progress_=accumulation_=0.f;
    duration_=windowTime(chapter_,pulse_);
    moving_=true;
    return true;
}

void Game::finish() {
    moving_=false;
    visible_=result_;
    progress_=duration_;
    accumulation_=0.f;
    if(chapter_==Chapter::Epilogue){
        if(voyage_==Voyage::Recovery){
            flooded_=deltaWet(visible_.delta);
            voyage_=Voyage::Arrived;
        }
        return;
    }

    flooded_=deltaWet(visible_.delta);
    deltaSupply_=deltaWorks(visible_.delta)?std::min(2,deltaSupply_+1):0;
    terraceSupply_=terraceWorks(visible_.terrace)?std::min(2,terraceSupply_+1):0;

    Chapter next=chapter_;
    switch(chapter_) {
    case Chapter::Landing:
        next=Chapter::Split;
        trail_=.18f;
        break;
    case Chapter::Split:
        trail_=std::min(.66f,.18f+.24f*std::min(deltaSupply_,terraceSupply_));
        if(deltaSupply_>=2 && terraceSupply_>=2) {
            deltaResidents_-=terraceParty;
            terraceResidents_=terraceParty;
            next=Chapter::Drought;
        }
        break;
    case Chapter::Drought:
        if(terraceWorks(visible_.terrace)) trail_=std::min(.92f,trail_+.045f);
        if(++pulse_==windows(chapter_,evolution_)) next=Chapter::Preparation;
        break;
    case Chapter::Preparation:
        if(terraceWorks(visible_.terrace)) trail_=std::min(.92f,trail_+.045f);
        if(++pulse_==windows(chapter_,evolution_)) next=Chapter::Flood;
        break;
    case Chapter::Flood:
        if(flooded_ && deltaResidents_>0) {
            refugeResidents_=deltaResidents_;
            deltaResidents_=0;
        }
        if(++pulse_==windows(chapter_,evolution_)) next=Chapter::Recovery;
        break;
    case Chapter::Recovery:
        if(deltaSupply_>=1 && terraceSupply_>=1) trail_=std::max(trail_,.96f);
        if(deltaSupply_>=2 && terraceSupply_>=2) {
            if(recoveryPlan_==1) {
                deltaResidents_+=refugeResidents_;
                refugeResidents_=0;
            }
            relocated_=recoveryPlan_==2 && refugeResidents_>0;
            next=Chapter::Convoy;
        }
        break;
    case Chapter::Settlement:{
        const int terraces=terraceWorks(visible_.terrace)?2+orchards_:0;
        const int delta=deltaWorks(visible_.delta)?3:0;
        const int balance=provisions_+terraces+delta-2-(colonists_+3)/4;
        provisions_=std::clamp(balance,0,36);
        if(balance<0 && colonists_>0)--colonists_;
        else if(provisions_>=4 && colonists_<homes_*2){
            provisions_-=2;++colonists_;
        }
        harvests_=std::min(harvests_+1,999999);
        pulse_=(pulse_+1)%4;
        break;
    }
    case Chapter::Convoy:
        if(++pulse_==windows(chapter_)) {
            trail_=1.f;
            next=Chapter::Epilogue;
            if(evolution_)voyage_=Voyage::Ready;
        }
        break;
    case Chapter::Epilogue:
        break;
    }
    if(next!=chapter_) {
        chapter_=next;
        pulse_=0;
        if(next!=Chapter::Epilogue) deltaSupply_=terraceSupply_=0;
    }
}

void Game::update(float dt) {
    if(!std::isfinite(dt) || dt<=0.f) return;
    if(voyage_==Voyage::Flight){
        const auto outlook=forecast(course_);
        flightTime_=std::min(outlook.seconds,flightTime_+dt);
        if(flightTime_>=outlook.seconds){
            visible_.storage-=outlook.reserveUsed;
            if(outlook.reserveUsed>0.f)visible_.delta=std::min(deltaSafety,visible_.delta+outlook.reserveUsed);
            if(!outlook.safe){
                refugeResidents_+=deltaResidents_;
                deltaResidents_=0;
            }
            voyage_=outlook.safe?Voyage::Arrived:Voyage::Recovery;
        }
    }
    if(!moving_)return;
    const float elapsed=std::min(duration_-progress_,accumulation_+dt);
    const float wholeSteps=std::floor(elapsed/step);
    progress_+=wholeSteps*step;
    accumulation_=elapsed-wholeSteps*step;
    if(progress_>=duration_) finish();
}

VoyageForecast Game::forecast(Course course) const {
    if(course==Course::Sunlit)return {true,0.f,80.f};
    if(course!=Course::Shadow)return {false,0.f,0.f};
    const bool water=organ_==Organ::Membrane && visible_.storage>=shadowReserve;
    return {water || crewSheltered_,water?shadowReserve:0.f,48.f};
}

bool Game::launch(Course course){
    if(voyage_!=Voyage::Ready || (course!=Course::Shadow && course!=Course::Sunlit))return false;
    course_=course;
    voyage_=Voyage::Flight;
    flightTime_=0.f;
    return true;
}

bool Game::selectStar(Star star){
    if(voyage_!=Voyage::FreePlay || star_==star || (star!=Star::Cold && star!=Star::Warm))return false;
    star_=star;
    return true;
}

View Game::view() const {
    const float p=moving_?std::clamp((progress_+accumulation_)/duration_,0.f,1.f):1.f;
    const Pulse before=moving_?from_:visible_;
    const Pulse after=moving_?result_:visible_;
    const float next=moving_?incoming_:nextIncoming();
    const Pulse preview=moving_?result_:predict(next);
    const Request local=request();
    int remaining=windows(chapter_,evolution_)-pulse_;
    if(chapter_==Chapter::Split || chapter_==Chapter::Recovery)
        remaining=windows(chapter_)-std::min(deltaSupply_,terraceSupply_);
    const bool usefulPulse=moving_ && terraceWorks(result_.terrace);
    float destination=trail_;
    if(usefulPulse && (chapter_==Chapter::Drought || chapter_==Chapter::Preparation))
        destination=std::min(.92f,trail_+.045f);
    if(usefulPulse && chapter_==Chapter::Split && deltaWorks(result_.delta))
        destination=std::min(.66f,trail_+.24f);
    if(usefulPulse && chapter_==Chapter::Recovery && deltaWorks(result_.delta))
        destination=std::min(1.f,.96f+.04f*float(std::min(deltaSupply_,terraceSupply_)));
    const float trailProgress=mix(trail_,destination,p);
    return {
        chapter_,organ_,routing_,
        chapter_==Chapter::Landing?(moving_?p:0.f):1.f,
        mix(before.delta,after.delta,p),mix(before.terrace,after.terrace,p),
        mix(before.basin,after.basin,p),mix(before.storage,after.storage,p),trailProgress,p,
        deltaResidents_,terraceResidents_,
        flooded_,organTrail_,relocated_,
        moving_,deltaWet(preview.delta),revised_,remaining,refugeResidents_,
        next,preview.delta,preview.terrace,preview.basin,preview.storage,
        mix(before.sea,after.sea,p),deltaSupply_>=2,terraceSupply_>=2,bridgeRoot_ || organTrail_ || trail_>=.84f,
        recoveryPlan_,valve_,local.need,local.bank,local.amount,
        (chapter_!=Chapter::Convoy || convoyRoute_!=0) && meets(local,preview),
        convoyRoute_,(chapter_==Chapter::Epilogue || chapter_==Chapter::Settlement) && convoyRoute_!=0?5:chapter_==Chapter::Convoy?pulse_:0,
        harvests_,provisions_,orchards_,homes_,colonists_,
        (chapter_==Chapter::Epilogue || chapter_==Chapter::Settlement) && convoyRoute_!=0?1.f:chapter_==Chapter::Convoy && moving_?p:0.f,
        evolution_,voyage_,course_,star_,course_==Course::None?0.f:flightTime_/forecast(course_).seconds,crewSheltered_
    };
}

View Game::afterCurrent() const {
    if(!moving_)return view();
    Game projected=*this;
    projected.finish();
    return projected.view();
}

bool Game::save(std::ostream& out) const {
    const auto flags=out.flags();
    const auto precision=out.precision(std::numeric_limits<float>::max_digits10);
    out << std::defaultfloat << std::noboolalpha << "LivingFirstSeason "<<(evolution_?5:(reservoir_ || bridgeRoot_)?4:chapter_==Chapter::Settlement?3:2)<<'\n';
    out << static_cast<int>(chapter_) << ' ' << static_cast<int>(organ_) << ' ' << routing_ << ' ' << pulse_ << '\n';
    out << deltaResidents_ << ' ' << terraceResidents_ << ' ' << refugeResidents_ << ' '
        << deltaSupply_ << ' ' << terraceSupply_ << '\n';
    out << organTrail_ << ' ' << moving_ << ' ' << flooded_ << ' ' << relocated_ << ' '
        << revised_ << ' ' << recoveryPlan_ << ' ' << valve_ << ' ' << convoyRoute_ << '\n';
    if(reservoir_ || bridgeRoot_)out<<reservoir_<<' '<<bridgeRoot_<<'\n';
    out << progress_ << ' ' << duration_ << ' ' << incoming_ << ' ' << trail_ << ' ' << accumulation_ << '\n';
    const auto write=[&out](const Pulse& p) {
        out << p.delta << ' ' << p.terrace << ' ' << p.basin << ' ' << p.storage << ' ' << p.sea << '\n';
    };
    write(visible_);
    write(from_);
    write(result_);
    if(chapter_==Chapter::Settlement)
        out<<harvests_<<' '<<provisions_<<' '<<orchards_<<' '<<homes_<<' '<<colonists_<<'\n';
    if(evolution_)out<<int(voyage_)<<' '<<int(course_)<<' '<<int(star_)<<' '<<flightTime_<<' '<<crewSheltered_<<'\n';
    out << "EndFirstSeason\n";
    out.flags(flags);
    out.precision(precision);
    return static_cast<bool>(out);
}

bool Game::load(std::istream& in) {
    std::string tag;
    int version=0;
    int chapterValue=0, organValue=0;
    Game saved;
    const auto inRange=[](auto n,auto min,auto max) { return n>=min && n<=max; };
    if(!(in>>tag>>version) || tag!="LivingFirstSeason" || (version<1 || version>5) ||
       !(in>>chapterValue>>organValue>>saved.routing_>>saved.pulse_) ||
       !inRange(chapterValue,0,static_cast<int>(version==1?Chapter::Epilogue:version==2?Chapter::Convoy:Chapter::Settlement)) ||
       !inRange(organValue,0,static_cast<int>(Organ::Membrane)) ||
       !inRange(saved.routing_,0,2)) return false;
    saved.chapter_=static_cast<Chapter>(chapterValue);
    saved.organ_=static_cast<Organ>(organValue);
    saved.evolution_=version==5;
    if(!inRange(saved.pulse_,0,std::max(0,windows(saved.chapter_,saved.evolution_)-1))) return false;
    if(!(in>>saved.deltaResidents_>>saved.terraceResidents_>>saved.refugeResidents_
          >>saved.deltaSupply_>>saved.terraceSupply_) ||
        !inRange(saved.deltaResidents_,0,startingPopulation) ||
        !inRange(saved.terraceResidents_,0,startingPopulation) ||
        !inRange(saved.refugeResidents_,0,startingPopulation) ||
        saved.deltaResidents_+saved.terraceResidents_+saved.refugeResidents_!=startingPopulation ||
        !inRange(saved.deltaSupply_,0,2) || !inRange(saved.terraceSupply_,0,2)) return false;
    if(!(in>>saved.organTrail_>>saved.moving_>>saved.flooded_>>saved.relocated_
          >>saved.revised_>>saved.recoveryPlan_>>saved.valve_) ||
       !inRange(saved.recoveryPlan_,0,2) || !inRange(saved.valve_,-1,1) ||
       (saved.organTrail_ && saved.organ_!=Organ::Roots)) return false;
    if(version>=2 && !(in>>saved.convoyRoute_)) return false;
    if(version==4 && !(in>>saved.reservoir_>>saved.bridgeRoot_))return false;
    if(saved.valve_!=0 && !saved.reservoir_ && saved.organ_!=Organ::Membrane)return false;
    if(!inRange(saved.convoyRoute_,0,2) ||
       (saved.chapter_!=Chapter::Convoy && saved.chapter_!=Chapter::Epilogue && saved.chapter_!=Chapter::Settlement && saved.convoyRoute_!=0) ||
       (saved.chapter_==Chapter::Convoy && (saved.pulse_>0 || saved.moving_) && saved.convoyRoute_==0)) return false;
    if(!(in>>saved.progress_>>saved.duration_>>saved.incoming_>>saved.trail_>>saved.accumulation_) ||
       !inRange(saved.duration_,1.f,60.f) || !inRange(saved.progress_,0.f,saved.duration_) ||
       !inRange(saved.incoming_,0.f,8.f) || !inRange(saved.trail_,0.f,1.f) ||
       !inRange(saved.accumulation_,0.f,1.f) ||
       (saved.moving_ && saved.progress_+saved.accumulation_>=saved.duration_)) return false;
    const auto read=[&](Pulse& p) {
        return (in>>p.delta>>p.terrace>>p.basin>>p.storage>>p.sea) &&
               inRange(p.delta,0.f,11.f) && inRange(p.terrace,0.f,2.f) &&
               inRange(p.basin,0.f,3.f) && inRange(p.storage,0.f,membraneCapacity) &&
               inRange(p.sea,0.f,1.f);
    };
    if(!read(saved.visible_) || !read(saved.from_) || !read(saved.result_))return false;
    if((version==3 || saved.chapter_==Chapter::Settlement) && (saved.chapter_!=Chapter::Settlement ||
        !(in>>saved.harvests_>>saved.provisions_>>saved.orchards_>>saved.homes_>>saved.colonists_) ||
        !inRange(saved.harvests_,0,999999) || !inRange(saved.provisions_,0,36) ||
        !inRange(saved.orchards_,0,6) || !inRange(saved.homes_,0,6) ||
        !inRange(saved.colonists_,0,2*saved.homes_)))return false;
    if(saved.evolution_){
        int voyage=0,course=0,star=0;
        if(!(in>>voyage>>course>>star>>saved.flightTime_>>saved.crewSheltered_) ||
           !inRange(voyage,0,int(Voyage::FreePlay)) || !inRange(course,0,int(Course::Sunlit)) || !inRange(star,0,int(Star::Warm)))return false;
        saved.voyage_=static_cast<Voyage>(voyage);
        saved.course_=static_cast<Course>(course);
        saved.star_=static_cast<Star>(star);
        const float duration=saved.forecast(saved.course_).seconds;
        if((saved.voyage_==Voyage::FreePlay)!=(saved.chapter_==Chapter::Settlement) ||
           inRange(saved.voyage_,Voyage::Ready,Voyage::Rescued)!=(saved.chapter_==Chapter::Epilogue) ||
           (saved.course_==Course::None)!=(saved.voyage_<Voyage::Flight) ||
           (saved.star_!=Star::None && saved.voyage_!=Voyage::FreePlay) ||
           (saved.crewSheltered_ && !saved.organTrail_) ||
           (saved.chapter_==Chapter::Epilogue && saved.moving_ && saved.voyage_!=Voyage::Recovery) ||
           (saved.voyage_!=Voyage::None && (saved.organ_==Organ::None || !saved.convoyRoute_)) ||
           !inRange(saved.flightTime_,0.f,duration) ||
           (saved.voyage_==Voyage::Flight && saved.flightTime_>=duration) ||
           (saved.voyage_>Voyage::Flight && saved.flightTime_!=duration))return false;
    }
    if(!(in>>tag) || tag!="EndFirstSeason" || (in>>tag)) return false;
    *this=saved;
    return true;
}

} // namespace season
