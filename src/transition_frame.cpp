#include "transition_frame.h"
#include "transition_policy.h"
#include <fstream>
#include <wrl/client.h>
#include <detours.h>
#include <mutex>
namespace transition_frame {
using Microsoft::WRL::ComPtr;
using Show=HRESULT (WINAPI*)(IDirect3DDevice9*,const RECT*,const RECT*,HWND,const RGNDATA*);
using Resize=HRESULT (WINAPI*)(IDirect3DDevice9*,D3DPRESENT_PARAMETERS*);
static Show show=nullptr;
static Resize resize=nullptr;
static IDirect3DDevice9* game=nullptr;
static std::mutex lock;
static FramePolicy policy;
static std::uint64_t revision=0;
static ComPtr<IDirect3DSurface9> frame;
static unsigned animated=0,animationErrors=0;
static unsigned copied=0,shown=0,held=0,failed=0,lastShown=0;
static std::filesystem::path logFile;
// Only cache complete prologue frames. Never retain a surface across a device reset.
static void clear(){
    ++revision;
    policy.clear();
    frame.Reset();
    if(copied || failed){
        std::ofstream(logFile,std::ios::app)<<"transition captured="<<copied<<" presented="<<shown
            <<" repeated="<<held<<" animated="<<animated<<" animationErrors="<<animationErrors<<" failed="<<failed<<'\n';
        copied=shown=held=failed=lastShown=animated=animationErrors=0;
    }
}
void beginApproach(){
    std::lock_guard<std::mutex> guard(lock);
    std::ofstream(logFile,std::ios::app)<<"meeting captured="<<copied<<" presented="<<shown
        <<" repeated="<<held<<" animated="<<animated<<" animationErrors="<<animationErrors<<" failed="<<failed<<'\n';
    policy.beginApproach();
    ++revision;
    copied=shown=held=failed=lastShown=animated=animationErrors=0;
}
bool primed(){
    std::lock_guard<std::mutex> guard(lock);
    return policy.approachReady();
}
void end(){
    std::lock_guard<std::mutex> guard(lock);
    clear();
}
void drawPage(){
    std::lock_guard<std::mutex> guard(lock);
    if(!policy.hasPage()){
        policy.beginPage();
        ++revision;
    }
}
bool pageShown(){
    std::lock_guard<std::mutex> guard(lock);
    return !game || policy.pageShown();
}
static HRESULT WINAPI onResize(IDirect3DDevice9* d,D3DPRESENT_PARAMETERS* p){
    if(d==game){
        std::lock_guard<std::mutex> guard(lock);
        frame.Reset();
        ++revision;
        policy.resetDevice();
    }
    return resize(d,p);
}
static bool drawLoading(IDirect3DDevice9* d,IDirect3DSurface9* back){
    D3DSURFACE_DESC desc{};
    if(FAILED(back->GetDesc(&desc)) || desc.Width<200 || desc.Height<120)return false;
    const auto now=GetTickCount64();
    // Present can run outside BeginScene/EndScene. ColorFill draws scanlines
    // directly into the back buffer without changing the game's shader state.
    for(int i=loadingDotCount-1; i>=0; --i){
        const auto dot=loadingDot(desc.Width,desc.Height,now,i);
        const auto color=D3DCOLOR_XRGB(210-16*i,255-13*i,255-10*i);
        for(int y=-dot.r;y<=dot.r;++y){
            const int dx=int(std::sqrt(float(dot.r*dot.r-y*y)));
            RECT line{dot.x-dx,dot.y+y,dot.x+dx+1,dot.y+y+1};
            if(FAILED(d->ColorFill(back,&line,color)))return false;
        }
    }
    return true;
}
// The stock loader can present without another mod draw. Animate at presentation time.
static HRESULT WINAPI onShow(IDirect3DDevice9* d,const RECT* src,const RECT* dst,HWND wnd,const RGNDATA* dirty){
    bool submitted=false,directPage=false;
    std::uint64_t submittedRevision=0;
    if(d==game){
        std::lock_guard<std::mutex> guard(lock);
        directPage=policy.hasPage() && !policy.pageShown();
        submittedRevision=revision;
        if(frame && policy.show(GetTickCount64())){
            ComPtr<IDirect3DSurface9> back;
            if(SUCCEEDED(d->GetBackBuffer(0,0,D3DBACKBUFFER_TYPE_MONO,&back)) &&
               SUCCEEDED(d->StretchRect(frame.Get(),nullptr,back.Get(),nullptr,D3DTEXF_NONE))){
                submitted=true;
                if(policy.hasApproachFrame()){
                    if(drawLoading(d,back.Get()))++animated;
                    else ++animationErrors;
                }
            }else ++failed;
        }
    }
    // Present may pump window messages. Never hold our lock across it or
    // credit a reset device or a new scene with the previous presentation.
    const auto result=show(d,src,dst,wnd,dirty);
    if(submitted || directPage){
        std::lock_guard<std::mutex> guard(lock);
        if(revision==submittedRevision){
            policy.presented(SUCCEEDED(result));
            if(!submitted)return result;
            if(SUCCEEDED(result)){
                ++shown;
                if(lastShown==copied)++held;
                lastShown=copied;
            }else ++failed;
        }
    }
    return result;
}
static bool configure(bool enable){
    if(DetourTransactionBegin()!=NO_ERROR)return false;
    auto apply=enable?DetourAttach:DetourDetach;
    if(DetourUpdateThread(GetCurrentThread())!=NO_ERROR ||
       apply(reinterpret_cast<PVOID*>(&show),reinterpret_cast<PVOID>(onShow))!=NO_ERROR ||
       apply(reinterpret_cast<PVOID*>(&resize),reinterpret_cast<PVOID>(onResize))!=NO_ERROR){
        DetourTransactionAbort();
        return false;
    }
    return DetourTransactionCommit()==NO_ERROR;
}
void start(IDirect3DDevice9* d,const std::filesystem::path& path){
    if(!d || game)return;
    logFile=path;
    // COM vtable order in d3d9.h, counting IUnknown's three entries from zero.
    // Reset must release our default-pool surface before Spore resizes the device.
    constexpr int resetMethod = 16;
    constexpr int presentMethod = 17;
    const auto methods=*reinterpret_cast<void***>(d);
    resize=reinterpret_cast<Resize>(methods[resetMethod]);
    show=reinterpret_cast<Show>(methods[presentMethod]);
    if(configure(true))game=d;
    std::ofstream(logFile,std::ios::app)<<"transition enabled="<<(game!=nullptr)<<'\n';
}
void stop(){
    end();
    if(game && configure(false))game=nullptr;
}
void capture(IDirect3DDevice9* d){
    if(!d || d!=game)return;
    std::lock_guard<std::mutex> guard(lock);
    ComPtr<IDirect3DSurface9> color;
    D3DSURFACE_DESC desc{};
    if(FAILED(d->GetRenderTarget(0,&color)) || FAILED(color->GetDesc(&desc)))return;
    if(!frame && FAILED(d->CreateRenderTarget(desc.Width,desc.Height,desc.Format,
            D3DMULTISAMPLE_NONE,0,FALSE,&frame,nullptr))){++failed;return;}
    if(FAILED(d->StretchRect(color.Get(),nullptr,frame.Get(),nullptr,D3DTEXF_NONE))){++failed;return;}
    policy.capture(GetTickCount64(),true);
    ++revision;
    ++copied;
}
}
