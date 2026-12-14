#include "scene.h"
#include "season_runtime.h"
#include "native_menu.h"
#include "native_solar.h"
#include "native_galaxy.h"
#include "galaxy_planet_native.h"
#include "game_window.h"
#include "terrain3d.h"
#include "fauna.h"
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
using namespace living;
namespace fs=std::filesystem;
namespace {
constexpr unsigned modeId=0x5ac701ae;
constexpr unsigned cameraId=0x5ac701af;
unsigned previousCamera=0;
int terrainSlot=-1;
ILayerPtr galaxyUI;
int galaxyUIFlags=0;
IEffectsWorldPtr galaxyEffects;
Swarm::SwarmState galaxyEffectState=Swarm::SwarmState::Active;
bool menuReady=false;
bool returningToGalaxy=false;
ULONGLONG quietSince=0;
ULONGLONG lastGalaxyDraw=0;
ILayerPtr probe;
int probeSlot=-1;
bool editor=false,autoSail=false,outward=false,surveySail=false,fast=false;
bool testProfile=false,hasSave=false,legacyHasSave=false,legacy=false;
int seasonSlot=1;
SeasonRuntime seasonRuntime;
float introAge=0;
int slot=1;
std::wstring notice;
ULONGLONG noticeUntil=0;
void say(const wchar_t* text){notice=text;noticeUntil=GetTickCount64()+4000;}
World world;
Scene scene;
bool active=false,hud=true,tracing=false;
float zoom=1,targetZoom=1;
int layerSlot=-1;
fs::path directory;
ULONGLONG lastFrame=0,lastReport=0,lastSave=0;
unsigned rendered=0;
bool previous[256]{};
fs::path savePath(){return directory/((testProfile?(fast?L"qa-fast-sector-":L"qa-sector-"):L"living-sector-")+std::to_wstring(slot)+L".sav");}
fs::path firstSeasonPath(){
    return directory/((testProfile?(fast?L"qa-fast-first-season-":L"qa-first-season-"):L"first-season-")
                      +std::to_wstring(seasonSlot)+L".sav");
}
bool checkpoint(){
    if(!legacy)return seasonRuntime.save(firstSeasonPath());
    auto dest=savePath(),tmp=dest;tmp+=L".tmp";
    std::ofstream out(tmp,std::ios::trunc);if(!out || !world.save(out))return false;
    out.close();return out && MoveFileExW(tmp.c_str(),dest.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
}
bool restore(){
    if(!legacy)return seasonRuntime.restore(firstSeasonPath());
    std::ifstream in(savePath());World replacement;
    if(!in || !replacement.load(in))return false;
    world=std::move(replacement);autoSail=false;return true;
}
void report(const char* event){
    if(!tracing)return;
    {
        std::ofstream f(directory/L"first-season-session.tsv",std::ios::app);
        f<<GetTickCount64()<<'\t'<<event<<'\t'<<active<<'\t'<<legacy<<'\t'<<rendered<<'\t'<<fast;
        for(int i=0;i<4;++i){
            float x=0,y=0,w=0,h=0;
            if(!active && native_menu::bounds(static_cast<native_menu::Entry>(i),x,y,w,h))
                f<<'\t'<<x+w*.5f<<','<<y+h*.5f;
            else f<<"\t-";
        }
        seasonRuntime.trace(f);
        f<<'\n';
    }
    float mx=0,my=0,mw=0,mh=0;
    bool menubutton=!active && native_menu::bounds(mx,my,mw,mh);
    const auto& c=world.communities[0];const auto& r=world.routes[world.target];auto other=world.communities[world.target];
    std::ofstream f(directory/L"sector-session.tsv",std::ios::app);
    f<<GetTickCount64()<<'\t'<<event<<'\t'<<active<<'\t'<<rendered<<'\t'<<world.clock<<'\t'<<world.objective()<<'\t'<<world.target
    <<'\t'<<world.selected<<'\t'<<c.shore<<'\t'<<world.targetDistance()<<'\t'<<world.contactAligned()<<'\t'<<world.docked
    <<'\t'<<world.adaptation<<'\t'<<world.dna<<'\t'<<world.party.active<<'\t'<<r.missions<<'\t'<<r.importsHome<<'\t'<<r.importsAway
    <<'\t'<<c.portWork<<'\t'<<other.portWork<<'\t'<<world.flight.active<<'\t'<<world.flight.progress<<'\t'<<r.deliveries
    <<'\t'<<world.history.size()<<'\t'<<fauna::visibleCount()<<'\t'<<fauna::animatedCount()<<'\t'<<scene.nativeSkin()<<'\t'<<zoom
    <<'\t'<<scene.focus<<'\t'<<editor<<'\t'<<world.flight.kind<<'\t'<<world.flight.amount<<'\t'<<testProfile<<'\t'<<fast
    <<'\t'<<world.water(0,0)<<'\t'<<c.destination<<'\t'<<c.roads<<'\t'<<c.food<<'\t'<<c.ore<<'\t'<<world.routes[1].charted<<'\t'<<world.routes[2].charted<<'\t'<<world.charter(1)<<'\t'<<world.charter(2)<<'\t'<<autoSail<<'\t'<<world.fieldStatus(world.target)<<'\t'<<scene.intro<<'\t'<<world.storm.coast<<'\t'<<world.storm.refuge<<'\t'<<world.rescueDistance()<<'\t'<<world.storm.evacuated<<'\t'<<world.storm.shielded<<'\t'<<world.storm.seeded<<'\t'<<world.storm.restored<<'\t'<<world.sunwardDistance()<<'\t'<<menubutton<<'\t'<<mx+mw*.5f<<'\t'<<my+mh*.5f<<'\t'<<world.storm.seedLoads<<'\t'<<world.storm.skiffTravel<<'\t'<<world.heat(0,world.selected)<<'\t'<<world.water(0,world.selected)<<'\t'<<world.assistance.progress<<'\t'<<world.assistanceReady()<<'\t'<<world.dockHome<<'\t'<<fauna::strayCount()<<'\n';
}
// Use the game's mixer so the user's in-game audio settings apply here too.
Audio::AudioTrack cueTrack=-1,environmentTrack=-1;
int lastEnvironment=-1;
void sound(int event){
    static const uint32_t assets[]={id("ui_ep1_terraform_select1"),id("ui_ep1_terraform_select2"),
        id("ui_ep1_terraform_commit_close1"),id("crg_to_tribe_musicb")};
    if(!Audio::AudioSystem::Get())return;
    if(cueTrack<0)cueTrack=Audio::CreateAudioTrack();
    if(cueTrack>=0)Audio::PlayAudio(assets[event],cueTrack);
}
void ambience(int environment){
    if(environment==lastEnvironment || !Audio::AudioSystem::Get())return;
    if(environmentTrack>=0){Audio::StopAudio(environmentTrack);environmentTrack=-1;}
    if(environment>=0){
        static const uint32_t assets[]={id("editor_ambience_scifi"),id("editor_ambience_forest"),id("editor_ambience_volcano")};
        environmentTrack=Audio::PlayAudio(assets[environment]);
        if(environmentTrack>=0)Audio::SetProperty(environmentTrack,Audio::kAudioVolume,.24f,0);
    }
    lastEnvironment=environment;
}
class Camera final:public App::DefaultCamera {
public:
    bool OnAttach(App::ICameraManager*) override{return true;}
    bool OnDeattach() override{return true;}
    void Update(int,App::cViewer* v) override {
        if(!v || !active)return;
        auto& c=legacy?scene.camera:seasonRuntime.orbit;
        auto vp=v->GetViewport();
        if(vp.Height){
            if(legacy){c.width=float(vp.Width);c.height=float(vp.Height);}
            else seasonRuntime.resize(float(vp.Width),float(vp.Height));
        }
        if(legacy){c.zoom=zoom;c.layout(world,scene.focus,editor);}
        Math::Vector3 eye{c.eye[0],c.eye[1],c.eye[2]},center{c.target[0],c.target[1],c.target[2]};
        v->SetNearPlane(legacy?.018f:.01f);v->SetFarPlane(130.f);
        v->SetAspectRatio(c.width/std::max(1.f,c.height));
        v->SetPerspectiveProjection(46.98f);
        v->SetCameraTransform(Transform().SetOffset(eye).SetRotation(Math::Matrix3::LookAt(eye,center,{c.up[0],c.up[1],c.up[2]})));
    }
};
class Layer final:public Graphics::ILayer{
    int refs=0;
    bool landscape;
public:
    explicit Layer(bool terrain=false):landscape(terrain){}
    int AddRef() override{return ++refs;}
    int Release() override{int n=--refs;if(!n)delete this;return n;}
    void DrawLayer(int,int,App::cViewer** viewers,Graphics::RenderStatistics&) override {
        auto d=Graphics::RenderUtils::GetDevice();
        if(landscape){
            if(active && (legacy?terrain3d::draw(d,world,scene.camera.view,scene.camera.projection):seasonRuntime.drawTerrain(d)))++rendered;
            return;
        }
        if(active && legacy)scene.drawHUD(d,world,editor,hud,GetTickCount64()<noticeUntil?notice:L"");
        else if(active)seasonRuntime.drawHud(d);
        else native_solar::draw(d,viewers?viewers[0]:nullptr);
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
class Mode final:public App::DefaultGameMode{
public:
    bool OnEnter() override {
        world=World{};active=true;hud=true;editor=autoSail=outward=false;notice.clear();scene.focus=0;scene.journal=false;zoom=targetZoom=1;
        std::error_code ec;
        if(legacy && fs::exists(savePath(),ec) && !restore()){active=false;report("invalid_save");return false;}
        scene.intro=world.clock<.01f?1:0;introAge=0;
        lastSave=GetTickCount64();rendered=0;
        scene.camera=Orbit{};scene.camera.layout(world,false,false);lastFrame=GetTickCount64();
        auto cm=GameModeManager.GetCameraManager();
        if(!cm){active=false;return false;}
        native_menu::remove();removeProbe();previousCamera=cm->GetActiveCameraID();
        cm->SetActiveCameraByID(cameraId);
        for(int i=8;i<=11;i++)if(!Renderer.Layer(i)){terrainSlot=i;break;}
        if(terrainSlot<0){active=false;cm->SetActiveCameraByID(previousCamera);return false;}
        Renderer.RegisterLayer(new Layer(true),terrainSlot);
        constexpr int ui=int(Graphics::LayerIndices::UI);
        galaxyUI=Renderer.Layer(ui);
        if(galaxyUI){
            for(int n=0;n<Renderer.NumLayers();n++){
                auto& entry=Renderer.LayerInfoAtIndex(n);if(entry.mIndex==ui)galaxyUIFlags=entry.mFlags;
            }
            Renderer.UnregisterLayer(ui);
        }
        game_window::setMenuActive(false);
        game_window::setStageActive(true);
        if(!legacy && Swarm::IEffectsManager::Get()){
            galaxyEffects=EffectsManager.DefaultWorld();
            if(galaxyEffects){
                galaxyEffectState=galaxyEffects->GetState();
                galaxyEffects->SetState(Swarm::SwarmState::Hidden);
            }
        }
        if(legacy){
            if(!fauna::enter())report("fauna-unavailable");
            fauna::update(world);
        }else if(!seasonRuntime.enter(firstSeasonPath())){
            report("invalid_save");
            active=false;
            OnExit();
            return false;
        }
        report("enter");return true;
    }
    void OnExit() override {
        if(active && !checkpoint())report("save_failed");
        if(legacy)legacyHasSave=fs::exists(savePath());else hasSave=fs::exists(firstSeasonPath());
        active=false;
        game_window::setStageActive(false);
        if(legacy)fauna::leave();else seasonRuntime.exit();
        if(galaxyEffects){galaxyEffects->SetState(galaxyEffectState);galaxyEffects=nullptr;}
        constexpr int ui=int(Graphics::LayerIndices::UI);
        if(galaxyUI && !Renderer.Layer(ui))Renderer.RegisterLayer(galaxyUI.get(),ui,galaxyUIFlags);
        galaxyUI=nullptr;galaxyUIFlags=0;menuReady=false;quietSince=0;
        returningToGalaxy=true;
        if(terrainSlot>=0){Renderer.UnregisterLayer(terrainSlot);terrainSlot=-1;}
        terrain3d::release();auto cm=GameModeManager.GetCameraManager();
        if(cm && previousCamera && previousCamera!=cameraId)cm->SetActiveCameraByID(previousCamera);
        ambience(-1);if(cueTrack>=0){Audio::StopAudio(cueTrack);cueTrack=-1;}report("exit");
    }
    bool OnMouseWheel(int delta,float,float,MouseState) override{
        if(legacy)targetZoom=std::clamp(targetZoom*(delta>0?1.35f:.74f),1.f,3.4f);
        return true;
    }
};
void updateControls(bool (&down)[256],bool (&pressed)[256],ScreenPoint p,float dt){
    if(pressed[VK_ESCAPE]){
        if(editor){editor=false;return;}if(scene.journal){scene.journal=false;return;}
        if(!checkpoint()){say(L"Не удалось сохранить сектор");report("save_failed");return;}
        GameModeManager.SetActiveMode(kGGEMode);return;
    }
    ambience(world.storm.active?2:targetZoom>1.5f && scene.focus<2?1:0);
    if(scene.intro){
        if(pressed[VK_RETURN]){scene.intro=0;introAge=0;sound(2);}
        else {
            introAge+=dt;int chapter=1+int(introAge/6.0f);
            if(chapter>3){scene.intro=0;sound(2);}else {
                scene.intro=chapter;scene.focus=chapter==2?1:0;
                targetZoom=chapter==3?2.0f:1.f;zoom+=(targetZoom-zoom)*(1-std::exp(-dt*1.4f));
                scene.camera.yaw=wrap(scene.camera.yaw+dt*.09f);scene.camera.zoom=zoom;
                scene.camera.layout(world,scene.focus,false);fauna::update(world);return;
            }
        }
        scene.focus=0;scene.camera.yaw=-1.36f;zoom=targetZoom=1.f;
    }
    if(pressed['H'])hud=!hud;
    if(pressed['J']){scene.journal=!scene.journal;scene.journalOffset=0;}
    if(scene.journal){
        int step=int(pressed[VK_UP])-int(pressed[VK_DOWN]);
        scene.journalOffset=std::clamp(scene.journalOffset+step*5,0,std::max(0,int(world.history.size())-6));
    }
    if(pressed['Z']){
        targetZoom=targetZoom>1.1f?1.f:3.4f;scene.camera.followResident=targetZoom>1.1f;
    }
    if(pressed['L']){scene.camera.followResident=!scene.camera.followResident;targetZoom=3.4f;if(scene.focus>=2)scene.focus=0;}
    if(pressed['V']){
        if(world.storm.active && !world.storm.shielded)scene.focus=scene.focus==3?0:3;
        else scene.focus=(world.party.active||world.flight.active)?(scene.focus==0?2:scene.focus==2?1:0):(scene.focus==0?1:0);
    }
    if(scene.focus==3 && (!world.storm.active || world.storm.shielded))scene.focus=0;
    if(scene.focus==2 && !world.party.active && !world.flight.active)scene.focus=0;
    zoom+=(targetZoom-zoom)*(1-std::exp(-dt*7));
    static ScreenPoint last{};
    if(down[VK_RBUTTON] && !pressed[VK_RBUTTON]){
        scene.camera.yaw=wrap(scene.camera.yaw-(p.x-last.x)*.008f);
        scene.camera.pitch=std::clamp(scene.camera.pitch+(p.y-last.y)*.006f,-1.2f,1.3f);
    }
    last=p;
    scene.camera.yaw=wrap(scene.camera.yaw+(int(down[VK_RIGHT])-int(down[VK_LEFT]))*dt*1.55f);
    scene.camera.pitch=std::clamp(scene.camera.pitch+(int(down[VK_UP])-int(down[VK_DOWN]))*dt*1.1f,-1.2f,1.3f);
    int ui=(hud||editor)?scene.hitButton(p,editor):0;
    if(ui && down[VK_LBUTTON])down[ui]=true;
    if(ui && pressed[VK_LBUTTON])pressed[ui]=true;
    if(pressed['M']){
        if(world.adaptation)say(L"Орган уже вырос");
        else if(world.dna<25)say(L"Переселение на новый берег даст 25 ДНК");
        else editor=!editor;
    }
    if(editor){
        if((pressed['1']||pressed['2']) && world.evolve(pressed['1']?1:2)){editor=false;sound(2);report("evolved");}
        return;
    }
    if(pressed[VK_F6]){if(restore()){say(L"Сектор восстановлен");report("restored");}else say(L"Сохранение недоступно");}
    if(pressed[VK_TAB]){world.cycleTarget();autoSail=false;}
    for(int i=0;i<4;i++)if(pressed['1'+i]){scene.camera.followResident=false;world.select(i);if(down[VK_SHIFT])world.call(i);}
    if(pressed[VK_LBUTTON] && !ui && scene.focus==0){int i=scene.camera.hitCoast(world,p);if(i>=0)world.select(i);}
    if(pressed['C'] && !world.call(world.selected))say(L"Для дороги нужен пригодный берег и свободные разведчики");
    if(pressed['R']||pressed['T']){world.climate(pressed['T']);sound(0);}
    if(pressed['W'] || pressed['S']){
        bool survey=pressed['S'];autoSail=!autoSail || survey!=surveySail;
        surveySail=survey;outward=survey && world.targetDistance()<7.4f;
    }
    if(down['A']||down['D']||pressed[VK_SPACE]||world.docked)autoSail=false;
    if(pressed['B']){
        if(world.bridge()){autoSail=false;sound(2);report("contact");}
        else say(L"Соедини заселённые берега вблизи соседа");
    }
    for(int i=0;i<3;i++)if(pressed["EFG"[i]]){
        if((i==2 && world.storm.active && !world.storm.shielded) || (i==0 && (world.objective()==13||world.objective()==14))){
            if(world.relief(i)){autoSail=false;sound(2);report("relief");}
            else say(i==2?L"Подведи планету ближе к научному кораблю":L"Выбери промёрзший порт и верни ему тепло и воду");
        }else if(world.expedition(i)){sound(0);report("expedition");}
        else if(!world.assistancePending())say(world.party.active?L"Дождись прибытия каравана":L"Для переправы нужен мост и груз на складе");
    }
    if(pressed['X'] && !world.separate())say(world.assistancePending()?L"Заверши помощь соседу":L"Дождись завершения переправы");
    bool won=world.complete();bool assisting=world.assistancePending();size_t before=world.history.size();
    float remaining=dt*(fast?18.f:1.f);
    while(remaining>0){
        float t=std::min(.08f,remaining);remaining-=t;
        world.turn((int(down['D'])-int(down['A']))*t*1.8f);
        bool rescue=world.storm.active && !world.storm.shielded && !surveySail;
        bool current=world.objective()==13 && !surveySail;
        if(autoSail && (surveySail?(outward?world.targetDistance()>=7.4f:world.targetDistance()<=7.4f):rescue?world.rescueDistance()<1.65f:current?world.sunwardDistance()<2.65f:world.targetDistance()<world.contactRange()-.16f))autoSail=false;
        if(down['Q'] && !autoSail && !rescue && !current && !world.docked && world.withinContactRange())
            world.select(world.communities[0].shore);
        if(down['Q']||autoSail){
            float aim=rescue?world.rescueBearing():current?world.sunwardBearing():world.targetBearing();
            if(autoSail && outward)aim+=pi;
            if(!autoSail)aim-=world.selected*pi/2;
            world.turn(std::clamp(wrap(aim-world.angle),-2.5f*t,2.5f*t));
        }
        if(down[VK_SPACE] && world.assistancePending())world.driveAssistance(t);
        else if(autoSail || down[VK_SPACE])world.stroke();
        world.tick(t);
    }
    if(assisting && !world.assistancePending() && world.assisted(world.target)){
        sound(2);
        say(world.adaptation==1?L"Соседний берег оттаял. Его инженеры открыли порт":L"Все три группы на берегу. Инженеры открыли порт");
        report("assisted");
    }
    if(!won && world.complete()){
        sound(3);
        auto& arrival=world.history.back();
        if(arrival.type==Arrival){
            scene.focus=arrival.to==0?0:1;
            if(arrival.to)world.target=arrival.to;
            int berth=world.communities[arrival.to].portShore;
            if(!arrival.to && berth>=0)world.select(berth);
            scene.camera.followResident=false;
            notice=std::wstring(L"Первый рейс завершён. В порту выгружено ")+std::to_wstring(arrival.amount)+(arrival.kind==1?L" ед. провизии":L" ед. руды");
            noticeUntil=GetTickCount64()+9500;
        }
        targetZoom=2.7f;report("arrived");
    }
    if(before!=world.history.size() || GetTickCount64()-lastSave>5000){
        if(!checkpoint()){report("save_failed");say(L"Не удалось записать сохранение");}
        lastSave=GetTickCount64();
    }
    scene.camera.zoom=zoom;scene.camera.layout(world,scene.focus,editor);fauna::update(world);
}
void frame(uint32_t,void*,void*){
    const auto now=GetTickCount64();auto mode=GameModeManager.GetActiveModeID();
    if(layerSlot>=0 && !Renderer.Layer(layerSlot))layerSlot=-1;
    if(layerSlot<0){for(int i=38;i>=34;i--)if(!Renderer.Layer(i)){layerSlot=i;Renderer.RegisterLayer(new Layer(),i);break;}}
    float dt=std::clamp(float(now-lastFrame)*.001f,0.f,.25f);lastFrame=now;
    game_window::attach();
    bool down[256]{},pressed[256]{};game_window::read(down,pressed);
    native_menu::updateSavedLoadingTitle(mode==kGGEMode,native_solar::stageLaunchPending());
    if(mode!=modeId){
        const bool gallery=mode==kGGEMode && native_solar::stageLaunchPending() &&
            !native_menu::stageWheelOpen() && native_menu::ready();
        native_solar::update(down,pressed,dt,mode,gallery,tracing?directory/L"native-solar.tsv":fs::path{});
    }
    native_galaxy::update(down,pressed,dt,mode,mode==modeId || native_solar::stageLaunchPending());
    if(mode!=modeId && mode!=kGGEMode){
        game_window::setMenuActive(false);
        if(probe)removeProbe();native_menu::remove();menuReady=false;returningToGalaxy=false;return;
    }
    auto p=game_window::pointer();
    if(mode==kGGEMode){
        if(!probe || probeSlot<0 || Renderer.Layer(probeSlot)!=probe.get()){
            removeProbe();for(int i:{11,14,15,9,8})if(!Renderer.Layer(i)){
                probeSlot=i;probe=new GalaxyReady();Renderer.RegisterLayer(probe.get(),i);break;}
        }
        // The initial logo video can report GGE before the galaxy graphics exist.
        // On return from our mode the GGE layout already exists even after a device reset.
        if(!returningToGalaxy && now-lastGalaxyDraw>750)quietSince=0;
        else if(!quietSince)quietSince=now;
        menuReady=quietSince && now-quietSince>=2200;
        native_menu::update(menuReady,hasSave,legacyHasSave);
        game_window::setMenuActive(menuReady && native_menu::available());
        if(native_solar::stageLaunchPending()){
            native_menu::takeEntry();
            return;
        }
        if(menuReady && pressed[VK_F9])native_menu::shortcut(native_menu::Entry::NewGame);
        if(menuReady && pressed[VK_F8])native_menu::shortcut(hasSave?native_menu::Entry::Continue:native_menu::Entry::NewGame);
        const auto entry=native_menu::takeEntry();
        if(menuReady && entry!=native_menu::Entry::None){
            if(entry==native_menu::Entry::SolarStage){
                native_solar::armStageLaunch();
                return;
            }
            legacy=entry==native_menu::Entry::Legacy;
            if(entry==native_menu::Entry::NewGame)while(fs::exists(firstSeasonPath()))++seasonSlot;
            returningToGalaxy=false;
            GameModeManager.SetActiveMode(modeId);
            return;
        }
    }else if(active && legacy){
        const auto input=game_window::takePointerInput();
        if(input.wheel)targetZoom=std::clamp(targetZoom*std::pow(1.35f,input.wheel),1.f,3.4f);
        updateControls(down,pressed,{p.x,p.y},dt);
    }else if(active){
        if(pressed[VK_ESCAPE]){
            if(!checkpoint()){report("save_failed");return;}
            GameModeManager.SetActiveMode(kGGEMode);
            return;
        }
        if(pressed[VK_F6]){
            if(restore())report("restored");else report("invalid_save");
        }
        const auto before=seasonRuntime.state();
        const bool captainWasRescued=seasonRuntime.captainRescued();
        bool changed=seasonRuntime.step(down,pressed,game_window::takePointerInput(),dt,fast?18.f:1.f);
        const auto after=seasonRuntime.state();
        ambience(after.chapter==season::Chapter::Flood?2:1);
        constexpr int advanceCue=2,completionCue=3;
        const bool completed=after.evolution?
            before.voyage!=after.voyage && after.voyage==season::Voyage::Rescued:
            before.chapter!=after.chapter && after.chapter==season::Chapter::Epilogue;
        if(completed || (!captainWasRescued && seasonRuntime.captainRescued()))sound(completionCue);
        else if(seasonRuntime.directFlight() && changed)sound(advanceCue);
        else if(before.chapter!=after.chapter || before.voyage!=after.voyage)sound(advanceCue);
        else if(before.organ!=after.organ || before.refugeResidents!=after.refugeResidents)sound(2);
        else if(!before.moving && after.moving)sound(0);
        if(changed || now-lastSave>5000){
            if(!checkpoint())report("save_failed");
            lastSave=now;
        }
    }
    if(tracing && now-lastReport>=250){lastReport=now;report(active?"play":menuReady?"menu":"loading");}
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
        fs::create_directories(directory,error);tracing=fs::exists(directory/L"e2e.flag",error);testProfile=tracing && fs::exists(directory/L"sector-test.flag",error);
    }
    fast=testProfile && fs::exists(directory/L"sector-fast.flag");
    while(fs::exists(savePath()))++slot;
    if(slot>1)--slot;
    legacyHasSave=fs::exists(savePath());
    while(fs::exists(firstSeasonPath()))++seasonSlot;
    if(seasonSlot>1)--seasonSlot;
    hasSave=fs::exists(firstSeasonPath());
    GameModeManager.GetCameraManager()->PutCamera(cameraId,new Camera(),u"LivingPlanetOrbit");
    native_solar::init(directory);
    native_galaxy::init(directory);
    GameModeManager.AddGameMode(new Mode(),modeId,"LivingPlanet");
    MessageManager.AddHandler(frame,nullptr,App::kMsgAppUpdate);
    report("loaded");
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
    scene.release();report("closed");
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
