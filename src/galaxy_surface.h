#pragma once
#include <d3d9.h>
#include <optional>
#include "galaxy_evolution.h"
#include "galaxy_ocean.h"
#include "galaxy_selection.h"
struct ResourceKey;
namespace App { class cViewer; }
namespace Terrain { class ITerrain; class cTerrainMapSet; }
namespace Graphics { class Model; }
namespace galaxy_surface {
enum class Entry { Ready, NoHabitat, Unavailable, WaitingForTerrain, WaitingForHeights, MissingTerrain, MissingScene, MissingModels, NoVisiblePlacement, CameraUnavailable };
struct Subject {
    unsigned slot,branch;
    bool cell;
    bool operator==(const Subject& other) const{return slot==other.slot && branch==other.branch && cell==other.cell;}
};
std::optional<Subject> pick(float x,float y);
Graphics::Model* pickSurfaceModel(float x,float y);
ResourceKey cellModel(const galaxy_selection::Branch&);
ResourceKey landModel(const galaxy_selection::Branch&);
void init();
Entry enterCells(float temperature,float water,const galaxy_selection::Ecosystem&,unsigned food=galaxy_ocean::initialFood);
void setCellPopulation(const galaxy_selection::Ecosystem&,unsigned food);
void setLandPopulation(const galaxy_selection::Ecosystem&,const ResourceKey& excludedResident);
void setLandForaging(bool fed);
bool prepareNative(Terrain::ITerrain*);
bool climateAppliedTo(const Terrain::cTerrainMapSet& map);
#ifdef SPORE_CORE_PLAYTEST
void holdFlatHeightSamples(bool hold);
#endif
bool applyClimate(galaxy_ecology::Climate climate,float water);
void restoreClimate();
std::optional<galaxy_evolution::Stage> shownStage();
Entry enter(const ResourceKey& species,unsigned population,galaxy_evolution::Stage,const galaxy_selection::Ecosystem*,
            bool focusOnEntry,const ResourceKey& excludedResident);
void update(float dt,float dragX,float dragY,float wheel,unsigned population);
bool draw(IDirect3DDevice9*,App::cViewer*);
void exit();
bool active();
bool cameraActive();
bool focus();
void releaseCamera();
}
