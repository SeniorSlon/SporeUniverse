#pragma once

#include <cstdint>

namespace native_solar {
inline constexpr wchar_t prologuePremise[]=
    L"После встречи со Стивом ты терраформировал этот мир Посохом Жизни. Теперь ты вернулся проверить, как прижилась жизнь.";

enum class OpeningBeat { Idle, Core, Contact, Seed, Awakening, Loading, Failed };
enum class StevePage { Arrival, Offer, Choice, Worlds, Body };
enum class SteveAnswer { Stay, Accept, Refuse };
constexpr SteveAnswer answerSteve(StevePage& page,bool next,bool worlds,bool body,bool refuse){
    if(refuse)return SteveAnswer::Refuse;
    if(page==StevePage::Choice && worlds){page=StevePage::Worlds;return SteveAnswer::Stay;}
    if(page==StevePage::Choice && body){page=StevePage::Body;return SteveAnswer::Stay;}
    if(!next)return SteveAnswer::Stay;
    switch(page){
    case StevePage::Arrival:page=StevePage::Offer;break;
    case StevePage::Offer:case StevePage::Worlds:case StevePage::Body:page=StevePage::Choice;break;
    case StevePage::Choice:return SteveAnswer::Accept;
    }
    return SteveAnswer::Stay;
}
class Opening {
public:
    OpeningBeat beat() const{return beat_;}
    void begin(){beat_=OpeningBeat::Core;}
    void clear(){beat_=OpeningBeat::Idle;}
    void fail(){beat_=OpeningBeat::Failed;}
    bool ready(){
        if(beat_!=OpeningBeat::Loading)return false;
        beat_=OpeningBeat::Contact;
        return true;
    }
    void advance(){
        switch(beat_){
        case OpeningBeat::Core:beat_=OpeningBeat::Loading;break;
        case OpeningBeat::Contact:beat_=OpeningBeat::Seed;break;
        case OpeningBeat::Seed:beat_=OpeningBeat::Awakening;break;
        case OpeningBeat::Awakening:clear();break;
        default:break;
        }
    }

private:
    OpeningBeat beat_=OpeningBeat::Idle;
};

enum class LaunchView { Gallery, Wheel, Chooser, Loading, Surface, System, OtherStage };
enum class LaunchAction { None, ZoomOut, Enter, Cancelled };
inline constexpr std::uint64_t surfaceZoomIntervalMs=1050;

inline bool stalledGalaxyLoad(bool inGalaxy,LaunchView view,std::uint64_t elapsed){
    return inGalaxy && view==LaunchView::Loading && elapsed>=45000;
}

inline LaunchView spaceLaunchView(LaunchView context,bool cinematic,bool confirmed){
    return context==LaunchView::Surface && cinematic && !confirmed?LaunchView::Loading:context;
}

class Handoff {
public:
    void arm(std::uint64_t now){
        *this=Handoff{};
        armed_=true;
        started_=now;
    }
    bool pending() const{return armed_;}
    bool waitingForPlayer() const{return waiting_;}
    void cancel(){*this=Handoff{};}
    void waitForPlayer(std::uint64_t now){
        if(pending() && !waiting_){
            waiting_=true;
            waitingSince_=now;
        }
    }
    void continueAfterPlayer(std::uint64_t now){
        if(!waiting_)return;
        started_+=now-waitingSince_;
        nextZoom_=now+650;
        zoomAttempts_=0;
        waiting_=false;
    }

    LaunchAction step(std::uint64_t now,LaunchView view,bool escape){
        if(!pending())return LaunchAction::None;
        if(waiting_)return LaunchAction::None;
        const bool inSelector=view==LaunchView::Gallery || view==LaunchView::Wheel || view==LaunchView::Chooser;
        if((escape && inSelector) || view==LaunchView::OtherStage || now-started_>=300000 ||
           (view==LaunchView::Gallery && now-started_>=3000) ||
           (systemSeen_ && now-firstSystem_>=12000)){
            cancel();
            return LaunchAction::Cancelled;
        }
        if(view==LaunchView::System){
            if(!systemSeen_){systemSeen_=true;firstSystem_=now;}
            if(now>=earliestEntry_){
                earliestEntry_=now+600;
                return LaunchAction::Enter;
            }
        }else if(view==LaunchView::Surface){
            if(!surfaceSeen_){surfaceSeen_=true;nextZoom_=now+650;}
            if(now>=nextZoom_ && zoomAttempts_<18){
                ++zoomAttempts_;
                nextZoom_=now+surfaceZoomIntervalMs;
                return LaunchAction::ZoomOut;
            }
        }
        return LaunchAction::None;
    }

private:
    bool armed_=false,systemSeen_=false,surfaceSeen_=false,waiting_=false;
    unsigned zoomAttempts_=0;
    std::uint64_t started_=0,firstSystem_=0,earliestEntry_=0,nextZoom_=0,waitingSince_=0;
};
}
