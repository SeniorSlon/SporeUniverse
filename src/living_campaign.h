#pragma once

#include <algorithm>
#include <array>

namespace living_campaign {

enum class Action { Bank, Organ, Release };
enum class Result { Idle, Flying, Retry, Arrival, Complete };

struct Zone {
    const wchar_t* title;
    std::array<const wchar_t*,3> sectors;
    std::array<Action,4> eyes,membrane;
    float fastTime,wideTime;
};

using A=Action;
inline constexpr std::array<Zone,6> zones{{
    {L"Три маяка", {L"Первый отклик",L"Отражение от кольца",L"Последний пеленг"},
        {A::Organ,A::Bank,A::Organ,A::Release},{A::Organ,A::Bank,A::Release,A::Organ},10.f,10.6f},
    {L"Охладить двигатели", {L"Холодный след кометы",L"Ледяной поток",L"Подать хладагент"},
        {A::Bank,A::Release,A::Organ,A::Release},{A::Organ,A::Release,A::Bank,A::Release},10.f,10.6f},
    {L"Коридор обломков", {L"Край поля",L"Встречный поток",L"Выход из кольца"},
        {A::Organ,A::Bank,A::Bank,A::Release},{A::Bank,A::Organ,A::Organ,A::Release},10.2f,10.8f},
    {L"Корабль дрейфует", {L"Перехват маяка",L"Захват капсулы",L"Буксир до луны"},
        {A::Bank,A::Release,A::Organ,A::Bank},{A::Organ,A::Release,A::Bank,A::Release},10.4f,11.f},
    {L"Удержаться в тени", {L"Граница затмения",L"Обход лунного выступа",L"Глубокая тень"},
        {A::Organ,A::Bank,A::Release,A::Organ},{A::Bank,A::Organ,A::Bank,A::Organ},10.3f,10.9f},
    {L"Вернуть капитана", {L"Стабилизировать капсулу",L"Разделить сигналы",L"Вернуть капсулу экипажу"},
        {A::Release,A::Organ,A::Bank,A::Release},{A::Organ,A::Release,A::Bank,A::Release},10.4f,11.f},
}};
inline constexpr unsigned legsPerSector=4,sectorsPerZone=3,legsPerZone=legsPerSector*sectorsPerZone;
inline constexpr unsigned totalLegs=unsigned(zones.size())*legsPerZone;
inline constexpr unsigned evolutionAt=4*legsPerZone;

class Campaign {
public:
    unsigned completed() const{return completed_;}
    unsigned zoneIndex() const{return std::min(completed_/legsPerZone,unsigned(zones.size()-1));}
    unsigned sectorIndex() const{return (completed_%legsPerZone)/legsPerSector;}
    unsigned legIndex() const{return completed_%legsPerSector;}
    const Zone& zone() const{return zones[zoneIndex()];}
    bool flying() const{return flying_;}
    bool prepared() const{return prepared_;}
    bool evolved() const{return evolved_;}
    bool needsEvolution() const{return completed_==evolutionAt && !evolved_;}
    unsigned lane() const{return lane_;}
    float duration() const{return departureLane_?zone().wideTime:zone().fastTime;}
    float progress() const{return std::clamp(elapsed_/duration(),0.f,1.f);}
    float maneuverStart() const{return .19f+.07f*float((sectorIndex()+legIndex())%3);}
    float maneuverEnd() const{return departureLane_?.94f:.82f;}
    bool ready() const{return flying_ && !prepared_ && progress()>=maneuverStart() && progress()<=maneuverEnd();}
    Action requiredAction(bool eyes) const{return (eyes?zone().eyes:zone().membrane)[legIndex()];}
    unsigned safeLane(bool eyes) const{
        return (zoneIndex()+sectorIndex()+legIndex()+unsigned(!eyes))%2;
    }
    bool start(unsigned lane){
        if(flying_ || needsEvolution() || completed_==totalLegs || lane>1)return false;
        lane_=departureLane_=lane;
        elapsed_=0.f;
        prepared_=false;
        flying_=true;
        return true;
    }
    bool act(Action command,unsigned lane,bool eyes){
        if(!ready() || command!=requiredAction(eyes) ||
           (command==Action::Bank && lane!=safeLane(eyes)))return false;
        if(command==Action::Bank)lane_=lane;
        prepared_=true;
        return true;
    }
    Result tick(float dt){
        if(!flying_)return Result::Idle;
        elapsed_+=std::max(0.f,dt);
        if(elapsed_<duration())return Result::Flying;
        flying_=false;
        if(!prepared_)return Result::Retry;
        return ++completed_==totalLegs?Result::Complete:Result::Arrival;
    }
    bool evolve(){
        if(!needsEvolution())return false;
        evolved_=true;
        return true;
    }
    bool restore(unsigned completed,bool evolved){
        if(completed>totalLegs || (completed>evolutionAt && !evolved) ||
           (completed<evolutionAt && evolved))return false;
        *this={};
        completed_=completed;
        evolved_=evolved;
        return true;
    }
private:
    unsigned completed_=0,lane_=0,departureLane_=0;
    float elapsed_=0.f;
    bool flying_=false,prepared_=false,evolved_=false;
};
}
