#include "camera.h"
#include "../stage_render.h"
#include <Spore/Graphics/RenderUtils.h>
#include <detours.h>

namespace native_galaxy::detail {
namespace {
// PostMain also renders the native star glows. Keep Spore's renderer and
// filter only inside its chart pass, before the mod draws expedition routes.
constexpr int postMain=int(Graphics::LayerIndices::PostMain);
using Device=IDirect3DDevice9*;
using Primitive=D3DPRIMITIVETYPE;
thread_local Device chartDevice=nullptr;

struct ChartPass final:Graphics::ILayer {
    ILayerPtr original;
    int refs=0;
    int AddRef() override{return ++refs;}
    int Release() override{const int left=--refs;if(!left)delete this;return left;}
    void DrawLayer(int flags,int index,App::cViewer** viewers,Graphics::RenderStatistics& stats) override{
        struct Scope {
            Device former=chartDevice;
            ~Scope(){chartDevice=former;}
        } scope;
        chartDevice=index==postMain?Graphics::RenderUtils::GetDevice():nullptr;
        original->DrawLayer(flags,index,viewers,stats);
    }
};
eastl::intrusive_ptr<ChartPass> pass;
bool attached=false;

bool guide(Device d,Primitive kind){
    if(!chartDevice || chartDevice!=d || kind==D3DPT_POINTLIST)return false;
    DWORD depth,blend,destination,test;
    if(FAILED(d->GetRenderState(D3DRS_ZWRITEENABLE,&depth)) ||
       FAILED(d->GetRenderState(D3DRS_ALPHABLENDENABLE,&blend)) ||
       FAILED(d->GetRenderState(D3DRS_DESTBLEND,&destination)) ||
       FAILED(d->GetRenderState(D3DRS_ALPHATESTENABLE,&test)))return false;
    const bool line=kind==D3DPT_LINELIST || kind==D3DPT_LINESTRIP;
    return stage_render::chartGuide(line,depth!=0,blend && destination==D3DBLEND_INVSRCALPHA,
        blend && destination==D3DBLEND_ONE,test!=0);
}

using Draw=HRESULT(WINAPI*)(Device,Primitive,UINT,UINT);
using Indexed=HRESULT(WINAPI*)(Device,Primitive,INT,UINT,UINT,UINT,UINT);
using DrawUP=HRESULT(WINAPI*)(Device,Primitive,UINT,const void*,UINT);
using IndexedUP=HRESULT(WINAPI*)(Device,Primitive,UINT,UINT,UINT,const void*,D3DFORMAT,const void*,UINT);
Draw draw=nullptr;
Indexed indexed=nullptr;
DrawUP drawUP=nullptr;
IndexedUP indexedUP=nullptr;

HRESULT WINAPI onDraw(Device d,Primitive type,UINT first,UINT count){
    return guide(d,type)?D3D_OK:draw(d,type,first,count);
}
HRESULT WINAPI onIndexed(Device d,Primitive type,INT base,UINT low,UINT size,UINT first,UINT count){
    return guide(d,type)?D3D_OK:indexed(d,type,base,low,size,first,count);
}
// UP draws clear stream zero and, for indexed draws, the index buffer.
HRESULT WINAPI onDrawUP(Device d,Primitive type,UINT count,const void* vertices,UINT stride){
    if(guide(d,type))return d->SetStreamSource(0,nullptr,0,0);
    return drawUP(d,type,count,vertices,stride);
}
HRESULT WINAPI onIndexedUP(Device d,Primitive type,UINT low,UINT size,UINT count,const void* indices,
                           D3DFORMAT format,const void* vertices,UINT stride){
    if(guide(d,type)){
        const auto result=d->SetStreamSource(0,nullptr,0,0);
        return FAILED(result)?result:d->SetIndices(nullptr);
    }
    return indexedUP(d,type,low,size,count,indices,format,vertices,stride);
}

bool configure(Device device,bool enable){
    if(enable==attached)return true;
    if(enable){
        // IDirect3DDevice9 in d3d9.h, starting with IUnknown at slot zero.
        const auto methods=*reinterpret_cast<void***>(device);
        draw=reinterpret_cast<Draw>(methods[81]);
        indexed=reinterpret_cast<Indexed>(methods[82]);
        drawUP=reinterpret_cast<DrawUP>(methods[83]);
        indexedUP=reinterpret_cast<IndexedUP>(methods[84]);
    }
    if(DetourTransactionBegin()!=NO_ERROR)return false;
    auto apply=enable?DetourAttach:DetourDetach;
    if(DetourUpdateThread(GetCurrentThread())!=NO_ERROR ||
       apply(reinterpret_cast<PVOID*>(&draw),reinterpret_cast<PVOID>(onDraw))!=NO_ERROR ||
       apply(reinterpret_cast<PVOID*>(&indexed),reinterpret_cast<PVOID>(onIndexed))!=NO_ERROR ||
       apply(reinterpret_cast<PVOID*>(&drawUP),reinterpret_cast<PVOID>(onDrawUP))!=NO_ERROR ||
       apply(reinterpret_cast<PVOID*>(&indexedUP),reinterpret_cast<PVOID>(onIndexedUP))!=NO_ERROR){
        DetourTransactionAbort();
        return false;
    }
    if(DetourTransactionCommit()!=NO_ERROR)return false;
    attached=enable;
    return true;
}
auto* chartSlot(){
    for(int i=0;i<Renderer.NumLayers();++i){
        auto& slot=Renderer.LayerInfoAtIndex(i);
        if(slot.mIndex==postMain)return &slot;
    }
    return static_cast<Graphics::IRenderer::cLayerInfo*>(nullptr);
}
}
bool hideChartGuides(){
    auto* slot=chartSlot();
    if(pass){
        if(slot && slot->mpRenderable.get()==pass.get())return true;
        trace("atlas-chart-postmain-replaced");
        return false;
    }
    auto* d=Graphics::RenderUtils::GetDevice();
    if(!d || !slot || !slot->mpRenderable){
        trace("atlas-chart-no-postmain-cancel-entry");
        return false;
    }
    eastl::intrusive_ptr<ChartPass> next=new ChartPass();
    next->original=slot->mpRenderable;
    if(!configure(d,true)){
        trace("atlas-chart-filter-unavailable-cancel-entry");
        return false;
    }
    pass=next;
    slot->mpRenderable=pass.get();
    return true;
}
void restoreChartGuides(){
    if(pass){
        auto* slot=chartSlot();
        if(slot && slot->mpRenderable.get()==pass.get())slot->mpRenderable=pass->original;
        pass=nullptr;
    }
    if(attached && !configure(nullptr,false))trace("atlas-chart-filter-inactive-detach-retry");
}
}
