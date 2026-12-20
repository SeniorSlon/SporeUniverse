#pragma once
#include "native_solar_entry.h"

namespace native_solar {
struct SteveView {
    bool choice=false;
    int hovered=-1,pressed=-1;
    bool worldsAsked=false,bodyAsked=false;
};
struct SteveRect { int x,y,w,h; };
constexpr SteveRect steveRect(bool choice,int index){
    return choice?SteveRect{310,390+index*52,580,46}:SteveRect{450,598,300,54};
}
constexpr int steveHit(bool choice,float x,float y){
    for(int i=0;i<(choice?4:1);++i){
        const auto r=steveRect(choice,i);
        if(x>=r.x && x<r.x+r.w && y>=r.y && y<r.y+r.h)return i;
    }
    return -1;
}
struct SteveDialogue {
    StevePage page=StevePage::Arrival;
    bool visible=false;
    SteveView view{};
    int captured=-1;

    int pointer(int target,bool clicked,bool down,bool released){
        view.hovered=target;
        if(clicked)captured=target;
        const int action=released && target==captured?target:-1;
        if(!down)captured=-1;
        view.pressed=target==captured?target:-1;
        return action;
    }

    SteveAnswer input(int action,bool next,bool worlds,bool body,bool refuse){
        if(!visible)return SteveAnswer::Stay;
        const auto previous=page;
        if(view.choice){
            worlds|=action==0;
            body|=action==1;
            next|=action==2;
            refuse|=action==3;
        }else next|=action==0;
        const auto answer=answerSteve(page,next,worlds,body,refuse);
        if(page!=previous){
            visible=false;
            view.choice=page==StevePage::Choice;
            view.worldsAsked|=page==StevePage::Worlds;
            view.bodyAsked|=page==StevePage::Body;
            captured=view.hovered=view.pressed=-1;
        }
        return answer;
    }
};
}
