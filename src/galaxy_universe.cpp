#include "galaxy_universe.h"
#include "space_skin.h"
#include <array>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <wrl/client.h>

namespace galaxy_universe {
namespace {
struct StarVertex { float x,y,z,rhw; DWORD color; };
struct SpriteVertex { float x,y,z,rhw; DWORD color; float u,v; };
enum class Art { Arms, BlueStar, OrangeStar, Ring, Shine, Count, Selection };
std::array<Microsoft::WRL::ComPtr<IDirect3DTexture9>,size_t(Art::Count)> art;
Microsoft::WRL::ComPtr<IDirect3DTexture9> selection;
ULONGLONG selectionRetry=0;
unsigned ringPixel(const std::vector<unsigned>& pixels,int x,int y){
    // Additive sprite. Mask the galaxy inside the ring and the label pointer above it.
    const int dx=x-32,dy=y-32;
    const unsigned pixel=pixels[(383+dy)*1143+429+dx];
    return dx*dx+dy*dy>=19*19 && dx*dx+dy*dy<30*30 && (pixel>>16&255)>16 && (pixel>>16&255)>(pixel&255)
        ?pixel|0xff000000u:0;
}
void loadSelection(IDirect3DDevice9* device){
    const auto& pixels=loadMapActions();
    if(pixels.empty())return;
    Microsoft::WRL::ComPtr<IDirect3DTexture9> texture;
    if(FAILED(device->CreateTexture(64,64,1,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&texture,nullptr)))return;
    D3DLOCKED_RECT lock{};
    if(FAILED(texture->LockRect(0,&lock,nullptr,0)))return;
    for(int y=0;y<64;++y){
        auto row=reinterpret_cast<unsigned*>(static_cast<BYTE*>(lock.pBits)+y*lock.Pitch);
        for(int x=0;x<64;++x)row[x]=ringPixel(pixels,x,y);
    }
    if(SUCCEEDED(texture->UnlockRect(0)))selection=texture;
}
void loadArt(IDirect3DDevice9* device){
    if(!selection && GetTickCount64()>=selectionRetry){
        selectionRetry=GetTickCount64()+1000;
        loadSelection(device);
    }
    constexpr uint32_t resources[]{0x3fa16323,0x7149d99e,0x494655ac,0x6d1dea80,0x86496d3f};
    static_assert(std::size(resources)==size_t(Art::Count));
    for(size_t i=0;i<art.size();++i)
        if(!art[i])art[i].Attach(loadGalaxyMapTexture(resources[i]));
}
void sprite(IDirect3DDevice9* device,Art key,float x,float y,float width,float height,DWORD color,float angle=0.f){
    const auto& texture=key==Art::Selection?selection:art[size_t(key)];
    if(!texture)return;
    const float c=std::cos(angle),s=std::sin(angle);
    const auto corner=[&](float u,float v){
        const float dx=(u-.5f)*width,dy=(v-.5f)*height;
        return SpriteVertex{x+dx*c-dy*s,y+dx*s+dy*c,0,1,color,u,v};
    };
    const SpriteVertex quad[]{corner(0,0),corner(1,0),corner(0,1),corner(1,1)};
    device->SetTexture(0,texture.Get());
    device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP,2,quad,sizeof(SpriteVertex));
}
void sprites(IDirect3DDevice9* device){
    device->SetFVF(D3DFVF_XYZRHW|D3DFVF_DIFFUSE|D3DFVF_TEX1);
    device->SetTextureStageState(0,D3DTSS_COLOROP,D3DTOP_MODULATE);
    device->SetTextureStageState(0,D3DTSS_COLORARG1,D3DTA_TEXTURE);
    device->SetTextureStageState(0,D3DTSS_COLORARG2,D3DTA_DIFFUSE);
    device->SetTextureStageState(0,D3DTSS_ALPHAOP,D3DTOP_MODULATE);
    device->SetTextureStageState(0,D3DTSS_ALPHAARG1,D3DTA_TEXTURE);
    device->SetTextureStageState(0,D3DTSS_ALPHAARG2,D3DTA_DIFFUSE);
    device->SetSamplerState(0,D3DSAMP_MINFILTER,D3DTEXF_LINEAR);
    device->SetSamplerState(0,D3DSAMP_MAGFILTER,D3DTEXF_LINEAR);
    device->SetSamplerState(0,D3DSAMP_ADDRESSU,D3DTADDRESS_CLAMP);
    device->SetSamplerState(0,D3DSAMP_ADDRESSV,D3DTADDRESS_CLAMP);
    device->SetRenderState(D3DRS_ALPHABLENDENABLE,TRUE);
    device->SetRenderState(D3DRS_BLENDOP,D3DBLENDOP_ADD);
    device->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE,FALSE);
    device->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_SRCALPHA);
    device->SetRenderState(D3DRS_DESTBLEND,D3DBLEND_ONE);
}
using Center=galaxy_stage::MapPoint;
Center screen(const Camera& camera,float x,float y,float w,float h){
    const auto point=camera.project(x,y);
    return {w*.36f+point.x*h,h*.5f+point.y*h};
}
Center center(const Camera& camera,const Galaxy& galaxy,float w,float h){
    const auto& place=galaxy.place;
    const float factor=h*camera.zoom*galaxy_stage::galaxyParallax(place.depth);
    return {w*.36f+(place.x-camera.x)*factor,h*.5f+(place.y-camera.y)*factor};
}
float sizeOf(const Camera& camera,const Galaxy& galaxy,float height){
    return height*galaxy.place.radius*camera.zoom*galaxy_stage::galaxyParallax(galaxy.place.depth);
}
float random(uint32_t& seed){
    seed=seed*1664525u+1013904223u;
    return float(seed>>8)/16777216.f;
}
void drawExpeditions(IDirect3DDevice9* device,const Camera& camera,const std::vector<Star>& stars,
                     const std::vector<Expedition>& expeditions,float width,float height){
    if(expeditions.empty())return;
    device->SetTexture(0,nullptr);
    device->SetFVF(D3DFVF_XYZRHW|D3DFVF_DIFFUSE);
    device->SetTextureStageState(0,D3DTSS_COLOROP,D3DTOP_SELECTARG1);
    device->SetTextureStageState(0,D3DTSS_COLORARG1,D3DTA_DIFFUSE);
    device->SetTextureStageState(0,D3DTSS_ALPHAOP,D3DTOP_SELECTARG1);
    device->SetTextureStageState(0,D3DTSS_ALPHAARG1,D3DTA_DIFFUSE);
    const float size=std::max(9.f,std::min(width,height)*.015f);
    for(const auto& flight:expeditions){
        if(flight.from>=stars.size() || flight.to>=stars.size() ||
           !(flight.progress>=0.f && flight.progress<=1.f))continue;
        const auto& origin=stars[flight.from];
        const auto& destination=stars[flight.to];
        const auto start=screen(camera,origin.x,origin.y,width,height);
        const auto end=screen(camera,destination.x,destination.y,width,height);
        const float dx=end.x-start.x,dy=end.y-start.y;
        const float distance=std::hypot(dx,dy);
        if(distance<1.f)continue;
        const auto point=[&](float progress,DWORD color){
            return StarVertex{start.x+dx*progress,start.y+dy*progress,0,1,color};
        };
        constexpr unsigned dashCount=12;
        std::array<StarVertex,dashCount*2> route;
        for(unsigned i=0;i<dashCount;++i){
            const float from=float(i)/dashCount;
            const float to=(float(i)+.55f)/dashCount;
            const DWORD color=from<flight.progress?0xc4ffbf64:0x52ffbf64;
            route[i*2]=point(from,color);
            route[i*2+1]=point(to,color);
        }
        device->DrawPrimitiveUP(D3DPT_LINELIST,dashCount,route.data(),sizeof(StarVertex));

        const auto position=point(flight.progress,0);
        const float forwardX=dx*size/distance,forwardY=dy*size/distance;
        const auto vertex=[&](float ahead,float side,DWORD color){
            return StarVertex{position.x+forwardX*ahead-forwardY*side,
                position.y+forwardY*ahead+forwardX*side,0,1,color};
        };
        const StarVertex ship[]{vertex(.95f,0.f,0xfffff6e1),vertex(-.55f,-.62f,0xf2ffb761),
            vertex(-.26f,0.f,0xfff8ce80),vertex(-.55f,.62f,0xf2ffb761)};
        device->DrawPrimitiveUP(D3DPT_TRIANGLEFAN,2,ship,sizeof(StarVertex));
    }
}
}
galaxy_stage::MapPoint project(const Camera& camera,const Galaxy& galaxy,float width,float height){
    return center(camera,galaxy,width,height);
}
galaxy_stage::MapPoint project(const Camera& camera,const Star& star,float width,float height){
    return screen(camera,star.x,star.y,width,height);
}
std::optional<unsigned> pick(const Camera& camera,float x,float y,float width,float height,const std::vector<Galaxy>& galaxies){
    if(width<=0 || height<=0)return {};
    std::optional<unsigned> result;
    float nearest=1.f;
    for(unsigned i=0;i<galaxies.size();++i){
        const auto point=center(camera,galaxies[i],width,height);
        const float dx=x-point.x,dy=y-point.y;
        const float radius=std::min(height*.16f,std::max(15.f,sizeOf(camera,galaxies[i],height)*.46f));
        const float distance=(dx*dx+dy*dy)/(radius*radius);
        if(distance<nearest){nearest=distance;result=i;}
    }
    return result;
}
std::optional<unsigned> pickStar(const Camera& camera,float x,float y,float w,float h,const std::vector<Star>& stars,
                                 float hitRadius){
    float nearest=hitRadius*h/720.f;
    std::optional<unsigned> result;
    for(unsigned i=0;i<stars.size();++i){
        const auto point=screen(camera,stars[i].x,stars[i].y,w,h);
        const float distance=std::hypot(x-point.x,y-point.y);
        if(distance<nearest){nearest=distance;result=i;}
    }
    return result;
}
static void drawMap(IDirect3DDevice9* device,const Camera& camera,const std::vector<Galaxy>& galaxies,
                    const std::vector<Star>& stars,unsigned selected,std::optional<Contact> contact,
                    const std::vector<Expedition>& expeditions,std::optional<unsigned> hovered){
    if(!device)return;
    D3DVIEWPORT9 viewport{};
    if(FAILED(device->GetViewport(&viewport)) || !viewport.Width || !viewport.Height)return;
    IDirect3DStateBlock9* state=nullptr;
    if(FAILED(device->CreateStateBlock(D3DSBT_ALL,&state)))return;
    loadArt(device);
    device->Clear(0,nullptr,D3DCLEAR_TARGET,D3DCOLOR_XRGB(5,9,29),1.f,0);
    const float scale=float(std::min(viewport.Width,viewport.Height));
    const float w=float(viewport.Width),h=float(viewport.Height);
    std::vector<StarVertex> dust;
    dust.reserve(700);
    uint32_t sky=0x4a13c25u;
    for(int i=0;i<700;++i){
        const bool foreground=i%4==0;
        const auto color=DWORD(18+random(sky)*(foreground?102.f:58.f));
        const float motion=foreground?.43f:.13f;
        const auto wrap=[](float point,float span){return point-std::floor(point/span)*span;};
        const float px=wrap(random(sky)*w-camera.x*h*motion,w);
        const float py=wrap(random(sky)*h-camera.y*h*motion,h);
        dust.push_back({px,py,0.f,1.f,
            D3DCOLOR_XRGB(color,color,std::min<DWORD>(255,color+25))});
    }
    std::vector<unsigned> drawn;
    for(unsigned g=0;g<galaxies.size();++g){
        const auto [x,y]=center(camera,galaxies[g],w,h);
        const float size=sizeOf(camera,galaxies[g],h);
        if(x+size>=0 && x-size<=w && y+size>=0 && y-size<=h)drawn.push_back(g);
    }
    std::sort(drawn.begin(),drawn.end(),[&](unsigned a,unsigned b){return galaxies[a].place.depth>galaxies[b].place.depth;});
    for(unsigned g:drawn){
        if(art[size_t(Art::Arms)])break;
        const auto& galaxy=galaxies[g];
        auto seed=galaxy.root+17u;
        const auto [cx,cy]=center(camera,galaxy,w,h);
        const float tilt=galaxy.place.angle;
        const float angle=6.2831853f*random(seed);
        const float spread=sizeOf(camera,galaxy,h)*.48f;
        const float hue=random(seed);
        for(int i=0;i<2400;++i){
            const float radial=std::pow(random(seed),1.75f);
            const float arm=float(i%3)*2.0943951f;
            const float a=arm+radial*6.5f+(random(seed)-.5f)*(.63f+radial)+angle;
            const float x=std::cos(a)*radial,y=std::sin(a)*radial;
            const float thickness=(random(seed)-.5f)*(.11f+.1f*radial);
            const float flatten=galaxy.place.flatten;
            const float light=(1.f-radial)*95.f+77.f+random(seed)*70.f;
            const DWORD r=DWORD(std::min(255.f,light*(.95f+hue*.22f)));
            const DWORD green=DWORD(std::min(255.f,light*(.83f+.18f*(1.f-hue))));
            const DWORD b=DWORD(std::min(255.f,light*(1.05f+.14f*(1.f-hue))));
            const float xr=x*std::cos(tilt)-y*flatten*std::sin(tilt);
            const float yr=x*std::sin(tilt)+y*flatten*std::cos(tilt)+thickness;
            dust.push_back({cx+xr*spread,cy+yr*spread,0.f,1.f,D3DCOLOR_XRGB(r,green,b)});
        }
    }
    device->SetVertexShader(nullptr);device->SetPixelShader(nullptr);
    device->SetFVF(D3DFVF_XYZRHW|D3DFVF_DIFFUSE);
    device->SetTexture(0,nullptr);
    device->SetTextureStageState(0,D3DTSS_COLOROP,D3DTOP_SELECTARG1);
    device->SetTextureStageState(0,D3DTSS_COLORARG1,D3DTA_DIFFUSE);
    device->SetTextureStageState(0,D3DTSS_ALPHAOP,D3DTOP_SELECTARG1);
    device->SetTextureStageState(0,D3DTSS_ALPHAARG1,D3DTA_DIFFUSE);
    device->SetTextureStageState(1,D3DTSS_COLOROP,D3DTOP_DISABLE);
    device->SetRenderState(D3DRS_ZENABLE,FALSE);device->SetRenderState(D3DRS_LIGHTING,FALSE);
    device->SetRenderState(D3DRS_ALPHABLENDENABLE,FALSE);
    device->SetRenderState(D3DRS_ALPHATESTENABLE,FALSE);
    device->SetRenderState(D3DRS_STENCILENABLE,FALSE);
    device->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE);
    const float fixedSize=1.5f;
    DWORD pointSize=0;
    std::memcpy(&pointSize,&fixedSize,sizeof(pointSize));
    device->SetRenderState(D3DRS_POINTSPRITEENABLE,FALSE);
    device->SetRenderState(D3DRS_POINTSCALEENABLE,FALSE);
    device->SetRenderState(D3DRS_POINTSIZE,pointSize);
    device->SetRenderState(D3DRS_POINTSIZE_MIN,pointSize);
    device->SetRenderState(D3DRS_POINTSIZE_MAX,pointSize);
    device->DrawPrimitiveUP(D3DPT_POINTLIST,UINT(dust.size()),dust.data(),sizeof(StarVertex));
    if(galaxies.empty()){
        sprites(device);
        const auto [x,y]=screen(camera,.12f,.03f,w,h);
        sprite(device,Art::Arms,x,y,1.23f*scale*camera.zoom,.75f*scale*camera.zoom,0xb8bdc9ff);
        device->SetTexture(0,nullptr);
        device->SetFVF(D3DFVF_XYZRHW|D3DFVF_DIFFUSE);
        device->SetTextureStageState(0,D3DTSS_COLOROP,D3DTOP_SELECTARG1);
        device->SetTextureStageState(0,D3DTSS_COLORARG1,D3DTA_DIFFUSE);
        device->SetTextureStageState(0,D3DTSS_ALPHAOP,D3DTOP_SELECTARG1);
        device->SetTextureStageState(0,D3DTSS_ALPHAARG1,D3DTA_DIFFUSE);
    }
    if(!stars.empty()){
        std::vector<StarVertex> glow;
        std::vector<StarVertex> centers;
        glow.reserve(stars.size()*36);
        centers.reserve(stars.size());
        for(unsigned i=0;i<stars.size();++i){
            const auto& star=stars[i];
            const auto [x,y]=screen(camera,star.x,star.y,w,h);
            if(x<-20.f || x>w+20.f || y<-20.f || y>h+20.f)continue;
            const float radius=scale*(i==selected?.024f:.010f);
            const DWORD color=star.color&0xffffffu;
            centers.push_back({x,y,0,1,color|0xff000000});
            for(int j=0;j<12;++j){
                const float a=float(j)*.5235988f,b=float(j+1)*.5235988f;
                glow.insert(glow.end(),{{x,y,0,1,color|0xaf000000},
                    {x+radius*std::cos(a),y+radius*std::sin(a),0,1,color},
                    {x+radius*std::cos(b),y+radius*std::sin(b),0,1,color}});
            }
        }
        device->SetRenderState(D3DRS_ALPHABLENDENABLE,TRUE);
        device->SetRenderState(D3DRS_BLENDOP,D3DBLENDOP_ADD);
        device->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE,FALSE);
        device->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_SRCALPHA);
        device->SetRenderState(D3DRS_DESTBLEND,D3DBLEND_ONE);
        if(!glow.empty())device->DrawPrimitiveUP(D3DPT_TRIANGLELIST,UINT(glow.size()/3),glow.data(),sizeof(StarVertex));
        device->SetRenderState(D3DRS_ALPHABLENDENABLE,FALSE);
        if(!centers.empty())device->DrawPrimitiveUP(D3DPT_POINTLIST,UINT(centers.size()),centers.data(),sizeof(StarVertex));
    }
    sprites(device);
    if(galaxies.empty()){
        for(unsigned i=0;i<stars.size();++i){
            const auto& star=stars[i];
            const auto [px,py]=screen(camera,star.x,star.y,w,h);
            if(px<-35.f || px>w+35.f || py<-35.f || py>h+35.f)continue;
            const auto type=(star.color&255u)>((star.color>>16)&255u)?Art::BlueStar:Art::OrangeStar;
            const float size=scale*(i==selected?.070f:.040f);
            sprite(device,type,px,py,size,size,0xff000000|star.color);
            if(i==selected){
                sprite(device,Art::Shine,px,py,size*1.28f,size*1.28f,0xd9c6eaff);
                sprite(device,Art::Ring,px,py,scale*.073f,scale*.073f,0xffffc34b);
            }
        }
    }else{
        for(unsigned i:drawn){
            const auto& galaxy=galaxies[i];
            const auto [x,y]=center(camera,galaxy,w,h);
            const float size=sizeOf(camera,galaxy,h);
            const auto opacity=DWORD(255.f-45.f*galaxy.place.depth);
            sprite(device,Art::Arms,x,y,size*1.28f,size*galaxy.place.flatten,
                (opacity<<24)|galaxy.place.tint,galaxy.place.angle);
            if(i==selected){
                if(selection)sprite(device,Art::Selection,x,y,scale*64/639,scale*64/639,0xffffffff);
                else sprite(device,Art::Ring,x,y,scale*.073f,scale*.073f,0xffffc34b);
                sprite(device,Art::Shine,x,y,size*.29f,size*.29f,0xd4dff3ff);
            }
        }
    }
    // The map fills the viewport even when the fixed-aspect HUD has side margins.
    if(hovered && *hovered!=selected){
        const auto highlight=[&](Center p){
            sprite(device,Art::Ring,p.x,p.y,scale*.059f,scale*.059f,0xff59edff);
        };
        if(*hovered<galaxies.size())highlight(project(camera,galaxies[*hovered],w,h));
        else if(galaxies.empty() && *hovered<stars.size())highlight(project(camera,stars[*hovered],w,h));
    }
    if(contact && contact->first<stars.size() && contact->second<stars.size()){
        const auto& a=stars[contact->first];
        const auto& b=stars[contact->second];
        const auto first=screen(camera,a.x,a.y,w,h);
        const auto last=screen(camera,b.x,b.y,w,h);
        const auto route=[&](float t){
            return Center{first.x+(last.x-first.x)*t,
                first.y+(last.y-first.y)*t-std::sin(3.1415927f*t)*std::hypot(last.x-first.x,last.y-first.y)*.17f};
        };
        const float travel=float(GetTickCount64()%3800)/3800.f;
        const auto signal=route(travel);
        sprite(device,Art::Shine,signal.x,signal.y,scale*.067f,scale*.067f,0xf2b3eeff);
        device->SetTexture(0,nullptr);
        device->SetFVF(D3DFVF_XYZRHW|D3DFVF_DIFFUSE);
        device->SetTextureStageState(0,D3DTSS_COLOROP,D3DTOP_SELECTARG1);
        device->SetTextureStageState(0,D3DTSS_COLORARG1,D3DTA_DIFFUSE);
        device->SetTextureStageState(0,D3DTSS_ALPHAOP,D3DTOP_SELECTARG1);
        device->SetTextureStageState(0,D3DTSS_ALPHAARG1,D3DTA_DIFFUSE);
        std::array<StarVertex,33> ribbon;
        for(unsigned i=0;i<ribbon.size();++i){
            const auto point=route(float(i)/float(ribbon.size()-1));
            ribbon[i]={point.x,point.y,0,1,D3DCOLOR_ARGB(153,116,222,255)};
        }
        device->DrawPrimitiveUP(D3DPT_LINESTRIP,UINT(ribbon.size()-1),ribbon.data(),sizeof(StarVertex));
    }
    drawExpeditions(device,camera,stars,expeditions,w,h);
    state->Apply();state->Release();
}
void draw(IDirect3DDevice9* device,const Camera& camera,const std::vector<Galaxy>& galaxies,unsigned selected,std::optional<unsigned> hovered){
    drawMap(device,camera,galaxies,{},selected,{},{},hovered);
}
void drawStars(IDirect3DDevice9* device,const Camera& camera,const std::vector<Star>& stars,unsigned selected,
               std::optional<Contact> contact,const std::vector<Expedition>& expeditions,std::optional<unsigned> hovered){
    drawMap(device,camera,{},stars,selected,contact,expeditions,hovered);
}
void release(){art={};selection.Reset();selectionRetry=0;}
}
