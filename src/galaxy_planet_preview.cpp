#include "galaxy_planet_preview.h"
#include <d3d9.h>
#include <wrl/client.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace galaxy_planet_preview {
namespace {
using galaxy_planet_design::Design;
using galaxy_planet_design::Brush;
using galaxy_planet_design::Terrain;
using galaxy_planet_design::Tool;

constexpr float pi=3.141592654f;
constexpr int rings=44,segments=128;
constexpr float reliefScale=.105f;
struct Vec {
    float x,y,z;
    Vec operator+(Vec p)const{return {x+p.x,y+p.y,z+p.z};}
    Vec operator-(Vec p)const{return {x-p.x,y-p.y,z-p.z};}
    Vec operator*(float s)const{return {x*s,y*s,z*s};}
    float dot(Vec p)const{return x*p.x+y*p.y+z*p.z;}
    Vec cross(Vec p)const{return {y*p.z-z*p.y,z*p.x-x*p.z,x*p.y-y*p.x};}
    Vec unit()const{return *this*(1.f/std::sqrt(dot(*this)));}
    Direction array()const{return {x,y,z};}
};
float unit(float value){return std::clamp(value,0.f,1.f);}
float mix(float a,float b,float t){return a+(b-a)*t;}
float ease(float a){return a*a*(3.f-2.f*a);}
Vec mix(Vec a,Vec b,float t){return a+(b-a)*t;}

struct Camera {
    float x,y,radius;
    Vec right,up,front;
    Camera(int w,int h,float yaw,float pitch,float zoom):
        x(.35f*w),y(.5f*h),radius(std::min(.285f*w,.34f*h)*std::clamp(zoom,minimumZoom,maximumZoom)),
        right{-std::sin(yaw),std::cos(yaw),0},
        up{-std::sin(pitch)*std::cos(yaw),-std::sin(pitch)*std::sin(yaw),std::cos(pitch)},
        front{std::cos(pitch)*std::cos(yaw),std::cos(pitch)*std::sin(yaw),std::sin(pitch)}{}
    Vec world(Vec p)const{return right*p.x+up*p.y+front*p.z;}
    Vec view(Vec p)const{return {p.dot(right),p.dot(up),p.dot(front)};}
};
bool valid(int w,int h,float yaw,float pitch,float zoom){
    return w>0 && h>0 && std::isfinite(yaw) && std::isfinite(pitch) && std::isfinite(zoom);
}
struct Vertex {float x,y,z,rhw;DWORD color;};
Vertex vertex(const Camera& camera,Vec view,DWORD color){
    return {camera.x+view.x*camera.radius,camera.y-view.y*camera.radius,0.f,1.f,color};
}
DWORD color(Vec value,float alpha=1.f){
    return D3DCOLOR_ARGB(unsigned(unit(alpha)*255.f),unsigned(unit(value.x)*255.f),
        unsigned(unit(value.y)*255.f),unsigned(unit(value.z)*255.f));
}

float lattice(int x,int y,int z){
    uint32_t bits=uint32_t(x)*0x8da6b343u ^ uint32_t(y)*0xd8163841u ^ uint32_t(z)*0xcb1ab31fu;
    bits=(bits^(bits>>16))*0x7feb352du;
    return float((bits^(bits>>15))>>8)*(2.f/16777215.f)-1.f;
}
float noise(Vec p){
    const int x=int(std::floor(p.x)),y=int(std::floor(p.y)),z=int(std::floor(p.z));
    const float u=ease(p.x-x),v=ease(p.y-y),w=ease(p.z-z);
    const auto layer=[&](int n){
        return mix(mix(lattice(x,y,n),lattice(x+1,y,n),u),
            mix(lattice(x,y+1,n),lattice(x+1,y+1,n),u),v);
    };
    return mix(layer(z),layer(z+1),w);
}
struct Stroke {
    Vec center;
    float minDot,invSpan,strength;
    Tool tool;
};
bool sameBrush(const Brush& a,const Brush& b){
    return a.x==b.x && a.y==b.y && a.z==b.z && a.radius==b.radius &&
        a.strength==b.strength && a.tool==b.tool;
}
const HeightMap* matchingMap(const Design& design,const HeightMap* map){
    if(!map || map->terrain!=design.terrain || !std::isfinite(map->sea) || !std::isfinite(map->water) ||
       map->appliedBrushes.size()>design.brushes.size() ||
       !std::equal(map->appliedBrushes.begin(),map->appliedBrushes.end(),design.brushes.begin(),sameBrush))
        return nullptr;
    return map;
}
float sampleElevation(const HeightMap& map,Vec p){
    const float longitude=std::atan2(p.y,p.x)/(2.f*pi);
    const float x=(longitude-std::floor(longitude))*float(HeightMap::width);
    const float latitude=std::asin(std::clamp(p.z,-1.f,1.f))/pi+.5f;
    const float y=unit(latitude)*float(HeightMap::height-1);
    const auto column=size_t(x),row=size_t(y);
    const size_t left=column%HeightMap::width,right=(column+1)%HeightMap::width;
    const size_t top=row*HeightMap::width,bottom=std::min(row+1,HeightMap::height-1)*HeightMap::width;
    const auto sample=[&](size_t index){
        const float value=map.heights[index];
        return std::isfinite(value)?std::clamp(value,-1.f,1.f):0.f;
    };
    return mix(mix(sample(top+left),sample(top+right),x-float(column)),
        mix(sample(bottom+left),sample(bottom+right),x-float(column)),y-float(row));
}
struct Surface {
    Terrain terrain;
    float sea,temperature,atmosphere;
    const HeightMap* sampled;
    std::vector<Stroke> strokes;
    Surface(const Design& design,const HeightMap* heightMap):
        terrain(design.terrain),sea(mix(-1.02f,.84f,unit(design.water))),
        temperature(unit(design.temperature)),atmosphere(unit(design.atmosphere)),sampled(heightMap){
        const size_t baked=sampled?sampled->appliedBrushes.size():0;
        if(sampled){
            const float water=unit(design.water), reference=unit(sampled->water);
            const float nativeSea=std::clamp(sampled->sea,-1.f,1.f);
            if(water<reference)sea=mix(-1.02f,nativeSea,water/reference);
            else if(water>reference)sea=mix(nativeSea,1.02f,(water-reference)/(1.f-reference));
            else sea=nativeSea;
        }
        strokes.reserve(design.brushes.size()-baked);
        for(size_t index=baked;index<design.brushes.size();++index){
            const auto& brush=design.brushes[index];
            const float edge=std::cos(brush.radius);
            strokes.push_back({{brush.x,brush.y,brush.z},edge,1.f/std::max(.00001f,1.f-edge),
                unit(brush.strength),brush.tool});
        }
    }
    float proceduralHeight(Vec p,float& base)const{
        const auto warp=p*2.4f+Vec{.37f,.88f,1.83f};
        const float shelf=noise(warp),medium=noise(p*6.7f+Vec{-2.f,3.f,1.f});
        const float fine=noise(p*16.3f),grain=noise(p*39.7f);
        base=shelf*.82f+medium*.27f;
        float relief=base+fine*.12f+grain*.048f;
        switch(terrain){
        case Terrain::Continents:break;
        case Terrain::Archipelago:
            base=shelf*.29f+medium*.49f-.18f;
            relief=base+fine*.31f+grain*.075f;
            break;
        case Terrain::Mountains:
            base=shelf*.68f+(1.f-std::abs(medium))*.43f;
            relief=base+fine*.23f+grain*.09f;
            break;
        case Terrain::Desert:
            base=shelf*.65f+medium*.28f+.08f;
            relief=base+std::sin(p.z*38.f+fine*9.f)*.045f+grain*.15f;
            break;
        }
        return relief;
    }
    float height(Vec p)const{
        float base=0.f;
        float relief=sampled?sampleElevation(*sampled,p):proceduralHeight(p,base);
        for(const auto& stroke:strokes){
            const float at=stroke.center.dot(p);
            if(at<=stroke.minDot)continue;
            const float influence=ease(unit((at-stroke.minDot)*stroke.invSpan))*stroke.strength;
            switch(stroke.tool){
            case Tool::Raise:relief+=influence*.68f;break;
            case Tool::Lower:relief-=influence*.68f;break;
            case Tool::Smooth:{
                if(sampled){
                    const Vec reference=std::abs(p.z)>.85f?Vec{0,1,0}:Vec{0,0,1};
                    const Vec side=reference.cross(p).unit()*.045f,up=p.cross(side);
                    base=.25f*(sampleElevation(*sampled,(p+side).unit())+sampleElevation(*sampled,(p-side).unit())+
                        sampleElevation(*sampled,(p+up).unit())+sampleElevation(*sampled,(p-up).unit()));
                }
                relief=mix(relief,base,influence);
                break;
            }
            }
        }
        return std::clamp(relief,-1.f,1.f);
    }
    float radius(float height)const{return 1.f+reliefScale*height;}
    Vec airColor()const{return mix({.26f,.56f,1.f},{.59f,.76f,1.f},temperature);}
};

Vec localPoint(float angle,float theta){
    return {std::cos(theta)*std::sin(angle),std::sin(theta)*std::sin(angle),std::cos(angle)};
}
struct Sample {Vec direction,local;float height;};
struct Grid {
    std::vector<Vec> localDirections;
    std::vector<Sample> samples;
    std::vector<Vertex> vertices;
    std::vector<uint16_t> triangles;
    std::array<float,8> parameters{};
    Terrain terrain=Terrain::Continents;
    std::vector<Brush> brushes;
    const HeightMap* sampled=nullptr;
    uint32_t revision=0;

    Grid(){
        samples.resize((rings+1)*(segments+1));
        vertices.resize(samples.size());
        localDirections.reserve(samples.size());
        for(int ring=0;ring<=rings;++ring)
            for(int segment=0;segment<=segments;++segment)
                localDirections.push_back(localPoint(.5f*pi*float(ring)/rings,2.f*pi*float(segment)/segments));
        triangles.reserve(rings*segments*6);
        for(int ring=rings;ring>0;--ring)
            for(int segment=0;segment<segments;++segment){
                const auto outerVertex=uint16_t(index(ring,segment));
                const auto innerVertex=uint16_t(index(ring-1,segment));
                triangles.insert(triangles.end(),{outerVertex,innerVertex,uint16_t(innerVertex+1),
                    outerVertex,uint16_t(innerVertex+1),uint16_t(outerVertex+1)});
            }
    }
    static size_t index(int ring,int segment){return size_t(ring)*(segments+1)+size_t(segment);}
    bool changed(const Camera& camera,const Design& design,float yaw,float pitch,const HeightMap* currentMap){
        const std::array next{camera.x,camera.y,camera.radius,yaw,pitch,design.temperature,design.atmosphere,design.water};
        const uint32_t currentRevision=currentMap?currentMap->revision:0;
        if(parameters==next && terrain==design.terrain && std::equal(brushes.begin(),brushes.end(),
            design.brushes.begin(),design.brushes.end(),sameBrush) && sampled==currentMap && revision==currentRevision)
            return false;
        parameters=next;
        terrain=design.terrain;
        brushes=design.brushes;
        sampled=currentMap;
        revision=currentRevision;
        return true;
    }
};
static_assert((rings+1)*(segments+1)<65536);
Vec sampleColor(const Surface& surface,const Sample& sample,Vec radial,Vec normal){
    constexpr Vec light={-.476f,.544f,.689f};
    const float lit=unit(normal.dot(light)),sun=unit(radial.dot(light)*1.9f+.12f);
    const float above=sample.height-surface.sea;
    const float texture=noise(sample.direction*53.4f)*.11f+.96f;
    const float icePoint=mix(.39f,.93f,surface.temperature);
    const float snow=ease(unit((std::abs(sample.direction.z)-icePoint+unit(above*1.6f)*.22f)/.18f));
    struct Palette {Vec ground,rock;};
    constexpr Palette palettes[]{
        {{.17f,.43f,.22f},{.58f,.50f,.37f}},
        {{.26f,.49f,.23f},{.63f,.55f,.35f}},
        {{.26f,.36f,.27f},{.64f,.65f,.67f}},
        {{.62f,.35f,.15f},{.81f,.63f,.40f}}
    };
    const auto& palette=palettes[unsigned(surface.terrain)];
    const float rock=unit(sample.height*.65f+(1.f-radial.dot(normal))*3.6f+.18f);
    const float arid=unit((surface.temperature-.56f)*1.25f+(1.f-surface.atmosphere)*.27f);
    auto base=mix(mix(palette.ground,{.72f,.45f,.21f},arid),palette.rock,rock);
    if(above<0.f){
        // Tint the ground according to depth while keeping its shape visible to the brush.
        const float depth=unit(-above*.65f);
        const auto water=mix(Vec{.06f,.43f,.53f},Vec{.055f,.20f,.39f},depth);
        base=mix(base,water,.34f+depth*.31f);
        base=mix(base,{.57f,.78f,.92f},snow*.48f);
    }else{
        if(surface.sea>-.99f)base=mix({.66f,.57f,.33f},base,ease(unit(above/.09f)));
        base=mix(base,{.79f,.89f,.94f},snow);
    }
    const float diffuse=(.27f+.73f*lit)*texture;
    const float haze=(.055f+.26f*std::pow(1.f-unit(radial.z),3.f))*(.36f+.64f*sun)*surface.atmosphere;
    return base*diffuse+surface.airColor()*haze;
}
void updateGrid(Grid& grid,const Camera& camera,const Surface& surface){
    for(size_t i=0;i<grid.samples.size();++i){
        const auto local=grid.localDirections[i];
        const auto direction=camera.world(local);
        const float height=surface.height(direction);
        grid.samples[i]={direction,local*surface.radius(height),height};
    }
    for(int ring=0;ring<=rings;++ring)
        for(int segment=0;segment<=segments;++segment){
            const auto index=Grid::index(ring,segment);
            const auto& sample=grid.samples[index];
            const auto radial=grid.localDirections[index];
            Vec normal=radial;
            if(ring){
                const auto radialTangent=grid.samples[Grid::index(std::min(rings,ring+1),segment)].local-
                    grid.samples[Grid::index(ring-1,segment)].local;
                const auto circleTangent=grid.samples[Grid::index(ring,(segment+1)%segments)].local-
                    grid.samples[Grid::index(ring,(segment+segments-1)%segments)].local;
                normal=radialTangent.cross(circleTangent).unit();
                if(normal.dot(radial)<0.f)normal=normal*(-1.f);
            }
            grid.vertices[index]=vertex(camera,sample.local,color(sampleColor(surface,sample,radial,normal)));
        }
}

void drawAtmosphere(IDirect3DDevice9* device,const Camera& camera,const Surface& surface){
    if(surface.atmosphere<=0.f)return;
    constexpr float radius[]{.89f,.997f,1.055f,1.113f,1.205f};
    constexpr float opacity[]{0.f,.42f,.24f,.09f,0.f};
    const auto pigment=surface.airColor();
    for(size_t band=0;band+1<std::size(radius);++band){
        std::array<Vertex,(segments+1)*2> strip;
        for(int segment=0;segment<=segments;++segment){
            const float theta=2.f*pi*float(segment)/segments;
            const Vec radial={std::cos(theta),std::sin(theta),0};
            const float light=.21f+.79f*unit(radial.dot({-.48f,.54f,0})+.47f);
            for(size_t side=0;side<2;++side){
                const size_t layer=band+side;
                strip[size_t(segment)*2+side]=vertex(camera,radial*radius[layer],
                    color(pigment,opacity[layer]*light*surface.atmosphere));
            }
        }
        device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP,segments*2,strip.data(),sizeof(Vertex));
    }
}
void drawCursor(IDirect3DDevice9* device,const Camera& camera,const Surface& surface,
                const Direction& direction,float radius){
    const Vec center{direction[0],direction[1],direction[2]};
    const Vec reference=std::abs(center.z)>.85f?Vec{0,1,0}:Vec{0,0,1};
    const Vec tangent=reference.cross(center).unit(),bitangent=center.cross(tangent);
    const float inner=std::cos(radius),outer=std::sin(radius);
    constexpr int sides=60;
    std::array<Vertex,2*sides> lines;
    unsigned count=0;
    std::optional<Vertex> previous;
    for(int side=0;side<=sides;++side){
        const float angle=2.f*pi*float(side)/sides;
        const auto point=center*inner+(tangent*std::cos(angle)+bitangent*std::sin(angle))*outer;
        const auto local=camera.view(point);
        if(local.z<.004f){previous.reset();continue;}
        const auto v=vertex(camera,local*surface.radius(surface.height(point)),D3DCOLOR_ARGB(231,185,242,255));
        if(previous){lines[count++]=*previous;lines[count++]=v;}
        previous=v;
    }
    if(count)device->DrawPrimitiveUP(D3DPT_LINELIST,count/2,lines.data(),sizeof(Vertex));
}
}

std::optional<Direction> hit(float x,float y,int width,int height,float yaw,float pitch,float zoom){
    if(!valid(width,height,yaw,pitch,zoom))return {};
    const Camera camera(width,height,yaw,pitch,zoom);
    const float side=(x-camera.x)/camera.radius,up=(camera.y-y)/camera.radius;
    const float depthSquared=1.f-side*side-up*up;
    if(!(depthSquared>=0.f))return {};
    return camera.world({side,up,std::sqrt(depthSquared)}).array();
}
std::optional<Direction> hit(float x,float y,int width,int height,const Design& design,float yaw,float pitch,float zoom,
                            const HeightMap* heightMap){
    if(!valid(width,height,yaw,pitch,zoom) || !std::isfinite(x) || !std::isfinite(y))return {};
    const Camera camera(width,height,yaw,pitch,zoom);
    const float side=(x-camera.x)/camera.radius,up=(camera.y-y)/camera.radius;
    constexpr float outer=1.f+reliefScale;
    const float projectedSquared=side*side+up*up;
    if(projectedSquared>outer*outer)return {};
    const Surface surface(design,matchingMap(design,heightMap));
    const auto intersection=[&](float depth,Direction* result){
        const float radius=std::sqrt(projectedSquared+depth*depth);
        if(radius<.0001f)return true;
        const auto direction=camera.world({side/radius,up/radius,depth/radius});
        if(result)*result=direction.array();
        return radius<=surface.radius(surface.height(direction));
    };
    // Find the front-most intersection, including sculpted relief at the limb.
    constexpr int layers=48;
    float outside=outer;
    for(int layer=1;layer<=layers;++layer){
        float inside=outer*(1.f-float(layer)/layers);
        if(!intersection(inside,nullptr)){outside=inside;continue;}
        for(int step=0;step<12;++step){
            const float midpoint=(inside+outside)*.5f;
            if(intersection(midpoint,nullptr))inside=midpoint;
            else outside=midpoint;
        }
        Direction direction{};
        intersection(inside,&direction);
        return direction;
    }
    return {};
}

void draw(IDirect3DDevice9* device,int width,int height,const Design& design,
          float yaw,float pitch,float zoom,const std::optional<Direction>& brushCursor,float brushRadius,
          const HeightMap* heightMap){
    if(!device || !valid(width,height,yaw,pitch,zoom))return;
    Microsoft::WRL::ComPtr<IDirect3DStateBlock9> state;
    if(FAILED(device->CreateStateBlock(D3DSBT_ALL,state.GetAddressOf())))return;
    device->SetVertexShader(nullptr);
    device->SetPixelShader(nullptr);
    device->SetFVF(D3DFVF_XYZRHW|D3DFVF_DIFFUSE);
    device->SetTexture(0,nullptr);
    device->SetTextureStageState(0,D3DTSS_COLOROP,D3DTOP_SELECTARG1);
    device->SetTextureStageState(0,D3DTSS_COLORARG1,D3DTA_DIFFUSE);
    device->SetTextureStageState(0,D3DTSS_ALPHAOP,D3DTOP_SELECTARG1);
    device->SetTextureStageState(0,D3DTSS_ALPHAARG1,D3DTA_DIFFUSE);
    device->SetTextureStageState(1,D3DTSS_COLOROP,D3DTOP_DISABLE);
    device->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE);
    device->SetRenderState(D3DRS_FILLMODE,D3DFILL_SOLID);
    device->SetRenderState(D3DRS_SHADEMODE,D3DSHADE_GOURAUD);
    device->SetRenderState(D3DRS_ZENABLE,FALSE);
    device->SetRenderState(D3DRS_ZWRITEENABLE,FALSE);
    device->SetRenderState(D3DRS_FOGENABLE,FALSE);
    device->SetRenderState(D3DRS_SCISSORTESTENABLE,FALSE);
    device->SetRenderState(D3DRS_CLIPPLANEENABLE,0);
    device->SetRenderState(D3DRS_ALPHATESTENABLE,FALSE);
    device->SetRenderState(D3DRS_STENCILENABLE,FALSE);
    device->SetRenderState(D3DRS_COLORWRITEENABLE,15);
    device->SetRenderState(D3DRS_SRGBWRITEENABLE,FALSE);
    device->SetRenderState(D3DRS_LIGHTING,FALSE);
    device->SetRenderState(D3DRS_BLENDOP,D3DBLENDOP_ADD);
    device->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE,FALSE);
    device->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_SRCALPHA);
    device->SetRenderState(D3DRS_DESTBLEND,D3DBLEND_INVSRCALPHA);
    device->SetRenderState(D3DRS_ALPHABLENDENABLE,TRUE);

    constexpr DWORD dusk=D3DCOLOR_ARGB(209,5,12,30);
    constexpr DWORD midnight=D3DCOLOR_ARGB(239,4,8,23);
    const Vertex background[]={{0,0,0,1,dusk},{float(width),0,0,1,midnight},
                               {0,float(height),0,1,midnight},{float(width),float(height),0,1,midnight}};
    device->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP,2,background,sizeof(Vertex));
    const Camera camera(width,height,yaw,pitch,zoom);
    const auto* sampled=matchingMap(design,heightMap);
    const Surface surface(design,sampled);
    drawAtmosphere(device,camera,surface);
    device->SetRenderState(D3DRS_ALPHABLENDENABLE,FALSE);
    static Grid grid;
    if(grid.changed(camera,design,yaw,pitch,sampled))updateGrid(grid,camera,surface);
    device->DrawIndexedPrimitiveUP(D3DPT_TRIANGLELIST,0,UINT(grid.vertices.size()),UINT(grid.triangles.size()/3),
        grid.triangles.data(),D3DFMT_INDEX16,grid.vertices.data(),sizeof(Vertex));
    if(brushCursor){
        device->SetRenderState(D3DRS_ALPHABLENDENABLE,TRUE);
        drawCursor(device,camera,surface,*brushCursor,brushRadius);
    }
    state->Apply();
}
}
