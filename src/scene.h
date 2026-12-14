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
    ScreenPoint project(float x,float y,float z)const;
};
