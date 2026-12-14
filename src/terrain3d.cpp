#include "world.h"
#include "work_party.h"
#include "planet_flight.h"
#include "terrain3d.h"
#include "season.h"
#include "season_course.h"
#include "space_skin.h"
#include <Spore/App/cViewer.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace terrain3d {
namespace {
constexpr float pi = living::pi;
constexpr float tau = 2 * pi;
float sat(float x) { return std::clamp(x, 0.f, 1.f); }
float mix(float a, float b, float t) { return a + (b-a)*t; }
float smooth(float a, float b, float x) {
    const float t = sat((x-a)/(b-a));
    return t*t*(3-2*t);
}
struct V { float x,y,z; };
V operator+(V a,V b) { return {a.x+b.x,a.y+b.y,a.z+b.z}; }
V operator-(V a,V b) { return {a.x-b.x,a.y-b.y,a.z-b.z}; }
V operator*(V a,float s) { return {a.x*s,a.y*s,a.z*s}; }
float dot(V a,V b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
V cross(V a,V b) { return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x}; }
V unit(V v) { return v*(1/std::sqrt(std::max(dot(v,v),1e-12f))); }
V direction(float longitude,float latitude) {
    const float r=std::cos(latitude);
    return {r*std::cos(longitude),r*std::sin(longitude),std::sin(latitude)};
}
struct Frame {
    V x,y,n;
    V vector(float a,float b,float c) const { return x*a+y*b+n*c; }
};
Frame axes(V n) {
    const V x=unit(cross(std::abs(n.z)<.998f ? V{0,0,1} : V{0,1,0},n));
    return {x,cross(n,x),n};
}
const Frame face=axes(unit({0,-1,.50f}));
V cheek(float x,float y) { return unit(face.vector(x,y,1)); }

using Color = V; // sRGB channels in the artist's 0..255 palette.
Color blend(Color a,Color b,float t) { return a+(b-a)*sat(t); }
DWORD packed(Color c) {
    auto channel=[](float x) {return DWORD(std::clamp(x,0.f,255.f)+.5f);};
    return D3DCOLOR_XRGB(channel(c.x),channel(c.y),channel(c.z));
}
uint32_t scramble(uint32_t x) {
    x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; return x ^ (x >> 16);
}
float fraction(uint32_t bits) { return float(bits>>8)*(1.f/16777216.f); }
struct Random {
    uint32_t state;
    float next() { return fraction(scramble(++state)); }
    V onSphere() { const float a=next()*tau, z=next()*2-1, r=std::sqrt(1-z*z); return {r*std::cos(a),r*std::sin(a),z}; }
};
float noise(V p) {
    const int x=int(std::floor(p.x)),y=int(std::floor(p.y)),z=int(std::floor(p.z));
    const float a=smooth(0,1,p.x-x),b=smooth(0,1,p.y-y),c=smooth(0,1,p.z-z);
    auto sample=[](int i,int j,int k) {
        return fraction(scramble(uint32_t(i)*73856093U ^ uint32_t(j)*19349663U ^ uint32_t(k)*83492791U)) * 2-1;
    };
    auto plane=[&](int k) {
        return mix(mix(sample(x,y,k),sample(x+1,y,k),a),mix(sample(x,y+1,k),sample(x+1,y+1,k),a),b);
    };
    return mix(plane(z),plane(z+1),c);
}
float detail(V n) { return noise(n*6.2f)*.55f+noise(n*14.7f)*.29f+noise(n*33.2f)*.16f; }

struct Vertex { V p,n; DWORD color; float u,v; };
constexpr DWORD fvf=D3DFVF_XYZ|D3DFVF_NORMAL|D3DFVF_DIFFUSE|D3DFVF_TEX1;
struct Mesh {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    UINT surfaceTriangles=0;
    uint32_t add(V p,V n,Color color) {
        vertices.push_back({p,n,packed(color),0,0}); return uint32_t(vertices.size()-1);
    }
    void tri(uint32_t a,uint32_t b,uint32_t c) {indices.insert(indices.end(),{a,b,c});}
    template<class Sample> void grid(int columns,int rows,Sample sample) {
        uint32_t base=uint32_t(vertices.size()),stride=uint32_t(columns+1);
        for(int j=0;j<=rows;j++) for(int i=0;i<=columns;i++) {
            sample(float(i)/columns,float(j)/rows);
            if(i && j) {
                uint32_t k=base+uint32_t(j)*stride+uint32_t(i);
                tri(k-stride-1,k-stride,k);tri(k-stride-1,k,k-1);
            }
        }
    }
};
// Compound all static geometry for one body into a single indexed draw.
struct Buffer {
    IDirect3DVertexBuffer9* vb=nullptr;
    IDirect3DIndexBuffer9* ib=nullptr;
    UINT count=0,triangles=0,surfaceTriangles=0;
    void free() { if(vb) vb->Release(); if(ib) ib->Release(); vb=nullptr;ib=nullptr; }
    bool upload(IDirect3DDevice9* d,const Mesh& m) {
        count=UINT(m.vertices.size());triangles=UINT(m.indices.size()/3);surfaceTriangles=m.surfaceTriangles;
        const UINT vs=count*sizeof(Vertex),is=triangles*3*sizeof(uint32_t);
        if(FAILED(d->CreateVertexBuffer(vs,D3DUSAGE_WRITEONLY,fvf,D3DPOOL_MANAGED,&vb,nullptr)) ||
           FAILED(d->CreateIndexBuffer(is,D3DUSAGE_WRITEONLY,D3DFMT_INDEX32,D3DPOOL_MANAGED,&ib,nullptr))) return false;
        void* data=nullptr;
        if(FAILED(vb->Lock(0,vs,&data,0))) return false;
        std::memcpy(data,m.vertices.data(),vs); if(FAILED(vb->Unlock())) return false;
        if(FAILED(ib->Lock(0,is,&data,0))) return false;
        std::memcpy(data,m.indices.data(),is); return SUCCEEDED(ib->Unlock());
    }
    bool render(IDirect3DDevice9* d,IDirect3DTexture9* colorMap=nullptr) const {
        if(FAILED(d->SetStreamSource(0,vb,0,sizeof(Vertex))) || FAILED(d->SetIndices(ib))) return false;
        if(surfaceTriangles) {
            d->SetTexture(0,colorMap);d->SetTextureStageState(0,D3DTSS_COLOROP,D3DTOP_MODULATE);
            const HRESULT result=d->DrawIndexedPrimitive(D3DPT_TRIANGLELIST,0,0,count,0,surfaceTriangles);
            d->SetTexture(0,nullptr);d->SetTextureStageState(0,D3DTSS_COLOROP,D3DTOP_SELECTARG1);
            if(FAILED(result)) return false;
        }
        return SUCCEEDED(d->DrawIndexedPrimitive(D3DPT_TRIANGLELIST,0,0,count,surfaceTriangles*3,triangles-surfaceTriangles));
    }
};
Buffer bodies[3],night;
constexpr int homeColumns=256,homeRows=128;
constexpr int surfaceColumns[]={homeColumns,192,176},surfaceRows[]={homeRows,96,88};
IDirect3DTexture9* maps[3]{};
IDirect3DTexture9* galaxyArms=nullptr;
IDirect3DTexture9* alternateMaps[2]{};
std::vector<DWORD> alternatePixels[2];
IDirect3DDevice9* boundDevice=nullptr;

struct Landmass {
    Frame frame;
    float width,length,tilt,peak;
    Landmass(float lon,float lat,float w,float l,float t,float h):
        frame(axes(direction(lon,lat))),width(w),length(l),tilt(t),peak(h) {}
};
const Landmass lands[]={
    {-.12f,.72f,.65f,.59f,.35f,.15f},{.53f,1.12f,.42f,.62f,-.4f,.14f},
    {1.50f,-.38f,.88f,.55f,-.43f,.19f},{2.17f,-.69f,.47f,.63f,.31f,.125f},
    {3.24f,.66f,.76f,.53f,.37f,.145f},{3.89f,.98f,.45f,.52f,.30f,.185f},
    {4.74f,-.41f,.57f,.54f,-.30f,.13f},{5.33f,-.73f,.64f,.48f,.25f,.11f},
    {.16f,-1.20f,.50f,.47f,-.5f,.11f},{1.86f,.64f,.26f,.22f,.30f,.06f},
    {3.58f,-.47f,.27f,.22f,.10f,.06f}
};
struct Ground { float radius,shore,ridge; Color color; };
// Highlands stand above each inhabited coast; the drainage basin ends at the tidal flats.
float coastLand(V p) {
    const float angle=std::atan2(p.y,p.x);
    const float x=std::remainder(angle,pi/2);
    const float lat=std::asin(std::clamp(p.z,-1.f,1.f));
    const float bend=.13f*std::sin(lat*5);
    return .42f-std::sqrt((x-bend)*(x-bend)*.85f+(lat-.34f)*(lat-.34f)*.88f);
}
float inlet(V p) {
    const float a=std::remainder(std::atan2(p.y,p.x),pi/2);
    const float lat=std::asin(std::clamp(p.z,-1.f,1.f));
    const float dx=(a-.19f)/.11f,dy=(lat+.12f)/.21f;
    return (std::sqrt(dx*dx+dy*dy)-1)*.20f;
}
bool townDistrict(V n) {
    const float lon=std::abs(std::remainder(std::atan2(n.y,n.x),pi/2));
    return lon<.32f && n.z>-.06f && n.z<.36f;
}
Ground planet(V p) {
    float footprint=-1.5f,crest=0;
    const float grain=detail(p);
    for(const auto& land:lands) {
        const float facing=dot(p,land.frame.n);
        if(facing<.39f) continue;
        const float x=dot(p,land.frame.x),y=dot(p,land.frame.y);
        const float u=(x+y*land.tilt)/land.width, v=(y-x*land.tilt)/land.length;
        footprint=std::max(footprint,1-std::sqrt(u*u+v*v));
        const float fold=v+.23f*std::sin(u*5.2f)+grain*.38f;
        const float spine=sat(1-std::abs(fold)*2.8f)*sat(1-u*u*1.75f);
        crest=std::max(crest,land.peak*spine*spine);
    }
    const float shore=std::min(inlet(p),std::max(footprint+grain*.37f+noise(p*2.9f)*.135f,
                                                coastLand(p)+grain*.045f));
    const float ridge=crest*smooth(.04f,.25f,shore);
    float height=.014f*smooth(-.017f,.02f,shore)+.052f*smooth(.015f,.32f,shore)+ridge;
    const float striation=std::sin(p.x*21+p.z*14+noise(p*4)*3);
    Color c;
    if(shore<0) {
        c=blend({20,67,126},{26,140,168},smooth(-.84f,-.12f,shore)*.87f+.1f*grain);
        c=blend(c,{88,209,195},smooth(-.22f,-.025f,shore));
        c=blend(c,{202,237,208},(1-smooth(.009f,.034f,std::abs(shore+.037f)))*.85f);
        c=c*(1+.037f*striation+.08f*grain);
    } else {
        c=blend({237,209,148},{138,191,86},smooth(.025f,.125f,shore));
        c=blend(c,{65,151,80},smooth(.12f,.36f,shore)*(.67f+.28f*grain));
        c=blend(c,{159,143,108},smooth(.027f,.069f,ridge));
        c=blend(c,{108,110,120},smooth(.073f,.13f,ridge));
        c=blend(c,{232,229,196},smooth(.112f,.153f,ridge+grain*.027f));
        c=c*(1+.12f*grain+.027f*striation);
    }
    const float facing=dot(p,face.n);
    if(facing>.84f) {
        const float x=dot(p,face.x)/facing,y=dot(p,face.y)/facing;
        const float mask=1-smooth(.62f,1.17f,(x*x/.201f)+(y+.008f)*(y+.008f)/.132f);
        const float nose=std::exp(-91*x*x-210*(y+.042f)*(y+.042f));
        const float socket=std::exp(-52*(std::abs(x)-.23f)*(std::abs(x)-.23f)-71*(y-.08f)*(y-.08f));
        height=mix(height,.004f+.060f*nose+.087f*socket,mask);
        Color skin=blend({56,136,139},{101,179,152},sat(.46f+grain*.31f+nose*.34f+socket*.18f));
        const float stripe=std::cos(y*85+x*x*95+3*grain);
        skin=blend(skin,{45,116,135},smooth(.20f,.47f,std::abs(x))*smooth(.27f,1.f,stripe)*.52f);
        c=blend(c,skin,mask);
    }
    return {1+height,shore,ridge,c};
}
struct Crater { V n; float r; };
const std::vector<Crater>& craters() {
    static const auto result=[] {
        Random random{541}; std::vector<Crater> list;
        for(int i=0;i<51;i++) {
            const V n=random.onSphere(); const float r=i<11?.14f+.15f*random.next():.044f+.087f*random.next();
            if(dot(n,face.n)>.91f) continue;
            list.push_back({n,r});
        }
        return list;
    }();
    return result;
}
Ground moon(V p) {
    const float grain=detail(p),zone=noise(p*2.6f),shelf=noise(p*7.5f);
    float radius=1+.035f*zone+.016f*grain,rim=0,basin=0;
    for(auto crater:craters()) {
        const float d2=2*(1-dot(p,crater.n))/(crater.r*crater.r);
        if(d2>=1.7f) continue;
        const float r=std::sqrt(std::max(0.f,d2));
        const float lip=1-smooth(.025f,.26f,std::abs(r-.87f));
        const float hollow=1-smooth(.43f,.9f,r);
        radius+=crater.r*(lip*.12f-hollow*.24f);
        rim=std::max(rim,lip);basin=std::max(basin,hollow);
    }
    Color color=blend({97,63,100},{199,109,64},smooth(-.5f,.58f,zone+grain*.5f));
    color=blend(color,{70,74,93},.75f*basin);
    color=blend(color,{238,179,103},.68f*rim);
    color=color*(1+shelf*.078f+grain*.1f);
    return {radius,0,0,color};
}
Ground archipelago(V p) {
    const float banks=noise(p*2.8f)*.72f+noise(p*6.8f)*.24f+noise(p*17.f)*.10f;
    const float shore=std::min(inlet(p),std::max(banks-.23f,coastLand(p)*.46f));
    const float crest=smooth(.015f,.30f,shore)*(.05f+.07f*std::abs(noise(p*11.f)));
    Color c=blend({16,52,112},{24,143,172},smooth(-.7f,-.12f,shore));
    c=blend(c,{84,220,201},smooth(-.14f,-.025f,shore));
    c=blend(c,{238,224,163},smooth(-.023f,.009f,shore));
    c=blend(c,{68,154,117},smooth(.012f,.13f,shore));
    return {1+crest,shore,crest,c};
}
Ground ground(int body,V normal) {
    return body==0?planet(normal):(body==1?archipelago(normal):moon(normal));
}
template<class Surface>
void landscape(Mesh& mesh,int lon,int lat,Surface sample) {
    // A single shared normal across the longitude seam, including both poles.
    const uint32_t start=uint32_t(mesh.vertices.size());
    mesh.grid(lon,lat,[&](float u,float v) {
        V n=direction(tau*u,(v-.5f)*pi);
        const Ground g=sample(n);
        auto& vertex=mesh.vertices[mesh.add(n*g.radius,n,{255,255,255})];
        vertex.u=u;vertex.v=v;
    });
    auto point=[&](int x,int y){return mesh.vertices[start+y*(lon+1)+(x+lon)%lon].p;};
    for(int j=1;j<lat;j++) for(int i=0;i<=lon;i++) {
        auto& v=mesh.vertices[start+j*(lon+1)+i];
        v.n=unit(cross(point(i+1,j)-point(i-1,j),point(i,j+1)-point(i,j-1)));
    }
    mesh.surfaceTriangles=UINT(mesh.indices.size()/3);
}

Color surfaceColor(V p,int body,std::array<Color,2>* alternates=nullptr) {
    const Ground groundSample=ground(body,p);
    Color c=groundSample.color;
    const float grains=noise(p*273.f),flecks=noise(p*88.f),ribs=noise(p*41.f);
    if(body==2) {
        const float seams=std::abs(noise(p*12.f)+.25f*ribs);
        return blend(c,{224,190,157},.19f*(1-smooth(.012f,.065f,seams)))*
               (1+.092f*grains+.065f*flecks+.032f*ribs);
    }
    const float facial=smooth(.90f,.968f,dot(face.n,p));
    if(groundSample.shore<0) {
        const float front=groundSample.shore+.035f+.014f*flecks;
        const float broken=.38f+.62f*smooth(-.40f,.50f,noise(p*34.f));
        const float foam=1-smooth(.002f,.012f,std::abs(front));
        const float wash=1-smooth(.003f,.012f,std::abs(front+.052f+.018f*ribs));
        // Irregular trains of wave crests. Noise changes their direction near the shoals.
        const float swell=std::sin(p.z*192.f+p.x*46.f+noise(p*19.f)*5.8f+flecks*.84f);
        const float wave=smooth(.68f,.995f,swell)*smooth(.03f,.55f,ribs+.24f*flecks);
        c=blend(c,{181,232,209},(foam*.85f+wash*.43f)*broken*(1-facial));
        c=blend(c,{123,202,204},wave*(.15f+.19f*smooth(-.65f,-.10f,groundSample.shore))*(1-facial));
        c=c*(1+.022f*grains+.033f*flecks);
    } else {
        const float rock=smooth(.013f,.064f,groundSample.ridge);
        float cleft=smooth(.2f,.85f,std::sin(p.z*180.f+p.x*113.f+8*ribs));
        c=c*(1+(.08f+.05f*rock)*grains+.07f*flecks+.07f*ribs-.10f*cleft*rock);
        c=blend(c,{202,195,128},smooth(.71f,.94f,flecks)*(.44f-.24f*rock));
    }
    if(alternates && groundSample.shore>=0) {
        const float inland=smooth(.014f,.24f,groundSample.shore);
        const float stone=smooth(.026f,.086f,groundSample.ridge);
        const float shade=1.f+(.14f*grains+.12f*flecks+.14f*ribs)+.10f*detail(p*3.f);
        const float grain=smooth(-.45f,.45f,ribs);
        const float opacity=smooth(0,.044f,groundSample.shore)*(1-facial*.82f);
        auto finish=[&](Color sand,Color ground,Color mountain) {
            return blend(c,blend(blend(sand,ground,inland),mountain,stone*.83f)*shade,opacity);
        };
        *alternates={finish({193,166,195},blend({105,75,156},{178,107,179},grain),{101,93,141}),
                     finish({238,188,131},blend({173,82,45},{220,136,62},grain),{135,83,68})};
    } else if(alternates) {
        *alternates={c,c};
    }
    return c;
}
bool uploadAlbedo(IDirect3DDevice9* d,IDirect3DTexture9** out,int width,std::vector<DWORD>& pixels) {
    int height=width/2;
    if(FAILED(d->CreateTexture(width,height,0,0,D3DFMT_X8R8G8B8,D3DPOOL_MANAGED,out,nullptr))) return false;
    for(UINT level=0;level<(*out)->GetLevelCount();level++) {
        D3DLOCKED_RECT lock{};if(FAILED((*out)->LockRect(level,&lock,nullptr,0))) return false;
        for(int y=0;y<height;y++)
            std::memcpy(static_cast<char*>(lock.pBits)+y*lock.Pitch,pixels.data()+y*width,width*sizeof(DWORD));
        if(FAILED((*out)->UnlockRect(level))) return false;
        const int nextW=std::max(1,width/2),nextH=std::max(1,height/2);
        for(int y=0;y<nextH;y++) for(int x=0;x<nextW;x++) {
            DWORD sum[3]{};
            for(int b=0;b<2;b++) for(int a=0;a<2;a++){
                const DWORD pixel=pixels[std::min(y*2+b,height-1)*width+std::min(x*2+a,width-1)];
                for(int k=0;k<3;k++) sum[k]+=(pixel>>(k*8))&255;
            }
            pixels[y*nextW+x]=D3DCOLOR_XRGB(sum[2]/4,sum[1]/4,sum[0]/4);
        }
        width=nextW;height=nextH;
    }
    return true;
}
constexpr int albedoWidth=1024;
bool albedo(IDirect3DDevice9* d,IDirect3DTexture9** out,int body) {
    constexpr int width=albedoWidth,height=width/2;
    std::vector<DWORD> pixels(size_t(width)*height);
    if(body==0)for(auto& alternate:alternatePixels)alternate.resize(pixels.size());
    for(int y=0;y<height;y++) for(int x=0;x<width;x++) {
        const size_t index=size_t(y)*width+x;
        const V n=direction((float(x)+.5f)*tau/width,((float(y)+.5f)/height-.5f)*pi);
        std::array<Color,2> alternates{};
        pixels[index]=packed(surfaceColor(n,body,body==0?&alternates:nullptr));
        if(body==0)for(size_t i=0;i<alternates.size();++i)alternatePixels[i][index]=packed(alternates[i]);
    }
    return uploadAlbedo(d,out,width,pixels);
}

void ellipsoid(Mesh& mesh,V center,const Frame& f,V size,Color color,int slices=16,int bands=10) {
    mesh.grid(slices,bands,[&](float u,float v){
        const V s=direction(u*tau,(v-.5f)*pi);
        mesh.add(center+f.vector(s.x*size.x,s.y*size.y,s.z*size.z),
            unit(f.vector(s.x/size.x,s.y/size.y,s.z/size.z)),color);
    });
}
struct Joint { V p;float radius; };
void tube(Mesh& mesh,const std::vector<Joint>& path,Color root,Color tip,int sides=8) {
    if(path.size()<2) return;
    const int steps=int(path.size())-1;
    Frame previous=axes(unit(path[1].p-path[0].p));
    std::vector<Frame> ring;
    for(int i=0;i<=steps;i++) {
        const V t=unit(path[std::min(i+1,steps)].p-path[std::max(0,i-1)].p);
        const V x=unit(previous.x-t*dot(t,previous.x));
        previous={x,cross(t,x),t};ring.push_back(previous);
    }
    mesh.grid(sides,steps,[&](float u,float v){
        const int i=int(v*steps+.5f);const float a=u*tau;
        const V radial=ring[i].vector(std::cos(a),std::sin(a),0);
        const int lo=std::max(i-1,0),hi=std::min(i+1,steps);
        const V span=path[hi].p-path[lo].p;
        const float slope=(path[hi].radius-path[lo].radius)/std::sqrt(std::max(1e-10f,dot(span,span)));
        mesh.add(path[i].p+radial*path[i].radius,unit(radial-ring[i].n*slope),blend(root,tip,v));
    });
}
void leaf(Mesh& mesh,V foot,V outward,V up,float length,float width,Color base,Color edge) {
    const V side=unit(cross(up,outward));
    auto position=[&](float u,float v){
        const float w=std::sin(pi*v)*width;
        return foot+outward*(length*v)+side*(u*w)+up*(length*(.55f*std::sin(pi*v)+.12f*v)-w*.50f*std::abs(u));
    };
    mesh.grid(4,6,[&](float s,float v){
        const float u=s*2-1;
        const V a=position(u+.015f,v)-position(u-.015f,v);
        const V b=position(u,v+.015f)-position(u,v-.015f);
        V normal=unit(cross(b,a)); if(dot(normal,up)<0) normal=normal*-1;
        const Color col=blend(base,edge,.28f*v+.52f*std::abs(u)+.19f*(1-smooth(0,.26f,std::abs(u))));
        mesh.add(position(u,v),normal,col);
    });
}
void foliage(Mesh& mesh,V p,Frame f,float h,float angle,int kind) {
    const V out=f.vector(std::cos(angle),std::sin(angle),0);
    if(kind==0) {
        // Crooked stalks carry fleshy rosettes with a pronounced central vein.
        const V crown=p+f.n*h+out*(h*.19f);
        tube(mesh,{{p-f.n*h*.09f,h*.10f},{p+f.n*h*.36f-out*h*.10f,h*.077f},
              {p+f.n*h*.70f,h*.057f},{crown,h*.042f}},{117,96,64},{179,157,84});
        for(int k=0;k<6;k++){
            const float a=angle+k*tau/6;
            leaf(mesh,crown,f.vector(std::cos(a),std::sin(a),0),f.n,
                h*(.52f+.11f*std::sin(k*2.f)),h*.105f,{34,106,79},{155,201,81});
        }
        ellipsoid(mesh,crown+f.n*(h*.075f),f,{h*.088f,h*.088f,h*.13f},{232,157,79},8,5);
    } else if(kind==1) {
        // Folded umbrella caps have a contrasting gill ring and lobed edges.
        const V top=p+f.n*h+out*(h*.17f);
        tube(mesh,{{p-f.n*h*.07f,h*.077f},{p+f.n*h*.52f,h*.05f},{top,h*.055f}},
             {103,100,68},{227,185,113},6);
        mesh.grid(18,7,[&](float u,float v){
            const float a=u*tau, wave=std::cos(7*a),theta=v*pi;
            const float r=h*.35f*std::sin(theta)*(1+.08f*wave);
            const V lateral=f.vector(std::cos(a),std::sin(a),0);
            const float z=h*(.20f*std::cos(theta)+.10f*std::cos(2*theta)+.024f*wave*std::sin(theta));
            Color col=v>.6f?blend({211,147,109},{246,208,134},.5f+.5f*wave):
                blend({159,65,117},{235,117,119},.28f+.42f*std::cos(theta)+.15f*wave);
            mesh.add(top+lateral*r+f.n*z,unit(lateral*std::sin(theta)+f.n*(1.8f*std::cos(theta))),col);
        });
    } else {
        for(int k=0;k<5;k++){
            const float a=angle+k*2.4f;
            const V lean=f.vector(std::cos(a),std::sin(a),0);
            const float rise=h*(.5f+.48f*std::abs(std::sin(1.7f*k+.3f)));
            const V tip=p+f.n*rise+lean*(h*.32f);
            const V joint=p+f.n*(rise*.46f)+lean*h*.09f;
            tube(mesh,{{p-f.n*h*.06f,h*.080f},{joint,h*.087f},{tip,h*.062f}},
                 {47,133,115},{238,136,86},8);
            const Frame mouth=axes(unit(tip-joint));
            mesh.grid(10,4,[&](float u,float v){
                const float a=tau*u, radius=h*(.071f+.018f*std::sin(pi*v)-.047f*v*v);
                const V radial=mouth.vector(std::cos(a),std::sin(a),0);
                mesh.add(tip+radial*radius+mouth.n*(h*.029f*std::sin(pi*v)-h*.033f*v*v),
                         unit(radial*(1-2*v)+mouth.n*.8f),blend({239,151,93},{98,81,80},v*v));
            });
            if(k%2==0) {
                const V bud=joint+lean*(h*.19f)+f.n*h*.13f;
                tube(mesh,{{joint,h*.053f},{bud,h*.042f},{bud+f.n*h*.052f,h*.009f}},
                     {161,133,90},{247,174,98},7);
            }
        }
    }
}
void wildFlora(Mesh& mesh) {
    Random random{407};
    for(int i=0;i<370;i++) {
        const V cluster=random.onSphere();const Ground g=planet(cluster);
        if(g.shore<.12f || g.ridge>.048f || dot(cluster,face.n)>.89f) continue;
        const Frame tangent=axes(cluster);
        const int kind=random.next()>.76f?1:0;
        for(int k=0;k<3;k++) {
            const float a=random.next()*tau;
            const V n=unit(cluster+tangent.vector(std::cos(a),std::sin(a),0)*(.028f+.05f*random.next()));
            const Ground terrain=planet(n);
            if(terrain.shore<.085f || terrain.ridge>.057f || townDistrict(n)) continue;
            foliage(mesh,n*terrain.radius,axes(n),.026f+.057f*random.next(),a,kind);
        }
    }
    // Boulder gardens and low succulent ground cover break up slopes between the taller groves.
    for(int i=0;i<720;i++) {
        const V n=random.onSphere();const auto g=planet(n);
        if(g.shore<.015f || dot(n,face.n)>.90f || townDistrict(n)) continue;
        const Frame f=axes(n);const V p=n*g.radius;
        const float size=.006f+.020f*random.next(),a=tau*random.next();
        if(g.ridge>.025f || random.next()<.40f) {
            ellipsoid(mesh,p,f,{size,size*(.6f+.5f*random.next()),size*.62f},
                blend({102,113,105},{189,172,125},random.next()),7,4);
        } else {
            for(int j=0;j<6;j++){
                const float theta=a+j*tau/6;
                leaf(mesh,p,f.vector(std::cos(theta),std::sin(theta),0),n,size*1.5f,size*.31f,
                     {52,119,86},{153,187,92});
            }
        }
    }
}
struct FaceStyle {
    Color skin,brow,lid,irisInner,irisOuter;
    float spacing,eyeY,browInner,browArc,browSlope,browRadius;
    V scale;
};
constexpr FaceStyle homeFaces[]={
    {{83,172,152},{51,132,125},{94,169,144},{47,146,134},{190,209,104},
     .210f,.095f,.208f,.096f,-.040f,.034f,{1,1,1}},
    {{104,150,178},{65,95,155},{101,144,171},{149,83,197},{238,188,252},
     .190f,.105f,.242f,.128f,-.048f,.022f,{.91f,1.16f,1.11f}},
    {{138,160,123},{93,110,69},{142,155,111},{182,70,37},{254,174,81},
     .231f,.088f,.147f,.031f,.095f,.042f,{1.16f,.76f,.93f}}
};
FaceStyle faceStyle(bool lunar,int style) {
    if(!lunar)return homeFaces[style];
    FaceStyle moon=homeFaces[0];
    moon.skin={142,121,145};
    moon.brow={126,112,135};
    moon.lid={148,132,146};
    moon.irisInner={185,120,58};
    moon.irisOuter={241,195,87};
    return moon;
}
void makeFace(Mesh& mesh,bool lunar,int style=0) {
    const FaceStyle part=faceStyle(lunar,style);
    const Color skin=part.skin,brow=part.brow;
    for(int sign:{-1,1}) {
        const V n=cheek(sign*part.spacing,part.eyeY);
        const Frame f=axes(n);
        ellipsoid(mesh,n*1.008f,f,{.186f*part.scale.x,.173f*part.scale.y,.122f*part.scale.z},skin,32,16);
        // The brow sweeps backward into the surface at the outer corners.
        std::vector<Joint> path;
        for(int k=0;k<=14;k++) {
            float t=float(k)/14;
            float x=sign*(.048f+.335f*t);
            const float y=part.browInner+part.browArc*std::sin(pi*t)+part.browSlope*t;
            path.push_back({cheek(x,y)*(1.034f+.063f*std::sin(pi*t)),.004f+part.browRadius*std::sin(pi*t)});
        }
        tube(mesh,path,brow,skin,12);
        // Nostrils are recessed dark ovals in small fleshy folds.
        V nostril=cheek(sign*.052f,-.046f);
        if(!lunar) {
            ellipsoid(mesh,nostril*1.055f,axes(nostril),{.043f,.032f,.019f},skin);
            ellipsoid(mesh,nostril*1.072f,axes(nostril),{.012f,.007f,.004f},brow*.55f);
        }
    }
    auto smile=[](float x){return -.230f+.073f*x*x+.008f*x;};
    // A concave oral cavity lies inside two separately modelled, tapering lips.
    mesh.grid(40,9,[&](float u,float v){
        const float x=2*u-1,t=v*2-1,w=sat(1-x*x);
        V n=cheek(x*.307f,smile(x)+t*(.035f*w+.002f));
        mesh.add(n*(1.018f+.022f*t*t*w),n,blend({46,44,61},{106,62,69},smooth(-.4f,-1.f,t)*w));
    });
    for(int edge:{-1,1}) {
        std::vector<Joint> path;
        for(int k=0;k<=36;k++) {
            const float x=k/18.f-1,w=sat(1-x*x);
            V n=cheek(x*.314f,smile(x)+edge*(.036f*w+.003f));
            path.push_back({n*(1.023f+.009f*w),.001f+(.010f+(edge<0?.012f:.004f))*w});
        }
        tube(mesh,path,lunar?skin:style?skin*.93f:Color{86,156,136},
             lunar?brow:style?skin*1.03f:Color{95,167,142},10);
    }
}
void eyes(Mesh& mesh,bool lunar,float open,float clock,int style=0) {
    const FaceStyle part=faceStyle(lunar,style);
    for(int sign:{-1,1}) {
        const V n=cheek(sign*part.spacing,part.eyeY);
        const Frame f=axes(n);const V center=n*1.087f;
        const V size{.139f*part.scale.x,.143f*part.scale.y,.117f*part.scale.z};
        const float gaze=.075f*std::sin(clock*.43f)+.048f;
        // Concentric corneal geometry preserves the iris and pupil at grazing angles.
        mesh.grid(34,26,[&](float u,float v){
            const float a=tau*u,t=pi*v;
            const float sx=std::sin(t)*std::cos(a),sy=std::sin(t)*std::sin(a),sz=std::cos(t);
            const float dx=sx-gaze,dy=sy+.005f,r=std::sqrt(dx*dx+dy*dy);
            Color col={239,231,185};
            if(sz>0 && r<.716f) {
                const float fiber=.5f+.5f*std::sin(a*29+1.15f*std::sin(a*9)+r*15);
                col=blend(part.irisInner,part.irisOuter,fiber*(1-.45f*r));
                col=blend(col,{26,66,74},smooth(.53f,.69f,r));
                col=blend({13,32,44},col,smooth(.29f,.39f,r));
            }
            mesh.add(center+f.vector(sx*size.x,sy*size.y,sz*size.z),
                unit(f.vector(sx/size.x,sy/size.y,sz/size.z)),col);
        });
        const V glint=center+f.vector(-.026f*part.scale.x,.037f*part.scale.y,.110f*part.scale.z);
        ellipsoid(mesh,glint,f,{.014f,.017f,.009f},{255,252,228},10,7);
        // The upper and lower lids slide over the eyeball. The folded rim stays visible when asleep.
        for(int upper:{-1,1}) {
            std::vector<Joint> rim;
            auto lid=[&](float u,float v){
                const float a=(u-.5f)*pi;
                const float edge=upper>0?mix(-.085f,1.00f,open):mix(-.11f,-.95f,open);
                const float b=mix(edge,upper*pi*.57f,v);
                return V{std::sin(a),std::cos(a)*std::sin(b),std::cos(a)*std::cos(b)};
            };
            const Color color=part.lid;
            const V lidSize{.145f*part.scale.x,.150f*part.scale.y,.131f*part.scale.z};
            mesh.grid(25,9,[&](float u,float v){
                V s=lid(u,v);
                mesh.add(center+f.vector(s.x*lidSize.x,s.y*lidSize.y,s.z*lidSize.z),unit(f.vector(s.x,s.y,s.z)),
                    blend(color*.82f,color*1.07f,smooth(0,.35f,v)));
            });
            for(int k=0;k<=24;k++) {
                const float u=k/24.f;const V s=lid(u,0);
                rim.push_back({center+f.vector(s.x*lidSize.x,s.y*lidSize.y,s.z*(lidSize.z+.001f)),
                              .002f+.004f*std::sin(u*pi)});
            }
            tube(mesh,rim,color*.74f,color*.74f,6);
        }
    }
}

Buffer shorePlants[2],traits[2],distantEyes[2],customFaces[3],customDistantEyes[2];
// Local coastal patches grow around the point where the colony meets its shore.
// The patch origin is at water level so size changes stay anchored to the crust.
void shorePatch(Mesh& mesh,int kind) {
    Random random{uint32_t(759+kind)};
    for(int i=0;i<23;i++) {
        const float a=random.next()*tau, distance=.02f+.12f*std::sqrt(random.next());
        const V foot={std::cos(a)*distance,std::sin(a)*distance,-.01f};
        const float h=.043f+.069f*random.next();
        foliage(mesh,foot,{{1,0,0},{0,1,0},{0,0,1}},h,a,kind==0?2:(i%4?0:1));
    }
}
void sail(Mesh& mesh) {
    // One ribbed dorsal sail, with its roots following the polar meridian.
    auto point=[](float u,float v) {
        const V n=unit({.16f,std::sin((u-.5f)*1.83f),std::cos((u-.5f)*1.83f)});
        const float height=.41f*std::pow(std::max(0.f,std::sin(pi*u)),.7f)*(.78f+.22f*std::cos(10*pi*u));
        return n*(1.045f+height*v)+V{-.09f*v*v,.035f*v*v,0};
    };
    for(int side:{-1,1}) mesh.grid(36,9,[&](float u,float v){
        const V p=point(u,v)+V{side*.018f*(1-v),0,0};
        V norm=unit(cross(point(u+.001f,v)-point(u-.001f,v),point(u,v+.001f)-point(u,v-.001f)));
        if(norm.x*side<0) norm=norm*-1;
        mesh.add(p,norm,blend({47,134,124},{233,142,71},v));
    });
    for(int i=0;i<=5;i++) {
        const float u=.027f+.946f*i/5;
        tube(mesh,{{point(u,0),.022f},{point(u,.5f),.014f},{point(u,1),.003f}},
             {86,132,94},{241,190,114},9);
    }
}
void roots(Mesh& mesh) {
    for(int side=0;side<9;side++){
        const float a=side*tau/9+.29f;
        const V n=direction(a,-.47f),along=direction(a+pi/2,0);
        const V elbow=n*1.143f+V{0,0,-.08f};
        const V wrist=n*1.166f+along*.055f+V{0,0,-.24f};
        tube(mesh,{{n*.977f,.059f},{n*1.075f,.052f},{elbow,.039f},{wrist,.025f}},
             {111,141,87},{145,107,76},12);
        for(int j=-1;j<=1;j++) {
            const V tip=wrist+n*(.055f+.032f*(1-std::abs(j)))+along*(j*.064f)+V{0,0,-.09f};
            tube(mesh,{{wrist,.022f},{(wrist+tip)*.5f+V{0,0,-.018f},.017f},{tip,.001f}},
                 {153,118,75},{220,164,85},8);
        }
    }
}

V asV(const Point& p) { return {p[0],p[1],p[2]}; }
Point point(V p) { return {p.x,p.y,p.z}; }
// Intersect the radial line with the same triangle the camera actually sees.
// The analytic height field has finer detail than the landscape vertices.
const std::vector<V>& surfaceVertices(int body) {
    static const auto samples=[]{
        std::array<std::vector<V>,3> positions;
        for(int i=0;i<3;i++){
            const int cols=surfaceColumns[i],rows=surfaceRows[i];
            auto& points=positions[i];points.reserve((rows+1)*(cols+1));
            for(int y=0;y<=rows;y++)for(int x=0;x<=cols;x++){
                const V n=direction(tau*(float(x)/cols),(float(y)/rows-.5f)*pi);
                points.push_back(n*ground(i,n).radius);
            }
        }
        return positions;
    }();
    return samples[body];
}
V onGround(int body,float lon,float lat,float height=0) {
    const V n=direction(lon,lat);
    const auto& surface=surfaceVertices(body);
    const int columns=surfaceColumns[body],rows=surfaceRows[body],stride=columns+1;
    float u=lon/tau;
    u=(u-std::floor(u))*columns;
    float v=std::clamp(.5f+lat/pi,0.f,1.f)*rows;
    const int x=std::min(int(u),columns-1),y=std::min(int(v),rows-1);
    const int index=y*stride+x;
    const V p=surface[index],diagonal=surface[index+stride+1];
    const V side=surface[index+(u-x>v-y?1:stride)];
    const V normal=cross(side-p,diagonal-p);
    const float denominator=dot(normal,n);
    const float radius=std::abs(denominator)>1e-9f?dot(normal,p)/denominator:std::sqrt(dot(p,p));
    return n*(radius+height);
}
void makePart(Mesh& mesh,const season::FacePart& part,int palette) {
    const float lon=part.lon,lat=part.lat;
    const V base=onGround(0,lon,lat),n=unit(base);
    const Frame tangent=axes(n);
    const float c=std::cos(part.angle),s=std::sin(part.angle);
    const Frame f{tangent.vector(c,s,0),tangent.vector(-s,c,0),n};

    constexpr Color roots[]={{59,115,113},{89,68,151},{146,78,56}};
    constexpr Color tips[]={{190,225,134},{224,152,242},{255,202,105}};
    constexpr Color pigments[]={{66,194,180},{249,132,94},{177,125,242},{244,205,94},{92,163,230}};
    const Color tip=part.dye<0?tips[palette]:pigments[part.dye];
    const Color root=part.dye<0?roots[palette]:tip*.58f;
    const size_t first=mesh.vertices.size();
    if(part.kind==season::PartKind::Eye){
        ellipsoid(mesh,base+n*.022f,f,{.145f,.135f,.095f},{237,240,221},28,18);
        ellipsoid(mesh,base+n*.102f,f,{.080f,.084f,.029f},tip,24,14);
        ellipsoid(mesh,base+n*.127f,f,{.039f,.053f,.012f},{25,32,45});
        ellipsoid(mesh,base+f.vector(-.015f,.022f,.138f),f,{.012f,.014f,.005f},{255,255,246});
    }else if(part.kind==season::PartKind::SlitEye){
        ellipsoid(mesh,base+n*.035f,f,{.17f,.087f,.075f},root,28,16);
        ellipsoid(mesh,base+n*.077f,f,{.139f,.066f,.054f},tip,28,16);
        ellipsoid(mesh,base+n*.125f,f,{.014f,.055f,.012f},{21,28,39});
        ellipsoid(mesh,base+f.vector(-.016f,.028f,.134f),f,{.015f,.01f,.005f},{255,245,210});
    }else if(part.kind==season::PartKind::ClusterEye){
        for(int i=0;i<7;++i){
            const float a=i*pi/3.f;
            const V socket=base+f.vector(i?.091f*std::cos(a):0,i?.091f*std::sin(a):0,i?.047f:.083f);
            ellipsoid(mesh,socket,f,{.064f,.064f,.056f},root,16,10);
            ellipsoid(mesh,socket+n*.037f,f,{.049f,.049f,.032f},tip,16,10);
            ellipsoid(mesh,socket+n*.066f,f,{.022f,.022f,.01f},{27,34,48});
        }
    }else if(part.kind==season::PartKind::Beak){
        for(int jaw:{-1,1}){
            std::vector<Joint> bill;
            for(int i=0;i<=16;++i){
                const float t=i/16.f;
                bill.push_back({base+f.vector(0,jaw*.045f*(1-t)+.023f-.055f*t*t,.22f*t),.087f*(1-t)+.003f});
            }
            tube(mesh,bill,root,tip,18);
        }
    }else if(part.kind==season::PartKind::Fangs){
        ellipsoid(mesh,base+n*.028f,f,{.169f,.081f,.058f},root,28,16);
        ellipsoid(mesh,base+n*.065f,f,{.138f,.061f,.037f},{63,33,55},28,16);
        for(int i=-2;i<=2;++i){
            const V at=base+f.vector(i*.049f,.046f,.098f);
            tube(mesh,{{at,.019f},{at+f.vector(0,-(.047f+.031f*(std::abs(i)==2)),.014f),.002f}}, {249,235,186},{255,249,224},12);
        }
    }else if(part.kind==season::PartKind::Mouth){
        std::vector<Joint> lips;
        for(int i=-10;i<=10;++i){
            const float x=i*.1f;
            lips.push_back({base+f.vector(.21f*x,.055f*x*x,.023f-.018f*x*x),.008f+.030f*(1-x*x)});
        }
        tube(mesh,lips,part.dye<0?Color{123,63,79}:root,part.dye<0?Color{203,117,116}:tip,14);
        for(auto& joint:lips){joint.p=joint.p+f.vector(0,.008f,.024f);joint.radius*=.32f;}
        tube(mesh,lips,{65,36,53},{68,37,50},10);
    }else if(part.kind==season::PartKind::Nose){
        ellipsoid(mesh,base+n*.035f,f,{.097f,.080f,.111f},root,24,16);
        for(int sign:{-1,1})
            ellipsoid(mesh,base+f.vector(sign*.037f,-.021f,.133f),f,{.017f,.011f,.008f},{45,43,52});
    }else if(part.kind==season::PartKind::Horn || part.kind==season::PartKind::Feeler){
        const bool antenna=part.kind==season::PartKind::Feeler;
        std::vector<Joint> stalk;
        for(int i=0;i<=20;++i){
            const float t=i/20.f;
            stalk.push_back({base+f.vector(.13f*t*t,.095f*t,.27f*t-.065f*t*t*t),
                             antenna?.028f-.015f*t:.084f*(1-t)+.002f});
        }
        tube(mesh,stalk,root,antenna?tip:Color{251,225,168},18);
        if(antenna){
            ellipsoid(mesh,stalk.back().p,f,{.052f,.055f,.06f},tip,24,14);
            ellipsoid(mesh,stalk.back().p+f.vector(-.018f,0,.05f),f,{.014f,.018f,.009f},{255,248,215});
        }
    }else if(part.kind==season::PartKind::Reservoir){
        for(int side:{-1,1}){
            const V sac=base+f.vector(.065f*side,0,.044f);
            ellipsoid(mesh,sac,f,{.082f,.12f,.091f},part.dye<0?Color{56,162,177}:tip,24,16);
            ellipsoid(mesh,sac+f.vector(-.02f,.016f,.083f),f,{.022f,.054f,.012f},{163,231,208});
        }
    }else if(part.kind==season::PartKind::BridgeRoot){
        for(int branch:{-1,0,1}){
            std::vector<Joint> rootPath;
            for(int i=0;i<=16;++i){
                const float t=i/16.f;
                rootPath.push_back({base+f.vector((t-.5f)*.36f,branch*.088f*t,.095f*std::sin(pi*t)),.031f-.022f*t});
            }
            tube(mesh,rootPath,root,tip,12);
        }
    }else{
        ellipsoid(mesh,base-n*.012f,f,{.111f,.073f,.052f},root,24,12);
        // Three flared lobes fan out from one fleshy, ground-anchored socket.
        for(int lobe:{-1,0,1}) {
            const float height=lobe==0?.282f:.207f;
            const float spread=lobe*.153f;
            std::vector<Joint> rib;
            for(int i=0;i<=14;i++) {
                const float t=i/14.f;
                const V p=base+f.vector(spread*(.24f+.76f*t*t),.066f*t*t,height*t);
                const float width=(.044f+.021f*std::sin(t*pi))*(1-t)+.0016f;
                rib.push_back({p,width});
            }
            tube(mesh,rib,root,tip,14);
            for(float t:{.40f,.62f,.80f}) {
                const float width=(.044f+.021f*std::sin(t*pi))*(1-t)+.002f;
                const V bud=base+f.vector(spread*(.24f+.76f*t*t),.066f*t*t-width,height*t);
                ellipsoid(mesh,bud,f,{.009f,.006f,.014f},tip,10,8);
            }
        }
    }
    for(size_t i=first;i<mesh.vertices.size();++i){
        auto& p=mesh.vertices[i].p;
        V delta=p-base;
        delta=delta+f.x*(dot(delta,f.x)*(part.width-1));
        p=base+delta*part.scale;
        auto& normal=mesh.vertices[i].n;
        normal=unit(normal+f.x*(dot(normal,f.x)*(1/part.width-1)));
    }
}
V inSector(const living::World& w,int body,V p) {
    const float a=w.angleOf(body,0),c=std::cos(a),s=std::sin(a);
    const auto center=w.position(body);
    const float r=w.radius(body);
    return {center[0]+(p.x*c-p.y*s)*r,center[1]+(p.x*s+p.y*c)*r,p.z*r};
}
struct Track { float lon,lat; };
Track track(int start,int end,float t,float side=0) {
    const float origin=start*pi/2;
    const float span=start==end?.23f:living::wrap((end-start)*pi/2);
    return {origin+span*t,.15f+(start==end?.17f*t:.12f*std::sin(t*pi))+
            .035f*std::sin(t*tau)+side};
}
void box(Mesh& mesh,V center,Frame f,V half,Color color) {
    const V extent[]={f.x*half.x,f.y*half.y,f.n*half.z};
    for(int i=0;i<3;i++) for(int s:{-1,1}){
        const V a=extent[(i+1)%3],b=extent[(i+2)%3],n=unit(extent[i])*float(s);
        const V p=center+extent[i]*float(s);
        auto first=mesh.add(p-a-b,n,color);
        mesh.add(p+a-b,n,color);mesh.add(p+a+b,n,color);mesh.add(p-a+b,n,color);
        mesh.tri(first,first+1,first+2);mesh.tri(first,first+2,first+3);
    }
}
void coastTrail(Mesh& mesh,int body,int a,int b,float progress) {
    if(progress<.01f) return;
    mesh.grid(4,1+int(64*progress),[&](float u,float v){
        const auto at=track(a,b,v*progress,(u-.5f)*.030f);
        const V p=onGround(body,at.lon,at.lat,.006f);
        Color c=(u==0 || u==1)?Color{83,81,71}:Color{224,181,121};
        mesh.add(p,unit(p),c*(.92f+.08f*std::cos(v*45)));
    });
}
constexpr Track seasonSites[]={{-.02f,.16f},{.335f,.39f},{-.145f,.73f},{-.43f,.29f}};
constexpr Track division={-.128f,.43f};

Track bend(Track start,Track end,float t,float curve){
    return {mix(start.lon,end.lon,t)+curve*std::sin(pi*t),mix(start.lat,end.lat,t)};
}

Track seasonTrack(float progress,float lane){
    auto p=bend(seasonSites[0],seasonSites[1],sat(progress),.055f);
    p.lat+=.06f*std::sin(pi*progress)+lane;
    return p;
}

Track convoyTrack(int route,float progress,float lane){
    const float t=sat(progress);
    const float bow=std::sin(pi*t);
    auto p=bend(seasonSites[0],seasonSites[1],t,route==2?-.095f:.090f);
    p.lat+=(route==2?.265f:-.102f)*bow+lane;
    return p;
}

V convoyGround(int route,float progress,float lane=0,float lift=0){
    const auto p=convoyTrack(route,progress,lane);
    const float deck=(route==2?.026f:.017f)*std::sin(pi*sat(progress));
    return onGround(0,p.lon,p.lat,.014f+deck+lift);
}

void convoyRoad(Mesh& mesh,const season::View& w){
    using season::Chapter;
    if(w.chapter!=Chapter::Convoy && w.chapter!=Chapter::Epilogue)return;
    const float built=w.chapter==Chapter::Epilogue?1.f:sat((w.convoyLeg+w.convoyProgress)/4.f);
    const Color underlay[]={Color{88,145,145},Color{138,129,94}};
    const Color finish[]={Color{160,208,187},Color{230,159,86}};
    for(int route=1;route<=2;route++){
        if(w.convoyRoute && w.convoyRoute!=route)continue;
        const bool chosen=w.convoyRoute==route;
        mesh.grid(4,48,[&](float u,float v){
            const V p=convoyGround(route,v,(u-.5f)*(chosen?.031f:.015f));
            const bool laid=chosen && v<=built;
            Color c=laid?finish[route-1]:underlay[route-1];
            mesh.add(p,unit(p),c*(.75f+.25f*std::sin(pi*u)));
        });
        if(!chosen)continue;
        for(int post=1;post<=7 && post*.125f<=built+.01f;post++){
            const float t=post*.125f;
            for(float side:{-.023f,.023f}){
                const V at=convoyGround(route,t,side);
                const V peak=at+unit(at)*.025f;
                tube(mesh,{{at,.0035f},{peak,.0023f}},underlay[route-1],finish[route-1],6);
                ellipsoid(mesh,peak,axes(unit(at)),{.0048f,.0048f,.0057f},finish[route-1],7,5);
            }
        }
        for(int stop=1;stop<=4;stop++){
            const float t=.24f*stop;
            if(t>built+.01f)break;
            const V at=convoyGround(route,t,.043f);
            const Frame local=axes(unit(at));
            ellipsoid(mesh,at+local.n*.012f,local,{.017f,.014f,.014f},underlay[route-1],10,7);
            box(mesh,at+local.n*.015f,local,{.009f,.008f,.006f},finish[route-1]);
        }
    }
}

void seasonChannel(Mesh& mesh,Track start,Track end,float curve,float amount,float clock,bool moving){
    const float volume=sat(amount/5);
    const float width=.023f+.024f*volume;
    mesh.grid(6,44,[&](float u,float v){
        const Track p=bend(start,end,v,curve);
        const float side=(u-.5f)*width;
        const float lon=p.lon+side;
        const float lat=p.lat+side*.43f;
        const float glint=.5f+.5f*std::sin(v*39-clock*(moving?5.2f:2.1f));
        const V q=onGround(0,lon,lat,.009f);
        const Color dry=blend({70,56,67},{181,142,98},std::abs(2*u-1));
        const Color wet=blend({34,126,177},{200,252,245},(u==0||u==1?.68f:.25f)*glint);
        mesh.add(q,unit(q),blend(dry,wet,std::min(1.f,volume*5.f)));
    });
}

void seasonPool(Mesh& mesh,Track at,float size,float fraction,Color center,Color fringe,float height,float clock){
    if(fraction<.01f)return;
    mesh.grid(52,7,[&](float u,float v){
        const float theta=tau*u;
        const float irregular=.87f+.08f*std::sin(3*theta)+.05f*std::sin(8*theta);
        const float r=size*v*irregular*std::sqrt(fraction);
        const V p=onGround(0,at.lon+r*std::cos(theta),at.lat+.69f*r*std::sin(theta),height);
        mesh.add(p,unit(p),blend(center,fringe,
            sat(.68f*v*v+.13f*std::sin(48*v+3*theta-clock*1.8f))));
    });
}

void seasonLandscape(Mesh& mesh,const season::View& w,season::Region selected,float clock,bool showSelection,float launchScene){
    if(w.chapter!=season::Chapter::Landing){
        const int families[]={w.deltaResidents,w.terraceResidents,w.refugeResidents};
        constexpr Color roofs[]={{213,135,72},{137,206,145},{217,204,121}};
        for(int hamlet=0;hamlet<3;hamlet++){
            const auto site=seasonSites[hamlet==0?0:1];
            const bool served=hamlet==0?w.delta>=2.f && w.delta<=3.f:w.terrace>=1.f;
            for(int plot=0;plot<(families[hamlet]+2)/3;plot++){
                const float lon=site.lon+.064f+.056f*(plot%2);
                const float lat=site.lat+(hamlet==2?.202f:.055f)+.073f*(plot/2);
                const V foot=onGround(0,lon,lat,.011f);
                const Frame local=axes(unit(foot));
                const V wall=foot+local.n*.022f;
                ellipsoid(mesh,wall,local,{.031f,.024f,.029f},{143,125,94},13,8);
                ellipsoid(mesh,wall+local.n*.021f,local,{.040f,.031f,.020f},roofs[hamlet],14,8);
                box(mesh,wall+local.vector(.020f,-.016f,-.008f),local,{.011f,.008f,.010f},
                    served?Color{249,213,131}:Color{102,95,85});
                const V post=foot+local.vector(-.039f,0,0);
                tube(mesh,{{post,.0036f},{post+local.n*.050f,.0023f}},{90,101,93},{155,162,120},6);
                ellipsoid(mesh,post+local.n*.050f,local,{.006f,.006f,.007f},roofs[hamlet],7,5);
            }
        }
    }
    if(w.chapter==season::Chapter::Settlement){
        for(int i=0;i<w.orchards;i++)for(int row=0;row<3;row++){
            const V p=onGround(0,seasonSites[1].lon-.12f+.041f*i,seasonSites[1].lat+.13f+.032f*row,.010f);
            const Frame f=axes(unit(p));
            ellipsoid(mesh,p+f.n*.014f,f,{.010f,.010f,.026f},{143,102,72},8,6);
            ellipsoid(mesh,p+f.n*.039f,f,{.024f,.021f,.022f},w.terrace>=1?Color{107,181,76}:Color{169,144,82},10,6);
        }
        for(int i=0;i<w.homes;i++){
            const V p=onGround(0,seasonSites[3].lon+.08f+.062f*(i%3),seasonSites[3].lat+.11f+.064f*(i/3),.012f);
            const Frame f=axes(unit(p));
            box(mesh,p+f.n*.019f,f,{.023f,.020f,.019f},{156,124,92});
            ellipsoid(mesh,p+f.n*.042f,f,{.034f,.031f,.022f},i*2<w.colonists?Color{224,164,78}:Color{132,143,150},12,8);
        }
    }
    const float ice=1-sat(w.melt);
    seasonPool(mesh,seasonSites[2],.164f,std::max(.065f,ice),{240,250,242},{96,188,214},.014f,0);
    const float total=std::max(0.f,w.delta+w.terrace+w.basin+w.sea);
    seasonChannel(mesh,seasonSites[2],division,.046f,total,clock,w.moving);
    seasonChannel(mesh,division,seasonSites[0],.055f,w.delta,clock,w.moving);
    if(w.chapter!=season::Chapter::Landing)
        seasonChannel(mesh,division,seasonSites[1],.023f,w.terrace,clock,w.moving);
    if(w.organ==season::Organ::Roots && !w.organTrail)
        seasonChannel(mesh,division,seasonSites[3],-.013f,w.basin,clock,w.moving);
    if(w.basin+w.sea>.05f)
        seasonChannel(mesh,seasonSites[3],{-.45f,-.116f},-.058f,w.basin+w.sea,clock,w.moving);
    float spill=w.flooded?1.f:0.f;
    if(w.moving && w.flooded!=w.previewWet){
        const float crest=sat((w.phaseProgress-.23f)/.69f);
        spill=w.previewWet?crest:1-crest;
    }
    seasonPool(mesh,seasonSites[0],.069f+.119f*spill,sat(w.delta*.29f),{32,144,190},
        {132,231,224},.012f+.008f*spill,clock);
    seasonPool(mesh,seasonSites[3],.144f,sat(w.basin*.45f),{36,145,156},{158,229,147},.012f,clock);
    if(w.terrace>0)
        seasonPool(mesh,{seasonSites[1].lon-.034f,seasonSites[1].lat-.062f},.056f,sat(w.terrace*.4f),
            {34,142,175},{174,233,214},.012f,clock);
    if(w.trail>.05f||w.organTrail){
        const float length=w.organTrail?1.f:sat(w.trail);
        mesh.grid(6,1+int(52*length),[&](float u,float v){
            const auto q=seasonTrack(v*length,(u-.5f)*(.02f+.007f*w.organTrail));
            const float rise=w.organTrail?.046f*std::sin(v*pi):0.f;
            const V p=onGround(0,q.lon,q.lat,.012f+rise);
            const Color sides=w.organTrail?Color{87,58,45}:Color{117,85,69};
            const Color middle=w.organTrail?Color{227,156,86}:Color{230,203,137};
            mesh.add(p,unit(p),blend(middle,sides,std::abs(2*u-1)));
        });
    }
    if(w.organ==season::Organ::Roots){
        for(int branch=-1;branch<=1;branch++){
            std::vector<Joint> growth;
            for(int i=0;i<=21;i++){
                const float t=i/21.f;
                const auto p=w.organTrail?seasonTrack(t,.015f*branch):bend(division,seasonSites[3],t,.03f*branch-.013f);
                const V q=onGround(0,p.lon,p.lat,.015f+.075f*std::sin(t*pi));
                growth.push_back({q,.010f+.013f*(1-t)});
            }
            tube(mesh,growth,{195,116,56},{89,158,79});
        }
    }else if(w.organ==season::Organ::Membrane){
        const V surface=onGround(0,division.lon,division.lat,.015f);
        const auto frame=axes(unit(surface));
        const float fullness=sat(w.storage/3);
        for(int i=0;i<5;i++){
            const float angle=i*tau/5;
            const float swell=.035f+.021f*fullness+.002f*std::sin(3*clock+i);
            const V c=surface+frame.vector(.058f*std::cos(angle),.058f*std::sin(angle),swell+.016f);
            ellipsoid(mesh,c,frame,{.052f,swell,swell},blend({107,121,159},{74,221,214},fullness),12,8);
        }
        ellipsoid(mesh,surface+frame.n*.055f,frame,{.055f,.052f,.057f},{126,209,180},14,9);
    }
    if(w.evolution){
        const auto delta=seasonSites[int(season::Region::Delta)];
        if(w.voyage!=season::Voyage::FreePlay){
            const V stem=onGround(0,delta.lon-.095f,delta.lat+.082f,.018f);
            const Frame local=axes(unit(stem));
            const float lift=w.voyage==season::Voyage::Rescued?sat(launchScene/.8f):0.f;
            const V top=stem+local.vector(-.09f*lift,.046f*lift,.071f);
            tube(mesh,{{stem,.012f},{(stem+top)*.5f,.010f},{top,.007f}},{121,162,72},{179,231,116},8);
            ellipsoid(mesh,top,local,{.031f,.018f,.014f},{197,245,122},14,10);
            if(w.voyage==season::Voyage::Ready)
                ellipsoid(mesh,top+local.vector(.031f,-.018f,.015f),local,{.019f,.016f,.016f},{149,247,152},10,7);
        }
        if(w.voyage!=season::Voyage::None){
            const float pulse=.5f+.5f*std::sin(clock*6.f);
            for(float side:{-1.f,1.f}){
                const V root=onGround(0,delta.lon+.36f*side,delta.lat-.20f,.016f);
                const Frame local=axes(unit(root));
                const float reach=w.voyage==season::Voyage::Flight?.15f+.06f*pulse:.14f;
                const V tip=root+local.vector(.08f*side,-.10f,reach);
                tube(mesh,{{root,.047f},{root+local.vector(.035f*side,-.04f,.09f),.031f},{tip,.011f}},
                     {140,129,116},{101,218,177},10);
                ellipsoid(mesh,tip,local,{.019f,.019f,.019f},{159,246,201},12,8);
            }
        }
        if(w.voyage==season::Voyage::Recovery || (w.voyage==season::Voyage::Flight && w.course==season::Course::Shadow &&
           w.voyageProgress>.20f && w.voyageProgress<.82f)){
            for(int i=0;i<24;++i){
                const float phase=i*tau/24;
                const V frost=onGround(0,delta.lon+.12f*std::cos(phase),delta.lat+.065f*std::sin(phase),.015f);
                ellipsoid(mesh,frost,axes(unit(frost)),{.016f,.010f,.006f},{183,229,242},7,5);
            }
        }
    }
    convoyRoad(mesh,w);
    if(!showSelection || w.chapter==season::Chapter::Epilogue)return;
    const auto target=seasonSites[int(selected)];
    mesh.grid(48,2,[&](float u,float v){
        const float t=u*tau;
        const float r=.068f+.013f*v+.004f*std::sin(clock*3);
        const V p=onGround(0,target.lon+r*std::cos(t),target.lat+.65f*r*std::sin(t),.018f);
        mesh.add(p,unit(p),blend({250,235,163},{153,106,69},v));
    });
}
void climateSurface(Mesh& mesh,const living::World& w,int body,int slot) {
    const float base=slot*pi/2,ice=w.snow(body,slot),flow=w.runoff(body,slot),water=w.water(body,slot);
    auto channel=[](float lat){return -.080f+.10f*std::sin(lat*7.f)+.026f*std::sin(lat*19);};
    if(ice>.015f) {
        mesh.grid(32,7,[&](float u,float v){
            const float theta=tau*u,edge=(.88f+.12f*std::sin(theta*5+.6f))*std::sqrt(ice);
            const float lon=base+channel(.54f)+.17f*std::cos(theta)*edge*v;
            const float lat=.54f+.165f*std::sin(theta)*edge*v;
            const V p=onGround(body,lon,lat,.008f+.033f*(1-v*v)*ice);
            mesh.add(p,unit(p),blend({245,249,241},{142,205,222},.20f*v+.44f*v*v+.13f*std::sin(theta*6)));
        });
    }
    if(flow>.012f) {
        mesh.grid(4,38,[&](float u,float v){
            const float lat=.54f-(.62f*std::min(1.f,flow*2.5f))*v;
            const float width=(.007f+.039f*flow)*(.60f+.85f*v);
            const V p=onGround(body,base+channel(lat)+(u-.5f)*width,lat,.007f);
            const float ripple=.5f+.5f*std::sin(v*51-w.clock*2.4f);
            mesh.add(p,unit(p),blend({35,143,181},{159,234,231},(u==0 || u==1?.65f:.23f)*ripple));
        });
    }
    if(water>.12f) {
        mesh.grid(30,5,[&](float u,float v){
            const float a=tau*u,width=.085f*water;
            const V p=onGround(body,base+channel(-.03f)+std::cos(a)*width*v,
                               -.03f+std::sin(a)*width*.64f*v,.007f);
            mesh.add(p,unit(p),blend({26,108,143},{98,210,199},v*v));
        });
    }
}
void reefsOrCrystals(Mesh& mesh,int body) {
    Random random{uint32_t(9347+body)};
    for(int k=0;k<175;k++) {
        const V n=random.onSphere();
        if(dot(n,face.n)>.88f || coastLand(n)>.04f) continue;
        const auto g=ground(body,n);
        if(body==1 && (g.shore<-.09f || g.shore>.11f)) continue;
        const Frame f=axes(n);const V root=n*g.radius;
        if(body==2){
            for(int i=0;i<4;i++){
                const float a=tau*random.next(),h=.04f+.115f*random.next();
                const V p=root+f.vector(std::cos(a),std::sin(a),0)*.027f;
                const V reach=n*h+f.vector(std::cos(a),std::sin(a),0)*h*.52f;
                tube(mesh,{{p,.013f},{p+reach*.72f,.018f},{p+reach,.0008f}},
                     {99,64,135},{211,160,237},5);
            }
        } else foliage(mesh,root,f,.038f+.054f*random.next(),tau*random.next(),2);
    }
    // Three ridged frills along each side of the ocean world's face.
    if(body==1) for(int s:{-1,1}) for(int k=0;k<3;k++) {
        const V n=cheek(s*(.41f+k*.048f),.24f-k*.10f);const Frame f=axes(n);
        leaf(mesh,n*1.005f,f.x*float(s),n,.28f-k*.028f,.066f,{33,144,153},{229,141,137});
    }
}
void emergencyCoast(Mesh& mesh,const living::World& w) {
    const auto& storm=w.storm;
    if(!storm.active && !storm.restored) return;
    const float lon=storm.coast*pi/2;
    const float frozen=storm.restored?0.f:1.f-storm.recovery;
    if(frozen>.005f) {
        // The harbour fast ice persists beneath the traveling shadow until
        // coast repairs reopen the tidal channel.
        Random random{3871};
        for(int k=0;k<43;k++){
            const float offset=.19f+(random.next()-.5f)*.27f;
            const float lat=-.12f+random.next()*.29f;
            const float size=(.012f+.031f*random.next())*std::sqrt(frozen);
            V p=onGround(0,lon+offset,lat,.010f);
            Frame f=axes(unit(p));
            ellipsoid(mesh,p+f.n*.004f,f,{size,size*(.7f+.36f*random.next()),size*.26f},
                     blend({119,185,210},{230,244,244},random.next()),7,4);
        }
        const V pier=onGround(0,lon+.19f,.09f,.013f);
        const Frame f=axes(unit(pier));
        box(mesh,pier+f.n*.013f,f,{.034f*frozen,.076f*frozen,.003f},{191,225,229});
        for(int i=0;i<6;i++){
            float side=i%2?1.f:-1.f;
            V p=pier+f.vector(side*.034f,.06f-(i/2)*.056f,.013f);
            tube(mesh,{{p,.006f*frozen},{p-f.n*(.018f*frozen),.0005f}},
                 {216,239,237},{117,188,215},5);
        }
    }
    if(storm.refuge>=0 && !storm.restored){
        coastTrail(mesh,0,storm.coast,storm.refuge,storm.evacuation);
        const int tents=int(std::ceil(std::min(6,storm.displaced)*storm.evacuation*(1-storm.recovery)/2.f));
        for(int j=0;j<tents;j++){
            const auto p=onGround(0,storm.refuge*pi/2-.09f+j*.094f,.205f);
            const Frame f=axes(unit(p));
            const V front=p-f.y*.032f,back=p+f.y*.032f;
            const Color canvas={245,178,86};
            for(int s:{-1,1}){
                const V side=f.x*(s*.036f),ridge=f.n*.052f;
                const V normal=unit(f.x*float(s)+f.n);
                const auto first=mesh.add(front+side,normal,canvas);
                mesh.add(back+side,normal,canvas*.94f);mesh.add(back+ridge,normal,canvas);
                mesh.add(front+ridge,normal,canvas*1.12f);
                mesh.tri(first,first+1,first+2);mesh.tri(first,first+2,first+3);
            }
            tube(mesh,{{front,.003f},{front+f.n*.056f,.002f}},
                 {98,80,69},{126,97,79},6);
        }
    }
    if(storm.seeded || storm.restored){
        float recovery=storm.restored?1.f:storm.recovery;
        Random random{1401};
        for(int i=0;i<24;i++) {
            float x=random.next(),y=random.next();
            const V p=onGround(0,lon+.027f+.115f*x,.21f+.075f*y);
            const Frame f=axes(unit(p));const float h=.012f+.048f*recovery;
            for(int j=0;j<3;j++) {
                const float a=x*tau+j*tau/3;
                leaf(mesh,p,f.vector(std::cos(a),std::sin(a),0),f.n,h,.010f,
                    {70,132,103},{153,215,131});
            }
        }
    }
    if(storm.restored) {
        // The new pair of harbour lights lines the once-frozen channel.
        for(int side:{-1,1}) {
            const V p=onGround(0,lon+.19f+side*.056f,.048f);
            const Frame f=axes(unit(p));
            tube(mesh,{{p,.009f},{p+f.n*.052f,.006f}},{97,111,112},{126,163,148},7);
            ellipsoid(mesh,p+f.n*.055f,f,{.010f,.010f,.009f},
                     side<0?Color{233,163,112}:Color{153,243,192},8,5);
        }
    }
}
void settlement(Mesh& mesh,const living::World& w,int body) {
    const auto& town=w.communities[body];
    const int origin=body?0:1;
    const float headwater=w.runoff(body,0);
    if(headwater>.02f) {
        // The cold upland faces the lowland across the pole. Follow that meridian
        // continuously to the head of the lowland channel.
        mesh.grid(3,90,[&](float u,float v){
            const float arc=.55f+(pi-1.10f)*v;
            V n=direction(pi,arc);
            n=unit(n+V{0,.065f*std::sin(tau*v)+(u-.5f)*(.005f+.027f*headwater),0});
            mesh.add(n*(ground(body,n).radius+.006f),n,blend({43,139,174},{132,211,221},u));
        });
    }
    for(int i=0;i<4;i++){
        climateSurface(mesh,w,body,i);
        if(town.roads&(1<<i)) coastTrail(mesh,body,origin,i,1);
    }
    if(town.destination>=0) coastTrail(mesh,body,town.shore,town.destination,town.construction);
    if(town.shore==town.sourceShore) coastTrail(mesh,body,town.shore,town.sourceShore,1);
    const float a=town.shore*pi/2;
    // Improvements purchased by the receiving community continue producing
    // at the settlement after its partner leaves.
    if(town.nutrition>0) {
        const int rows=std::min(5,1+int(town.nutrition/2));
        for(int row=0;row<rows;row++) for(int i=0;i<7;i++) {
            const V p=onGround(body,a-.23f+i*.022f,.32f+row*.021f,.002f);
            const Frame f=axes(unit(p));
            ellipsoid(mesh,p+f.n*.009f,f,{.010f,.007f,.011f},
                      (i+row)%3==0?Color{241,192,81}:Color{131,188,89},6,4);
        }
    }
    if(town.industry>0) {
        const V p=onGround(body,a+.18f,.30f);
        const Frame f=axes(unit(p));
        box(mesh,p+f.n*.015f,f,{.035f,.027f,.018f},{128,103,98});
        const int kilns=std::min(3,1+int(town.industry/4));
        for(int k=0;k<kilns;k++){
            const V foot=p+f.x*(k*.020f-.018f);
            tube(mesh,{{foot+f.n*.019f,.010f},{foot+f.n*.073f,.008f},
                       {foot+f.n*.077f,.011f}},{143,102,82},{215,147,82},8);
        }
    }
    // Harvesters carry their return load until the simulation credits the store.
    if(town.gathering>.5f){
        float t=(1-town.gathering)*2.f;
        for(int j=0;j<3;j++){
            auto at=track(town.shore,town.sourceShore,work_party::distance(t,j),work_party::lane(j));
            const V p=onGround(body,at.lon,at.lat,.031f);
            const Frame f=axes(unit(p));
            box(mesh,p+f.x*.012f,f,{.012f,.012f,.013f},town.workKind==1?Color{172,194,90}:Color{223,142,79});
        }
    }
    const int port=town.portShore>=0?town.portShore:town.shore;
    if(town.port || town.portWork>.02f) {
        const float work=town.port?1.f:town.portWork;
        const float lon=port*pi/2+.19f;
        const V pier=onGround(body,lon,.09f,.013f);
        const Frame f=axes(unit(pier));
        const float len=.09f*work+.012f;
        box(mesh,pier+f.y*(.089f-len),f,{.035f,len,.009f},{156,121,91});
        for(int j=0;j<6;j++){
            const float t=j/5.f;
            if(t>work) break;
            for(int s:{-1,1})box(mesh,pier+f.vector(.035f*s,.085f-.17f*t,.004f),f,
                                   {.005f,.006f,.019f},{107,95,87});
        }
        if(work>.58f){
            const V crane=pier+f.vector(-.047f,.034f,0);
            tube(mesh,{{crane,.010f},{crane+f.n*.112f,.008f},{crane+f.vector(.072f,0,.120f),.006f}},
                 {157,91,53},{245,180,84},6);
            tube(mesh,{{crane+f.vector(.065f,0,.12f),.002f},{crane+f.vector(.065f,0,.040f),.002f}},
                 {60,68,79},{80,86,93},5);
        }
    }
    if(town.food+town.ore>0) {
        for(int cargo=0;cargo<2;cargo++){
            int piles=std::clamp(int((cargo?town.ore:town.food)/3.f),0,8);
            for(int j=0;j<piles;j++){
                const V p=onGround(body,a+.115f+(j%4)*.021f,.23f+cargo*.035f+(j/4)*.017f,.009f);
                box(mesh,p,axes(unit(p)),{.009f,.008f,.008f},cargo?Color{182,113,83}:Color{157,192,80});
            }
        }
    }
    if(body==0)emergencyCoast(mesh,w);
}
void stars(Mesh& mesh) {
    const V galactic=unit({-.30f,.47f,.81f});
    mesh.grid(176,88,[&](float u,float v){
        const V n=direction(tau*u,(v-.5f)*pi);
        const float cloud=noise(n*5.f)*.57f+noise(n*11.3f)*.27f+noise(n*26)*.16f;
        const float lane=dot(n,galactic)+.14f*noise(n*3.2f);
        const float band=std::exp(-13.f*lane*lane),dust=sat(.40f+cloud);
        Color c=blend({6,12,30},{19,35,63},.46f+.38f*n.z);
        const float patch=noise(n*2.1f+V{9,7,4});
        c=blend(c,blend({54,67,111},{97,71,102},.46f+.7f*patch),band*dust*.85f);
        c=blend(c,{87,136,147},band*smooth(.20f,.75f,cloud)*.42f);
        c=blend(c,{8,17,37},band*(1-smooth(.006f,.08f,std::abs(lane+.12f*cloud)))*.52f);
        mesh.add(n,n,c);
    });
    Random random{84811};
    for(int i=0;i<5100;i++) {
        const V n=random.onSphere();const Frame f=axes(n);
        if(i>2700 && std::abs(dot(n,galactic))>.24f) continue;
        const float bright=random.next(),tint=random.next();
        const Color core=blend({153,191,228},{253,223,182},tint)*(.43f+.57f*bright);
        const float size=.00080f+.00165f*std::pow(bright,4.f);
        const uint32_t center=mesh.add(n*.95f,n,core);
        for(int j=0;j<8;j++){
            const float a=tau*j/8;
            const float ray=(j%2==0 && bright>.982f)?3.f:1.f;
            mesh.add(n*.95f+f.vector(std::cos(a),std::sin(a),0)*(size*ray),n,
                     bright>.982f?Color{28,40,65}:core*.58f);
        }
        for(int j=0;j<8;j++) mesh.tri(center,center+1+j,center+1+(j+1)%8);
    }
    const Frame sun=axes({1,0,0});
    mesh.grid(80,20,[&](float u,float v){
        const float a=tau*u,theta=.080f*v;
        const V p=sun.vector(theta*std::cos(a),theta*std::sin(a),.92f);
        const float edge=.25f+.022f*std::sin(9*a)+.014f*std::sin(17*a);
        Color c=blend({255,253,209},{255,195,88},smooth(.05f,edge,v));
        c=blend(c,{243,124,55},smooth(edge,.37f,v));
        c=blend(c,{12,22,40},smooth(.33f,1.f,v));
        mesh.add(p,sun.n,c);
    });
}
D3DMATRIX transform(Frame f,V origin,float scale=1) {
    D3DMATRIX m{};
    const V rows[]={f.x*scale,f.y*scale,f.n*scale,origin};
    for(int i=0;i<4;i++) {m.m[i][0]=rows[i].x;m.m[i][1]=rows[i].y;m.m[i][2]=rows[i].z;}
    m._44=1;return m;
}
Frame yaw(float a) { return {{std::cos(a),std::sin(a),0},{-std::sin(a),std::cos(a),0},{0,0,1}}; }
void setWorld(IDirect3DDevice9* d,D3DMATRIX m) {d->SetTransform(D3DTS_WORLD,&m);}
void light(IDirect3DDevice9* d,DWORD index,V direction,Color c) {
    D3DLIGHT9 l{};l.Type=D3DLIGHT_DIRECTIONAL;
    l.Diffuse={c.x,c.y,c.z,1};l.Direction={direction.x,direction.y,direction.z};
    d->SetLight(index,&l);d->LightEnable(index,TRUE);
}
template<class Build>
bool make(IDirect3DDevice9* d,Buffer& destination,Build build) {
    Mesh mesh;build(mesh);return destination.upload(d,mesh);
}
void bodyMesh(Mesh& mesh,int body) {
    landscape(mesh,surfaceColumns[body],surfaceRows[body],[body](V n){return ground(body,n);});
    if(body==0)wildFlora(mesh);else reefsOrCrystals(mesh,body);
    if(body!=0)makeFace(mesh,body==2);
}
bool prepare(IDirect3DDevice9* d) {
    if(boundDevice==d) return true;
    release();
    const bool ok=albedo(d,&maps[0],0) && albedo(d,&maps[1],1) &&
        albedo(d,&maps[2],2) && make(d,night,stars) &&
        make(d,bodies[0],[](Mesh& mesh){bodyMesh(mesh,0);}) &&
        make(d,bodies[1],[](Mesh& mesh){bodyMesh(mesh,1);}) &&
        make(d,bodies[2],[](Mesh& mesh){bodyMesh(mesh,2);}) &&
        make(d,shorePlants[0],[](Mesh& mesh){shorePatch(mesh,0);}) &&
        make(d,shorePlants[1],[](Mesh& mesh){shorePatch(mesh,1);}) &&
        make(d,traits[0],sail) && make(d,traits[1],roots) &&
        make(d,customFaces[0],[](Mesh& mesh){makeFace(mesh,false,0);}) &&
        make(d,customFaces[1],[](Mesh& mesh){makeFace(mesh,false,1);}) &&
        make(d,customFaces[2],[](Mesh& mesh){makeFace(mesh,false,2);}) &&
        make(d,customDistantEyes[0],[](Mesh& mesh){eyes(mesh,false,1.f,0.f,1);}) &&
        make(d,customDistantEyes[1],[](Mesh& mesh){eyes(mesh,false,1.f,0.f,2);}) &&
        make(d,distantEyes[0],[](Mesh& mesh){eyes(mesh,false,1.f,0.f);}) &&
        make(d,distantEyes[1],[](Mesh& mesh){eyes(mesh,true,1.f,0.f);});
    if(ok) boundDevice=d;else release();
    return ok;
}
IDirect3DTexture9* homeMap(IDirect3DDevice9* d,int palette) {
    if(palette==0)return maps[0];
    auto& map=alternateMaps[palette-1];
    auto& pixels=alternatePixels[palette-1];
    if(!map && !pixels.empty()) {
        IDirect3DTexture9* candidate=nullptr;
        if(uploadAlbedo(d,&candidate,albedoWidth,pixels))map=candidate;
        else if(candidate)candidate->Release();
        std::vector<DWORD>().swap(pixels);
    }
    return map?map:maps[0];
}
bool drawEyes(IDirect3DDevice9* d,bool isMoon,float open,float clock,int style) {
    static Mesh mesh;
    mesh.vertices.clear();mesh.indices.clear();eyes(mesh,isMoon,open,clock,style);
    return SUCCEEDED(d->DrawIndexedPrimitiveUP(D3DPT_TRIANGLELIST,0,UINT(mesh.vertices.size()),UINT(mesh.indices.size()/3),
                     mesh.indices.data(),D3DFMT_INDEX32,mesh.vertices.data(),sizeof(Vertex)));
}
bool atmosphere(IDirect3DDevice9* d,V eye,V center,float radius,Color haze) {
    const V offset=eye-center;
    const float distance=std::sqrt(dot(offset,offset));
    if(distance<1.12f*radius) return true;
    static Mesh mesh;mesh.vertices.clear();mesh.indices.clear();
    const Frame f=axes(unit(offset));
    // Each hoop follows the true perspective tangent to a spherical atmospheric layer.
    mesh.grid(150,10,[&](float u,float v){
        const float r=radius*(.987f+.10f*v);
        const float depth=r*r/distance,side=std::sqrt(std::max(0.f,r*r-depth*depth));
        const float a=u*tau;
        const V across=f.vector(std::cos(a),std::sin(a),0);
        const V n=unit(across*side+f.n*depth);
        const float sunset=.55f+.45f*n.x;
        mesh.add(center+n*r,n,haze*(std::exp(-3.2f*v)*(1-v)*(.46f+.54f*sunset)));
    });
    return SUCCEEDED(d->DrawIndexedPrimitiveUP(D3DPT_TRIANGLELIST,0,UINT(mesh.vertices.size()),UINT(mesh.indices.size()/3),
                     mesh.indices.data(),D3DFMT_INDEX32,mesh.vertices.data(),sizeof(Vertex)));
}
bool weather(IDirect3DDevice9* d,const living::World& w,Frame rotation,V center) {
    if(w.weatherPulse<=0 || w.weatherShore<0 || w.weatherShore>3) return true;
    const V normal=direction(w.weatherShore*pi/2,.15f);
    const Frame basis=axes(rotation.vector(normal.x,normal.y,normal.z));
    const V origin=center+basis.n*(planet(normal).radius+.014f);
    setWorld(d,transform(basis,origin));
    const float fade=smooth(0,.23f,w.weatherPulse)*smooth(1,.92f,w.weatherPulse);
    static Mesh mesh;mesh.vertices.clear();mesh.indices.clear();
    Random random{38171};
    const Frame local=yaw(0);
    if(w.sunny) {
        // Dust and pollen catch the oblique sunlight above the warmed ground.
        for(int i=0;i<36;i++) {
            const float a=random.next()*tau,r=.17f*std::sqrt(random.next());
            const float t=std::fmod(random.next()+w.clock*.38f,1.f);
            const V pos{r*std::cos(a)+t*.06f,r*std::sin(a)+.008f*std::sin(t*tau+a),t*.24f};
            const float s=.003f+.007f*std::sin(t*pi);
            ellipsoid(mesh,pos,local,{s,s,s*1.7f},{255,210,92},6,4);
        }
        for(int i=0;i<4;i++) {
            const float x=(i-1.5f)*.071f,y=random.next()*.07f;
            // A graded cross section gives each ray a soft edge from every heading.
            mesh.grid(8,8,[&](float u,float v) {
                const float a=tau*u,r=(.009f+.009f*(1-v))*(.14f+.86f*std::sin(pi*v));
                const V p{x+v*.15f+std::cos(a)*r,y+v*.06f+std::sin(a)*r,.025f+.34f*v};
                auto id=mesh.add(p,{0,0,1},{255,201,92});
                mesh.vertices[id].color=(mesh.vertices[id].color&0xffffff) |
                    (DWORD(38*std::sin(pi*v)*fade)<<24);
            });
        }
    } else {
        for(int i=0;i<10;i++) {
            const float a=tau*i/10,r=i<7?.089f:.035f,s=.045f+.026f*random.next();
            const V p{r*std::cos(a),r*.62f*std::sin(a),.315f+.026f*random.next()};
            ellipsoid(mesh,p,local,{s*1.25f,s,s*(i<7?.67f:.95f)},blend({126,157,177},{202,215,218},random.next()),13,8);
        }
        for(int i=0;i<55;i++){
            const float a=random.next()*tau,r=.153f*std::sqrt(random.next());
            const float t=std::fmod(random.next()+w.clock*1.7f,1.f);
            const V p{r*std::cos(a)-.025f*t,r*std::sin(a),.015f+(1-t)*.275f};
            const float size=.0035f+.0015f*random.next();
            ellipsoid(mesh,p,local,{size,size,size*3.4f},{137,217,244},5,4);
        }
    }
    for(auto& vertex:mesh.vertices) if((vertex.color>>24)==255)
        vertex.color=(vertex.color&0xffffff)|(DWORD(255*fade)<<24);
    d->SetRenderState(D3DRS_LIGHTING,w.sunny?FALSE:TRUE);
    d->SetRenderState(D3DRS_ALPHABLENDENABLE,TRUE);d->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_SRCALPHA);
    d->SetRenderState(D3DRS_DESTBLEND,w.sunny?D3DBLEND_ONE:D3DBLEND_INVSRCALPHA);
    d->SetTextureStageState(0,D3DTSS_ALPHAOP,D3DTOP_SELECTARG1);d->SetTextureStageState(0,D3DTSS_ALPHAARG1,D3DTA_DIFFUSE);
    d->SetRenderState(D3DRS_ZWRITEENABLE,FALSE);
    return SUCCEEDED(d->DrawIndexedPrimitiveUP(D3DPT_TRIANGLELIST,0,UINT(mesh.vertices.size()),UINT(mesh.indices.size()/3),
                     mesh.indices.data(),D3DFMT_INDEX32,mesh.vertices.data(),sizeof(Vertex)));
}
struct SavedState {
    IDirect3DStateBlock9* state=nullptr;
    explicit SavedState(IDirect3DDevice9* d) { d->CreateStateBlock(D3DSBT_ALL,&state); }
    ~SavedState() { if(state) { state->Apply();state->Release(); } }
};
Mesh villageMeshes[3];
float villageTime[3]={-10,-10,-10};
Mesh frostMesh;
void frostFront(Mesh& mesh,const living::World& w) {
    mesh.vertices.clear();mesh.indices.clear();
    if(!w.storm.active || w.storm.restored) return;
    const auto& landscape=surfaceVertices(0);
    const float reduction=(1.f-.75f*w.storm.recovery)*(.45f+.55f*w.frost(0,w.storm.coast));
    const float heading=w.frostLongitude();
    const int first=int(std::floor(heading*homeColumns/tau))-42;
    // Share the crust's actual triangles, including around the longitude seam.
    // Otherwise, two different triangulations intersect visibly on steep terrain.
    mesh.grid(84,homeRows,[&](float u,float v){
        const int col=(first+int(std::round(84*u))+2*homeColumns)%homeColumns;
        const int row=int(std::round(homeRows*v));
        const V surface=landscape[row*(homeColumns+1)+col],n=unit(surface);
        const float lat=(v-.5f)*pi,longitude=col*tau/homeColumns;
        const float x=(living::wrap(longitude-heading)-.13f*std::sin(lat*2.8f))/.79f;
        const float fleck=noise(n*26.f),ripple=noise(n*6.3f);
        const float edge=smooth(1.f,.52f,std::abs(x)+ripple*.13f);
        const float rim=smooth(.55f,.16f,std::abs(x-.36f)+.14f*ripple);
        const float lace=smooth(-.42f,.30f,fleck+.24f*std::sin(32*lat+6*x))*rim;
        Color color=blend({31,42,85},{148,201,226},rim);
        color=blend(color,{230,244,247},lace);
        const float intensity=edge*(.50f+.33f*rim)*reduction;
        auto i=mesh.add(surface+n*.0011f,n,color);
        mesh.vertices[i].color=(mesh.vertices[i].color&0xffffff)|(DWORD(255*sat(intensity))<<24);
    });
}
bool withinView(V p,float radius,const D3DMATRIX& view,const D3DMATRIX& projection) {
    const float x=view._41+p.x*view._11+p.y*view._21+p.z*view._31;
    const float y=view._42+p.x*view._12+p.y*view._22+p.z*view._32;
    const float depth=-(view._43+p.x*view._13+p.y*view._23+p.z*view._33);
    return depth+radius>0 && std::abs(x)<(depth+radius)/projection._11+radius &&
        std::abs(y)<(depth+radius)/projection._22+radius;
}
bool submit(IDirect3DDevice9* d,const Mesh& m) {
    if(m.indices.empty()) return true;
    return SUCCEEDED(d->DrawIndexedPrimitiveUP(D3DPT_TRIANGLELIST,0,UINT(m.vertices.size()),UINT(m.indices.size()/3),
            m.indices.data(),D3DFMT_INDEX32,m.vertices.data(),sizeof(Vertex)));
}
bool drawParts(IDirect3DDevice9* d,const season::Appearance& appearance) {
    if(appearance.parts.empty())return true;
    static season::Appearance previous;
    static Mesh mesh;
    if(previous.palette!=appearance.palette || previous.parts!=appearance.parts){
        mesh.vertices.clear();mesh.indices.clear();
        for(const auto& part:appearance.parts)makePart(mesh,part,appearance.palette);
        previous=appearance;
    }
    return submit(d,mesh);
}
bool seasonRain(IDirect3DDevice9* d,const season::View& w,float clock){
    if(w.chapter!=season::Chapter::Flood)return true;
    const float intens=w.moving?.44f+.48f*std::sin(pi*w.phaseProgress):.26f;
    Mesh rain;
    Random random{15311};
    for(int i=0;i<95;i++){
        const float lon=-.28f+.80f*random.next();
        const float lat=.18f+.52f*random.next();
        const V normal=direction(lon,lat);
        const Frame space=axes(normal);
        const float speed=.60f+.85f*random.next();
        const float travel=std::fmod(clock*speed+random.next(),1.f);
        const V at=onGround(0,lon,lat,.058f+.26f*(1-travel));
        const float width=.0015f+random.next()*.0025f;
        rain.grid(1,2,[&](float u,float v){
            const V p=at+space.vector((u-.5f)*width+v*.023f,0,-v*.049f);
            const auto vertex=rain.add(p,normal,v>.5f?Color{172,219,246}:Color{149,198,244});
            const float alpha=intens*std::sin(pi*v)*smooth(0,.14f,travel)*smooth(1.f,.91f,travel);
            rain.vertices[vertex].color=(rain.vertices[vertex].color&0xffffff)|(DWORD(210.f*alpha)<<24);
        });
    }
    d->SetRenderState(D3DRS_LIGHTING,FALSE);
    d->SetRenderState(D3DRS_ZWRITEENABLE,FALSE);
    d->SetRenderState(D3DRS_ALPHABLENDENABLE,TRUE);
    d->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_SRCALPHA);
    d->SetRenderState(D3DRS_DESTBLEND,D3DBLEND_INVSRCALPHA);
    d->SetTextureStageState(0,D3DTSS_ALPHAOP,D3DTOP_SELECTARG1);
    d->SetTextureStageState(0,D3DTSS_ALPHAARG1,D3DTA_DIFFUSE);
    return submit(d,rain);
}
V shipTrack(const living::World& w,bool freight,int a,int b,int shoreA,int shoreB,float progress) {
    const float offset=freight?.19f:0.f,lat=freight?.018f:.15f;
    const V from=asV(coastPoint(w,a,shoreA,offset,lat,freight?.076f:.022f));
    const V to=asV(coastPoint(w,b,shoreB,offset,lat,freight?.076f:.022f));
    const float t=freight?smooth(.075f,.91f,progress):sat(progress);
    if(!freight) return from+(to-from)*t+V{0,0,.16f*std::sin(pi*t)};
    // Rise along the departure meridian, clear both limbs above their poles,
    // then descend on the receiving dock's meridian even when it faces away.
    auto climb=[&](int id,V dock,float s){
        const auto at=w.position(id);const V center{at[0],at[1],0};
        const V r=dock-center;const float length=std::sqrt(dot(r,r));
        const float lat0=std::asin(r.z/length),az=std::atan2(r.y,r.x);
        const V n=direction(az,mix(lat0,pi*.5f,s));
        return center+n*mix(length,1.68f,s)+V{0,0,.10f*std::sin(pi*s)};
    };
    if(t<.22f) return climb(a,from,t/.22f);
    if(t>.78f) return climb(b,to,(1-t)/.22f);
    const float cruise=(t-.22f)/.56f;
    const V start=climb(a,from,1),end=climb(b,to,1);
    return start+(end-start)*cruise+V{0,0,.36f*std::sin(pi*cruise)};
}
bool crossingProps(IDirect3DDevice9* d,const living::World& w) {
    static Mesh mesh;mesh.vertices.clear();mesh.indices.clear();
    if(w.flight.active && w.flight.progress>.085f && w.flight.progress<.90f){
        const float t=w.flight.progress;
        const V ship=asV(vesselPoint(w,true,t));
        const V dir=unit(asV(vesselPoint(w,true,t+.003f))-asV(vesselPoint(w,true,t-.003f)));
        const V across=unit(cross(dir,{0,0,1}));
        for(int side:{-1,1}){
            const V nozzle=ship-dir*.064f+across*(side*.023f);
            const float flicker=.052f+.009f*std::sin(w.clock*21+side);
            tube(mesh,{{nozzle,.009f},{nozzle-dir*.018f,.0065f},{nozzle-dir*flicker,.0005f}},
                 {229,249,242},{95,180,227},8);
        }
    }
    if(w.storm.active && !w.storm.restored){
        const V skiff=asV(rescuePoint(w));
        const float pulse=.5f+.5f*std::sin(5.5f*w.clock);
        if(w.storm.shielded){
            // Two external ribs of the mineral rescue cage hug the scout hull.
            for(int sign:{-1,1}){
                std::vector<Joint> cage;
                for(int i=0;i<=20;i++){
                    const float a=pi*i/20;
                    cage.push_back({skiff+V{sign*.045f,.136f*std::cos(a),.069f*std::sin(a)},.0045f});
                }
                tube(mesh,cage,{135,104,155},{203,164,219},7);
            }
        }else{
            const V antenna=skiff+V{0,0,.105f};
            tube(mesh,{{skiff+V{0,0,.038f},.0035f},{antenna,.002f}},
                {113,147,154},{167,188,181},7);
            const float s=.009f+.008f*pulse;
            ellipsoid(mesh,antenna,yaw(0),{s,s,s},{255,133+70*pulse,61},10,6);
            for(int j=0;j<7;j++){
                const float t=std::fmod(float(j)/7+.22f*w.clock,1.f);
                V p=skiff+V{.052f+.095f*t,.026f*std::sin(5*t+j),.009f-.11f*t};
                const float chip=.002f+.005f*(1-t);
                ellipsoid(mesh,p,yaw(0),{chip,chip*.65f,chip*.64f},{151,211,234},6,4);
            }
        }
    }
    if(w.assistancePending() && w.adaptation==1 && w.assistance.progress>0) {
        const auto behind=w.position(w.target);
        for(int line=-3;line<=3;line++){
            std::vector<Joint> wake;
            const float phase=w.clock*.55f+line*.8f;
            for(int j=0;j<=18;j++){
                const float u=j/18.f;
                V p={behind[0]-.65f-u*2.4f,behind[1]+u*.98f+line*.13f,
                     .26f+line*.12f+.09f*std::sin(phase-u*5.f)};
                wake.push_back({p,(.015f+.017f*std::sin(pi*u))*(1-.9f*u)});
            }
            tube(mesh,wake,{218,177,94},{141,105,63},5);
        }
    }
    if(w.docked) {
        const int home=w.dockHome,peer=w.dockAway;
        for(int line=-1;line<=1;line++){
            std::vector<Joint> joints;
            for(int j=0;j<=26;j++) {
                const float u=j/26.f;
                V p=shipTrack(w,false,0,w.target,home,peer,u);
                const V delta=shipTrack(w,false,0,w.target,home,peer,sat(u+.01f))-
                    shipTrack(w,false,0,w.target,home,peer,sat(u-.01f));
                const V lateral=unit(cross(delta,{0,0,1}));
                float lift=w.assistancePending() && w.adaptation==2
                    ?std::sin(pi*u)*(.09f+.015f*std::sin(4*w.clock+u*7+line)):0.f;
                p=p+lateral*(line*(.022f+.014f*std::sin(pi*u)+lift*.24f))+V{0,0,lift-.020f};
                joints.push_back({p,.012f+.007f*std::cos(5*u*pi+line)+lift*.18f});
            }
            const bool roots=w.adaptation==2;
            tube(mesh,joints,roots?Color{140,151,84}:Color{91,153,150},roots?Color{192,156,94}:Color{196,193,120},7);
        }
    }
    for(bool freight:{false,true}) {
        const auto& trip=freight?w.flight:w.party;
        if(!trip.active || !trip.kind) continue;
        const int count=std::min(6,trip.amount);
        for(int j=0;j<count;j++) {
            const float t=sat((trip.progress-.89f-j*.007f)/.060f);
            V p=asV(vesselPoint(w,freight,freight?trip.progress:sat(trip.progress-j*.009f)));
            p=p+V{(j%3-1)*.025f,(j/3)*.025f,freight?.052f:.032f};
            const V warehouse=asV(coastPoint(w,trip.to,trip.toShore,.115f+(j%4)*.021f,.23f+.02f*(j/4),.020f));
            if(t>0) p=p+(warehouse-p)*t+V{0,0,.025f*std::sin(pi*t)};
            const Color col=trip.kind==1?Color{176,213,85}:Color{237,142,86};
            box(mesh,p,yaw(0),{.012f,.012f,.013f},col);
        }
    }
    return submit(d,mesh);
}
}

// Orthographic inventory portraits share the actual part mesh, colours and normals.
const std::array<unsigned,thumbnailSize*thumbnailSize>& partThumbnail(season::PartKind kind,int palette){
    constexpr int size=thumbnailSize;
    static std::array<unsigned,size*size> portraits[3][int(season::PartKind::Count)]{};
    static bool ready[3][int(season::PartKind::Count)]{};
    auto& pixels=portraits[palette][int(kind)];
    if(ready[palette][int(kind)])return pixels;
    Mesh mesh;
    makePart(mesh,{kind},palette);
    const V base=onGround(0,0,0),eye=unit({.84f,-.22f,.50f});
    const Frame camera=axes(eye);
    struct Sample {float x,y,z;Color color;};
    std::vector<Sample> points;
    float left=100,right=-100,top=100,bottom=-100;
    const V light=unit({.6f,-.55f,.7f});
    for(const auto& vertex:mesh.vertices){
        const auto p=vertex.p-base;
        const float x=dot(p,camera.x),y=-dot(p,camera.y);
        left=std::min(left,x);right=std::max(right,x);top=std::min(top,y);bottom=std::max(bottom,y);
        const auto rgb=vertex.color;
        Color albedo{float((rgb>>16)&255),float((rgb>>8)&255),float(rgb&255)};
        points.push_back({x,y,dot(p,eye),albedo*(.55f+.54f*std::max(0.f,dot(vertex.n,light)))});
    }
    const float scale=(size-8)/std::max(right-left,bottom-top);
    for(auto& p:points){p.x=size*.5f+(p.x-(right+left)*.5f)*scale;p.y=size*.5f+(p.y-(bottom+top)*.5f)*scale;}
    std::array<float,size*size> depth;depth.fill(-100);
    for(size_t i=0;i<mesh.indices.size();i+=3){
        const auto &a=points[mesh.indices[i]],&b=points[mesh.indices[i+1]],&c=points[mesh.indices[i+2]];
        const float den=(b.y-c.y)*(a.x-c.x)+(c.x-b.x)*(a.y-c.y);
        if(std::abs(den)<.0001f)continue;
        for(int y=int(std::min({a.y,b.y,c.y}));y<=int(std::max({a.y,b.y,c.y}));++y){
            for(int x=int(std::min({a.x,b.x,c.x}));x<=int(std::max({a.x,b.x,c.x}));++x){
                const float u=((b.y-c.y)*(x+.5f-c.x)+(c.x-b.x)*(y+.5f-c.y))/den;
                const float v=((c.y-a.y)*(x+.5f-c.x)+(a.x-c.x)*(y+.5f-c.y))/den,w=1-u-v;
                const float z=u*a.z+v*b.z+w*c.z;
                if(std::min({u,v,w})<0 || z<=depth[y*size+x])continue;
                depth[y*size+x]=z;pixels[y*size+x]=packed(a.color*u+b.color*v+c.color*w);
            }
        }
    }
    ready[palette][int(kind)]=true;
    return pixels;
}

Point coastPoint(const living::World& w,int body,int shore,float offset,float latitude,float height) {
    return point(inSector(w,body,onGround(body,shore*pi/2+offset,latitude,height)));
}
Point roadPoint(const living::World& w,int body,int start,int end,float progress,float side) {
    const auto route=track(start,end,sat(progress),side);
    return point(inSector(w,body,onGround(body,route.lon,route.lat,.007f)));
}
Point vesselPoint(const living::World& w,bool freight,float progress) {
    const auto& trip=freight?w.flight:w.party;
    return point(shipTrack(w,freight,trip.from,trip.to,trip.fromShore,trip.toShore,progress));
}
Point vesselPoint(const living::World& w,bool freight) {
    return vesselPoint(w,freight,freight?w.flight.progress:w.party.progress);
}
Point assistancePoint(const living::World& w,float progress) {
    auto p=shipTrack(w,false,w.target,0,w.dockAway,w.dockHome,progress);
    p.z+=.102f*std::sin(pi*progress);
    return point(p);
}
Point rescuePoint(const living::World& w) {
    const auto p=w.rescuePosition();
    return {p[0],p[1],.34f};
}
Point seasonPoint(const living::World& w,season::Region region,float lonOffset,float latOffset,float height){
    const auto at=seasonSites[int(region)];
    return point(inSector(w,0,onGround(0,at.lon+lonOffset,at.lat+latOffset,height)));
}
Point seasonPath(const living::World& w,float progress,float lane){
    const auto at=seasonTrack(progress,lane);
    return point(inSector(w,0,onGround(0,at.lon,at.lat,.014f)));
}
Point landingCraft(const living::World& w,float time){
    const auto parked=coastPoint(w,0,0,-.139f,.148f,.04f);
    const float t=sat(time/1.6f);
    const V ground{parked[0],parked[1],parked[2]};
    const V from=ground*1.45f+V{0,-.33f,.23f};
    return point(from+(ground-from)*t);
}
Point convoyPoint(const living::World& w,int route,float progress,float lane){
    return point(inSector(w,0,convoyGround(route,progress,lane)));
}
float convoyJourney(const season::View& w){
    if(w.convoyLeg<4)return (w.convoyLeg+w.convoyProgress)*.25f;
    return 1.f-w.convoyProgress;
}

static bool drawSpaceMesh(IDirect3DDevice9* d,App::cViewer& viewer,const Mesh& mesh,Frame basis,V center,float size,bool luminous=false){
    IDirect3DStateBlock9* saved=nullptr;
    if(FAILED(d->CreateStateBlock(D3DSBT_ALL,&saved)))return false;
    if(!viewer.BeginUpdate()){saved->Release();return false;}
    d->SetVertexShader(nullptr);d->SetPixelShader(nullptr);d->SetFVF(fvf);
    d->SetTexture(0,nullptr);
    d->SetTextureStageState(0,D3DTSS_COLOROP,D3DTOP_SELECTARG1);
    d->SetTextureStageState(0,D3DTSS_COLORARG1,D3DTA_DIFFUSE);
    d->SetTextureStageState(0,D3DTSS_ALPHAOP,luminous?D3DTOP_SELECTARG1:D3DTOP_DISABLE);
    if(luminous)d->SetTextureStageState(0,D3DTSS_ALPHAARG1,D3DTA_DIFFUSE);
    d->SetTextureStageState(1,D3DTSS_COLOROP,D3DTOP_DISABLE);
    d->SetRenderState(D3DRS_LIGHTING,FALSE);
    d->SetRenderState(D3DRS_FOGENABLE,FALSE);
    d->SetRenderState(D3DRS_ALPHABLENDENABLE,luminous);
    if(luminous){
        d->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_SRCALPHA);
        d->SetRenderState(D3DRS_DESTBLEND,D3DBLEND_ONE);
        d->SetRenderState(D3DRS_BLENDOP,D3DBLENDOP_ADD);
    }
    d->SetRenderState(D3DRS_ALPHATESTENABLE,FALSE);
    d->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE);
    d->SetRenderState(D3DRS_ZENABLE,TRUE);
    d->SetRenderState(D3DRS_ZWRITEENABLE,!luminous);
    d->SetRenderState(D3DRS_ZFUNC,D3DCMP_LESSEQUAL);
    d->SetRenderState(D3DRS_COLORWRITEENABLE,15);
    setWorld(d,transform(basis,center,size));
    const bool drawn=submit(d,mesh);
    viewer.EndUpdate();
    saved->Apply();saved->Release();
    return drawn;
}

namespace {
bool drawCoursePlanet(IDirect3DDevice9*,const season::Appearance&,V,float,V,Frame,float,float);
}

bool drawLivingFace(IDirect3DDevice9* d,App::cViewer& viewer,Point center,float radius,float angle,
                    const season::Appearance& appearance,bool eyes,bool membrane,float openness){
    if(!d || radius<=0.f || !prepare(d))return false;
    static Mesh faceMesh;
    static int lastPalette=-1,lastShape=-1,lastBlink=-1;
    const int palette=std::clamp(appearance.palette,0,2);
    const int shape=eyes?1:membrane?2:0;
    const int blink=std::clamp(int(openness*6.f+.5f),0,6);
    if(palette!=lastPalette || shape!=lastShape || blink!=lastBlink){
        faceMesh.vertices.clear();faceMesh.indices.clear();
        for(float side:{-1.f,1.f}){
            const float lon=.30f*side,lat=.20f;
            const auto first=faceMesh.vertices.size();
            makePart(faceMesh,{eyes?season::PartKind::ClusterEye:season::PartKind::Eye,lon,lat,1.18f},palette);
            const float eyeHeight=onGround(0,lon,lat).z;
            for(size_t i=first;i<faceMesh.vertices.size();++i)
                faceMesh.vertices[i].p.z=eyeHeight+(faceMesh.vertices[i].p.z-eyeHeight)*(.14f+.86f*blink/6.f);
        }
        makePart(faceMesh,{season::PartKind::Mouth,0.f,-.20f,1.18f},palette);
        if(membrane)for(float side:{-1.f,1.f})
            makePart(faceMesh,{season::PartKind::Crest,side*.54f,.30f,1.20f},palette);
        lastPalette=palette;lastShape=shape;lastBlink=blink;
    }
    const auto spin=yaw(angle);
    const V planet{center[0],center[1],center[2]};
    IDirect3DStateBlock9* saved=nullptr;
    if(FAILED(d->CreateStateBlock(D3DSBT_ALL,&saved)))return false;
    if(!viewer.BeginUpdate()){saved->Release();return false;}
    d->SetVertexShader(nullptr);d->SetPixelShader(nullptr);d->SetFVF(fvf);
    d->SetSamplerState(0,D3DSAMP_MINFILTER,D3DTEXF_LINEAR);
    d->SetSamplerState(0,D3DSAMP_MAGFILTER,D3DTEXF_LINEAR);
    d->SetTextureStageState(0,D3DTSS_COLORARG1,D3DTA_DIFFUSE);
    d->SetTextureStageState(0,D3DTSS_COLORARG2,D3DTA_TEXTURE);
    d->SetTextureStageState(0,D3DTSS_ALPHAOP,D3DTOP_DISABLE);
    d->SetTextureStageState(1,D3DTSS_COLOROP,D3DTOP_DISABLE);
    d->SetRenderState(D3DRS_FOGENABLE,FALSE);
    d->SetRenderState(D3DRS_ALPHATESTENABLE,FALSE);
    d->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE);
    d->SetRenderState(D3DRS_ZFUNC,D3DCMP_LESSEQUAL);
    d->SetRenderState(D3DRS_COLORWRITEENABLE,15);
    d->SetRenderState(D3DRS_NORMALIZENORMALS,TRUE);
    d->SetRenderState(D3DRS_COLORVERTEX,TRUE);
    d->SetRenderState(D3DRS_DIFFUSEMATERIALSOURCE,D3DMCS_COLOR1);
    d->SetRenderState(D3DRS_AMBIENTMATERIALSOURCE,D3DMCS_COLOR1);
    d->SetRenderState(D3DRS_SPECULARENABLE,FALSE);
    for(DWORD i=2;i<8;++i)d->LightEnable(i,FALSE);
    const bool globe=drawCoursePlanet(d,appearance,planet,radius,planet+spin.n,spin,0.f,openness);
    viewer.EndUpdate();
    saved->Apply();saved->Release();
    return drawSpaceMesh(d,viewer,faceMesh,spin,planet,radius) && globe;
}

bool drawSeedInSpace(IDirect3DDevice9* d,App::cViewer& viewer,Point center,float size,float time){
    if(!d || size<=0.f)return false;
    static const Mesh pod=[]{
        Mesh mesh;
        constexpr int husks=5;
        for(int i=0;i<husks;++i){
            const float start=i*tau/husks;
            const auto shell=[&](float u,float v){
                const float a=start+(u-.5f)*1.36f+v*.68f;
                const float profile=std::pow(std::max(.001f,std::sin(pi*v)),.78f);
                const float r=(.46f+.13f*std::cos((u-.5f)*pi))*
                    profile*(1.12f-.54f*v)+.15f*v*v;
                return V{r*std::cos(a)+.18f*v*v,r*std::sin(a),-1.f+1.68f*v+.28f*v*v};
            };
            mesh.grid(11,18,[&](float u,float v){
                const auto du=shell(u+.005f,v)-shell(u-.005f,v);
                const auto dv=shell(u,std::min(1.f,v+.005f))-shell(u,std::max(0.f,v-.005f));
                const auto n=unit(cross(du,dv));
                const float ridge=std::pow(std::abs(2.f*u-1.f),6.f);
                const float veins=1.f-smooth(.04f,.24f,std::abs(std::sin(20.f*v+4.f*std::abs(2.f*u-1.f))));
                mesh.add(shell(u,v),n,blend({96,106,39},{244,193,80},ridge*.67f+veins*.28f));
            });
        }
        const V stem{.12f,-.01f,.43f};
        tube(mesh,{{{0,0,-.63f},.14f},{{-.08f,0,.03f},.16f},{stem,.078f},
                   {{.23f,.02f,.79f},.036f}},{44,153,125},{146,255,172},12);
        for(int i=0;i<3;++i){
            const float a=i*tau/3.f;
            leaf(mesh,stem,{std::cos(a),std::sin(a),.34f},{0,0,1},
                 .61f-.06f*i,.16f,{36,173,133},{184,255,129});
        }
        return mesh;
    }();
    const auto spin=yaw(time*2.f);
    const auto tilt=axes(unit({.29f,-.37f,1.f}));
    const Frame orientation{tilt.vector(spin.x.x,spin.x.y,0),tilt.vector(spin.y.x,spin.y.y,0),tilt.n};
    static Mesh shaded=pod;
    const V sun=unit({-.65f,-.36f,.85f});
    for(size_t i=0;i<pod.vertices.size();++i){
        const auto& v=pod.vertices[i];
        const auto n=orientation.vector(v.n.x,v.n.y,v.n.z);
        const auto intensity=.40f+.77f*std::max(0.f,dot(n,sun));
        const Color tint{float((v.color>>16)&255),float((v.color>>8)&255),float(v.color&255)};
        shaded.vertices[i].color=packed(tint*intensity);
    }
    return drawSpaceMesh(d,viewer,shaded,orientation,{center[0],center[1],center[2]},size);
}

bool drawSolarSignal(IDirect3DDevice9* d,App::cViewer& viewer,Point center,float radius,float time,SolarSignal kind){
    if(!d || radius<=0.f)return false;
    static Mesh signal;
    signal.vertices.clear();
    signal.indices.clear();
    const bool blast=kind==SolarSignal::Blast;
    const bool wind=kind==SolarSignal::Wind;
    const bool cruise=kind==SolarSignal::Cruise;
    const bool sail=kind==SolarSignal::Sail || cruise;
    const bool orbital=kind==SolarSignal::Orbit;
    const bool echo=kind==SolarSignal::Echo;
    const Color edge=blast?Color{255,134,46}:wind?Color{255,190,89}:cruise?Color{119,180,255}:
        echo?Color{143,252,145}:sail?Color{129,239,176}:Color{102,246,216};
    const auto setAlpha=[&](float opacity){
        auto& color=signal.vertices.back().color;
        color=(color&0x00FFFFFFu)|(DWORD(sat(opacity)*255.f)<<24);
    };
    const auto ring=[&](float range,float width,float height){
        signal.grid(48,6,[&](float u,float v){
            const float a=tau*u, b=tau*v;
            const float r=range+width*std::cos(b);
            const V dir{std::cos(a),std::sin(a),0};
            const auto ripple=.46f+.54f*std::pow(std::abs(std::sin(3.f*a-time*2.f)),3.f);
            signal.add(dir*r+V{0,0,height+width*std::sin(b)},dir,edge*ripple);
            setAlpha(blast?.90f*(1.f-time*.5f):wind?.30f:orbital?.26f:.43f);
        });
    };
    if(blast)ring(.75f+2.8f*time,.09f,0.f);
    else if(!sail)ring(1.f,orbital?.0045f:.011f,0.f);
    const Frame identity=yaw(0.f);
    for(int i=0;i<18 && !sail && !orbital && !blast;++i){
        const float phase=float(i)/18.f*tau+time*(wind?.9f:.35f);
        const float r=.28f+.63f*std::abs(std::sin(float(i)*1.61f));
        const V position{r*std::cos(phase),r*std::sin(phase),.26f*std::sin(time+float(i))};
        const auto first=signal.vertices.size();
        ellipsoid(signal,position,identity,{.015f,.015f,wind?.064f:.032f},edge,6,4);
        for(auto it=signal.vertices.begin()+first;it!=signal.vertices.end();++it)
            it->color=(it->color&0x00FFFFFFu)|0x68000000u;
    }
    if(blast){
        const float fade=sat(1.f-time*.5f);
        const auto fragment=[&](V at,float size,Color color,float opacity){
            const auto first=signal.vertices.size();
            ellipsoid(signal,at,identity,{size,size,size},color,9,5);
            for(auto it=signal.vertices.begin()+first;it!=signal.vertices.end();++it)
                it->color=(it->color&0x00FFFFFFu)|(DWORD(sat(opacity)*255.f)<<24);
        };
        if(time<.55f)fragment({0,0,0},.5f+time*2.f,{255,241,176},1.f-time/.55f);
        for(int i=0;i<24;++i){
            const float angle=float(i)*2.3999632f;
            const float travel=(.5f+time*2.25f)*(.60f+.4f*std::abs(std::sin(float(i)*1.57f)));
            const V direction{std::cos(angle),std::sin(angle),.6f*std::sin(float(i)*1.61f)};
            fragment(direction*travel,(.055f+.07f*std::abs(std::sin(angle)))*fade,edge,fade);
        }
    }else if(echo){
        const auto beacon=yaw(time*.75f);
        box(signal,{0,0,0},beacon,{.115f,.078f,.079f},{112,133,143});
        ellipsoid(signal,{0,0,.09f},beacon,{.055f,.055f,.055f},{174,255,153},12,7);
        for(float side:{-1.f,1.f}){
            tube(signal,{{beacon.x*(side*.10f),.019f},{beacon.x*(side*.22f)+V{0,0,.10f},.011f}},
                {102,163,148},{166,213,181},8);
        }
    }else if(kind==SolarSignal::Debris){
        for(int i=0;i<25;++i){
            const float seed=float(i+1);
            const float spin=seed*2.3999632f+time*.13f;
            const float band=1.23f+.97f*std::abs(std::sin(seed*1.78f));
            const float rock=.065f+.11f*std::abs(std::cos(seed*2.51f));
            const V at{band*std::cos(spin),band*std::sin(spin),.54f*std::sin(seed*3.97f+time*.24f)};
            ellipsoid(signal,at,yaw(-spin*1.7f),{rock,rock*.74f,rock*1.35f},
                      Color{130,109,97}*(.65f+.35f*std::abs(std::sin(seed))),7,4);
        }
    }else if(wind || sail){
        for(int strand=0;strand<3;++strand){
            const float wobble=float(strand)*.67f;
            signal.grid(40,6,[&](float u,float v){
                const float a=4.9f*u+wobble+time*.62f;
                const float fade=std::sin(pi*u)*std::sin(pi*v);
                const float r=(sail?.72f:1.42f)-u*(sail?.07f:.62f)+(v-.5f)*.23f;
                const V dir{std::cos(a),std::sin(a),0};
                signal.add(dir*r+V{0,0,(sail?.56f:.94f)*(u-.5f)+std::sin(a)*.16f},dir,edge);
                setAlpha((sail?.47f:.38f)*fade);
            });
        }
    }
    return drawSpaceMesh(d,viewer,signal,identity,{center[0],center[1],center[2]},radius,kind!=SolarSignal::Debris);
}

bool drawGravityLink(IDirect3DDevice9* d,App::cViewer& viewer,Point planet,Point ship,float time,float progress){
    const V origin{planet[0],planet[1],planet[2]};
    const V gap=V{ship[0],ship[1],ship[2]}-origin;
    const float distance=std::sqrt(dot(gap,gap));
    if(!d || distance<1e-4f)return false;
    const auto axis=axes(gap*(1.f/distance));
    static Mesh link;
    link.vertices.clear();
    link.indices.clear();
    for(int strand=0;strand<3;++strand){
        link.grid(30,5,[&](float u,float v){
            const float wave=std::sin(pi*u);
            const float angle=tau*(u-time*.4f+float(strand)/3.f);
            const float r=wave*(.04f+(.5f-v)*.028f);
            const auto p=axis.vector(r*std::cos(angle),r*std::sin(angle),.36f+.64f*u);
            const auto opacity=(.24f+.58f*progress)*wave*std::sin(pi*v);
            const auto vertex=link.add(p,axis.n,{132,240,224});
            link.vertices[vertex].color=(link.vertices[vertex].color&0x00FFFFFFu)|(DWORD(sat(opacity)*255.f)<<24);
        });
    }
    return drawSpaceMesh(d,viewer,link,yaw(0.f),origin,distance,true);
}

static void lifeSeed(Mesh& mesh,float time){
    const Frame f=yaw(0);
    const V seed{-.27f,-.12f,.04f+.035f*std::cos(time)};
    ellipsoid(mesh,seed,f,{.065f,.065f,.112f},{197,245,122},24,14);
    for(int i=0;i<3;i++){
        const float a=time*.7f+i*tau/3;
        ellipsoid(mesh,seed+V{.12f*std::cos(a),.10f*std::sin(a),.045f*std::sin(2*a)},f,
                  {.015f,.015f,.015f},{213,253,169},8,6);
    }
}
static bool drawCore(IDirect3DDevice9* d){
    if(!galaxyArms)galaxyArms=loadGalaxyArms();
    if(!galaxyArms)return true;
    const V center{.05f,3.8f,.80f},right{4.8f,0,.53f},up{0,3.1f,1.65f};
    const V n{0,-1,0};
    const DWORD tint=0xffffffff;
    const Vertex quad[]={{center-right+up,n,tint,0,0},{center+right+up,n,tint,1,0},
                         {center-right-up,n,tint,0,1},{center+right-up,n,tint,1,1}};
    d->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_SRCALPHA);
    d->SetTextureStageState(0,D3DTSS_ALPHAOP,D3DTOP_SELECTARG1);
    d->SetTextureStageState(0,D3DTSS_ALPHAARG1,D3DTA_TEXTURE);
    d->SetTexture(0,galaxyArms);
    d->SetTextureStageState(0,D3DTSS_COLORARG1,D3DTA_TEXTURE);
    const auto result=d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP,2,quad,sizeof(Vertex));
    d->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_ONE);
    d->SetTextureStageState(0,D3DTSS_ALPHAOP,D3DTOP_DISABLE);
    d->SetTexture(0,nullptr);
    d->SetTextureStageState(0,D3DTSS_COLORARG1,D3DTA_DIFFUSE);
    return SUCCEEDED(result);
}

namespace {
constexpr float coursePixels=100.f,courseDistance=8.f;
V coursePosition(season_course::Point p){
    return {(p.x-season_course::width*.5f)/coursePixels,0,(season_course::height*.5f-p.y)/coursePixels};
}

D3DMATRIX courseView(){
    D3DMATRIX view{};
    view._11=view._32=view._44=1.f;
    view._23=-1.f;
    view._43=-courseDistance;
    return view;
}

D3DMATRIX courseProjection(float width,float height){
    const float scale=std::max(.05f,std::min(width/season_course::width,height/season_course::height));
    D3DMATRIX projection{};
    projection._11=2.f*courseDistance*coursePixels*scale/std::max(1.f,width);
    projection._22=2.f*courseDistance*coursePixels*scale/std::max(1.f,height);
    constexpr float front=.01f,back=130.f;
    projection._33=back/(front-back);
    projection._34=-1.f;
    projection._43=front*back/(front-back);
    return projection;
}

void courseStar(Mesh& lightMesh,Mesh& starMesh,V center,float radius,Color tint,float time,bool selected){
    const Frame toward=axes({0,-1,0});
    lightMesh.grid(80,12,[&](float u,float v){
        const float a=u*tau;
        const float spread=radius*(.75f+v*(selected?2.95f:2.55f));
        const float spikes=.90f+.105f*std::pow(std::abs(std::cos(a*3.f+time*.14f)),14.f);
        const V p=center+toward.vector(std::cos(a)*spread*spikes,std::sin(a)*spread*spikes,0);
        lightMesh.add(p,toward.n,tint*(std::exp(-4.8f*v)*(1.f-v)*.92f));
    });
    starMesh.grid(64,32,[&](float u,float v){
        const V n=direction(u*tau,(v-.5f)*pi);
        const float granules=.5f+.5f*noise(n*18.f+V{time*.019f,0,0});
        const float edge=smooth(.05f,.95f,-n.y);
        const auto heat=blend(tint*.60f,{255,255,237},.13f+edge*.61f+granules*.24f);
        starMesh.add(center+n*radius,n,heat);
    });
}

template<class Path>
void curveLight(Mesh& mesh,const Path& sample,Color tint,float size,int segments){
    mesh.grid(segments,6,[&](float u,float v){
        const V p=coursePosition(sample(u));
        const V tangent=coursePosition(sample(u+.001f))-coursePosition(sample(u-.001f));
        const V side=unit(cross({0,-1,0},tangent));
        const float offset=v*2.f-1.f;
        const float glow=std::pow(1.f-std::abs(offset),3.f);
        mesh.add(p+side*(offset*size/coursePixels),{0,-1,0},tint*glow);
    });
}

bool drawCoursePlanet(IDirect3DDevice9* d,const season::Appearance& appearance,V center,float radius,
                      V lightAt,Frame spin,float clock,float eyesOpen){
    d->SetRenderState(D3DRS_ALPHABLENDENABLE,FALSE);
    d->SetRenderState(D3DRS_ZENABLE,TRUE);
    d->SetRenderState(D3DRS_ZWRITEENABLE,TRUE);
    d->SetRenderState(D3DRS_LIGHTING,TRUE);
    d->SetRenderState(D3DRS_AMBIENT,D3DCOLOR_XRGB(74,80,111));
    light(d,0,unit(center-lightAt+V{0,.76f,-.31f}),{.83f,.79f,.71f});
    light(d,1,unit({.18f,.79f,-.57f}),{.41f,.54f,.69f});
    setWorld(d,transform(spin,center,radius));
    bool rendered=bodies[0].render(d,homeMap(d,std::clamp(appearance.palette,0,2)));
    if(appearance.legacyFace){
        const int style=std::clamp(appearance.face,0,2);
        rendered=customFaces[style].render(d) && rendered;
        rendered=drawEyes(d,false,eyesOpen,clock,style) && rendered;
    }
    return drawParts(d,appearance) && rendered;
}

bool drawCourseWorld(IDirect3DDevice9* d,const season::View& view,const season::Appearance& appearance,
                     const season_course::Scene& scene){
    using namespace season_course;
    const bool galaxy=scene.galaxy;
    const auto homePoint=galaxy?home:route(scene.course,scene.progress,scene.rotation);
    const V planetAt=coursePosition(homePoint);
    const V camera{0,-courseDistance,0};
    static Mesh lights,suns,land;
    for(auto* mesh:{&lights,&suns,&land}){mesh->vertices.clear();mesh->indices.clear();}
    setWorld(d,transform(yaw(0),{0,0,0}));
    d->SetRenderState(D3DRS_LIGHTING,FALSE);
    d->SetRenderState(D3DRS_ZENABLE,FALSE);
    d->SetRenderState(D3DRS_ZWRITEENABLE,FALSE);
    d->SetRenderState(D3DRS_ALPHABLENDENABLE,TRUE);
    d->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_ONE);
    d->SetRenderState(D3DRS_DESTBLEND,D3DBLEND_ONE);
    V lightAt=coursePosition(sun);
    if(galaxy){
        lightAt=coursePosition(star(season::Star::Warm,scene.rotation));
        for(const auto kind:{season::Star::Cold,season::Star::Warm}){
            const auto at=star(kind,scene.rotation);
            const bool selected=scene.target==kind;
            const Color tint=kind==season::Star::Cold?Color{73,164,255}:Color{255,154,58};
            curveLight(lights,[&](float t){return season_course::Point{mix(home.x,at.x,t),mix(home.y,at.y,t)-60.f*std::sin(t*pi)};},
                       tint*(selected?.78f:.27f),selected?6.f:4.f,52);
            courseStar(lights,suns,coursePosition(at),selected?.30f:.24f,tint,scene.clock,selected);
        }
    }else{
        courseStar(lights,suns,lightAt,.41f,{255,151,56},scene.clock,false);
        curveLight(lights,[&](float t){return orbit(scene.rotation+tau*t,orbitRadius);},{41,92,130},3.f,96);
        for(const auto candidate:{season::Course::Shadow,season::Course::Sunlit}){
            const bool selected=scene.course==candidate;
            const Color tint=candidate==season::Course::Shadow?Color{74,170,239}:Color{247,179,79};
            curveLight(lights,[&](float t){return route(candidate,t,scene.rotation);},tint*(selected?.90f:.45f),selected?7.5f:4.f,82);
        }
        const auto signal=coursePosition(route(season::Course::Shadow,1.f,scene.rotation));
        courseStar(lights,suns,signal,.052f,{125,238,255},scene.clock,true);
        const float pulse=std::fmod(scene.clock*.67f,1.f);
        const float radius=.08f+.20f*pulse;
        curveLight(lights,[&](float t){return season_course::Point{signal.x*coursePixels+width*.5f+radius*coursePixels*std::cos(t*tau),
                       height*.5f-signal.z*coursePixels+radius*coursePixels*std::sin(t*tau)};},
                   Color{78,170,210}*(1.f-pulse),3.f,64);
    }
    d->SetRenderState(D3DRS_ALPHABLENDENABLE,FALSE);
    d->SetRenderState(D3DRS_ZENABLE,TRUE);
    d->SetRenderState(D3DRS_ZWRITEENABLE,TRUE);
    bool rendered=submit(d,suns);
    d->SetRenderState(D3DRS_ZENABLE,FALSE);
    d->SetRenderState(D3DRS_ZWRITEENABLE,FALSE);
    d->SetRenderState(D3DRS_ALPHABLENDENABLE,TRUE);
    rendered=submit(d,lights) && rendered;
    const float planetRadius=galaxy?1.0f:mix(readyPlanetRadius/coursePixels,.50f,scene.progress);
    rendered=atmosphere(d,camera,planetAt,planetRadius,{77,173,243}) && rendered;
    const auto spin=yaw(-1.34f+.27f*std::sin(scene.rotation)+.13f*std::sin(scene.clock*.63f));
    rendered=drawCoursePlanet(d,appearance,planetAt,planetRadius,lightAt,spin,scene.clock,1.f) && rendered;
    seasonLandscape(land,view,season::Region::Delta,scene.clock,false,4.f);
    return submit(d,land) && rendered;
}

void flightRing(Mesh& mesh,V center,float radius,float width,Color tint,float time){
    const Frame faceCamera=axes({0,-1,0});
    mesh.grid(72,6,[&](float u,float v){
        const float a=tau*u;
        const float offset=2.f*v-1.f;
        const float ring=radius+width*offset;
        const float wave=.70f+.30f*std::cos(3.f*a-time*2.f);
        const float glow=(1.f-std::abs(offset))*(1.f-std::abs(offset))*wave;
        mesh.add(center+faceCamera.vector(ring*std::cos(a),ring*std::sin(a),0),faceCamera.n,tint*glow);
    });
}

void flightTrail(Mesh& mesh,V center,V tail,Color tint,float width){
    const V normal{0,-1,0};
    const V side=unit(cross(normal,tail));
    mesh.grid(16,8,[&](float u,float v){
        const float edge=2.f*v-1.f;
        const float glow=1.f-std::abs(edge);
        const V p=center+tail*u+side*(edge*width*(1.f-.8f*u));
        mesh.add(p,normal,tint*(glow*glow*(1.f-u)*(1.f-u)));
    });
}

void flightShip(Mesh& mesh,Mesh& lights,V at,float clock,bool rescue){
    const Frame f=axes(unit({0,-1,.24f}));
    if(rescue){
        ellipsoid(mesh,at,f,{.30f,.13f,.11f},{116,180,187},24,12);
        ellipsoid(mesh,at+f.y*.055f+f.n*.082f,f,{.133f,.097f,.070f},{100,242,230},20,10);
        for(int i=-2;i<=2;++i){
            const float x=i*.084f;
            ellipsoid(mesh,at+f.vector(x,-.052f,.106f-.10f*std::abs(x)),f,{.027f,.018f,.017f},
                      {223,252,163},10,6);
        }
        flightRing(lights,at,.37f+.21f*std::fmod(clock*.75f,1.f),.049f,{83,220,208},clock);
        return;
    }
    const float angle=.22f+.20f*std::sin(clock*2.f);
    const Frame hull{f.x*std::cos(angle)+f.y*std::sin(angle),f.y*std::cos(angle)-f.x*std::sin(angle),f.n};
    ellipsoid(mesh,at,hull,{.34f,.105f,.091f},{239,158,75},24,12);
    ellipsoid(mesh,at+hull.vector(.107f,.020f,.079f),hull,{.130f,.066f,.041f},{108,212,234},16,8);
    for(float sign:{-1.f,1.f}){
        tube(mesh,{{at+hull.vector(-.19f,.088f*sign,.01f),.060f},
                   {at+hull.vector(-.26f,.218f*sign,-.014f),.027f},
                   {at+hull.vector(-.38f,.245f*sign,-.018f),.006f}},
             {113,156,170},{225,235,212},8);
        const V engine=at+hull.vector(-.28f,.068f*sign,.018f);
        flightTrail(lights,engine,hull.x*(-.54f-.14f*std::sin(11.f*clock+sign)),{93,221,244},.045f);
    }
    flightRing(lights,at,.47f+.033f*std::sin(clock*4.f),.053f,{235,187,93},clock);
}

bool drawApproachWorld(IDirect3DDevice9* d,float time,bool descent){
    const float travel=descent?1.f:smooth(0.f,38.f,time);
    const float radius=mix(.89f,1.91f,travel);
    const V planet{mix(2.74f,1.48f,travel),.40f,mix(.51f,.32f,travel)};
    const V moon{3.11f-.40f*travel,1.7f,1.66f-.17f*travel};
    const V sun{-3.55f,2.9f,1.96f};
    const V camera{0,-courseDistance,0};
    static Mesh bodiesInShot,glow;
    bodiesInShot.vertices.clear();bodiesInShot.indices.clear();
    glow.vertices.clear();glow.indices.clear();
    courseStar(glow,bodiesInShot,sun,.18f,{255,189,127},time,false);
    const auto litMoon=axes(unit({-.55f,-.72f,.44f}));
    ellipsoid(bodiesInShot,moon,litMoon,{.25f,.25f,.25f},{107,114,154},26,15);
    setWorld(d,transform(yaw(0.f),{0,0,0}));
    d->SetRenderState(D3DRS_LIGHTING,FALSE);
    d->SetRenderState(D3DRS_ZENABLE,FALSE);
    d->SetRenderState(D3DRS_ZWRITEENABLE,FALSE);
    d->SetRenderState(D3DRS_ALPHABLENDENABLE,TRUE);
    bool rendered=submit(d,glow);
    rendered=atmosphere(d,camera,planet,radius,{76,175,235}) && rendered;
    const season::Appearance surface{};
    rendered=drawCoursePlanet(d,surface,planet,radius,sun,yaw(-1.22f+time*.049f),time,0.f) && rendered;
    d->SetRenderState(D3DRS_LIGHTING,FALSE);
    setWorld(d,transform(yaw(0.f),{0,0,0}));
    return submit(d,bodiesInShot) && rendered;
}

bool drawCoreWorld(IDirect3DDevice9* d,float time){
    static Mesh glow,stars;
    glow.vertices.clear();glow.indices.clear();
    stars.vertices.clear();stars.indices.clear();
    const float arrival=smooth(1.7f,2.5f,time);
    const V center{0,2.f,.72f};
    constexpr Color coreColors[]={{112,58,239},{136,176,247},{231,103,201}};
    if(arrival<1.f)for(int arm=0;arm<28;++arm){
        glow.grid(80,10,[&](float u,float v){
            const float a=arm*tau/28.f-time*.50f+1.1f*u+.05f*std::sin(time*5.f+arm);
            const float r=.09f+u*8.f;
            const V p=center+V{std::cos(a)*r,6.f-8.f*u,std::sin(a)*r+(v-.5f)*.20f};
            const float fade=std::sin(pi*v)*std::sin(pi*u)*(1.f-arrival);
            glow.add(p,{0,-1,0},coreColors[arm%3]*fade);
        });
    }
    if(arrival>0.f)glow.grid(100,24,[&](float u,float v){
        const float x=24.f*(u-.5f);
        const float height=1.6f*(v-.5f);
        const float y=height+1.28f+.17f*std::sin(x*.85f+time*.32f);
        const float haze=std::sin(pi*u)*std::sin(pi*v)*std::exp(-1.6f*height*height);
        glow.add({x,7.5f,y},{0,-1,0},blend({42,21,105},{140,74,240},
            .70f+.25f*std::cos(x*.85f+time*.3f))*(haze*arrival));
    });
    for(int i=0;i<88;++i){
        const float a=i*2.3999632f-time*(.15f+.13f*std::sin(float(i)));
        const float r=.52f+4.7f*fraction(scramble(i+19));
        const V p=center+V{r*std::cos(a),3.5f,std::sin(a)*r*.66f};
        const float twinkle=(.51f+.35f*std::sin(time*2.f+i))*arrival;
        ellipsoid(stars,p,yaw(0),{.019f,.006f,.012f},Color{255,206,112}*twinkle,5,3);
    }
    d->SetRenderState(D3DRS_LIGHTING,FALSE);
    d->SetRenderState(D3DRS_ZENABLE,FALSE);
    d->SetRenderState(D3DRS_ZWRITEENABLE,FALSE);
    d->SetRenderState(D3DRS_ALPHABLENDENABLE,TRUE);
    setWorld(d,transform(yaw(0),{0,0,0}));
    return submit(d,glow) && submit(d,stars);
}

bool drawSolarChartWorld(IDirect3DDevice9* d,float time,unsigned choices){
    static Mesh glow,starsInChart;
    glow.vertices.clear();glow.indices.clear();
    starsInChart.vertices.clear();starsInChart.indices.clear();
    const season_course::Point home{600.f,476.f};
    courseStar(glow,starsInChart,coursePosition(home),.091f,{167,209,246},time,false);
    for(unsigned i=0;i<choices && i<2;++i){
        const season_course::Point next{choices==1?600.f:i==0?360.f:840.f,289.f};
        const Color color=i==0?Color{143,205,255}:Color{255,183,97};
        curveLight(glow,[&](float t){return season_course::Point{mix(home.x,next.x,t),
            mix(home.y,next.y,t)-54.f*std::sin(pi*t)};},color*.47f,4.5f,56);
        courseStar(glow,starsInChart,coursePosition(next),.31f,color,time,true);
    }
    d->SetRenderState(D3DRS_LIGHTING,FALSE);
    d->SetRenderState(D3DRS_ZENABLE,FALSE);
    d->SetRenderState(D3DRS_ZWRITEENABLE,FALSE);
    d->SetRenderState(D3DRS_ALPHABLENDENABLE,TRUE);
    setWorld(d,transform(yaw(0.f),{0,0,0}));
    return submit(d,glow) && submit(d,starsInChart);
}

void flightMaterial(Mesh& mesh,Mesh& lights,V at,float clock,bool membrane){
    const Color shell=membrane?Color{95,183,239}:Color{209,146,82};
    const Color bright=membrane?Color{189,240,255}:Color{255,207,110};
    const auto spin=yaw(clock*.83f);
    const Frame front=axes({0,-1,0});
    if(membrane){
        ellipsoid(mesh,at,front,{.156f,.196f,.112f},shell,18,10);
        ellipsoid(mesh,at+front.vector(-.052f,.058f,.105f),front,{.071f,.082f,.025f},bright,14,8);
        for(int i=0;i<3;++i){
            const float a=clock*1.5f+i*tau/3.f;
            ellipsoid(mesh,at+front.vector(.244f*std::cos(a),.214f*std::sin(a),.025f),
                      front,{.028f,.032f,.024f},bright,9,6);
        }
    }else{
        mesh.grid(7,4,[&](float u,float v){
            const V n=direction(u*tau,(v-.5f)*pi);
            const V rotated=spin.vector(n.x,n.y,n.z);
            const float jagged=.195f+.042f*std::sin(u*5.f*tau)*std::sin(v*pi);
            mesh.add(at+rotated*jagged,rotated,blend(shell,bright,.38f+.28f*std::sin(5.f*u+v*12.f)));
        });
        tube(mesh,{{at+spin.vector(-.15f,-.10f,.01f),.036f},
                   {at+spin.vector(-.23f,-.04f,.11f),.023f},
                   {at+spin.vector(-.20f,-.03f,.22f),.004f}},shell,bright,7);
    }
    flightRing(lights,at,.315f+.028f*std::sin(clock*4.9f),.044f,shell,clock);
}

bool drawFlightWorld(IDirect3DDevice9* d,const season::Appearance& appearance,const planet_flight::Flight& flight){
    using planet_flight::Phase;
    const auto phase=flight.phase();
    const auto organ=flight.organ();
    const bool membrane=organ==season::Organ::Membrane;
    const bool material=phase==Phase::Trial || phase==Phase::FreePlay;
    const bool rescue=phase==Phase::Rendezvous || phase==Phase::Rescued;
    const bool hazard=phase!=Phase::Evolve && phase!=Phase::Rescued;
    const float clock=flight.time();
    const V center=coursePosition(flight.position());
    const V target=coursePosition(flight.target());
    const V obstacle=coursePosition(flight.hazard());
    constexpr float radius=.53f;
    const auto star=flight.star();
    const Color solar=star==season::Star::Cold?Color{85,173,255}:
                      star==season::Star::Warm?Color{255,154,68}:Color{246,193,130};
    const V solarCenter=coursePosition({1060.f,phase==Phase::FreePlay?166.f:100.f});
    const Color organGlow=membrane?Color{98,189,255}:Color{138,239,129};
    const V camera{0,-courseDistance,0};
    static Mesh stars,lights,objects,signals;
    for(auto* mesh:{&stars,&lights,&objects,&signals}){
        mesh->vertices.clear();
        mesh->indices.clear();
    }
    courseStar(lights,stars,solarCenter,.32f,solar,clock,true);
    constexpr float orbitWidth=198.f,orbitHeight=111.f;
    static const auto spawn=planet_flight::Flight{}.position();
    const season_course::Point orbitCenter{spawn.x-orbitWidth,spawn.y};
    const V satellite=coursePosition(orbitCenter);
    const V satelliteSun=unit({.63f,-.53f,.46f});
    stars.grid(24,12,[&](float u,float v){
        const V n=direction(u*tau,(v-.5f)*pi);
        const float rock=noise(n*7.8f);
        const float lit=sat(dot(n,satelliteSun))*(.84f+.16f*rock);
        stars.add(satellite+n*(.28f+.012f*rock),n,blend({19,28,52},{108,124,152},lit));
    });
    for(float edge:{-.035f,.035f}){
        curveLight(lights,[&](float u){
            const float a=tau*u;
            return season_course::Point{orbitCenter.x+(orbitWidth+100.f*edge)*std::cos(a),
                                        orbitCenter.y+(orbitHeight+60.f*edge)*std::sin(a)};
        },edge>0.f?Color{55,112,150}:Color{23,52,82},edge>0.f?2.9f:1.5f,84);
    }
    Random flecks{8251};
    for(int i=0;i<36;++i){
        const float speed=.035f+.095f*flecks.next();
        const float x=std::fmod(flecks.next()*14.f+clock*speed,14.f)-7.f;
        const float z=8.f*flecks.next()-4.f;
        const float brightness=.20f+.52f*flecks.next();
        flightTrail(lights,{x,0,z},{.07f+.25f*speed,0,.009f},{brightness*90,brightness*146,brightness*202},.012f);
    }
    if(material)flightMaterial(objects,signals,target,clock,membrane);
    else flightShip(objects,signals,target,clock,rescue);
    if(hazard){
        const Frame spin=yaw(clock*1.91f);
        objects.grid(10,7,[&](float u,float v){
            const V n=direction(u*tau,(v-.5f)*pi);
            const V rotated=spin.vector(n.x,n.y,n.z);
            const float rock=.232f+.07f*noise(n*8.f);
            objects.add(obstacle+rotated*rock,rotated,blend({181,76,53},{248,175,96},.45f+.49f*noise(n*5.f)));
        });
        const auto drift=flight.hazardVelocity();
        const V tail=unit({-drift.x,0,drift.y})*1.45f;
        flightTrail(lights,obstacle,tail,{203,85,41},.25f);
        flightTrail(signals,obstacle,tail*.78f,{254,144,76},.082f);
        flightRing(signals,obstacle,.37f,.045f,{229,104,59},clock);
    }
    const auto velocity=flight.velocity();
    const float speed=std::hypot(velocity.x,velocity.y);
    if(speed>8.f){
        const V wake=unit({-velocity.x,0,velocity.y});
        const float thrust=smooth(8.f,380.f,speed);
        const Color trail=flight.slowed()?Color{221,100,53}:organGlow;
        flightTrail(lights,center+wake*(radius*.70f),wake*(.45f+1.35f*thrust),trail*thrust,.32f);
    }
    const float charge=flight.pulseHold();
    if(charge>0.f)
        flightRing(lights,center,radius+.05f+.17f*charge,.07f,organGlow*charge,clock);
    const float pulse=sat(flight.pulseFlash()/planet_flight::Flight::flashDuration);
    if(pulse>0.f){
        const float reach=(phase==Phase::Evolve?planet_flight::Flight::shipPulseRange:flight.pulseRange())/coursePixels;
        const float flare=1.f-pulse;
        flightRing(lights,center,mix(radius,reach,flare),.105f,organGlow*(.25f+.75f*pulse),clock);
    }
    const float transfer=flight.transferProgress();
    if(phase==Phase::Rescued && transfer<1.f){
        const V span=target-center;
        const float travel=smooth(0.f,.82f,transfer);
        const V capsule=center+span*travel+V{0,0,.45f*std::sin(travel*pi)};
        const Color gold{255,221,118};
        const float fade=1.f-smooth(.80f,1.f,transfer);
        flightTrail(signals,capsule,center-capsule+V{0,0,-.08f},gold*fade,.12f);
        flightRing(signals,capsule,.14f,.064f,gold*fade,clock);
        flightRing(signals,target,.52f,.09f,gold*(smooth(.51f,.80f,transfer)*fade),clock);
    }

    setWorld(d,transform(yaw(0),{0,0,0}));
    d->SetRenderState(D3DRS_LIGHTING,FALSE);
    d->SetRenderState(D3DRS_ALPHABLENDENABLE,FALSE);
    d->SetRenderState(D3DRS_ZENABLE,TRUE);
    d->SetRenderState(D3DRS_ZWRITEENABLE,TRUE);
    bool rendered=submit(d,stars);
    d->SetRenderState(D3DRS_ZENABLE,FALSE);
    d->SetRenderState(D3DRS_ZWRITEENABLE,FALSE);
    d->SetRenderState(D3DRS_ALPHABLENDENABLE,TRUE);
    rendered=submit(d,lights) && rendered;
    rendered=atmosphere(d,camera,center,radius,blend({77,173,243},organGlow,pulse*.6f)) && rendered;

    const auto spin=yaw(-.46f+.15f*std::sin(clock*1.65f)+velocity.x*.00063f);
    const float blink=1.f-.93f*smooth(.080f,0.f,std::abs(std::remainder(clock+.73f,3.9f)));
    rendered=drawCoursePlanet(d,appearance,center,radius,solarCenter,spin,clock,blink) && rendered;
    if(organ!=season::Organ::None)
        rendered=traits[membrane?0:1].render(d) && rendered;

    // Move the props in front of the planet and keep their projected centers aligned with the game coordinates.
    constexpr float propDepth=-.86f;
    setWorld(d,transform(yaw(0),{0,propDepth,0},1.f+propDepth/courseDistance));
    rendered=submit(d,objects) && rendered;
    d->SetRenderState(D3DRS_LIGHTING,FALSE);
    d->SetRenderState(D3DRS_ZENABLE,FALSE);
    d->SetRenderState(D3DRS_ZWRITEENABLE,FALSE);
    d->SetRenderState(D3DRS_ALPHABLENDENABLE,TRUE);
    return submit(d,signals) && rendered;
}
}

struct SolarInterlude {float time; bool descent; unsigned chartChoices; bool core=false;};
static bool drawMode(IDirect3DDevice9* d,const living::World& w,const D3DMATRIX& view,const D3DMATRIX& projection,
                     const season::View* firstSeason,season::Region selected,bool showSelection,
                     const season::Appearance* appearance=nullptr,bool editing=false,int intro=-1,float launchScene=0.f,
                     const season_course::Scene* course=nullptr,const planet_flight::Flight* flight=nullptr,
                     const SolarInterlude* solar=nullptr) {
    if(!d || !prepare(d)) return false;
    SavedState saved(d);if(!saved.state) return false;
    d->SetVertexShader(nullptr);d->SetPixelShader(nullptr);d->SetFVF(fvf);
    d->SetTexture(0,nullptr);d->SetTextureStageState(0,D3DTSS_COLOROP,D3DTOP_SELECTARG1);
    d->SetTextureStageState(0,D3DTSS_COLORARG1,D3DTA_DIFFUSE);d->SetTextureStageState(0,D3DTSS_ALPHAOP,D3DTOP_DISABLE);
    d->SetTextureStageState(0,D3DTSS_COLORARG2,D3DTA_TEXTURE);
    d->SetTextureStageState(0,D3DTSS_TEXCOORDINDEX,0);d->SetTextureStageState(0,D3DTSS_TEXTURETRANSFORMFLAGS,D3DTTFF_DISABLE);
    d->SetSamplerState(0,D3DSAMP_MIPFILTER,D3DTEXF_LINEAR);d->SetSamplerState(0,D3DSAMP_MINFILTER,D3DTEXF_LINEAR);
    d->SetSamplerState(0,D3DSAMP_MAGFILTER,D3DTEXF_LINEAR);d->SetSamplerState(0,D3DSAMP_MAXMIPLEVEL,0);
    d->SetSamplerState(0,D3DSAMP_MIPMAPLODBIAS,0);d->SetSamplerState(0,D3DSAMP_SRGBTEXTURE,FALSE);
    d->SetSamplerState(0,D3DSAMP_ADDRESSU,D3DTADDRESS_WRAP);d->SetSamplerState(0,D3DSAMP_ADDRESSV,D3DTADDRESS_CLAMP);
    d->SetTextureStageState(1,D3DTSS_COLOROP,D3DTOP_DISABLE);
    d->SetRenderState(D3DRS_SCISSORTESTENABLE,FALSE);d->SetRenderState(D3DRS_CLIPPLANEENABLE,0);
    d->SetRenderState(D3DRS_CLIPPING,TRUE);d->SetRenderState(D3DRS_STENCILENABLE,FALSE);
    d->SetRenderState(D3DRS_FOGENABLE,FALSE);d->SetRenderState(D3DRS_FILLMODE,D3DFILL_SOLID);
    d->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE);d->SetRenderState(D3DRS_COLORWRITEENABLE,15);
    d->SetRenderState(D3DRS_SRGBWRITEENABLE,FALSE);d->SetRenderState(D3DRS_VERTEXBLEND,D3DVBF_DISABLE);
    d->SetRenderState(D3DRS_INDEXEDVERTEXBLENDENABLE,FALSE);d->SetStreamSourceFreq(0,1);
    d->SetRenderState(D3DRS_DEPTHBIAS,0);d->SetRenderState(D3DRS_SLOPESCALEDEPTHBIAS,0);
    d->SetRenderState(D3DRS_SHADEMODE,D3DSHADE_GOURAUD);d->SetRenderState(D3DRS_ALPHATESTENABLE,FALSE);
    d->SetRenderState(D3DRS_ALPHABLENDENABLE,FALSE);d->SetRenderState(D3DRS_LIGHTING,FALSE);
    d->SetRenderState(D3DRS_ZENABLE,FALSE);d->SetRenderState(D3DRS_ZWRITEENABLE,FALSE);
    d->SetRenderState(D3DRS_ZFUNC,D3DCMP_LESSEQUAL);
    if(FAILED(d->Clear(0,nullptr,D3DCLEAR_TARGET|D3DCLEAR_ZBUFFER,D3DCOLOR_XRGB(9,17,37),1,0))) return false;
    auto skyView=view;skyView._41=skyView._42=skyView._43=0;
    auto skyProjection=projection;
    // Keep the sky at mid-depth independently of the gameplay camera's clip range.
    for(int i=0;i<4;i++) skyProjection.m[i][2]=skyProjection.m[i][3]*.5f;
    d->SetTransform(D3DTS_VIEW,&skyView);d->SetTransform(D3DTS_PROJECTION,&skyProjection);
    setWorld(d,transform(yaw(0),{0,0,0}));
    bool result=night.render(d);
    d->SetTransform(D3DTS_VIEW,&view);d->SetTransform(D3DTS_PROJECTION,&projection);
    const V eye{-(view._41*view._11+view._42*view._12+view._43*view._13),
                -(view._41*view._21+view._42*view._22+view._43*view._23),
                -(view._41*view._31+view._42*view._32+view._43*view._33)};
    const V center{w.x,w.y,0};
    d->SetRenderState(D3DRS_ALPHABLENDENABLE,TRUE);d->SetRenderState(D3DRS_BLENDOP,D3DBLENDOP_ADD);
    d->SetRenderState(D3DRS_SEPARATEALPHABLENDENABLE,FALSE);
    d->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_ONE);d->SetRenderState(D3DRS_DESTBLEND,D3DBLEND_ONE);
    const Color haze[]={{78,181,224},{70,210,210},{183,119,94}};
    if(intro==0 || (course && course->galaxy) || flight || solar){
        result=drawCore(d) && result;
    }
    const int bodyCount=intro==0 || course || flight || solar?0:firstSeason?1:3;
    for(int i=0;i<bodyCount;i++){
        const auto at=w.position(i);
        result=atmosphere(d,eye,{at[0],at[1],0},w.radius(i),haze[i]) && result;
    }
    d->SetRenderState(D3DRS_ALPHABLENDENABLE,FALSE);
    d->SetRenderState(D3DRS_ZENABLE,D3DZB_TRUE);d->SetRenderState(D3DRS_ZWRITEENABLE,TRUE);
    d->SetRenderState(D3DRS_LIGHTING,TRUE);d->SetRenderState(D3DRS_COLORVERTEX,TRUE);
    d->SetRenderState(D3DRS_DIFFUSEMATERIALSOURCE,D3DMCS_COLOR1);d->SetRenderState(D3DRS_AMBIENTMATERIALSOURCE,D3DMCS_COLOR1);
    d->SetRenderState(D3DRS_EMISSIVEMATERIALSOURCE,D3DMCS_MATERIAL);d->SetRenderState(D3DRS_SPECULARENABLE,FALSE);
    d->SetRenderState(D3DRS_NORMALIZENORMALS,TRUE);d->SetRenderState(D3DRS_AMBIENT,D3DCOLOR_XRGB(93,99,115));
    D3DMATERIAL9 mat{};mat.Diffuse=mat.Ambient={1,1,1,1};d->SetMaterial(&mat);
    for(DWORD i=2;i<8;i++) d->LightEnable(i,FALSE);
    light(d,0,{-1,0,0},{.96f,.85f,.68f});
    light(d,1,unit({.21f,.54f,-.82f}),{.18f,.24f,.35f});
    if(solar)return (solar->core?drawCoreWorld(d,solar->time):
        solar->chartChoices?drawSolarChartWorld(d,solar->time,solar->chartChoices):
        drawApproachWorld(d,solar->time,solar->descent)) && result;
    if(flight)return drawFlightWorld(d,*appearance,*flight) && result;
    if(course)return drawCourseWorld(d,*firstSeason,*appearance,*course) && result;
    if(intro==0){
        Mesh scene;lifeSeed(scene,w.clock);
        return submit(d,scene) && result;
    }
    if(intro==1 && firstSeason && firstSeason->evolution){
        Mesh scene;
        const auto release=landingCraft(w,.36f);
        const auto soil=seasonPoint(w,season::Region::Delta,-.095f,.082f,.020f);
        const V source{release[0],release[1],release[2]},end{soil[0],soil[1],soil[2]};
        const float t=sat((w.clock-.36f)/1.12f);
        const V seed=source+(end-source)*(t*t);
        ellipsoid(scene,seed,axes(unit(seed)),{.034f,.029f,.039f},{194,248,116},18,12);
        for(int i=0;i<7;++i){
            const float trail=sat(t-.045f*i);
            const V glow=source+(end-source)*(trail*trail);
            const float size=.014f-.0013f*i;
            ellipsoid(scene,glow,axes(unit(glow)),{size,size,size},{191,241,132},8,6);
        }
        result=submit(d,scene) && result;
    }else if(intro==1){
        Mesh scene;
        const V craft{.69f,-1.22f,.80f};

        for(int i=0;i<3;i++){
            const float t=std::fmod(w.clock*.42f+i/3.f,1.f);
            const V center=V{.54f,-.80f,.40f}+(craft-V{.54f,-.80f,.40f})*t;
            const Frame f=axes(unit(craft-V{.54f,-.80f,.40f}));
            std::vector<Joint> wave;
            for(int j=0;j<=48;j++){
                const float a=tau*j/48,rad=.062f+.16f*t;
                wave.push_back({center+f.vector(rad*std::cos(a),rad*std::sin(a),0),.006f});
            }
            tube(scene,wave,{105,243,222},{120,236,249},6);
        }
        result=submit(d,scene) && result;
    }
    const Frame rotation=yaw(w.angle);
    const int palette=appearance?std::clamp(appearance->palette,0,2):0;
    const int style=appearance?std::clamp(appearance->face,0,2):0;
    for(int body=0;body<bodyCount;body++){
        const auto at=w.position(body);
        const Frame spin=yaw(w.angleOf(body,0));
        const float radius=w.radius(body);
        if(!withinView({at[0],at[1],0},radius*1.6f,view,projection)) continue;
        setWorld(d,transform(spin,{at[0],at[1],0},radius));
        result=bodies[body].render(d,body==0?homeMap(d,palette):maps[body]) && result;
        if(body==0) {
            if(!appearance || appearance->legacyFace)result=customFaces[style].render(d) && result;
            if(appearance && !(firstSeason && firstSeason->evolution && intro==1))result=drawParts(d,*appearance) && result;
        }
        if(!firstSeason && body==0 && w.adaptation) result=traits[w.adaptation-1].render(d) && result;
        const float blink=1-sat(std::abs(std::fmod(w.clock+2.7f+body*2.1f,6.3f)-.13f)/.13f);
        const float open=1-std::max(blink,body==0?std::sin(pi*w.blink):0.f);
        const V camera=eye-V{at[0],at[1],0};
        const int eyeStyle=body==0?style:0;
        if(body!=0 || !appearance || appearance->legacyFace){
            if(dot(camera,camera)>65.f*radius*radius) {
                const Buffer& eyesBuffer=eyeStyle?customDistantEyes[eyeStyle-1]:distantEyes[body==2?1:0];
                result=eyesBuffer.render(d) && result;
            } else result=drawEyes(d,body==2,open,w.clock*.75f+body,eyeStyle) && result;
        }
        if(firstSeason){
            if(editing)continue;
            Mesh landscapeOverlay;
            seasonLandscape(landscapeOverlay,*firstSeason,selected,w.clock,showSelection,launchScene);
            result=submit(d,landscapeOverlay)&&result;
            result=seasonRain(d,*firstSeason,w.clock)&&result;
            continue;
        }
        Mesh& village=villageMeshes[body];
        if(w.clock<villageTime[body] || w.clock-villageTime[body]>.24f){
            village.vertices.clear();village.indices.clear();
            settlement(village,w,body);
            if(body==0)frostFront(frostMesh,w);
            villageTime[body]=w.clock;
        }
        result=submit(d,village) && result;
        if(body==0 && w.storm.active && !w.storm.restored && !frostMesh.indices.empty()){
            d->SetRenderState(D3DRS_LIGHTING,FALSE);
            d->SetRenderState(D3DRS_ZWRITEENABLE,FALSE);
            d->SetRenderState(D3DRS_ALPHABLENDENABLE,TRUE);
            d->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_SRCALPHA);
            d->SetRenderState(D3DRS_DESTBLEND,D3DBLEND_INVSRCALPHA);
            d->SetTextureStageState(0,D3DTSS_ALPHAOP,D3DTOP_SELECTARG1);
            d->SetTextureStageState(0,D3DTSS_ALPHAARG1,D3DTA_DIFFUSE);
            result=submit(d,frostMesh) && result;
            d->SetRenderState(D3DRS_ALPHABLENDENABLE,FALSE);
            d->SetRenderState(D3DRS_ZWRITEENABLE,TRUE);
            d->SetRenderState(D3DRS_LIGHTING,TRUE);
        }
        for(int slot=0;slot<4;slot++){
            const float hydration=w.water(body,slot);
            const int kind=body==1 || (slot%2==0 && body==0)?0:1;
            const float scale=(.17f+hydration*.64f)*(1.f-.58f*w.frost(body,slot));
            const V n=direction(slot*pi/2+.42f,.33f),worldNormal=spin.vector(n.x,n.y,n.z);
            const V p=inSector(w,body,n*ground(body,n).radius);
            setWorld(d,transform(axes(worldNormal),p,radius*scale));
            result=shorePlants[kind].render(d) && result;
        }
    }
    if(firstSeason)return result;
    setWorld(d,transform(yaw(0),{0,0,0}));
    result=crossingProps(d,w) && result;
    return weather(d,w,rotation,center) && result;
}
bool draw(IDirect3DDevice9* d,const living::World& w,const D3DMATRIX& view,const D3DMATRIX& projection){
    return drawMode(d,w,view,projection,nullptr,season::Region::Delta,false);
}
bool drawSeason(IDirect3DDevice9* d,const living::World& w,const season::View& firstSeason,season::Region selected,
                const D3DMATRIX& view,const D3DMATRIX& projection,bool showSelection,
                const season::Appearance* appearance,bool editing,int intro,float launchScene){
    return drawMode(d,w,view,projection,&firstSeason,selected,showSelection,appearance,editing,intro,launchScene);
}
bool drawCourse(IDirect3DDevice9* d,const living::World& world,const season::View& firstSeason,
                const season::Appearance& appearance,const season_course::Scene& course,float width,float height){
    return drawMode(d,world,courseView(),courseProjection(width,height),&firstSeason,season::Region::Delta,false,
                    &appearance,false,-1,0.f,&course);
}
bool drawFlight(IDirect3DDevice9* d,const living::World& world,const season::Appearance& appearance,
                const planet_flight::Flight& flight,float width,float height){
    return drawMode(d,world,courseView(),courseProjection(width,height),nullptr,season::Region::Delta,false,
                    &appearance,false,-1,0.f,nullptr,&flight);
}
bool drawSolarApproach(IDirect3DDevice9* d,float width,float height,float time,bool descent){
    static const living::World scene;
    const SolarInterlude shot{time,descent,0};
    return drawMode(d,scene,courseView(),courseProjection(width,height),nullptr,season::Region::Delta,false,
                    nullptr,false,-1,0.f,nullptr,nullptr,&shot);
}
bool drawSolarCore(IDirect3DDevice9* d,float width,float height,float time){
    static const living::World scene;
    const SolarInterlude shot{time,false,0,true};
    return drawMode(d,scene,courseView(),courseProjection(width,height),nullptr,season::Region::Delta,false,
                    nullptr,false,-1,0.f,nullptr,nullptr,&shot);
}
Point solarApproachShip(float width,float height,float time,bool descent){
    const float travel=descent?1.f:smooth(0.f,38.f,time);
    const float shipDepth=courseDistance-.24f;
    const auto projection=courseProjection(width,height);
    const float pixelsPerUnit=projection._11*width*.5f/shipDepth;
    return {width*.5f+mix(-3.16f,-1.60f,travel)*pixelsPerUnit,
            height*.5f-(.56f+.10f*std::sin(time*.32f))*pixelsPerUnit,
            .61f*pixelsPerUnit};
}
bool drawSolarChart(IDirect3DDevice9* d,float width,float height,float time,unsigned choices){
    if(!choices)return false;
    static const living::World scene;
    const SolarInterlude shot{time,false,choices};
    return drawMode(d,scene,courseView(),courseProjection(width,height),nullptr,season::Region::Delta,false,
                    nullptr,false,-1,0.f,nullptr,nullptr,&shot);
}
void release() {
    if(galaxyArms){galaxyArms->Release();galaxyArms=nullptr;}
    night.free();for(auto& body:bodies)body.free();
    for(auto& time:villageTime)time=-10;
    for(auto& b:shorePlants)b.free();
    for(auto& b:traits)b.free();
    for(auto& b:distantEyes)b.free();
    for(auto& b:customFaces)b.free();
    for(auto& b:customDistantEyes)b.free();
    for(auto& map:maps){if(map)map->Release();map=nullptr;}
    for(auto& map:alternateMaps){if(map)map->Release();map=nullptr;}
    for(auto& pixels:alternatePixels)std::vector<DWORD>().swap(pixels);
    boundDevice=nullptr;
}
}
