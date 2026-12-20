#pragma once
#include <d3d9.h>
#include <cstdint>
#include <vector>
const std::vector<unsigned>& loadMapActions();
IDirect3DTexture9* loadSpaceSkin(IDirect3DDevice9* device);
IDirect3DTexture9* loadStevePortrait(IDirect3DDevice9* device);
IDirect3DTexture9* loadGalaxyArms();
IDirect3DTexture9* loadGalaxyMapTexture(uint32_t instance);
IDirect3DTexture9* loadCaptainPortrait(IDirect3DDevice9*);
IDirect3DTexture9* loadCreationPortrait(IDirect3DDevice9*,uint32_t instance,uint32_t group,uint32_t modelGroup);
