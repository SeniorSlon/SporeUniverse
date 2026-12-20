#include "space_skin.h"
#include <Spore/Resource/IResourceManager.h>
#include <Spore/Resource/Database.h>
#include <Spore/Graphics/ITextureManager.h>
#include <Spore/RenderWare/Raster.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <vector>
using Microsoft::WRL::ComPtr;

static IDirect3DTexture9* loadPng(IDirect3DDevice9* device,const ResourceKey& key,UINT maximumEdge=2048) {
    auto* resources=Resource::IResourceManager::Get();
    if(!device || !resources)return nullptr;
    auto db=resources->FindRecord(key);
    Resource::IRecord* record=nullptr;
    if (!db || !db->OpenRecord(key, &record) || !record) return nullptr;
    struct Close { Resource::Database* db; Resource::IRecord* rec; ~Close(){db->CloseRecord(rec);} } close{db,record};
    auto stream = record->GetStream();
    int size = stream ? int(stream->GetSize()) : 0;
    if (size <= 0 || size > 16*1024*1024) return nullptr;
    std::vector<BYTE> png(size);
    if (stream->Read(png.data(), size) != size) return nullptr;
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICStream> memory;
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    ComPtr<IWICFormatConverter> pixels;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) ||
        FAILED(factory->CreateStream(&memory)) || FAILED(memory->InitializeFromMemory(png.data(), size)) ||
        FAILED(factory->CreateDecoderFromStream(memory.Get(), nullptr, WICDecodeMetadataCacheOnLoad, &decoder)) ||
        FAILED(decoder->GetFrame(0, &frame)) || FAILED(factory->CreateFormatConverter(&pixels)) ||
        FAILED(pixels->Initialize(frame.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) return nullptr;
    UINT width=0,height=0;
    if (FAILED(pixels->GetSize(&width,&height)) || !width || !height || width>2048 || height>2048) return nullptr;
    IWICBitmapSource* source=pixels.Get();
    ComPtr<IWICBitmapScaler> scaler;
    if (const UINT edge=width>height?width:height; edge>maximumEdge) {
        width=std::max(1u,width*maximumEdge/edge);
        height=std::max(1u,height*maximumEdge/edge);
        if (FAILED(factory->CreateBitmapScaler(&scaler)) ||
            FAILED(scaler->Initialize(source,width,height,WICBitmapInterpolationModeFant))) return nullptr;
        source=scaler.Get();
    }
    ComPtr<IDirect3DTexture9> texture;
    if (FAILED(device->CreateTexture(width,height,1,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&texture,nullptr))) return nullptr;
    D3DLOCKED_RECT bits{};
    if (FAILED(texture->LockRect(0,&bits,nullptr,0))) return nullptr;
    HRESULT copied=source->CopyPixels(nullptr,bits.Pitch,bits.Pitch*height,(BYTE*)bits.pBits);
    texture->UnlockRect(0);
    return SUCCEEDED(copied)?texture.Detach():nullptr;
}
IDirect3DTexture9* loadSpaceSkin(IDirect3DDevice9* device){
    return loadPng(device,ResourceKey(0xb5c41506,0x2f7d0004,0x31a44893));
}
IDirect3DTexture9* loadStevePortrait(IDirect3DDevice9* device){
    return loadPng(device,ResourceKey(0x606ffb3e,0x2f7d0004,0xd509ffbf));
}
IDirect3DTexture9* loadCaptainPortrait(IDirect3DDevice9* device){
    return loadPng(device,ResourceKey(0x06577404,0x2f7d0004,0x40626200));
}
IDirect3DTexture9* loadCreationPortrait(IDirect3DDevice9* device,uint32_t instance,uint32_t group,uint32_t modelGroup){
    constexpr uint32_t png=0x2F7D0004;
    constexpr UINT previewEdge=64;
    if(!instance)return nullptr;
    if(auto* image=loadPng(device,{instance,png,group},previewEdge))return image;
    if(group!=modelGroup)
        if(auto* image=loadPng(device,{instance,png,modelGroup},previewEdge))return image;
    // The images group directly follows its stock model group.
    const auto imageGroup=modelGroup+1;
    return imageGroup==group?nullptr:loadPng(device,{instance,png,imageGroup},previewEdge);
}

IDirect3DTexture9* loadGalaxyMapTexture(uint32_t instance){
    auto* manager=Graphics::ITextureManager::Get();
    if(!manager)return nullptr;
    TexturePtr texture=manager->GetTexture(ResourceKey(instance,0x2f4e681b,0),6);
    auto* raster=texture?texture->GetLoadedRaster():nullptr;
    if(!raster || !raster->pTexture)return nullptr;
    raster->pTexture->AddRef();
    return raster->pTexture;
}
IDirect3DTexture9* loadGalaxyArms(){return loadGalaxyMapTexture(0xe6822e05);}
