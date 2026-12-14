#pragma once
#include <d3d9.h>
#include <array>

namespace living { struct World; }
namespace season { enum class PartKind; enum class Region; struct View; struct Appearance; }
namespace season_course { struct Scene; }
namespace planet_flight { class Flight; }
namespace App { class cViewer; }
namespace terrain3d {
using Point = std::array<float,3>;
bool drawSeedInSpace(IDirect3DDevice9*,App::cViewer&,Point center,float size,float time);
enum class SolarSignal { Beacon, Wind, Sail, Orbit, Debris, Cruise, Echo, Blast };
bool drawSolarSignal(IDirect3DDevice9*,App::cViewer&,Point center,float radius,float time,SolarSignal);
bool drawGravityLink(IDirect3DDevice9*,App::cViewer&,Point planet,Point ship,float time,float progress);
bool drawLivingFace(IDirect3DDevice9*,App::cViewer&,Point center,float radius,float yaw,
                    const season::Appearance&,bool eyes,bool membrane,float openness);
bool drawSolarApproach(IDirect3DDevice9*,float width,float height,float time,bool descent);
bool drawSolarCore(IDirect3DDevice9*,float width,float height,float time);
Point solarApproachShip(float width,float height,float time,bool descent);
bool drawSolarChart(IDirect3DDevice9*,float width,float height,float time,unsigned choices);
Point coastPoint(const living::World&, int body, int shore, float offset=0,
                 float latitude=.15f, float height=0);
Point roadPoint(const living::World&, int body, int start, int end, float progress,
                float side=0);
Point vesselPoint(const living::World&, bool freight);
Point vesselPoint(const living::World&, bool freight, float progress);
Point assistancePoint(const living::World&, float progress);
Point rescuePoint(const living::World&);
// Draw before the native model world, on the same render target and depth surface.
bool draw(IDirect3DDevice9* device, const living::World& world,
          const D3DMATRIX& view, const D3DMATRIX& projection);
Point seasonPoint(const living::World&,season::Region,float lonOffset=0,float latOffset=0,float height=.008f);
Point seasonPath(const living::World&,float progress,float lane=0);
Point landingCraft(const living::World&,float time);
Point convoyPoint(const living::World&,int route,float progress,float lane=0);
float convoyJourney(const season::View&);
bool drawSeason(IDirect3DDevice9*,const living::World&,const season::View&,season::Region,
                const D3DMATRIX& view,const D3DMATRIX& projection,bool showSelection,
                const season::Appearance* appearance=nullptr,bool editing=false,int intro=-1,float launchScene=0.f);
bool drawCourse(IDirect3DDevice9*,const living::World&,const season::View&,const season::Appearance&,
                const season_course::Scene&,float viewportWidth,float viewportHeight);
bool drawFlight(IDirect3DDevice9*,const living::World&,const season::Appearance&,
                const planet_flight::Flight&,float viewportWidth,float viewportHeight);
constexpr int thumbnailSize=64;
const std::array<unsigned,thumbnailSize*thumbnailSize>& partThumbnail(season::PartKind,int palette);
void release();
}
