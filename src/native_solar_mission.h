#pragma once

#include <algorithm>
#include <array>
#include <cmath>

namespace native_solar {
enum class Passage { ApproachWind, ThroughWind, ApproachMoon, Orbit, WideArc, WideExit, Debris, Intercept };

inline std::array<float,3> cameraForward(float yaw,float pitch,float lookAhead){
    const float horizontal=std::cos(pitch)+lookAhead;
    const float vertical=-std::sin(pitch);
    const float distance=std::hypot(horizontal,vertical);
    return {horizontal*std::cos(yaw)/distance,horizontal*std::sin(yaw)/distance,vertical/distance};
}

inline float steeringBlend(float dt,bool steering,bool orbitalKick){
    const float response=steering?12.f:orbitalKick?1.8f:6.f;
    return 1.f-std::exp(-response*dt);
}

class SolarJourney {
public:
    static constexpr float orbitCaptureRange=1.3f;
    static constexpr float orbitCaptureSpeed=.24f;
    static constexpr float releaseAlignment=.88f;
    static constexpr unsigned gateCount=3;
    static constexpr float maneuverBoost=1.35f;

    static float cruiseMultiplier(Passage passage,float range,bool requested){
        if(!requested || passage==Passage::ThroughWind || passage==Passage::Orbit)return 1.f;
        const float openSpace=std::clamp((range-.20f)/.27f,0.f,1.f);
        return 1.f+2.25f*openSpace*openSpace*(3.f-2.f*openSpace);
    }
    static float flightMultiplier(Passage passage,float range,bool shift,bool aligned,bool braking){
        if(!shift || braking || passage==Passage::Orbit)return 1.f;
        const float localBoost=passage==Passage::ThroughWind?1.20f:maneuverBoost;
        return std::max(localBoost,cruiseMultiplier(passage,range,aligned));
    }

    Passage passage() const{return passage_;}
    unsigned gate() const{return gate_;}
    bool gateNeedsAbility() const{return gate_!=1;}
    void reach(bool inside,bool usingAbility=false){
        if(!inside)return;
        switch(passage_){
        case Passage::ApproachWind:passage_=Passage::ThroughWind;break;
        case Passage::ThroughWind:if(crossGate(usingAbility))passage_=Passage::ApproachMoon;break;
        case Passage::WideArc:passage_=Passage::WideExit;break;
        case Passage::WideExit:passage_=Passage::Debris;break;
        case Passage::Debris:if(crossGate(usingAbility))passage_=Passage::Intercept;break;
        default:break;
        }
    }
    bool captureOrbit(float range,float speed){
        if(passage_!=Passage::ApproachMoon || range>orbitCaptureRange || speed>orbitCaptureSpeed)return false;
        passage_=Passage::Orbit;
        return true;
    }
    bool releaseOrbit(float tangentAlignment){
        if(passage_!=Passage::Orbit || tangentAlignment<releaseAlignment)return false;
        passage_=Passage::Debris;
        return true;
    }
    bool takeWideRoute(){
        if(passage_!=Passage::ApproachMoon)return false;
        passage_=Passage::WideArc;
        return true;
    }

private:
    bool crossGate(bool usingAbility){
        if(usingAbility!=gateNeedsAbility())return false;
        if(++gate_<gateCount)return false;
        gate_=0;
        return true;
    }
    Passage passage_=Passage::ApproachWind;
    unsigned gate_=0;
};

enum class Echo { Dormant, Offered, Tracking, Recovered, Skipped };

class DistressEcho {
public:
    static constexpr float captureRange=.048f;
    Echo state() const{return state_;}
    void update(Passage passage,float shipRange,float echoRange,bool select){
        if(passage!=Passage::Intercept)return;
        if(state_==Echo::Dormant && shipRange<=.72f)state_=Echo::Offered;
        if(state_==Echo::Offered){
            if(shipRange<=.32f)state_=Echo::Skipped;
            else if(select)state_=Echo::Tracking;
        }else if(state_==Echo::Tracking){
            if(select)state_=Echo::Skipped;
            else if(echoRange<=captureRange)state_=Echo::Recovered;
        }
    }
private:
    Echo state_=Echo::Dormant;
};

class Rendezvous {
public:
    static constexpr float captureRange=1.f, minimumRange=.40f, captureSpeed=.20f;
    float progress() const{return lock_;}
    bool complete() const{return lock_>=1.f;}
    void update(float range,float speed,bool field,float dt,bool matchedSignal=false){
        if(complete())return;
        if(field && range>=minimumRange && range<=captureRange && speed<=captureSpeed)
            lock_=std::min(1.f,lock_+dt/(matchedSignal?3.f:5.f));
        else lock_=std::max(0.f,lock_-dt*.65f);
    }
private:
    float lock_=0.f;
};
}
