#pragma once
#include "world.h"
#include <windows.h>
#include <d3d9.h>
#include <string>
struct ScreenPoint {float x,y;};
struct Orbit {
    bool followResident=false;
    float yaw=-1.36f,pitch=.44f,zoom=1,width=1280,height=720;
    float eye[3]{},target[3]{},up[3]{0,0,1};
    D3DMATRIX view{},projection{};
    void layout(const living::World&,int focus,bool editor);
    ScreenPoint project(float x,float y,float z)const;
    int hitCoast(const living::World&,ScreenPoint)const;
};
class Scene {
public:
    Orbit camera;
    bool journal=false;
    int focus=0,intro=0,journalOffset=0;
    bool nativeSkin()const{return skin!=nullptr;}
    bool drawHUD(IDirect3DDevice9*,const living::World&,bool editor,bool show,const std::wstring& notice);
    int hitButton(ScreenPoint,bool editor)const;
    void release();
private:
    IDirect3DTexture9* texture=nullptr;
    IDirect3DTexture9* skin=nullptr;
    bool triedSkin=false;
    int phase=0;
    std::wstring signature;
    ULONGLONG updated=0;
};