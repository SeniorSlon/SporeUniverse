#include "native_menu.h"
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
int layerSlot=-1, probeSlot=-1;
ILayerPtr probe;
ULONGLONG quietSince=0,lastGalaxyDraw=0,lastFrame=0;
fs::path directory;
bool tracing=false;
class Layer final:public Graphics::ILayer{
    int refs=0;
public:
    int AddRef() override{return ++refs;}
    int Release() override{int n=--refs;if(!n)delete this;return n;}
    void DrawLayer(int,int,App::cViewer** viewers,Graphics::RenderStatistics&) override {
        auto d=Graphics::RenderUtils::GetDevice();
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
void removeProbe(){
    if(probe && probeSlot>=0 && Renderer.Layer(probeSlot)==probe.get())Renderer.UnregisterLayer(probeSlot);
    probe=nullptr;probeSlot=-1;lastGalaxyDraw=0;quietSince=0;
}
void frame(uint32_t,void*,void*){
    const auto now=GetTickCount64();auto mode=GameModeManager.GetActiveModeID();
    if(layerSlot>=0 && !Renderer.Layer(layerSlot))layerSlot=-1;
    if(layerSlot<0){for(int i=38;i>=34;i--)if(!Renderer.Layer(i)){layerSlot=i;Renderer.RegisterLayer(new Layer(),i);break;}}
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
    if(mode!=kGGEMode){
        game_window::setMenuActive(false);
        if(probe)removeProbe();native_menu::remove();return;
    }

    if(mode==kGGEMode){
        if(!probe || probeSlot<0 || Renderer.Layer(probeSlot)!=probe.get()){
            removeProbe();for(int i:{11,14,15,9,8})if(!Renderer.Layer(i)){
                probeSlot=i;probe=new GalaxyReady();Renderer.RegisterLayer(probe.get(),i);break;}
        }
        // The initial logo video can report GGE before the galaxy graphics exist.
        // On return from our mode the GGE layout already exists even after a device reset.
        if(now-lastGalaxyDraw>750)quietSince=0;
        else if(!quietSince)quietSince=now;
        const bool menuReady=quietSince && now-quietSince>=2200;
        native_menu::update(menuReady);
        game_window::setMenuActive(menuReady && native_menu::available());
        if(native_solar::stageLaunchPending()){
            native_menu::takeEntry();
            return;
        }
        if(menuReady && native_menu::takeEntry()==native_menu::Entry::SolarStage)
            native_solar::armStageLaunch();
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
    if(layerSlot>=0)Renderer.UnregisterLayer(layerSlot);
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
