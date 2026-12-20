#pragma once

#include <cstdint>
#include <optional>
#include <set>
#include <cmath>

namespace native_solar {
// Diagnostic only. An angular match is never authority to create a save.
struct StarPick {
    std::optional<std::uint32_t> best;
    float first=1.f,second=1.f;
    void add(std::uint32_t id,float depth,float lateralSquared){
        if(!(depth>0.f) || !std::isfinite(depth) || !(lateralSquared>=0.f))return;
        const float score=lateralSquared/depth/depth;
        if(score<first){second=first;first=score;best=id;}
        else if(score<second)second=score;
    }
    std::optional<std::uint32_t> result() const{
        // Within about three degrees and at least twice as close as the runner-up.
        if(first>.0025f || second<=4.f*first)return {};
        return best;
    }
};
using StarterIDs=std::set<std::uint32_t>;
inline std::optional<std::uint32_t> removedStarter(const StarterIDs& before,const StarterIDs& after){
    if(before.size()!=after.size()+1)return {};
    for(auto key:after)if(!before.count(key))return {};
    for(auto key:before)if(!after.count(key))return key;
    return {};
}

// A menu star can be stale after returning from another campaign.
// Compare IDs across the mode change, never retain engine pointers.
enum class StarMatch { Missing, Saved, NotStarter, Different, Same };
struct DirectEntryProbe {
    std::uint32_t id=0;
    bool present=false,starter=false,saved=false;
    void observe(std::uint32_t value,bool fresh,bool existing){
        id=value;present=true;starter=fresh;saved=existing;
    }
    StarMatch compare(std::uint32_t active) const{
        if(!present)return StarMatch::Missing;
        if(saved)return StarMatch::Saved;
        if(!starter)return StarMatch::NotStarter;
        return id==active?StarMatch::Same:StarMatch::Different;
    }
};

struct CoreComposition {
    float shipX,shipRadius,steveX,steveRadius,shipAxisX;
};
constexpr CoreComposition coreComposition(float width,float height){
    const float size=width<height?width:height;
    // Scale radii by the short edge so wide screens leave room for dialogue.
    // Long Tail points along local -Y. Aim its tail left, away from Steve.
    return {width*.32f,size*.164f,width*.62f,size*.172f,-1.f};
}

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
    bool coversStockUI(bool overlayAvailable) const{
        if(!overlayAvailable)return false;
        return beat_==OpeningBeat::Core || beat_==OpeningBeat::Loading || beat_==OpeningBeat::Failed;
    }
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
// Let the player reclaim the native UI without forcing a mode switch.
constexpr std::uint64_t returnRetryDelayMs = 45000;
constexpr std::uint64_t worldCreationTimeoutMs = 180000;
constexpr bool wheelReturnDelayed(std::uint64_t elapsed){return elapsed >= returnRetryDelayMs;}
constexpr bool releaseWheelControl(std::uint64_t elapsed,bool escape){
    return elapsed>=worldCreationTimeoutMs || (escape && wheelReturnDelayed(elapsed));
}
enum class WheelExit { Wait, CloseSetup, Menu, Complete };
constexpr WheelExit wheelExit(LaunchView view,bool readySurface,std::uint64_t cancellingMs=0){
    switch(view){
    case LaunchView::Gallery:case LaunchView::Wheel:return WheelExit::Complete;
    // An unrecognised modal can also block gallery readiness. Give control
    // back to the stock UI if the setup never acknowledges cancellation.
    case LaunchView::Chooser:return wheelReturnDelayed(cancellingMs)?WheelExit::Complete:WheelExit::CloseSetup;
    case LaunchView::Surface:if(!readySurface)return WheelExit::Wait;break;
    case LaunchView::Loading:return WheelExit::Wait;
    default:break;
    }
    return WheelExit::Menu;
}
enum class LaunchAction { None, ZoomOut, Enter, Cancelled };
inline constexpr std::uint64_t surfaceZoomIntervalMs=1050;

enum class GalleryTimeout { None, RestoreControls, ShowError };
inline GalleryTimeout galleryTimeout(bool inGalaxy,LaunchView view,std::uint64_t elapsed,bool cancelling){
    // Only time out the gallery loader, never a running Space simulation.
    constexpr std::uint64_t galleryLoadTimeoutMs = 45000;
    if(!inGalaxy || view!=LaunchView::Loading || elapsed<galleryLoadTimeoutMs)return GalleryTimeout::None;
    return cancelling?GalleryTimeout::RestoreControls:GalleryTimeout::ShowError;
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
    void cancel(){*this=Handoff{};}
    bool acceptWheel(Opening& opening,SteveAnswer answer,std::uint64_t now){
        if(answer!=SteveAnswer::Accept || opening.beat()!=OpeningBeat::Core || pending())return false;
        opening.advance();
        arm(now);
        return true;
    }

    LaunchAction step(std::uint64_t now,LaunchView view,bool escape){
        if(!pending())return LaunchAction::None;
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
    bool armed_=false,systemSeen_=false,surfaceSeen_=false;
    unsigned zoomAttempts_=0;
    std::uint64_t started_=0,firstSystem_=0,earliestEntry_=0,nextZoom_=0;
};
}
