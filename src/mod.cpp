#include "native_menu.h"
#include "stage_render.h"
#include <wrl/client.h>
#include "native_solar.h"
#include "native_galaxy.h"
#include "galaxy_planet_native.h"
#include "game_window.h"
#include <Spore/App/DefaultCamera.h>
#include <Spore/App/ICameraManager.h>
#include <Spore/ModAPI.h>
#include <Spore/CommonIDs.h>
#include <Spore/App/DefaultGameMode.h>
#include <Spore/App/IGameModeManager.h>
#include <Spore/App/IMessageManager.h>
#include <Spore/App/SPPropertyIDs.h>
#include <Spore/Swarm/IEffectsManager.h>
#include <Spore/Graphics/IRenderer.h>
#include <Spore/Graphics/RenderUtils.h>
#include <shlobj.h>
#include <Spore/Audio/AudioSystem.h>
#include <fstream>
#include <filesystem>
#include <vector>
namespace fs=std::filesystem;
namespace {
using stage_render::noLayer;
using SceneSlot = Graphics::LayerIndices;
// The galaxy probe needs a depth buffer during a scene pass, before the UI.
constexpr std::array galaxyProbeSlots{
    int(SceneSlot::PlanetRibbons1), int(SceneSlot::BlobShadows),
    int(SceneSlot::PreMain), int(SceneSlot::TerrainRTT), int(SceneSlot::PlanetRings)
};
// Allow gaps between draws but restart the warmup after a loading screen.
// GGE reports itself during the studio logos too.
constexpr ULONGLONG galaxyDrawTimeoutMs = 750;
constexpr ULONGLONG galaxyWarmupMs = 2200;
int overlaySlot = noLayer;
int probeSlot = noLayer;
ILayerPtr probe,overlay;
ULONGLONG quietSince=0,lastGalaxyDraw=0,lastFrame=0;
fs::path directory;
bool tracing=false;
class StageViewport {
    IDirect3DDevice9* changed=nullptr;
    D3DVIEWPORT9 previous{};
public:
    bool prepare(IDirect3DDevice9* device){
        Microsoft::WRL::ComPtr<IDirect3DSurface9> target,back;
        D3DSURFACE_DESC surface{},screen{};
        if(FAILED(device->GetRenderTarget(0,&target)) ||
           FAILED(device->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&back)) ||
           FAILED(target->GetDesc(&surface)) || FAILED(back->GetDesc(&screen)) ||
           FAILED(device->GetViewport(&previous)))return false;
        const auto action=stage_render::pass(screen.Width,screen.Height,surface.Width,surface.Height,
            previous.X,previous.Y,previous.Width,previous.Height);
#ifdef SPORE_ENTRY_PROBE
        static unsigned remaining=100;
        static int last=-1;
        if(remaining && last!=int(action) && !directory.empty()){
            --remaining;
            last=int(action);
            std::ofstream(directory/L"render-probe.tsv",std::ios::app)<<GetTickCount64()
                <<" pass="<<last<<" screen="<<screen.Width<<'x'<<screen.Height
                <<" target="<<surface.Width<<'x'<<surface.Height<<" viewport="
                <<previous.X<<','<<previous.Y<<','<<previous.Width<<'x'<<previous.Height<<'\n';
        }
#endif
        if(action==stage_render::Pass::Skip)return false;
        if(action==stage_render::Pass::Expand){
            const D3DVIEWPORT9 full{0,0,surface.Width,surface.Height,0.f,1.f};
            if(FAILED(device->SetViewport(&full)))return false;
            changed=device;
        }
        return true;
    }
    ~StageViewport(){if(changed)changed->SetViewport(&previous);}
};
class StageOverlay final:public Graphics::ILayer{
    int refs=0;
public:
    int AddRef() override{return ++refs;}
    int Release() override{int n=--refs;if(!n)delete this;return n;}
    void DrawLayer(int,int,App::cViewer** viewers,Graphics::RenderStatistics&) override {
        auto d=Graphics::RenderUtils::GetDevice();
        if(!d)return;
        StageViewport viewport;
        if((native_solar::stageLaunchPending() || native_galaxy::stageActive()) && !viewport.prepare(d))return;
        native_solar::draw(d,viewers?viewers[0]:nullptr);
        native_galaxy::draw(d,viewers?viewers[0]:nullptr);
        if(tracing)game_window::captureRequestedFrame(d,directory);
    }
};
// GGE is reported during the studio logos as well. Offer the stage when the
// galaxy is actually rendering a 3D scene with a depth buffer.
class GalaxyReady final:public Graphics::ILayer{
    int refs=0;
public:
    int AddRef() override{return ++refs;}
    int Release() override{int n=--refs;if(!n)delete this;return n;}
    void DrawLayer(int,int,App::cViewer**,Graphics::RenderStatistics&) override{
        auto d=Graphics::RenderUtils::GetDevice();IDirect3DSurface9* z=nullptr;
        if(d && SUCCEEDED(d->GetDepthStencilSurface(&z)) && z){lastGalaxyDraw=GetTickCount64();z->Release();}
    }
};
bool ownsLayer(const ILayerPtr& layer, int slot){
    return slot != noLayer && Renderer.Layer(slot) == layer.get();
}

void releaseLayer(ILayerPtr& layer, int& slot){
    if(ownsLayer(layer, slot))Renderer.UnregisterLayer(slot);
    slot = noLayer;
    layer = nullptr;
}

void removeProbe(){
    releaseLayer(probe, probeSlot);
    lastGalaxyDraw = 0;
    quietSince = 0;
}

void ensureGalaxyProbe(){
    if(ownsLayer(probe, probeSlot))return;
    if(probeSlot != noLayer)removeProbe();
    if(!probe)probe = new GalaxyReady();
    probeSlot = stage_render::registerFirstFree(Renderer, probe.get(), galaxyProbeSlots);
}

bool ensureOverlay(){
    if(ownsLayer(overlay, overlaySlot))return true;
    if(!overlay)overlay = new StageOverlay();
    overlaySlot = stage_render::registerFirstFree(Renderer, overlay.get(), stage_render::overlaySlots);
    return overlaySlot != noLayer;
}

void frame(uint32_t,void*,void*){
    const auto now=GetTickCount64();auto mode=GameModeManager.GetActiveModeID();
    if(!ensureOverlay() && native_solar::stageLaunchPending())native_solar::syncOpeningUI(false);
    float dt=std::clamp(float(now-lastFrame)*.001f,0.f,.25f);lastFrame=now;
    game_window::attach();
    bool down[256]{},pressed[256]{};game_window::read(down,pressed);
    native_menu::updateSavedLoadingTitle(mode==kGGEMode,native_solar::stageLaunchPending());
    {
        const bool gallery=mode==kGGEMode && native_solar::stageLaunchPending() &&
            !native_menu::stageWheelOpen() && native_menu::ready();
        native_solar::update(down,pressed,dt,mode,gallery,tracing?directory/L"native-solar.tsv":fs::path{});
    }
    native_galaxy::update(down,pressed,dt,mode,native_solar::stageLaunchPending());
    // Native setup can replace the renderer's layers during this very update.
    if(native_solar::stageLaunchPending()){
        native_solar::syncOpeningUI(ensureOverlay());
    }
    if(mode!=kGGEMode){
        game_window::setMenuActive(false);
        if(probe)removeProbe();
        native_menu::remove();
        return;
    }

    ensureGalaxyProbe();
    // The initial logo video can report GGE before the galaxy graphics exist.
    // On return from our mode the GGE layout already exists even after a device reset.
    if(now-lastGalaxyDraw>galaxyDrawTimeoutMs)quietSince=0;
    else if(!quietSince)quietSince=now;
    const bool menuReady=quietSince && now-quietSince>=galaxyWarmupMs;
    // Preserve the wheel's Space button even if the galaxy probe goes
    // quiet while Steve covers the menu. It dispatches the accepted offer.
    if(!native_solar::stageLaunchPending() || !native_menu::stageWheelOpen())
        native_menu::update(menuReady);
    game_window::setMenuActive(menuReady && native_menu::available());
    if(native_solar::stageLaunchPending()){
        native_menu::takeEntry();
        return;
    }
    if(menuReady && native_menu::takeEntry()==native_menu::Entry::SolarStage){
        native_solar::armStageLaunch();
        native_solar::syncOpeningUI(ensureOverlay());
    }
}
void enableFloraShaderCompilation(){
    constexpr uint32_t fragmentCompilation=0x05FB85A3;
    // The hidden flora editor uses shader combinations absent from the stock cache.
    if(auto* properties=App::GetAppProperties())
        properties->SetProperty(fragmentCompilation,&App::Property().SetValueBool(true));
}
void init(){
    wchar_t path[MAX_PATH]{};
    if(SUCCEEDED(SHGetFolderPathW(nullptr,CSIDL_LOCAL_APPDATA,nullptr,0,path))){
        directory=fs::path(path)/L"SporeLivingPlanet";std::error_code error;
        fs::create_directories(directory,error);tracing=fs::exists(directory/L"e2e.flag",error);
    }
    native_solar::init(directory);
    native_galaxy::init(directory);
    MessageManager.AddHandler(frame,nullptr,App::kMsgAppUpdate);
}
void dispose(){
    native_galaxy::exit();
    galaxy_planet_native::removeTerrainMessageGuard();
    native_solar::removeSurfaceCameraGuard();
    native_solar::exit();
    native_menu::remove();game_window::detach();
    removeProbe();
    MessageManager.RemoveHandler(frame,App::kMsgAppUpdate);
    releaseLayer(overlay, overlaySlot);
}
}
BOOL WINAPI DllMain(HMODULE module,DWORD reason,LPVOID){
    if(reason==DLL_PROCESS_ATTACH){
        ModAPI::AddInitFunction(enableFloraShaderCompilation);
        ModAPI::AddPostInitFunction(init);
        ModAPI::AddDisposeFunction(dispose);
    }
    return TRUE;
}
