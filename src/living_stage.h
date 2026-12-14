#pragma once

#include <algorithm>
#include <cmath>
#include <iterator>

namespace living_stage {
enum class Beat {
    Beacon, Reply, Evolve, Escort, Farewell, Chart, Crossing, NewStar, Settled,
    Intercept, Adapt, Transfer, Independence, FirstOrgan
};
enum class Organ { None, Eyes, Membrane };
enum class Route { Shelter, Direct };
enum class Passage { Trial, Flare, Drift, LastFlare, MoonShadow };
enum class Order { Accepted, ScanFirst, WaitForOpening, ShieldFirst, ShieldTooShort };
enum class Work { Waiting, Linked, Finished };

struct Encounter {
    float period, direct, shelter, openStart, openEnd;
};
inline constexpr Encounter encounters[]{
    {16.f,4.f,6.f,.20f,.70f},
    {20.f,5.f,7.f,.24f,.67f}
};
inline constexpr unsigned interceptLinks=4,transferLinks=3;

class Stage {
public:
    Beat beat() const{return beat_;}
    Organ organ() const{return organ_;}
    Passage passage() const{return Passage(passage_);}
    const Encounter& encounter() const{return encounters[std::min(passage_,1u)];}
    float wave() const{return std::fmod(clock_,encounter().period)/encounter().period;}
    float shield() const{return shield_;}
    float recharge() const{return recharge_;}
    bool surveyed() const{return surveyed_;}
    bool moving() const{return remaining_>0.f;}
    unsigned targetStar() const{return star_;}
    bool beginEvolution(){
        if(beat_!=Beat::Beacon || organ_!=Organ::None)return false;
        beat_=Beat::FirstOrgan;
        return true;
    }
    bool arrivedAtBeacon(){
        if(beat_!=Beat::Beacon)return false;
        beat_=Beat::Reply;
        return true;
    }
    bool reply(){
        if(beat_!=Beat::Reply)return false;
        beat_=organ_==Organ::None?Beat::Evolve:Beat::Escort;
        resetEncounter();
        return true;
    }
    bool grow(Organ selected){
        if((beat_!=Beat::FirstOrgan && beat_!=Beat::Evolve) ||
           (selected!=Organ::Eyes && selected!=Organ::Membrane))return false;
        organ_=selected;
        beat_=beat_==Beat::FirstOrgan?Beat::Beacon:Beat::Escort;
        resetEncounter();
        return true;
    }
    bool ability(bool inPosition){
        if(beat_!=Beat::Escort || moving() || !inPosition || recharge_>0.f || shield_>0.f)return false;
        if(organ_==Organ::Eyes)surveyed_=true;
        if(organ_==Organ::Membrane)shield_=encounter().direct+.65f;
        return true;
    }
    Order order(Route route) const{
        if(organ_==Organ::Eyes){
            if(!surveyed_)return Order::ScanFirst;
            const auto& e=encounter();
            if(route==Route::Direct && (wave()<e.openStart || wave()+e.direct/e.period>e.openEnd))
                return Order::WaitForOpening;
        }else{
            if(shield_<=0.f)return Order::ShieldFirst;
            if(shield_<encounter().direct*(route==Route::Direct?1.f:.65f))return Order::ShieldTooShort;
        }
        return Order::Accepted;
    }
    bool start(Route route){
        if(beat_!=Beat::Escort || moving() || order(route)!=Order::Accepted)return false;
        remaining_=flightTime(route);
        routeOrdered_=true;
        return true;
    }
    bool divert(Route route,float seconds){
        if(beat_!=Beat::Escort || !moving() || order(route)!=Order::Accepted)return false;
        remaining_=seconds;
        return true;
    }
    float flightTime(Route route) const{return route==Route::Direct?encounter().direct:encounter().shelter;}
    void tick(float dt){
        if(beat_!=Beat::Escort)return;
        clock_+=dt;
        recharge_=std::max(0.f,recharge_-dt);
        if(shield_>0.f){
            shield_=std::max(0.f,shield_-dt);
            if(shield_==0.f)recharge_=4.f;
        }
        remaining_=std::max(0.f,remaining_-dt);
    }
    bool complete(bool arrived){
        if(beat_!=Beat::Escort || !arrived || !routeOrdered_)return false;
        if(++passage_==std::size(encounters))beat_=Beat::Intercept;
        resetEncounter();
        return true;
    }
    unsigned workIndex() const{return workIndex_;}
    bool working() const{return beat_==Beat::Intercept || beat_==Beat::Transfer;}
    bool signalVisible() const{return organ_==Organ::Membrane || surveyed_;}
    float workTime() const{
        if(beat_==Beat::Intercept)return organ_==Organ::Eyes?2.4f:3.6f;
        return organ_==Organ::Eyes?3.f:4.5f;
    }
    float workProgress() const{return workProgress_/workTime();}
    bool revealSignal(){
        if(!working() || organ_!=Organ::Eyes || surveyed_)return false;
        surveyed_=true;
        return true;
    }
    Work track(bool aligned,bool active,float dt){
        if(!working())return Work::Waiting;
        if(!aligned || !active || !signalVisible()){
            workProgress_=0.f;
            return Work::Waiting;
        }
        workProgress_+=std::max(0.f,dt);
        if(workProgress_<workTime())return Work::Waiting;
        workProgress_=0.f;
        surveyed_=beat_==Beat::Transfer && organ_==Organ::Eyes;
        if(++workIndex_<(beat_==Beat::Intercept?interceptLinks:transferLinks))return Work::Linked;
        workIndex_=0;
        beat_=beat_==Beat::Intercept?Beat::Adapt:Beat::Independence;
        return Work::Finished;
    }
    bool upgrade(){
        if(beat_!=Beat::Adapt)return false;
        beat_=Beat::Transfer;
        return true;
    }
    bool finishRescue(){
        if(beat_!=Beat::Independence)return false;
        beat_=Beat::Farewell;
        return true;
    }
    bool finishExpedition(){
        if(beat_!=Beat::Intercept)return false;
        beat_=Beat::Independence;
        return true;
    }
    void openChart(){
        if(beat_==Beat::Farewell || beat_==Beat::NewStar || beat_==Beat::Settled)beat_=Beat::Chart;
    }
    void cancelChart(){if(beat_==Beat::Chart)beat_=lastArrival_;}
    bool depart(unsigned choice){
        if(beat_!=Beat::Chart || choice>1)return false;
        pendingStar_=choice;
        beat_=Beat::Crossing;
        return true;
    }
    void transferFailed(){if(beat_==Beat::Crossing)beat_=Beat::Chart;}
    bool transferArrived(){
        if(beat_!=Beat::Crossing)return false;
        star_=pendingStar_;
        lastArrival_=beat_=Beat::NewStar;
        return true;
    }
    bool settle(){
        if(beat_!=Beat::NewStar)return false;
        lastArrival_=beat_=Beat::Settled;
        return true;
    }
    bool resume(Beat beat,Organ organ,unsigned passage,unsigned star,unsigned work=0){
        if((organ!=Organ::Eyes && organ!=Organ::Membrane) || passage>unsigned(Passage::MoonShadow) || star>1)
            return false;
        if(beat==Beat::Escort && passage>=std::size(encounters))beat=Beat::Intercept;
        switch(beat){
        case Beat::Beacon:if(passage || star || work)return false;break;
        case Beat::Intercept:if(work>=interceptLinks)return false;break;
        case Beat::Transfer:if(work>=transferLinks)return false;break;
        case Beat::Escort:case Beat::Adapt:case Beat::Independence:
        case Beat::Farewell:case Beat::NewStar:case Beat::Settled:
            if(work)return false;
            break;
        default:return false;
        }
        beat_=beat;organ_=organ;passage_=passage;star_=star;
        workIndex_=work;workProgress_=0.f;
        lastArrival_=beat==Beat::NewStar || beat==Beat::Settled?beat:Beat::Farewell;
        resetEncounter();
        return true;
    }
private:
    void resetEncounter(){
        clock_=encounter().period*encounter().openStart*.5f;
        remaining_=shield_=recharge_=0.f;
        surveyed_=false;
        routeOrdered_=false;
    }
    Beat beat_=Beat::Beacon,lastArrival_=Beat::Farewell;
    Organ organ_=Organ::None;
    unsigned passage_=0,star_=0,pendingStar_=0;
    unsigned workIndex_=0;
    float clock_=0.f,remaining_=0.f,shield_=0.f,recharge_=0.f;
    float workProgress_=0.f;
    bool surveyed_=false,routeOrdered_=false;
};
}
