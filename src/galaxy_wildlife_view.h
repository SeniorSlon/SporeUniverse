#pragma once
#include <cstdint>
#include <filesystem>
#include <optional>
#include <vector>

struct IDirect3DDevice9;
struct ResourceKey;
namespace App { class cViewer; }
namespace Graphics { class Texture; }
namespace Math { struct Vector3; }
namespace Terrain { class ITerrain; }
namespace galaxy_wildlife { struct State; }

namespace galaxy_wildlife_view {
struct PlantPaint {
    uint32_t width=0,height=0;
    std::vector<uint32_t> pixels;
};
void setPlantPaintDirectory(const std::filesystem::path&);
bool savePlantPaint(const ResourceKey&,const PlantPaint&);
bool applyPlantPaint(const ResourceKey&,Graphics::Texture*);
bool update(Terrain::ITerrain*,const Math::Vector3& anchor,const galaxy_wildlife::State&,
            const std::vector<ResourceKey>& fauna,const std::vector<ResourceKey>& flora,float dt,
            unsigned plantBiomass=1,const std::vector<Math::Vector3>* nests=nullptr);
void clear();
bool focus(std::optional<unsigned> species={});
bool canFocusAnimal(std::optional<unsigned> species);
bool canFocusPlant(const ResourceKey&);
bool focusPlant(const ResourceKey&);
void replacePlant(const ResourceKey& original,const ResourceKey& replacement);
ResourceKey focusedPlant();
void updateCamera(float dragX,float dragY,float wheel);
void releaseCamera();
bool cameraActive();
std::optional<uint32_t> focusedAnimal();
bool draw(IDirect3DDevice9*,App::cViewer*);
}
