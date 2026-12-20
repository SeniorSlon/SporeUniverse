#pragma once
#include <cstdint>
#include <cmath>
#include <algorithm>

namespace transition_frame {
using Milliseconds = std::uint64_t;
// Give the approach one presentation before Space setup blocks the main thread.
// If the renderer is unavailable, waiting indefinitely would trap the player.
constexpr Milliseconds firstFrameTimeoutMs = 500;
// Cover a short synchronous load, but never hide the game behind a stale frame indefinitely.
constexpr Milliseconds frameLifetimeMs = 5000;
// Resume at most one 20 fps step ahead instead of skipping the entire approach after a stall.
constexpr Milliseconds maxAnimationStepMs = 50;

inline bool canLaunch(bool ready, Milliseconds waited){
    return ready || waited >= firstFrameTimeoutMs;
}

class FramePolicy {
    Milliseconds capturedAt = 0;
    bool available = false;
    bool approaching = false;
    bool approachCaptured = false;
    bool approachPresented = false;
    bool pageDrawn = false, pagePresented = false;
public:
    void clear(){ *this = FramePolicy{}; }

    void resetDevice(){
        available = false;
        pageDrawn = pagePresented = false;
        approachCaptured = false;
        approachPresented = false;
    }

    void beginPage(){
        // A failed capture may reuse this page, never the previous answer.
        pageDrawn=true;
        pagePresented=false;
        available=false;
    }
    bool hasPage()const{ return pageDrawn; }
    bool pageShown()const{ return pagePresented; }

    // The old dialogue frame may still be shown while the approach is prepared.
    void beginApproach(){
        pageDrawn = pagePresented = false;
        approaching = true;
        approachCaptured = false;
        approachPresented = false;
    }

    void capture(Milliseconds now, bool succeeded){
        if(!succeeded)return;
        available = true;
        capturedAt = now;
        approachCaptured = approaching;
    }

    bool hasApproachFrame()const{ return approachCaptured; }
    void presented(bool success){
        if(!success)return;
        if(pageDrawn)pagePresented=true;
        approachPresented=approachCaptured;
    }
    bool approachReady()const{ return approachPresented; }
    bool show(Milliseconds now)const{ return available && now - capturedAt <= frameLifetimeMs; }
};

struct ApproachClock{
    std::uint64_t previous=0,elapsed=0;
    bool started=false;
    std::uint64_t sample(std::uint64_t now){
        const auto delta=started && now>previous?now-previous:0;
        elapsed += std::min(delta, maxAnimationStepMs);
        previous=now;
        started=true;
        return elapsed;
    }
};
// Match the 1200 x 680 HUD in season_view. The ring sits in the gap between
// the loading caption and the Esc hint. Leave two positions empty for a visible tail.
constexpr int loadingDotCount = 12;
constexpr int ringPositions = loadingDotCount + 2;
constexpr Milliseconds revolutionMs = 1200;
constexpr float ringOffsetY = 239.f;
struct LoadingDot{int x,y,r;float scale;};
inline LoadingDot loadingDot(int w,int h,std::uint64_t now,int index){
    const float scale=std::min(w/1200.f,h/680.f);
    const float phase=6.2831853f*(float(now % revolutionMs) / revolutionMs - float(index) / ringPositions);
    // Draw smaller dots on progressively smaller orbits to form the spiral.
    const float orbit=scale*(17.f-index*.72f);
    return {int(std::round(w*.5f+orbit*std::cos(phase))),
        int(std::round(h*.5f+ringOffsetY*scale+orbit*std::sin(phase))),
        std::max(1,int(std::round(scale*(3.7f-.21f*index)))),scale};
}
}
