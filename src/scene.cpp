#include "scene.h"
#include <DirectXMath.h>
#include <cstring>
using namespace DirectX;
namespace {
XMMATRIX matrix(const D3DMATRIX& m){XMFLOAT4X4 f;std::memcpy(&f,&m,sizeof f);return XMLoadFloat4x4(&f);}
}
ScreenPoint Orbit::project(float x,float y,float z)const{
 auto q=XMVector3TransformCoord(XMVectorSet(x,y,z,1),matrix(view)*matrix(projection));
 if(XMVectorGetZ(q)<0 || XMVectorGetZ(q)>1)return {-10000,-10000};
 return {(1+XMVectorGetX(q))*.5f*width,(1-XMVectorGetY(q))*.5f*height};
}
