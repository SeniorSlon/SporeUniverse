#include "game_window.h"
#include "native_menu.h"
#include "native_galaxy.h"
#include <commctrl.h>
#include <windowsx.h>
#include <array>
#include <string>
#include <fstream>
#include <algorithm>
#include <wrl/client.h>
using Microsoft::WRL::ComPtr;
namespace game_window {
namespace {
HWND canvas=nullptr;bool keys[256]{},edges[256]{};
bool stageActive=false,menuActive=false,menuPress=false,universePress=false,nativeHistoryPress=false;
PointerInput input{};
bool trackingLeave=false;
bool middleOrbit=false;
#ifdef SPORE_ENTRY_PROBE
Position menuClick{};
bool menuClickPending=false;
#endif
constexpr UINT nativeZoomMessage=WM_APP+0x51b;
constexpr UINT nativeCancelMessage=WM_APP+0x51c;

void rememberPointer(HWND wnd,LONG x,LONG y){
 RECT client{};
 if(GetClientRect(wnd,&client)){
    input.clientWidth=client.right-client.left;
    input.clientHeight=client.bottom-client.top;
    POINT point{x,y};
    input.inside=PtInRect(&client,point)!=FALSE;
 }else input.inside=false;
 input.position={float(x),float(y)};
}
void resetControls(HWND wnd){
 const bool ownedCapture=input.dragging || input.leftDown || menuPress || universePress;
 std::fill(std::begin(keys),std::end(keys),false);
 std::fill(std::begin(edges),std::end(edges),false);
 input.dragging=false;
 input.clicked=input.released=input.leftDown=false;
 input.deltaX=input.deltaY=input.wheel=0;
 menuPress=universePress=nativeHistoryPress=false;
 native_galaxy::cancelPointer();
 native_menu::cancelPointer();
 if(ownedCapture && wnd && GetCapture()==wnd)ReleaseCapture();
}
LRESULT CALLBACK events(HWND wnd,UINT msg,WPARAM key,LPARAM param,UINT_PTR,DWORD_PTR){
 if(msg==nativeZoomMessage)return DefSubclassProc(wnd,WM_MOUSEWHEEL,key,param);
 if(msg==nativeCancelMessage){
    const auto scan=MapVirtualKeyW(VK_ESCAPE,MAPVK_VK_TO_VSC);
    const LPARAM down=1|(scan<<16);
    DefSubclassProc(wnd,WM_KEYDOWN,VK_ESCAPE,down);
    return DefSubclassProc(wnd,WM_KEYUP,VK_ESCAPE,down|0xc0000000);
 }
 const bool move=msg==WM_MOUSEMOVE;
 const bool leftDown=msg==WM_LBUTTONDOWN || msg==WM_LBUTTONDBLCLK;
 const bool leftUp=msg==WM_LBUTTONUP;
 const bool rightDown=msg==WM_RBUTTONDOWN || msg==WM_RBUTTONDBLCLK ||
    ((msg==WM_MBUTTONDOWN || msg==WM_MBUTTONDBLCLK) && native_galaxy::chartActive());
 const bool middleUp=msg==WM_MBUTTONUP && middleOrbit;
 if((msg==WM_MBUTTONDOWN || msg==WM_MBUTTONDBLCLK) && rightDown)middleOrbit=true;
 if(middleUp || msg==WM_CAPTURECHANGED || msg==WM_KILLFOCUS || msg==WM_CANCELMODE)middleOrbit=false;
 // A two-button drag ends only when the last participating button is released.
 if((msg==WM_RBUTTONUP && middleOrbit) || (middleUp && (key&MK_RBUTTON)))return 0;
 const bool rightUp=msg==WM_RBUTTONUP || middleUp;
 if(move || leftDown || leftUp || msg==WM_MOUSEWHEEL || msg==WM_KEYDOWN)
    native_galaxy::restoreFloraBuildInput();
 if(leftUp && nativeHistoryPress){
    nativeHistoryPress=false;
    return DefSubclassProc(wnd,msg,key,param);
 }
 if((leftDown || leftUp || rightDown || rightUp || move || msg==WM_MOUSEWHEEL ||
     msg==WM_KEYDOWN || msg==WM_KEYUP || msg==WM_CHAR) && native_galaxy::historyUsesNativeInput()){
    if(leftDown)nativeHistoryPress=true;
    return DefSubclassProc(wnd,msg,key,param);
 }
 if(move || leftDown || leftUp || rightDown || rightUp){
    auto previous=input.position;
    rememberPointer(wnd,GET_X_LPARAM(param),GET_Y_LPARAM(param));
#ifdef SPORE_ENTRY_PROBE
    if(leftDown && !stageActive && !menuActive && input.inside){
        menuClick=input.position;
        menuClickPending=true;
    }
#endif
    if(move && universePress)native_galaxy::dragChart(input.position.x,input.position.y,input.clientWidth,input.clientHeight);
    if(stageActive && input.dragging && (move || rightUp)){
        input.deltaX+=input.position.x-previous.x;
        input.deltaY+=input.position.y-previous.y;
    }
    if(input.inside && !trackingLeave){
        TRACKMOUSEEVENT track{sizeof(track),TME_LEAVE,wnd,0};
        trackingLeave=TrackMouseEvent(&track)!=FALSE;
    }
 }
 if(leftDown && native_galaxy::pointerDown(input.position.x,input.position.y,input.clientWidth,input.clientHeight)){
    universePress=true;
    SetCapture(wnd);
    return 0;
 }
 if(leftUp && universePress){
    universePress=false;
    native_galaxy::pointerUp(input.position.x,input.position.y,input.clientWidth,input.clientHeight);
    if(GetCapture()==wnd)ReleaseCapture();
    return 0;
 }
 if(menuActive && !stageActive && (leftDown || leftUp)){
    if(leftDown && native_menu::pointerDown(input.position.x,input.position.y,input.clientWidth,input.clientHeight)){
        menuPress=true;
        SetCapture(wnd);
        return 0;
    }
    if(leftUp && menuPress){
        menuPress=false;
        native_menu::pointerUp(input.position.x,input.position.y,input.clientWidth,input.clientHeight);
        if(GetCapture()==wnd)ReleaseCapture();
        return 0;
    }
 }
 if(stageActive && (leftDown || leftUp || rightDown || rightUp)){
    const int button=(leftDown || leftUp)?VK_LBUTTON:VK_RBUTTON;
    const bool down=leftDown || rightDown;
    if(down && !keys[button]){
        edges[button]=true;
        if(leftDown && input.inside){input.click=input.position;input.clicked=true;input.leftDown=true;SetCapture(wnd);}
    }
    keys[button]=down;
    if(leftUp && input.leftDown){
        input.leftDown=false;
        if(input.inside){input.release=input.position;input.released=true;}
        if(!input.dragging && GetCapture()==wnd)ReleaseCapture();
    }
    if(rightDown && input.inside){
        input.dragging=true;
        SetCapture(wnd);
    }
    if(rightUp){
        input.dragging=false;
        if(!input.leftDown && GetCapture()==wnd)ReleaseCapture();
    }
    return 0;
 }
 if(stageActive && msg==WM_MOUSEWHEEL){
    POINT p{GET_X_LPARAM(param),GET_Y_LPARAM(param)};
    if(ScreenToClient(wnd,&p)){
        rememberPointer(wnd,p.x,p.y);
        if(input.inside){
            input.wheelPosition=input.position;
            input.wheel+=float(GET_WHEEL_DELTA_WPARAM(key))/WHEEL_DELTA;
        }
    }
    return 0;
 }
 if(msg==WM_MOUSELEAVE)trackingLeave=input.inside=false;
 if(msg==WM_KILLFOCUS || msg==WM_CANCELMODE){
    resetControls(wnd);
    trackingLeave=input.inside=false;
 }
 if(msg==WM_CAPTURECHANGED && (input.dragging || input.leftDown || menuPress || universePress)){
    input.dragging=false;
    input.deltaX=input.deltaY=0;
    keys[VK_RBUTTON]=false;
    keys[VK_LBUTTON]=input.leftDown=false;
    menuPress=universePress=false;
    native_galaxy::cancelPointer();
    native_menu::cancelPointer();
 }
 if(key<256 && (msg==WM_KEYDOWN||msg==WM_KEYUP)){
   if(msg==WM_KEYDOWN && !keys[key])edges[key]=true;
   keys[key]=msg==WM_KEYDOWN;
   // Do not send gameplay keys on to the galaxy screen or its account dialogs.
   if(stageActive && (key==VK_ESCAPE || key==VK_RETURN || key==VK_SPACE || key==VK_TAB || key==VK_DELETE || key==VK_SHIFT ||
       (key>='0' && key<='Z') || (key>=VK_LEFT && key<=VK_DOWN) || key==VK_F6))return 0;
 }
 if(stageActive && msg==WM_CHAR){native_galaxy::textInput(wchar_t(key));return 0;}
 if(msg==WM_NCDESTROY){resetControls(wnd);RemoveWindowSubclass(wnd,events,1);canvas=nullptr;input={};trackingLeave=false;}
 return DefSubclassProc(wnd,msg,key,param);
}
BOOL CALLBACK locate(HWND wnd,LPARAM){
 DWORD pid=0;auto thread=GetWindowThreadProcessId(wnd,&pid);
 if(pid!=GetCurrentProcessId() || thread!=GetCurrentThreadId())return TRUE;
 wchar_t cls[64]{};GetClassNameW(wnd,cls,64);
 if(wcscmp(cls,L"Canvas")==0 && SetWindowSubclass(wnd,events,1,0)){canvas=wnd;return FALSE;}return TRUE;
}
bool bmp(IDirect3DDevice9* d,const std::filesystem::path& file){
 ComPtr<IDirect3DSurface9> target,resolved,copy;
 if(FAILED(d->GetRenderTarget(0,&target)))return false;
 D3DSURFACE_DESC desc{};target->GetDesc(&desc);
 if(desc.Format!=D3DFMT_X8R8G8B8 && desc.Format!=D3DFMT_A8R8G8B8)return false;
 if(desc.MultiSampleType!=D3DMULTISAMPLE_NONE){
   if(FAILED(d->CreateRenderTarget(desc.Width,desc.Height,desc.Format,D3DMULTISAMPLE_NONE,0,FALSE,&resolved,nullptr)) ||
      FAILED(d->StretchRect(target.Get(),nullptr,resolved.Get(),nullptr,D3DTEXF_NONE)))return false;
 }else resolved=target;
 if(FAILED(d->CreateOffscreenPlainSurface(desc.Width,desc.Height,desc.Format,D3DPOOL_SYSTEMMEM,&copy,nullptr)) ||
    FAILED(d->GetRenderTargetData(resolved.Get(),copy.Get())))return false;
 D3DLOCKED_RECT bits{};if(FAILED(copy->LockRect(&bits,nullptr,D3DLOCK_READONLY)))return false;
 BITMAPFILEHEADER head{};BITMAPINFOHEADER info{};
 head.bfType=0x4d42;head.bfOffBits=sizeof(head)+sizeof(info);head.bfSize=head.bfOffBits+desc.Width*desc.Height*4;
 info.biSize=sizeof(info);info.biWidth=desc.Width;info.biHeight=-int(desc.Height);info.biPlanes=1;info.biBitCount=32;
 std::ofstream out(file,std::ios::binary|std::ios::trunc);
 out.write((const char*)&head,sizeof(head));out.write((const char*)&info,sizeof(info));
 for(UINT i=0;i<desc.Height;i++)out.write((const char*)bits.pBits+bits.Pitch*i,desc.Width*4);
 copy->UnlockRect();out.close();return bool(out);
}
}
#ifdef SPORE_CORE_PLAYTEST
bool captureTestLayer(IDirect3DDevice9* device,const std::filesystem::path& file){return bmp(device,file);}
#endif
#ifdef SPORE_ENTRY_PROBE
bool takeMenuClick(Position& click){
    if(!menuClickPending)return false;
    click=menuClick;
    menuClickPending=false;
    return true;
}
#endif
Position pointer(){return trackingLeave && input.inside?input.position:Position{-1.f,-1.f};}
Position clientSize(){
 RECT bounds{};
 if(canvas && GetClientRect(canvas,&bounds))return {float(bounds.right-bounds.left),float(bounds.bottom-bounds.top)};
 return {};
}
PointerInput takePointerInput(){
 const auto frame=input;
 input.deltaX=input.deltaY=input.wheel=0;
 input.clicked=input.released=false;
 return frame;
}
void attach(){if(!canvas)EnumWindows(locate,0);}
static void zoomOneStep(int delta){
    if(!canvas)return;
    const auto size=clientSize();
    POINT center{LONG(size.x*.5f),LONG(size.y*.5f)};
    if(size.x>0 && size.y>0 && ClientToScreen(canvas,&center))
        PostMessageW(canvas,nativeZoomMessage,MAKEWPARAM(0,WORD(delta)),MAKELPARAM(center.x,center.y));
}
void zoomOutOneStep(){zoomOneStep(-WHEEL_DELTA);}
void zoomInOneStep(){zoomOneStep(WHEEL_DELTA);}
void cancelNativeSetup(){if(canvas)PostMessageW(canvas,nativeCancelMessage,0,0);}
void setStageActive(bool active){
 if(stageActive==active)return;
 stageActive=active;
 resetControls(canvas);
}
void setMenuActive(bool active){
 if(menuActive==active)return;
 menuActive=active;
 if(!active && menuPress)resetControls(canvas);
}
void detach(){
 if(!canvas)return;
 resetControls(canvas);
 RemoveWindowSubclass(canvas,events,1);
 canvas=nullptr;
 input={};
 trackingLeave=false;
}
void read(bool (&held)[256],bool (&pressed)[256]){
 for(int i=0;i<256;i++){held[i]=keys[i];pressed[i]=edges[i];edges[i]=false;}
}
void captureRequestedFrame(IDirect3DDevice9* d,const std::filesystem::path& directory){
 static ULONGLONG last=0;auto now=GetTickCount64();if(now-last<120 || !d)return;last=now;
 auto request=directory/L"capture.request";std::ifstream in(request);std::string token;
 if(!(in>>token) || token.empty() || token.size()>64 || token.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789")!=std::string::npos)return;
 in.close();auto destination=directory/("capture-"+token+".bmp");auto temporary=destination;temporary+=L".tmp";
 if(bmp(d,temporary)){
   std::error_code error;std::filesystem::remove(request,error);
   MoveFileExW(temporary.c_str(),destination.c_str(),MOVEFILE_REPLACE_EXISTING);
 }
}
}
