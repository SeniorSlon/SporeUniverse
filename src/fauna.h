#pragma once
#include <array>

namespace living { struct World; }
namespace season { struct View; }

namespace fauna {
bool enter(bool firstSeason=false);
std::array<float,3> workerPosition(const living::World&,int body);
void update(const living::World& world);
void updateSeason(const living::World&,const season::View&,float elapsed,float launchScene=0.f);
void introShip(const living::World&,int page,float time,bool evolution=false);
void showSeasonActors(bool show);
std::array<float,3> seasonRunner(const living::World&);
void leave();
int visibleCount();
int animatedCount();
int strayCount();
}
