#include "season_view.h"
#include "universe/map_hud.h"
#include "fauna.h"
#include "planet_flight.h"
#include "space_skin.h"
#include "terrain3d.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <iterator>
#include <string>
#include <vector>

namespace season_view {
namespace {
using season::Action;
using season::Chapter;
using season::Course;
using season::Need;
using season::Organ;
using season::Region;
using season::Star;
using season::View;
using season::Voyage;
using planet_flight::Flight;
using planet_flight::Phase;

constexpr COLORREF frame=RGB(54,100,113), panel=RGB(15,30,42), shade=RGB(24,47,59);
constexpr COLORREF ink=RGB(243,251,248), pale=RGB(188,225,230), gold=RGB(252,223,145);
constexpr COLORREF accent=RGB(68,167,148), coral=RGB(247,165,112);
constexpr COLORREF regionColor[]={RGB(107,191,231),RGB(103,204,153),RGB(205,244,240),RGB(240,180,105)};
constexpr Region sites[]={Region::Delta,Region::Terrace,Region::Ridge,Region::Basin};
constexpr const wchar_t* regionShort[]={L"Дельта",L"Терраса",L"Ледник",L"Чаша"};

struct Canvas {
    HDC dc=CreateCompatibleDC(nullptr);
    HBITMAP bitmap=nullptr;
    HGDIOBJ original=nullptr;
    unsigned* data=nullptr;
    HFONT fonts[5]{},mapFonts[3]{};
    Canvas(){
        if(!dc)return;
        BITMAPINFO info{};
        info.bmiHeader.biSize=sizeof(info.bmiHeader);
        info.bmiHeader.biWidth=canvasWidth;
        info.bmiHeader.biHeight=-canvasHeight;
        info.bmiHeader.biPlanes=1;
        info.bmiHeader.biBitCount=32;
        info.bmiHeader.biCompression=BI_RGB;
        bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,reinterpret_cast<void**>(&data),nullptr,0);
        if(!bitmap)return;
        original=SelectObject(dc,bitmap);
        SetBkMode(dc,TRANSPARENT);
        constexpr int sizes[]={14,16,19,25,37};
        for(int i=0;i<5;i++)
            fonts[i]=CreateFontW(-sizes[i],0,0,0,i>1?670:500,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,
                                 ANTIALIASED_QUALITY,0,L"Segoe UI");
        constexpr int mapSizes[]={15,16,20};
        for(int i=0;i<3;++i)
            mapFonts[i]=CreateFontW(-mapSizes[i],0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,0,0,
                                    ANTIALIASED_QUALITY,0,L"Arial");
    }
    ~Canvas(){
        for(auto font:mapFonts)if(font)DeleteObject(font);
        if(original)SelectObject(dc,original);
        if(bitmap)DeleteObject(bitmap);
        for(auto font:fonts)if(font)DeleteObject(font);
        if(dc)DeleteDC(dc);
    }
    void clear(){std::memset(data,0,canvasWidth*canvasHeight*sizeof(unsigned));}
    void rounded(Rect r,COLORREF bg,COLORREF edge,int radius){
        HBRUSH brush=CreateSolidBrush(bg);
        HPEN pen=CreatePen(PS_SOLID,1,edge);
        auto b=SelectObject(dc,brush),p=SelectObject(dc,pen);
        RoundRect(dc,r.x,r.y,r.x+r.w,r.y+r.h,radius,radius);
        SelectObject(dc,p);SelectObject(dc,b);DeleteObject(pen);DeleteObject(brush);
    }
    void line(int x,int y,int endX,int endY,COLORREF color){
        HPEN pen=CreatePen(PS_SOLID,1,color);
        auto old=SelectObject(dc,pen);
        MoveToEx(dc,x,y,nullptr);LineTo(dc,endX,endY);
        SelectObject(dc,old);DeleteObject(pen);
    }
    void path(std::initializer_list<POINT> points,int weight,COLORREF color){
        const HPEN pen=CreatePen(PS_SOLID,weight,color);
        const auto old=SelectObject(dc,pen);
        Polyline(dc,points.begin(),int(points.size()));
        SelectObject(dc,old);
        DeleteObject(pen);
    }
    void shape(std::initializer_list<POINT> vertices,COLORREF fill,COLORREF edge){
        const HBRUSH brush=CreateSolidBrush(fill);
        const HPEN pen=CreatePen(PS_SOLID,1,edge);
        const auto b=SelectObject(dc,brush),p=SelectObject(dc,pen);
        Polygon(dc,vertices.begin(),int(vertices.size()));
        SelectObject(dc,p);SelectObject(dc,b);
        DeleteObject(pen);DeleteObject(brush);
    }
    void label(Rect r,const wchar_t* value,int size,COLORREF color,bool wrap=false,bool centered=false){
        auto old=SelectObject(dc,fonts[size]);
        const UINT flags=DT_NOPREFIX|(centered?DT_CENTER:0)|(wrap?DT_WORDBREAK:(DT_SINGLELINE|DT_END_ELLIPSIS));
        RECT shadow{r.x+1,r.y+2,r.x+r.w+1,r.y+r.h+2};
        SetTextColor(dc,RGB(8,18,29));
        DrawTextW(dc,value,-1,&shadow,flags);
        SetTextColor(dc,color);
        RECT bounds{r.x,r.y,r.x+r.w,r.y+r.h};
        DrawTextW(dc,value,-1,&bounds,flags);
        SelectObject(dc,old);
    }
    void journalEntry(Rect r,const std::wstring& text,COLORREF color){
        // Even a legal planet name can be wider than the entire second line.
        // Keep ordinary word wrapping when it fits. Split only the displayed copy.
        auto old=SelectObject(dc,fonts[1]);
        RECT bounds{0,0,r.w,r.h};
        const auto value=text.c_str();
        const int height=DrawTextW(dc,value,-1,&bounds,DT_CALCRECT|DT_NOPREFIX|DT_WORDBREAK);
        if((bounds.right<=r.w && height<=r.h) || text.find_first_of(L"\r\n")!=std::wstring::npos){
            SelectObject(dc,old);
            label(r,value,1,color,true);
            return;
        }
        // Measure both lines with the same font fallback as the renderer.
        auto fits=[&](const std::wstring& s){
            RECT box{};
            return DrawTextW(dc,s.c_str(),-1,&box,DT_CALCRECT|DT_SINGLELINE|DT_NOPREFIX)>0 && box.right<=r.w;
        };
        size_t fit=0,limit=text.size();
        while(limit-fit>1){
            const size_t mid=fit+(limit-fit)/2;
            if(fits(text.substr(0,mid)))fit=mid;
            else limit=mid;
        }
        if(fit && text[fit-1]>=0xd800 && text[fit-1]<=0xdbff)--fit;
        if(!fit){
            SelectObject(dc,old);
            label(r,value,1,color,true);
            return;
        }
        // If even two lines are too short, keep the end of the name visible.
        auto tail=text.substr(fit);
        if(!fits(tail)){
            auto suffix=[&](size_t pos){
                if(pos<text.size() && text[pos]>=0xdc00 && text[pos]<=0xdfff)++pos;
                return L"…"+text.substr(pos);
            };
            size_t lo=fit,hi=text.size();
            while(hi-lo>1){
                const size_t mid=lo+(hi-lo)/2;
                if(fits(suffix(mid)))hi=mid;
                else lo=mid;
            }
            tail=suffix(hi);
        }
        SelectObject(dc,old);
        const int line=r.h/2;
        label({r.x,r.y,r.w,line},text.substr(0,fit).c_str(),1,color);
        label({r.x,r.y+line,r.w,r.h-line},tail.c_str(),1,color);
    }
};
Canvas* canvas=nullptr;
IDirect3DTexture9* texture=nullptr;
IDirect3DTexture9* nativeSkin=nullptr;
MapSheet mapSheet;

IDirect3DTexture9* stevePortrait=nullptr;
IDirect3DTexture9* captainPortrait=nullptr;
bool prologueArtAttempted=false;
IDirect3DDevice9* boundDevice=nullptr;
ULONGLONG lastUpload=0;
bool lastEditor=false;
bool lastFlight=false;
bool lastSolar=false;
bool lastPointerDown=false;
bool lastMapOpen=false;
float lastMapRotation=0.f;
struct SkinPiece {Rect position;Rect atlas;};
std::vector<SkinPiece> chrome;
Rect radioPortrait{};
struct CreationPortrait {
    UniverseView::InventoryArtwork key;
    IDirect3DTexture9* image=nullptr;
};
std::array<CreationPortrait,planetInventoryPageSize> inventoryPortraits;
constexpr int inventoryLeft=267,inventoryContentWidth=666,inventoryFirstRow=193,inventoryRowHeight=53;
constexpr Rect inventoryArtwork(size_t row){return {inventoryLeft,inventoryFirstRow+inventoryRowHeight*int(row)+1,46,46};}
constexpr bool inventorySpeciesRows(InventoryTab tab){
    return tab==InventoryTab::Species || tab==InventoryTab::Introduce || tab==InventoryTab::Library;
}

constexpr Rect briefing={20,18,470,127}, mapCard={997,19,183,162};
constexpr Rect introCard={205,493,790,161}, nextRect={820,605,150,35}, skipRect={683,605,124,35};
constexpr Rect statusCard={893,507,288,148};
constexpr Rect landingHints={21,545,263,57};
constexpr Rect overviewButton={14,601,82,68}, residentButton={101,601,87,68};
constexpr Rect faceButton={1020,187,155,33}, courseButton={997,189,177,36};
constexpr Rect voyageCard={20,18,470,171}, voyageAction={87,142,350,34};
constexpr Rect rescueCard={20,18,470,209},continueAction={87,181,350,34};
constexpr Rect mapBack={26,584,134,76}, mapPrimary={998,584,176,76};
constexpr Rect mapChoices[]={{893,132,271,53},{893,190,271,53}};
constexpr Rect flightGoal{18,18,434,93}, flightDock{18,606,548,62};
constexpr Rect flyPulse{201,586,88,75}, flyRoots{30,618,237,39}, flyMembrane{277,618,275,39};
constexpr Rect flyRescue{30,618,241,39}, flyContinue{282,618,270,39}, flyEdit{1001,618,181,39};
constexpr Rect flyCold{890,18,142,39}, flyWarm{1040,18,142,39};
constexpr Rect edgeRail={11,645,1178,28};
constexpr Rect solarStarRoutes[]={{268,516,326,90},{606,516,326,90}};
constexpr Rect solarRefinement{372,490,456,106};
constexpr Rect solarOrgans[]={{120,462,455,108},{625,462,455,108}};
constexpr Rect solarGrow{438,578,324,38};
constexpr Rect siteButton(int i){return {1004,48+i*31,169,28};}
constexpr Rect plaque={1,1,274,81}, blueStrip={708,113,76,39}, grayStrip={733,288,53,27};
constexpr Rect blueDisc={918,357,38,39}, goldDisc={796,373,36,38};
constexpr Rect darkDisc={955,356,39,40};

struct Pointer {
    ScreenPoint local;
    bool down;
    bool over(Rect r)const {return r.contains(local);}
};

void native(Canvas& c,Rect dst,Rect piece,COLORREF fallback=panel,int radius=22){
    if(nativeSkin)chrome.push_back({dst,piece});
    else c.rounded(dst,fallback,frame,radius);
}
void metal(Canvas& c,Rect r){
    if(!nativeSkin){
        c.rounded(r,RGB(26,48,67),RGB(98,145,174),13);
        return;
    }
    constexpr int cap=9;
    constexpr Rect slices[]={{733,289,8,25},{745,289,22,25},{776,289,8,25}};
    chrome.push_back({{r.x,r.y,cap,r.h},slices[0]});
    chrome.push_back({{r.x+cap,r.y,r.w-2*cap,r.h},slices[1]});
    chrome.push_back({{r.x+r.w-cap,r.y,cap,r.h},slices[2]});
}

struct Button {
    Action action;
    const wchar_t* caption;
    const wchar_t* tip;
    const wchar_t* key;
    Rect bounds;
    bool enabled;
};
struct Binding {
    Action action;
    const wchar_t* caption;
    const wchar_t* tip;
    const wchar_t* key;
};
constexpr Binding binding[]={
    {Action::Thaw,L"Растопить лёд",L"Вода к лагерю",L"E"},
    {Action::DeltaPriority,L"В Дельту",L"Низкому берегу",L"D"},
    {Action::SplitFlow,L"В оба русла",L"Разделить воду",L"B"},
    {Action::TerracePriority,L"На Террасу",L"Высокому берегу",L"T"},
    {Action::RootsTrail,L"Корни на тропе",L"Сухой путь",L"K"},
    {Action::RootsSpillway,L"Корни у стока",L"Отвод в Чашу",L"O"},
    {Action::Membrane,L"Мембрана",L"Запас воды",L"M"},
    {Action::Store,L"Накопить",L"Удержать воду",L"S"},
    {Action::Release,L"Выпустить",L"Отдать воду из запаса",L"W"},
    {Action::ReturnToDelta,L"Вернуть жителей",L"Обжить Дельту",L"V"},
    {Action::SettleRefuge,L"Новое село",L"Жить на высоте",L"U"},
    {Action::Advance,L"Пустить воду",L"Подать воду в русло",L"↵"},
    {Action::Resolve,L"К результату",L"Ускорить течение",L"↵"},
    {Action::MoveToRefuge,L"Увести на высоту",L"По сухой тропе",L"J"},
    {Action::ChooseFord,L"Через брод",L"У воды",L"G"},
    {Action::ChooseRidge,L"По склону",L"На высоте",L"Y"},
    {Action::FoundColony,L"Освоить Чашу",L"Заселить третий берег",L"N"},
    {Action::PlantOrchard,L"Посадить сад",L"2 пайка · на Террасе",L"P"},
    {Action::BuildHome,L"Поставить дом",L"3 пайка · в Чаше",L"L"}
};
std::vector<Button> buttons(const season::Game& game,Region selected,int introStep){
    std::vector<Button> result;
    if(introStep>=0 ||
       (game.chapter()==Chapter::Landing && selected!=Region::Ridge))return result;
    const auto view=game.view();
    const bool closing=view.moving && view.chapter==Chapter::Convoy && game.afterCurrent().chapter==Chapter::Epilogue;
    for(const auto& item:binding){
        const bool enabled=game.can(item.action);
        const bool project=view.chapter==Chapter::Settlement &&
            (item.action==Action::PlantOrchard || item.action==Action::BuildHome);
        const bool showBlockedAdvance=item.action==Action::Advance && !view.moving && !view.needMet &&
            view.need!=Need::None && (view.chapter!=Chapter::Drought || view.organ!=Organ::None);
        if(!enabled && !showBlockedAdvance && !project)continue;
        if(closing && item.action!=Action::Resolve)continue;
        const auto caption=item.action==Action::Advance && view.chapter==Chapter::Settlement?L"Смена сезона":item.action==Action::Advance && game.chapter()==Chapter::Flood?L"Встретить паводок":
            item.action==Action::Advance && game.chapter()==Chapter::Convoy?L"Вести караван":item.caption;
        const auto tip=project?item.tip:!enabled?L"Сверь прогноз":item.action==Action::Advance && game.chapter()==Chapter::Convoy?L"Дальше по пути":item.tip;
        result.push_back({item.action,caption,tip,item.key,{},enabled});
    }
    const int count=int(result.size());
    if(count==0)return result;
    const int pitch=std::min(101,(statusCard.x-205)/count);
    const int width=pitch*count;
    const int start=std::min((canvasWidth-width)/2,statusCard.x-10-width);
    for(int i=0;i<count;i++)result[i].bounds={start+i*pitch,563,pitch,104};
    return result;
}

struct Goal { const wchar_t* chapter;const wchar_t* title;const wchar_t* hint; };
std::wstring amount(float number){return std::to_wstring(int(std::round(number)));}

std::wstring requirement(const View& v){
    switch(v.need){
    case Need::DeltaSupply:
        return v.needAmount>=3.f?L"Дельте нужно ровно 3":L"Дельте нужно 2–3";
    case Need::TerraceSupply: return L"Террасе нужно "+amount(v.needAmount);
    case Need::SharedSupply: return L"Дельте 2–3 · Террасе "+amount(v.needAmount);
    case Need::DryPassage: return L"Сухая тропа · Дельте 2–3, Террасе 2";
    case Need::PreparationShelter: return L"Дельте ровно 3 · Террасе хотя бы 1";
    case Need::FirstRefuge:
        return v.refugeResidents>0?L"Экипаж укрылся":L"Безопасно · Дельте не больше 3";
    case Need::RecoveryLink:
        return v.refugeResidents>0 && v.recoveryPlan==0?L"Выбери дом для экипажа":L"Дельте 2–3 · Террасе хотя бы 1";
    case Need::ConvoyFord: return v.needAmount<2.f?L"Для брода · Дельте 1, Террасе 1+":L"Для брода · Дельте 1–2, Террасе 1+";
    case Need::ConvoyHighCache: return L"Привал · Дельте 1–3, Террасе "+amount(v.needAmount)+L"+";
    case Need::ConvoyDeliver: return L"Для разгрузки · Дельте 3, Террасе 1+";
    case Need::ConvoyRidgePassage: return L"Для подъёма · Дельте 2–3, Террасе 2+";
    case Need::ConvoyReturn: return L"Домой · Дельте 2–3, Террасе 1+";
    case Need::None: return v.chapter==Chapter::Convoy?L"Сначала выбери дорогу":L"Первый сезон завершён";
    }
    return {};
}

Goal currentGoal(const View& v,Region selected){
    switch(v.chapter){
    case Chapter::Landing:
        if(v.moving)return {L"Радио экипажа",L"Вода бежит к кораблю",L"Проследи, как разведчица спускается к ручью."};
        if(selected!=Region::Ridge)return {L"Радио экипажа",L"У лагеря пересохла река",L"Нажми на белую метку «Ледник» у истока реки."};
        return {L"Радио экипажа",L"У лагеря пересохла река",L"Растопи лёд. Вода потечёт по руслу к кораблю."};
    case Chapter::Split:
        if(v.routing==0)return {L"Разведчица · Терраса",L"Пусти воду на оба берега",L"«У корабля уже по щиколотку, а я всё ещё стою в пыли. До меня ручей дотянешь?»"};
        if(v.routing==2)return {L"Механик · Дельта",L"Оставь воду и у корабля",L"«Вижу ручей на том берегу. А у нас он кончился. Открой понемногу в обе стороны»."};
        return {L"Разведчица · Терраса",L"Открой оба русла",L"Нажми «Пустить воду», чтобы напоить оба берега."};
    case Chapter::Drought:
        if(v.organ==Organ::None)
            return {L"Засуха",L"Вырасти первый орган",L"Мембрана хранит воду. Корни открывают дорогу на высоту."};
        if(v.organ==Organ::Membrane)
            return {L"Засуха",L"Испытай мембрану",L"Выбери «Накопить» или «Выпустить», затем пусти воду."};
        return {L"Засуха",L"Напои поселения",L"Выбери русло по прогнозу и пусти воду к нужному берегу."};
    case Chapter::Preparation:
        return {L"Оттепель",L"Подготовься к паводку",L"Отведи воду от лагеря или подготовь путь на высоту."};
    case Chapter::Flood:
        if(v.refugeResidents>0)return {L"Радио экипажа",L"Перекличка на холме",
            v.flooded?L"«Мы на холме. Сюда вода пока не добралась».":L"«Мы перебрались на холм. Здесь сухо. Переждём?»"};
        if(v.storage>=2 && !v.flooded)return {L"Радио экипажа",L"Вода осталась в запасе",
            L"«У входа сухо. Можно оставить вещи в лагере?»"};
        return {L"Большая вода",L"Проследи за жителями",L"Если Дельту затопит, жителям понадобится убежище."};
    case Chapter::Recovery:
        if(v.refugeResidents>0 && v.recoveryPlan==0)
            return {L"После воды",L"Выбери дом для экипажа",v.canRetreat?
                L"Верни экипаж в Дельту или оставь на высоте.":L"Открой дорогу экипажу обратно в Дельту."};
        return {L"После воды",L"Соедини поселения",L"Обеспечь оба берега водой и закончи дорогу."};
    case Chapter::Convoy:
        if(v.evolution && !v.convoyRoute)return {L"Ремонт корабля",L"Отправь караван за деталями",v.organ==Organ::Membrane?
            L"Мембрана снабжает стоянку у брода.":L"Корень-мост открыл сухую дорогу по склону."};
        if(v.evolution)return {L"Ремонт корабля",L"Проведи караван с деталями",L"Настрой русла по прогнозу и нажми «Вести караван»."};
        if(!v.convoyRoute)return {L"Первый караван",L"Выбери дорогу",L"Через реку ведёт брод. По склону можно обойти воду."};
        return {L"Первый караван",L"Проведи караван",L"Сверяй потребности на каждом участке."};
    case Chapter::Settlement:
        if(v.colonists>=12)return {L"Самостоятельная колония",L"Чаша заселена",L"Двенадцать поселенцев зависят от твоего урожая."};
        return {L"Освоение Чаши",L"Посели 12 жителей у Чаши",L"Полей сады Террасы и построй дома у третьего берега."};
    case Chapter::Epilogue:
        return {L"Первый сезон прожит",v.relocated?L"Новый дом на высоте":L"Два живых берега",
            L"Караван открыл путь к Чаше. Заложи новое поселение."};
    }
    return {};
}

bool pin(const living::World& world,const Orbit& orbit,Region region,ScreenPoint& out){
    const auto p=regionPoint(world,region);
    const auto origin=world.position(0);
    const float visibility=(orbit.eye[0]-p[0])*(p[0]-origin[0])+
        (orbit.eye[1]-p[1])*(p[1]-origin[1])+(orbit.eye[2]-p[2])*p[2];
    if(visibility<=.020f)return false;
    out=orbit.project(p[0],p[1],p[2]);
    return out.x>0 && out.x<orbit.width && out.y>0 && out.y<orbit.height;
}
Rect pinRect(ScreenPoint p,Region region){
    const int width=region==Region::Ridge?127:83;
    return {int(p.x)-width/2,int(p.y)-38,width,24};
}
bool pinClear(ScreenPoint p,Voyage voyage){
    const auto card=voyage==Voyage::Rescued?rescueCard:voyage!=Voyage::None && voyage!=Voyage::FreePlay?voyageCard:briefing;
    if(p.x>=card.x-18 && p.x<=card.x+card.w+18 && p.y-38<card.y+card.h && p.y>=card.y)return false;
    return p.x>=25 && p.x<=canvasWidth-26 && p.y>=116 && p.y<556 &&
        !(p.x>=mapCard.x-8 && p.y<=mapCard.y+mapCard.h+8) &&
        !(p.x>=statusCard.x-8 && p.y>=statusCard.y && p.y<statusCard.y+statusCard.h+20);
}

constexpr Rect waves{320,1001,34,23}, seed{628,771,35,32}, glow{974,550,30,32};
constexpr Rect marker{406,731,25,29}, orbitIcon{451,997,28,27}, personIcon{287,9,20,29};
constexpr Rect house{524,698,19,23}, arrow{571,1000,22,24}, ascent{785,126,40,54};
constexpr Rect markerRoad{323,926,30,31}, trailSteps{542,775,32,26};

void button(Canvas& c,Rect r,const wchar_t* text,bool primary,Pointer pointer,bool enabled=true,Rect glyph={}){
    const bool hover=enabled && pointer.over(r);
    const int offset=hover && pointer.down?2:0;
    const Rect cap={r.x,r.y+offset,r.w,r.h-offset};
    native(c,cap,enabled && (primary || hover)?blueStrip:grayStrip);
    const int glyphSpace=glyph.w?24:0;
    if(glyph.w)native(c,{r.x+11,r.y+(r.h-16)/2+offset,16,16},glyph);
    c.label({r.x+8+glyphSpace,r.y+(r.h-20)/2+offset,r.w-16-glyphSpace,20},
            text,1,enabled?ink:pale,false,true);
}

void workshopPanel(Canvas& c,Rect r);

void transmission(Canvas& c,Rect r,const wchar_t* channel,const wchar_t* title,const wchar_t* body,
                  Rect glyph,bool highlighted=false,bool portrait=false,bool alert=false){
    workshopPanel(c,r);
    native(c,{r.x+11,r.y+12,49,49},highlighted?goldDisc:blueDisc,highlighted?accent:shade,49);
    if(portrait && stevePortrait)radioPortrait={r.x+5,r.y+6,61,61};
    else if(nativeSkin)native(c,{r.x+23,r.y+23,25,25},glyph);
    const int textX=r.x+67;
    const int lineWidth=r.w-84;
    native(c,{textX,r.y+10,lineWidth,22},grayStrip);
    c.label({textX+9,r.y+12,lineWidth-18,19},channel,0,pale);
    c.label({textX,r.y+34,lineWidth,32},title,3,highlighted?gold:ink);
    c.label({textX,r.y+69,lineWidth,r.h-72},body,1,alert?coral:ink,true);
}

Rect actionIcon(Action action){
    switch(action){
    case Action::FoundColony:case Action::BuildHome:return house;
    case Action::PlantOrchard:return seed;
    case Action::Thaw:return glow;
    case Action::DeltaPriority:case Action::SplitFlow:case Action::TerracePriority:return waves;
    case Action::RootsTrail:case Action::RootsSpillway:return seed;
    case Action::Membrane:case Action::Store:case Action::Release:return trailSteps;
    case Action::ReturnToDelta:case Action::SettleRefuge:return house;
    case Action::MoveToRefuge:case Action::ChooseRidge:return ascent;
    case Action::ChooseFord:return markerRoad;
    case Action::Advance:case Action::Resolve:return arrow;
    }
    return marker;
}

bool illustrate(Canvas& c,Action action,int x,int y){
    constexpr COLORREF deep=RGB(12,44,89), water=RGB(63,185,224), foam=RGB(200,250,255), amber=RGB(240,181,80);
    const auto stream=[&](std::initializer_list<POINT> route){
        c.path(route,10,deep);
        c.path(route,7,water);
        c.path(route,2,foam);
    };
    const auto plume=[&](int side,int altitude){
        const int endpoint=x+side*18;
        stream({{x,y+16},{x,y+5},{x+side*8,y+altitude+5},{endpoint,y+altitude}});
        c.shape({{endpoint+side*2,y+altitude-1},{endpoint-side*8,y+altitude-5},{endpoint-side*4,y+altitude+7}},foam,deep);
    };
    if(action==Action::DeltaPriority || action==Action::SplitFlow || action==Action::TerracePriority){
        if(action!=Action::TerracePriority)plume(-1,-6);
        if(action!=Action::DeltaPriority)plume(1,-13);
        c.rounded({x-5,y+12,10,9},foam,deep,8);
        return true;
    }
    if(action==Action::Membrane || action==Action::Store || action==Action::Release){
        c.rounded({x-13,y-12,26,31},RGB(35,91,141),deep,18);
        c.rounded({x-10,y+2,20,13},water,deep,10);
        c.path({{x-8,y+5},{x-2,y+2},{x+7,y+5}},2,foam);
        if(action==Action::Store){
            c.path({{x,y-20},{x,y-6}},5,amber);
            c.shape({{x-6,y-9},{x+6,y-9},{x,y-2}},amber,deep);
        }else if(action==Action::Release){
            c.path({{x+4,y+10},{x+11,y+2},{x+18,y-5}},5,amber);
            c.shape({{x+19,y+1},{x+20,y-9},{x+10,y-8}},amber,deep);
        }else{
            c.rounded({x-5,y-18,10,12},foam,deep,9);
            c.path({{x-7,y-4},{x-2,y-7},{x+5,y-5}},2,foam);
        }
        return true;
    }
    if(action==Action::ChooseFord || action==Action::ChooseRidge){
        const COLORREF moss=RGB(125,168,106);
        if(action==Action::ChooseFord){
            c.shape({{x-17,y+11},{x-8,y-15},{x+4,y-10},{x+16,y-16},{x+17,y+13}},water,deep);
            c.path({{x-18,y+7},{x-5,y+0},{x+10,y+3},{x+18,y-3}},5,amber);
            for(int i=-1;i<=1;i++)c.rounded({x+i*9-2,y+i*2,4,4},foam,deep,3);
        }else{
            c.shape({{x-19,y+13},{x,y-18},{x+18,y+13}},moss,deep);
            c.shape({{x-7,y-7},{x,y-17},{x+7,y-7},{x+1,y-2}},foam,deep);
            c.path({{x-13,y+11},{x+3,y+4},{x-3,y-1},{x+2,y-9}},4,amber);
        }
        return true;
    }
    return false;
}

void icon(Canvas& c,Rect r,Rect glyph,const wchar_t* text,const wchar_t* note,const wchar_t* key,bool primary,
          bool enabled=true,Pointer pointer={{-1.f,-1.f},false},const Action* art=nullptr){
    const int x=r.x+r.w/2;
    const bool hover=pointer.over(r);
    const bool pressed=enabled && hover && pointer.down;
    const int size=art?62:50;
    const int disc=pressed?size-5:size;
    const int cy=r.y+size/2+(pressed?3:0);
    if(hover)native(c,{x-size/2-3,r.y-3,size+6,size+6},blueDisc,RGB(63,165,201),size+6);
    native(c,{x-disc/2,cy-disc/2,disc,disc},!enabled?darkDisc:primary?goldDisc:blueDisc,
           primary?RGB(107,87,47):shade,disc);
    const bool original=enabled && art && illustrate(c,*art,x,cy);
    if(nativeSkin && !original && glyph.w>0 && glyph.h>0){
        const int iconSize=art?(enabled?35:27):27;
        const int width=glyph.w>=glyph.h?iconSize:int(float(iconSize)*glyph.w/glyph.h);
        const int height=glyph.h>=glyph.w?iconSize:int(float(iconSize)*glyph.h/glyph.w);
        chrome.push_back({{x-width/2,cy-height/2,width,height},glyph});
    }
    if(key){
        native(c,{x+size/2-11,cy+size/2-18,19,20},darkDisc,panel,19);
        c.label({x+size/2-11,cy+size/2-18,19,20},key,0,primary?gold:ink,false,true);
    }
    const int padding=art && r.w<88?2:-3;
    c.label({r.x+padding,r.y+size+2,r.w-2*padding,20},text,0,!enabled?pale:primary?gold:ink,false,true);
    if(note)c.label({r.x+padding,r.y+size+21,r.w-2*padding,18},note,0,pale,false,true);
}

void toolShell(Canvas& c,const std::vector<Button>& actions){
    if(actions.empty())return;
    const int x=actions.front().bounds.x-13;
    const auto& last=actions.back().bounds;
    const int width=last.x+last.w+7-x;
    metal(c,{x,604,width,66});
    native(c,{x+8,611,9,29},blueStrip);
    native(c,{x+width-17,611,9,29},blueStrip);
}

void toolTip(Canvas& c,const Button& b){
    const int center=b.bounds.x+b.bounds.w/2;
    const int x=std::clamp(center-119,188,statusCard.x-248);
    native(c,{x,490,238,49},plaque);
    c.label({x+10,495,218,20},b.caption,1,ink,false,true);
    c.label({x+10,516,218,20},b.tip,0,b.enabled?pale:gold,false,true);
}

struct Intro {const wchar_t* speaker;const wchar_t* title;const wchar_t* dialogue;};
constexpr Intro intro[]={
    {L"СТИВ · ЦЕНТР ГАЛАКТИКИ",L"Встреча со Стивом",L"«Привет, капитан! Я Стив. Подержи семечко. Слышишь? За весь полёт оно ни разу не стукнуло. А возле этой планеты — уже трижды»."},
    {L"СТИВ · ОРБИТАЛЬНАЯ СВЯЗЬ",L"Три удара в ответ",L"«Капитан, внизу тоже стучат. Садись у реки. Погоди, а семечко куда делось? Только что было у тебя в кабине…»"},
    {L"СТИВ · ПО РАДИО",L"Открой глаза",L"«Капитан? В кабине пусто. Если слышишь меня, посмотри на корабль. Ох. Кажется, тебе для этого сначала понадобятся глаза»."}
};
constexpr Intro evolutionIntro[]={
    {L"СТИВ · ЦЕНТР ГАЛАКТИКИ",L"Семечко",L"«Капитан, возьми его. Оно впервые ответило на сигнал с планеты. Попробуй сесть у сухого русла»."},
    {L"АВАРИЙНАЯ ПОСАДКА",L"Семечко падает",L"Корабль задевает берег. Семечко вылетает из люка и прорастает. Капитан обмякает в кресле. Его последний удар сердца отзывается под землёй."},
    {L"РАЗВЕДЧИЦА · ЛАГЕРЬ У КОРАБЛЯ",L"Глаза планеты открываются",L"«Мы перенесли твоё тело в лагерь. Капитан, если это ты, дай знак. Видишь лёд у истока? Наша река пересохла»."}
};
constexpr Intro flightIntro[]={
    {L"СТИВ · ЦЕНТР ГАЛАКТИКИ",L"Семечко",L"«Капитан, семечко впервые ответило на сигнал с планеты. Попробуй зайти на орбиту»."},
    {L"АВАРИЯ НА ОРБИТЕ",L"Корабль теряет управление",L"Семечко падает на планету. Последний удар сердца капитана отзывается под землёй."},
    {L"СТИВ · ПО РАДИО",L"Планета просыпается",L"«Капитан, ты теперь целая планета! Догони корабль и притяни его импульсом»."}
};
void drawIntro(Canvas& c,int step,bool evolution,Pointer pointer,bool directFlight){
    const auto& current=(directFlight?flightIntro:evolution?evolutionIntro:intro)[std::clamp(step,0,2)];
    transmission(c,introCard,current.speaker,current.title,current.dialogue,
                 step==1?seed:personIcon,step==0);
    for(int i=0;i<3;++i){
        const Rect led={introCard.x+introCard.w-79+i*18,introCard.y+15,12,12};
        native(c,led,i==step?goldDisc:i<step?blueDisc:darkDisc,i<=step?accent:shade,12);
    }
    if(step==0){
        radioPortrait={280,186,172,172};
        const Rect contact={294,355,144,26};
        native(c,contact,blueStrip);
        c.label({contact.x,contact.y+4,contact.w,18},L"Стив · на связи",0,ink,false,true);
    }else if(!evolution){
        radioPortrait={introCard.x+5,introCard.y+6,61,61};
    }
    button(c,skipRect,L"Пропустить",false,pointer);
    button(c,nextRect,step==2?(directFlight?L"Лететь":evolution?L"Пробудиться":L"К редактору"):L"Дальше   ↵",true,pointer);
}

const wchar_t* prepareCaption(const View& v){
    if(v.voyage==Voyage::Recovery)return L"Помочь экипажу отогреться";
    return v.organ==Organ::Membrane?L"Набрать воду в мембрану":L"Укрыть экипаж на Террасе";
}

Hit voyageActionFor(const season::Game& game){
    for(const auto action:{Action::RescueCaptain,Action::ContinuePlanet,Action::PrepareVoyage})
        if(game.can(action))return {Kind::Action,action};
    return {};
}

bool hasCourse(const View& v){return v.voyage!=Voyage::None && v.voyage!=Voyage::Rescued;}

void drawVoyageSurface(Canvas& c,const season::Game& game,const CourseMap& map,Pointer pointer){
    const auto v=game.view();
    if(hasCourse(v))button(c,courseButton,L"Карта   ·   Tab",v.voyage==Voyage::Ready || v.voyage==Voyage::FreePlay,pointer,
                           true,orbitIcon);
    if(v.voyage==Voyage::FreePlay)return;
    const wchar_t* title=L"Корабль отремонтирован";
    const wchar_t* detail=L"Выбери путь к Стиву на карте. Для короткого пути через тень подготовь экипаж.";
    if(v.voyage==Voyage::Ready && !game.can(Action::PrepareVoyage))
        detail=v.crewSheltered?L"Экипаж укрыт на Террасе. Можно лететь через тень.":L"Мембрана готова к короткому перелёту через тень.";
    if(v.voyage==Voyage::Flight){
        title=L"Планета покидает орбиту";
        detail=L"Планета летит к Стиву. Открой карту, чтобы увидеть, сколько пути осталось.";
    }
    if(v.voyage==Voyage::Recovery){
        title=L"Экипаж пережидает холод";
        detail=v.moving?L"Тёплая вода идёт по руслу. Экипаж заканчивает подготовку переноса."
            :L"Лагерь в укрытии. Пусти тёплую воду для переноса сознания.";
    }
    if(v.voyage==Voyage::Arrived){
        title=L"Стив на связи";
        detail=v.course==Course::Sunlit?L"Экипаж дождался встречи на освещённом пути. Корабль готов к переносу.":
            v.deltaResidents==0 && v.refugeResidents>0?L"Экипаж отогрелся в укрытии. Корабль готов к переносу.":
            v.crewSheltered?L"Экипаж пережил холод на Террасе. Корабль готов к переносу.":L"Экипаж пережил холод с запасом воды. Корабль готов к переносу.";
    }
    if(v.voyage==Voyage::Rescued){
        title=L"Стадия пройдена";
        detail=L"Капитан вернулся в кабину. Планета жива и готова продолжить путешествие.";
    }
    const bool contact=v.voyage==Voyage::Arrived || v.voyage==Voyage::Rescued;
    transmission(c,v.voyage==Voyage::Rescued?rescueCard:voyageCard,contact?L"Стив":L"Экипаж",title,
        map.saveFailed?L"Не удалось записать спасение. Повтори подтверждение.":detail,
        v.voyage==Voyage::Flight?orbitIcon:personIcon,v.voyage==Voyage::Rescued,contact,map.saveFailed);
    const auto action=voyageActionFor(game);
    if(action.kind==Kind::Action)
        button(c,action.action==Action::ContinuePlanet?continueAction:voyageAction,action.action==Action::RescueCaptain?L"Спасти капитана":
            action.action==Action::ContinuePlanet?L"Продолжить за планету":prepareCaption(v),true,pointer,true,arrow);
    else if(v.voyage==Voyage::Recovery && v.moving){
        c.label({voyageAction.x,voyageAction.y,voyageAction.w,21},L"Экипаж готовится",1,ink);
        native(c,{voyageAction.x,voyageAction.y+23,voyageAction.w,9},grayStrip);
        const int width=int(voyageAction.w*std::clamp(v.phaseProgress,0.f,1.f));
        if(width>1)native(c,{voyageAction.x,voyageAction.y+23,width,9},blueStrip,accent,8);
    }
}

ScreenPoint orbitPoint(Course course,float t,float rotation){
    const auto p=season_course::route(course,t,rotation);
    return {p.x,p.y};
}

void drawCourseMap(Canvas& c,const season::Game& game,const CourseMap& map,Pointer pointer){
    const auto view=game.view();
    const bool stars=view.voyage==Voyage::FreePlay;
    const bool ready=view.voyage==Voyage::Ready;
    const auto picked=ready?map.course:view.course;
    constexpr Rect heading{18,18,305,65};
    native(c,heading,plaque);
    native(c,{29,27,42,42},blueDisc,shade,42);
    native(c,{39,37,22,22},orbitIcon);
    c.label({82,28,229,26},stars?L"Галактика":L"Звёздная система",3,ink);
    c.label({83,58,229,17},stars?L"Выбери цель":L"Встреча со Стивом",0,pale);

    const auto tag=[&](season_course::Point p,const wchar_t* name,int dy,bool selected){
        constexpr int width=142;
        const Rect bounds{std::clamp(int(p.x)-width/2,12,canvasWidth-width-12),int(p.y)+dy,width,24};
        native(c,bounds,selected?blueStrip:grayStrip);
        c.label({bounds.x+5,bounds.y+3,bounds.w-10,20},name,0,selected?gold:ink,false,true);
    };
    if(stars){
        const auto cold=season_course::star(Star::Cold,map.rotation);
        const auto warm=season_course::star(Star::Warm,map.rotation);
        tag(cold,L"Холодная звезда",34,map.star==Star::Cold);
        tag(warm,L"Тёплая звезда",34,map.star==Star::Warm);
        tag(season_course::home,L"Живая планета",111,true);
    }else{
        const auto end=season_course::route(Course::Shadow,1.f,map.rotation);
        const auto at=season_course::route(picked,view.voyageProgress,map.rotation);
        if(std::hypot(at.x-end.x,at.y-end.y)>105.f)
            tag(end,L"Сигнал Стива",-36,false);
        tag(at,L"Живая планета",ready?88:65,true);
    }

    const Rect navigation{880,87,296,ready||stars?261:170};
    metal(c,navigation);
    native(c,{891,97,274,29},blueStrip);
    c.label({905,100,240,23},stars?L"Ближайшие звёзды":ready?L"Маршрут к Стиву":L"Перелёт к Стиву",2,ink);
    if(ready || stars){
        for(int i=0;i<2;++i){
            const auto course=i==0?Course::Shadow:Course::Sunlit;
            const bool selected=stars?map.star==(i==0?Star::Cold:Star::Warm):picked==course;
            const auto r=mapChoices[i];
            native(c,r,selected||pointer.over(r)?blueStrip:grayStrip);
            native(c,{r.x+8,r.y+8,36,36},selected?goldDisc:blueDisc,shade,36);
            native(c,{r.x+16,r.y+17,20,19},stars?glow:i==0?orbitIcon:arrow);
            const wchar_t* label=stars?(i==0?L"Холодная звезда":L"Тёплая звезда"):(i==0?L"Короткая дуга":L"Освещённый обход");
            c.label({r.x+53,r.y+7,r.w-59,23},label,1,selected?gold:ink);
            const auto note=stars?std::wstring(i==0?L"Орган для защиты от холода":L"Можно принять переселенцев"):
                amount(game.forecast(course).seconds)+(i==0?L" с · через холодную тень":L" с · экипаж останется в тепле");
            c.label({r.x+53,r.y+29,r.w-60,19},note.c_str(),0,pale);
        }
        if(ready){
            const auto forecast=game.forecast(picked);
            const wchar_t* camp=picked==Course::Sunlit?L"Лагерь остаётся на своём берегу."
                :view.crewSheltered?L"Экипаж укрыт на Террасе."
                :forecast.safe?L"Запас воды поможет экипажу в Дельте."
                :L"Подготовь экипаж на поверхности или выбери обход.";
            c.label({898,254,262,44},camp,1,forecast.safe?pale:coral,true);
            const auto reserve=L"Вода в запасе: "+amount(view.storage)+L"  Уйдёт: "+amount(forecast.reserveUsed);
            c.label({898,303,262,23},reserve.c_str(),1,ink);
        }else{
            const auto choice=map.star!=Star::None && map.star!=view.star?L"Подтверди новый курс.":
                view.star==Star::None?L"Выбери следующую звезду.":view.star==Star::Cold?L"Цель: холодная звезда":L"Цель: тёплая звезда";
            c.label({898,264,262,25},choice,1,pale);
        }
    }else{
        const auto caption=picked==Course::Shadow?L"Короткая дуга":L"Освещённый обход";
        c.label({899,151,260,28},caption,2,ink);
        const auto flight=view.voyage==Voyage::Flight?amount(view.voyageProgress*100.f)+L" % до встречи":std::wstring(L"Сигнал Стива принят");
        c.label({899,191,260,24},flight.c_str(),1,pale);
        native(c,{899,224,252,12},grayStrip);
        const int size=int(252.f*view.voyageProgress);
        if(size>1)native(c,{899,224,size,12},blueStrip);
    }
    const auto dock=[&](Rect bounds,Rect glyph,const wchar_t* caption,bool primary){
        native(c,{bounds.x,bounds.y+36,bounds.w,40},plaque);
        icon(c,bounds,glyph,caption,nullptr,nullptr,primary,true,pointer);
    };
    dock(mapBack,orbitIcon,L"К поверхности",false);
    if(ready)dock(mapPrimary,arrow,L"Дать импульс",true);
    else if(stars && map.star!=Star::None && map.star!=view.star)
        dock(mapPrimary,marker,L"Выбрать звезду",true);
}

constexpr FlightControl flightControls[]={FlightControl::Pulse,FlightControl::Roots,FlightControl::Membrane,
    FlightControl::Rescue,FlightControl::Continue,FlightControl::Edit,FlightControl::Cold,FlightControl::Warm};

Rect flightControl(const Flight& flight,FlightControl control){
    const auto phase=flight.phase();
    switch(control){
    case FlightControl::Pulse:
        return phase==Phase::CatchShip || phase==Phase::Trial || phase==Phase::FreePlay?flyPulse:Rect{};
    case FlightControl::Roots: return phase==Phase::Evolve?flyRoots:Rect{};
    case FlightControl::Membrane: return phase==Phase::Evolve?flyMembrane:Rect{};
    case FlightControl::Rescue: return flight.canRescue()?flyRescue:Rect{};
    case FlightControl::Continue: return phase==Phase::Rescued?flyContinue:Rect{};
    case FlightControl::Edit: return phase==Phase::Evolve || phase==Phase::FreePlay?flyEdit:Rect{};
    case FlightControl::Cold: return phase==Phase::FreePlay?flyCold:Rect{};
    case FlightControl::Warm: return phase==Phase::FreePlay?flyWarm:Rect{};
    default: return {};
    }
}

void flightTag(Canvas& c,float x,float y,const wchar_t* label,bool active){
    constexpr int width=152;
    const int px=std::clamp(int(x)-width/2,12,canvasWidth-width-12);
    int py=int(y)+47;
    if(py+25>=flyPulse.y)py=int(y)-72;
    const Rect r={px,py,width,25};
    native(c,r,active?blueStrip:grayStrip);
    c.label({r.x+4,r.y+3,r.w-8,20},label,0,active?gold:ink,false,true);
}

void drawFlight(Canvas& c,const Flight& flight,Pointer pointer,bool saveFailed){
    const auto phase=flight.phase();
    const auto position=flight.position();
    const auto target=flight.target();
    const auto hazard=flight.hazard();
    const bool membrane=flight.organ()==Organ::Membrane;
    const bool sampling=phase==Phase::Trial || phase==Phase::FreePlay;
    const bool flying=phase==Phase::CatchShip || sampling || phase==Phase::Rendezvous;
    const bool inRange=std::hypot(target.x-position.x,target.y-position.y)<=flight.pulseRange();
    const bool canRescue=flight.canRescue();
    const bool retryRescue=saveFailed && canRescue;
    const auto star=flight.star();
    const wchar_t* sample=membrane?L"Облако росы":L"Минерал";
    const wchar_t* title=L"Догони корабль";
    const wchar_t* note=L"Подлети к кораблю. Удерживай E или левую кнопку мыши.";
    switch(phase){
    case Phase::CatchShip: break;
    case Phase::Evolve:
        title=L"Выбери орган планеты";
        note=L"Корни хватают сразу вблизи. Мембрана тянет издалека, пока держишь импульс.";
        break;
    case Phase::Trial:
        title=membrane?L"Собери три облака росы":L"Собери три минерала";
        note=membrane?L"Оставайся рядом и держи E до заполнения шкалы.":L"Подлетай вплотную и удерживай E для захвата.";
        if(flight.collected()==1)note=L"Облети поток и зайди к образцу сбоку.";
        if(flight.collected()==2)note=membrane?L"Третье облако быстрее. Держись рядом, пока шкала заполняется.":
            L"Третий минерал быстрее. Упреждай его поворот и хватай вблизи.";
        break;
    case Phase::Rendezvous:
        title=L"Встреться со Стивом";
        note=retryRescue?L"Не удалось записать спасение. Повтори подтверждение.":
            canRescue?L"Стив готов. Нажми E, чтобы вернуть капитана в кабину.":L"Подведи планету к кораблю Стива для переноса.";
        break;
    case Phase::Rescued:
        title=L"Капитан спасён";
        note=L"Продолжи путешествие за планету и выбери следующую звезду.";
        break;
    case Phase::FreePlay:
        title=star==Star::None?L"Выбери звезду":star==Star::Cold?L"Холодная звезда":L"Тёплая звезда";
        note=star==Star::None?L"На тёплой звезде цели быстрее. На холодной поток движется медленнее.":
            star==Star::Warm?L"Здесь цели и поток движутся быстрее.":L"Здесь поток движется медленнее.";
        break;
    }

    if(flying){
        if(std::hypot(target.x-hazard.x,target.y-hazard.y)>154.f)
            flightTag(c,hazard.x,hazard.y,L"Замедляющий поток",false);
        const bool ready=phase==Phase::Rendezvous?canRescue:inRange;
        flightTag(c,target.x,target.y,sampling?sample:phase==Phase::Rendezvous?L"Корабль Стива":L"Корабль капитана",ready);
    }

    workshopPanel(c,flightGoal);
    native(c,{29,29,35,35},phase==Phase::Rescued?goldDisc:blueDisc,shade,35);
    if(nativeSkin)native(c,{36,35,22,22},phase==Phase::Rescued?personIcon:orbitIcon);
    c.label({75,26,362,31},title,3,phase==Phase::Rescued?gold:ink);
    c.label({75,59,363,44},note,1,retryRescue?coral:pale,true);

    if(phase==Phase::Rescued)metal(c,{flyContinue.x-12,flightDock.y,flyContinue.w+24,flightDock.h});
    else if(phase==Phase::Rendezvous)metal(c,{flightDock.x,flightDock.y,flyRescue.w+24,flightDock.h});
    else metal(c,flightDock);
    if(flying && !canRescue){
        c.label({33,619,159,19},L"WASD / ↑↓←→ · полёт",0,ink);
        c.label({33,641,159,19},L"Пробел · ускорение",0,pale);
    }
    if(flightControl(flight,FlightControl::Pulse).w){
        const bool recharging=flight.cooldown()>0.f;
        const bool ready=inRange && !recharging;
        icon(c,flyPulse,glow,L"Импульс",nullptr,L"E",ready,true,pointer);
        const bool slowedDuringHold=sampling && membrane && flight.slowed() && !inRange;
        const wchar_t* pulseNote=slowedDuringHold?L"Поток замедляет планету":recharging?L"Импульс восстанавливается":
            ready?(sampling&&membrane?L"Держи до заполнения шкалы":L"Цель в радиусе импульса"):L"Подлети к цели";
        c.label({303,620,244,23},pulseNote,1,slowedDuringHold?coral:ready?gold:pale);
        if(sampling && membrane){
            native(c,{303,646,236,8},grayStrip);
            const int charged=int(236.f*flight.pulseHold());
            if(charged>=2)native(c,{303,646,charged,8},blueStrip,accent,7);
        }else if(flight.slowed())c.label({303,642,244,20},L"Поток замедляет планету",0,coral);
    }
    for(const auto control:flightControls){
        if(control==FlightControl::Pulse)continue;
        const Rect r=flightControl(flight,control);
        if(!r.w)continue;
        switch(control){
        case FlightControl::Roots: button(c,r,L"1 · Корни",true,pointer,true,seed);break;
        case FlightControl::Membrane: button(c,r,L"2 · Мембрана",true,pointer,true,waves);break;
        case FlightControl::Rescue: button(c,r,L"E · Спасти капитана",true,pointer,true,arrow);break;
        case FlightControl::Continue: button(c,r,L"↵ · Продолжить за планету",true,pointer,true,arrow);break;
        case FlightControl::Edit: button(c,r,L"I · Облик планеты",false,pointer);break;
        case FlightControl::Cold: button(c,r,L"1 · Холодная",star==Star::Cold,pointer);break;
        case FlightControl::Warm: button(c,r,L"2 · Тёплая",star==Star::Warm,pointer);break;
        default: break;
        }
    }
    if(phase==Phase::FreePlay){
        constexpr Rect counter{955,67,227,39};
        native(c,counter,plaque);
        const auto score=L"Всего собрано   "+std::to_wstring(flight.score());
        c.label({counter.x+12,counter.y+10,counter.w-24,21},score.c_str(),1,ink,false,true);
    }else if(phase==Phase::Trial){
        metal(c,{925,609,257,59});
        for(int i=0;i<Flight::trialTarget;++i){
            const bool collected=i<flight.collected();
            native(c,{943+i*27,628,22,22},collected?goldDisc:darkDisc,collected?accent:shade,22);
        }
        const auto count=std::to_wstring(flight.collected())+L" / "+std::to_wstring(Flight::trialTarget);
        c.label({1033,624,138,30},count.c_str(),2,ink,false,true);
    }
}

void drawLanding(Canvas& c,const season::Game& game,Region selected,Pointer pointer){
    const auto v=game.view();
    const auto actions=buttons(game,selected,-1);
    toolShell(c,actions);
    if(v.moving){
        c.label({433,545,334,21},L"Вода идёт к лагерю",1,ink,false,true);
        native(c,{486,662,228,7},grayStrip);
        const int width=int(228*v.phaseProgress);
        if(width>2)native(c,{486,662,width,7},blueStrip);
    }else if(selected!=Region::Ridge || v.evolution){
        workshopPanel(c,landingHints);
        c.label({35,552,237,19},L"Колесо · приблизить",0,ink);
        c.label({35,574,237,19},L"Правая кнопка · вращать",0,pale);
    }
    for(const auto& a:actions){
        icon(c,a.bounds,actionIcon(a.action),a.caption,a.tip,a.key,true,true,pointer,&a.action);
        if(pointer.over(a.bounds))toolTip(c,a);
    }
}

void forecastRow(Canvas& c,int y,const wchar_t* bank,int water,int people,bool risk){
    c.label({911,y+1,70,23},bank,0,ink);
    for(int tick=0;tick<5;tick++){
        const bool filled=tick<water;
        if(risk && filled)c.rounded({986+tick*12,y+4,10,13},coral,RGB(231,113,74),4);
        else native(c,{986+tick*12,y+4,11,14},filled?blueStrip:grayStrip,filled?accent:shade,4);
    }
    const auto volume=std::to_wstring(water),count=std::to_wstring(people);
    c.label({1050,y-1,31,23},volume.c_str(),2,risk?coral:ink,false,true);
    if(nativeSkin)chrome.push_back({{1104,y+1,13,18},personIcon});
    c.label({1124,y,27,22},count.c_str(),1,pale,false,true);
}

void siteMark(Canvas& c,int index,int x,int y,COLORREF color){
    constexpr COLORREF edge=RGB(16,39,57);
    if(index==0)c.rounded({x-5,y-5,11,11},color,edge,11);
    else if(index==1)c.rounded({x-5,y-5,11,11},color,edge,3);
    else if(index==2)c.shape({{x,y-7},{x+7,y},{x,y+7},{x-7,y}},color,edge);
    else c.shape({{x-7,y-4},{x+7,y-4},{x,y+7}},color,edge);
}

void drawGame(Canvas& c,const living::World& world,const season::Game& game,const Orbit& orbit,Region selected,const Layout& layout,Pointer pointer,const CourseMap& map){
    const View view=game.view();
    const Goal goal=currentGoal(view,selected);
    if(view.evolution)metal(c,{11,645,185,28});
    else{
        metal(c,edgeRail);
        native(c,{24,650,153,12},blueStrip);
        native(c,{1037,650,138,12},blueStrip);
    }
    if(view.voyage==Voyage::None || view.voyage==Voyage::FreePlay){
        const auto channel=view.voyage==Voyage::FreePlay?
            view.star==Star::Cold?L"Цель · холодная звезда":view.star==Star::Warm?L"Цель · тёплая звезда":L"Свободная игра":
            goal.chapter;
        const auto hint=view.evolution && view.chapter==Chapter::Landing && !view.moving && selected==Region::Ridge?
            L"«Капитан, ты отвечаешь через планету». Растопи лёд, чтобы подать воду к кораблю.":goal.hint;
        transmission(c,briefing,channel,goal.title,hint,
            view.voyage==Voyage::FreePlay?orbitIcon:view.chapter==Chapter::Landing?personIcon:waves);
    }
    icon(c,overviewButton,orbitIcon,L"Общий вид",nullptr,L"R",false,true,pointer);
    icon(c,residentButton,personIcon,L"За жителем",nullptr,L"C",false,true,pointer);
    if(view.evolution && view.voyage!=Voyage::None)drawVoyageSurface(c,game,map,pointer);
    if(view.evolution && view.chapter!=Chapter::Landing && view.chapter!=Chapter::Epilogue)
        button(c,view.voyage==Voyage::FreePlay?Rect{1020,233,155,33}:faceButton,L"Облик   ·   I",false,pointer,true,seed);
    if(view.chapter==Chapter::Epilogue && !view.evolution){
        const auto actions=buttons(game,selected,-1);
        for(const auto& b:actions)icon(c,b.bounds,house,b.caption,b.tip,b.key,true,true,pointer);
        return;
    }

    workshopPanel(c,mapCard);
    native(c,{1005,25,167,20},grayStrip);
    c.label({1013,26,152,20},L"Берега планеты",0,ink);
    for(int index=0;index<4;index++){
        const Rect row=siteButton(index);
        const bool active=sites[index]==selected;
        native(c,row,active||pointer.over(row)?blueStrip:grayStrip);
        native(c,{row.x+7,row.y+4,20,20},active?goldDisc:darkDisc);
        siteMark(c,index,row.x+17,row.y+14,regionColor[index]);
        c.label({row.x+31,row.y+6,row.w-55,20},regionShort[index],0,ink);
        const wchar_t digit[]={wchar_t(L'1'+index),0};
        c.label({row.x+row.w-22,row.y+7,13,17},digit,0,active?gold:pale);

        ScreenPoint projected{};
        if(!pin(world,orbit,sites[index],projected))continue;
        projected=layout.local(projected);
        if(!pinClear(projected,view.voyage))continue;
        const Rect p=pinRect(projected,sites[index]);
        const int x=int(projected.x),y=int(projected.y);
        const bool target=sites[index]==Region::Ridge && view.chapter==Chapter::Landing;
        const bool hovering=pointer.over(p)||std::hypot(pointer.local.x-projected.x,pointer.local.y-projected.y)<16.f;
        const auto color=target?ink:regionColor[index];
        siteMark(c,index,x,y,color);
        if(active||target||hovering){
            c.line(x,p.y+p.h,x,y-5,color);
            native(c,p,active||target?blueStrip:grayStrip);
            c.label({p.x+6,p.y+4,p.w-12,18},regionShort[index],0,ink,false,true);
        }
    }
    if(view.chapter==Chapter::Epilogue)return;
    if(view.chapter==Chapter::Landing){
        drawLanding(c,game,selected,pointer);
        return;
    }

    const View plan=game.afterCurrent();
    const auto actions=buttons(game,selected,-1);
    toolShell(c,actions);
    const Button* hovered=nullptr;
    for(const auto& a:actions){
        const bool selectedFlow=(a.action==Action::DeltaPriority && view.routing==0)||
            (a.action==Action::SplitFlow && view.routing==1)||(a.action==Action::TerracePriority && view.routing==2);
        const bool selectedPlan=(a.action==Action::Store && view.valve==1)||(a.action==Action::Release && view.valve==-1)||
            (a.action==Action::ReturnToDelta && view.recoveryPlan==1)||(a.action==Action::SettleRefuge && view.recoveryPlan==2)||
            (a.action==Action::ChooseFord && view.convoyRoute==1)||(a.action==Action::ChooseRidge && view.convoyRoute==2);
        const bool confirm=a.action==Action::Advance||a.action==Action::Resolve;
        const bool describe=a.action==Action::RootsTrail||a.action==Action::RootsSpillway||a.action==Action::Membrane||
            a.action==Action::ChooseFord||a.action==Action::ChooseRidge||a.action==Action::MoveToRefuge;
        icon(c,a.bounds,actionIcon(a.action),a.caption,describe||!a.enabled?a.tip:nullptr,a.key,
             a.enabled && (selectedFlow||selectedPlan||confirm),a.enabled,pointer,&a.action);
        if(pointer.over(a.bounds))hovered=&a;
    }
    if(view.moving){
        const int width=int(366*std::clamp(view.phaseProgress,0.f,1.f));
        const auto feedback=view.previewWet && view.chapter==Chapter::Flood?L"Паводок вышел из русла":
            view.chapter==Chapter::Convoy?L"Караван в пути":L"Текущий поток";
        const auto suffix=plan.chapter==Chapter::Epilogue?L"":L"   ·   Подготовь следующий поток";
        const std::wstring active=std::wstring(feedback)+suffix;
        c.label({295,545,610,22},active.c_str(),1,ink,false,true);
        native(c,{417,671,366,6},grayStrip);
        if(width>2)native(c,{417,671,width,6},blueStrip);
    }

    workshopPanel(c,statusCard);
    native(c,{statusCard.x+8,statusCard.y+7,statusCard.w-16,26},blueStrip);
    c.label({912,520,174,23},L"Прогноз",2,ink);
    const auto source=L"Приток "+amount(plan.incoming);
    c.label({1082,524,85,20},source.c_str(),0,ink);
    constexpr const wchar_t* weather[]={L"Оттепель",L"Засуха",L"Дожди",L"Половодье"};
    const auto target=plan.chapter==Chapter::Settlement?
        std::wstring(weather[(4-plan.remaining)%4])+L" · пайки "+std::to_wstring(plan.provisions)+L"/36":requirement(plan);
    c.label({912,550,252,20},target.c_str(),0,plan.needMet?pale:gold);
    forecastRow(c,573,L"Дельта",int(std::round(plan.previewDelta)),view.deltaResidents,plan.previewWet);
    forecastRow(c,597,L"Терраса",int(std::round(plan.previewTerrace)),view.terraceResidents,false);
    const std::wstring consequence=view.chapter==Chapter::Settlement?
        L"Чаша "+std::to_wstring(view.colonists)+L"/"+std::to_wstring(2*view.homes)+L"   Сады "+std::to_wstring(view.orchards)+L"/6":
        plan.previewWet?
        (view.refugeResidents>0?L"Паводок · в укрытии "+amount(float(view.refugeResidents)):L"Риск · низкая дорога под водой"):
        view.chapter==Chapter::Convoy?
        (view.convoyRoute==2?L"Склон · участок ":view.convoyRoute==1?L"Брод · участок ":L"Участок ")+
            amount(view.convoyLeg+1)+L" из 5":
        view.refugeResidents>0?L"В укрытии "+amount(float(view.refugeResidents)):
        game.can(Action::Store)?L"Запас воды "+amount(view.storage)+L" / 3":
        view.organ==Organ::Roots?(view.organTrail?L"Высокая тропа открыта":L"Сток · в Чашу "+amount(plan.previewBasin)):
        L"";
    c.label({912,624,252,20},consequence.c_str(),0,plan.previewWet?coral:pale);
    if(hovered)toolTip(c,*hovered);
}

constexpr Rect shapePanel{937,35,246,407};
constexpr Rect partsPanel(int tab){return {16,20,258,tab<2?420:569};}
constexpr Rect editorSlot[]={
    {28,494,72,82},{109,494,72,82},{190,494,72,82},
    {29,86,111,83},{148,86,111,83},{29,173,111,83},{148,173,111,83},
    {29,367,111,83},{148,367,111,83},
    {952,189,105,32},{1062,189,105,32},{952,233,105,32},{1062,233,105,32},
    {952,278,215,32},{952,323,215,32},{26,603,220,40},{964,603,210,40},
    {29,260,111,83},{148,260,111,83},{338,28,224,38},{576,28,224,38}
};
constexpr const wchar_t* partNames[]={L"Глаз",L"Рот",L"Нос",L"Хохолок",L"Водяной мешок",L"Корень-мост",L"Рог",L"Усик-фонарик",L"Кошачий глаз",L"Фасеточный",L"Клюв",L"Клыкастая пасть"};
using EA=EditorAction;
constexpr EA partActions[]={EA::Eye,EA::Mouth,EA::Nose,EA::Crest,EA::Reservoir,EA::BridgeRoot,EA::Horn,EA::Feeler,EA::SlitEye,EA::ClusterEye,EA::Beak,EA::Fangs};
constexpr int shelves[][6]={{0,8,9,-1,-1,-1},{1,10,11,-1,-1,-1},{2,3,6,7,4,5}};
constexpr Rect card(int i){return {27+i%2*120,183+i/2*122,115,112};}
constexpr Rect tabRect(int i){return {28+i%2*120,72+i/2*37,115,33};}
constexpr Rect swatch(int i){return {31+i%3*78,346+i/3*77,67,62};}
constexpr Rect globeSwatch(int i){return {29+i*79,199,77,83};}
Rect controlRect(EA action,int tab){
    if(action>=EA::EyesTab && action<=EA::PaintTab)return tabRect(int(action)-int(EA::EyesTab));
    if(action>=EA::Dye0 && action<=EA::AutoDye)return tab==3?swatch(int(action)-int(EA::Dye0)):Rect{};
    if(action>=EA::Palette0 && action<=EA::Palette2)return tab==3?globeSwatch(int(action)-int(EA::Palette0)):Rect{};
    if(tab<3)for(int i=0;i<6;++i){
        const int k=shelves[tab][i];if(k>=0 && partActions[k]==action)return card(i);
    }
    if((action>=EA::Left && action<=EA::Begin) || action==EA::Play || action==EA::Symmetry)
        return editorSlot[int(action)-1];
    return {};
}
void workshopPanel(Canvas& c,Rect r){
    if(!nativeSkin){c.rounded(r,panel,frame,24);return;}
    // Keep the atlas corners at their original size and tile the honeycomb interior.
    const int cap=std::min({19,r.w/2,r.h/2});
    for(int y=0;y<r.h;){
        const bool edgeY=y==0 || y==r.h-cap;
        const int h=edgeY?cap:std::min(plaque.h-2*cap,r.h-cap-y);
        const int sy=y==0?plaque.y:y==r.h-cap?plaque.y+plaque.h-cap:plaque.y+cap;
        for(int x=0;x<r.w;){
            const bool edgeX=x==0 || x==r.w-cap;
            const int w=edgeX?cap:std::min(plaque.w-2*cap,r.w-cap-x);
            const int sx=x==0?plaque.x:x==r.w-cap?plaque.x+plaque.w-cap:plaque.x+cap;
            native(c,{r.x+x,r.y+y,w,h},{sx,sy,w,h});x+=w;
        }
        y+=h;
    }
}
void drawEditor(Canvas& c,const season::Appearance& appearance,int adding,int selectedPart,bool canUndo,bool symmetry,bool playing,int tab,Pointer pointer,bool evolution){
    workshopPanel(c,partsPanel(tab));
    native(c,{27,29,236,37},grayStrip);
    if(nativeSkin)native(c,{41,35,23,23},seed);
    c.label({73,32,169,32},L"Мастерская",3,ink);
    constexpr const wchar_t* tabs[]={L"Глаза",L"Рты",L"Детали",L"Окраска"};
    for(int i=0;i<4;++i){
        const auto r=tabRect(i);
        button(c,r,tabs[i],i==tab,pointer);
        if(i==tab)native(c,{r.x+9,r.y+11,11,11},goldDisc,accent,11);
    }
    const int selectedKind=selectedPart>=0?int(appearance.parts[selectedPart].kind):-1;
    int described=adding>=0?adding:selectedKind;
    native(c,{28,150,234,28},grayStrip);
    c.label({39,152,213,26},tab==3?L"Поверхность планеты":tab==2?L"Выросты и органы":tab==1?L"Форма рта":L"Форма глаз",2,ink);
    if(tab<3)for(int i=0;i<6;++i){
        const int k=shelves[tab][i];if(k<0)continue;
        const auto r=card(i);
        const bool hover=pointer.over(r),active=adding==k || selectedKind==k;
        if(hover)described=k;
        const int x=r.x+r.w/2,y=r.y+42;
        native(c,{r.x+2,r.y+29,r.w-4,78},grayStrip);
        native(c,{x-41,y-41,82,82},active?goldDisc:hover?blueDisc:darkDisc);
        const auto& portrait=terrain3d::partThumbnail(static_cast<season::PartKind>(k),appearance.palette);
        GdiFlush();
        for(int row=0;row<64;++row)for(int col=0;col<64;++col){
            const unsigned color=portrait[row*64+col];
            if(color)c.data[(y-32+row)*canvasWidth+x-32+col]=color;
        }
        c.label({r.x,r.y+86,r.w,24},partNames[k],0,active?gold:ink,false,true);
    }
    constexpr const wchar_t* colors[]={L"Лагуна",L"Сумерки",L"Закат"};
    constexpr COLORREF land[]={RGB(113,196,87),RGB(161,120,228),RGB(229,156,86)};
    if(tab==3)for(int i=0;i<3;++i){
        const auto r=globeSwatch(i);const int x=r.x+r.w/2,y=r.y+25;
        native(c,{x-27,y-27,54,54},appearance.palette==i?goldDisc:blueDisc);
        c.rounded({x-18,y-18,36,36},RGB(51,143,171),frame,36);
        c.shape({{x-14,y-8},{x-5,y-14},{x+5,y-9},{x+3,y-2},{x-3,y+2},{x-6,y+11},{x-12,y+4}},land[i],land[i]);
        c.shape({{x+6,y+6},{x+13,y},{x+15,y+4},{x+8,y+12}},land[i],land[i]);
        c.label({r.x,r.y+53,r.w,21},colors[i],0,appearance.palette==i?gold:ink,false,true);
    }
    if(tab==3){
        native(c,{28,293,234,28},grayStrip);
        c.label({39,295,213,26},L"Цвет детали",2,ink);
        c.label({31,325,225,20},selectedKind<0?L"Выбери деталь на планете":partNames[selectedKind],0,pale);
        constexpr COLORREF dyes[]={RGB(66,194,180),RGB(249,132,94),RGB(177,125,242),RGB(244,205,94),RGB(92,163,230)};
        constexpr const wchar_t* names[]={L"Бирюза",L"Коралл",L"Сирень",L"Янтарь",L"Лазурь",L"Авто"};
        for(int i=0;i<6;++i){
            const auto r=swatch(i);const int x=r.x+r.w/2;
            const bool active=selectedKind>=0 && appearance.parts[selectedPart].dye==(i==5?-1:i);
            native(c,{x-22,r.y,44,44},active?goldDisc:darkDisc);
            if(i<5)c.rounded({x-14,r.y+8,28,28},dyes[i],ink,28);
            else c.label({x-15,r.y+9,30,22},L"↺",1,ink,false,true);
            c.label({r.x,r.y+45,r.w,19},names[i],0,active?gold:pale,false,true);
        }
    }
    for(int i=0;i<2;++i){
        const auto r=editorSlot[19+i];const bool on=i?playing:symmetry;
        button(c,r,i?(playing?L"Остановить пробу":L"Оживить планету"):(symmetry?L"Парные детали   ✓":L"Парные детали"),on,pointer);
        native(c,{r.x+13,r.y+12,14,14},on?goldDisc:darkDisc);
    }
    workshopPanel(c,shapePanel);
    native(c,{948,47,224,32},blueStrip);
    c.label({959,51,201,27},described<0?L"Форма планеты":partNames[described],2,ink);
    const wchar_t* hint=described==4?(evolution?L"Украшение. Заработать способность запасать воду можно в самой стадии.":L"Хранит воду. После посадки можно наполнять и опустошать мешок."):
        described==5?(evolution?L"Украшение. Рабочий мост вырастет, если выбрать корни во время стадии.":L"Даёт жителям переход на высоту ещё во время засухи."):
        tab==3?L"Выбери деталь на планете, затем образец краски слева.":selectedPart>=0?L"Вправо — ширина. Вверх — размер. Золотая ручка — поворот.":L"Перетащи деталь слева на поверхность планеты.";
    c.label({953,88,207,78},hint,1,pale,true);
    const bool has=selectedPart>=0;
    if(has){
        const auto& part=appearance.parts[selectedPart];
        const std::wstring values=std::to_wstring(int(std::round(part.angle*57.29578f)))+L"°   ·   Ширина "+std::to_wstring(int(std::round(100*part.width)))+L"%";
        c.label({953,160,210,22},values.c_str(),1,gold);
    }
    if(!evolution)metal(c,edgeRail);
    const wchar_t* labels[]={L"Влево",L"Вправо",L"Уже",L"Шире",L"Зеркальная копия",L"Удалить деталь",L"Отменить правку",L"Готово"};
    for(int i=0;i<8;++i){
        const bool enabled=i==7 || (i==6?canUndo:has && (i!=4 || appearance.parts.size()<season::maxFaceParts));
        const auto r=editorSlot[9+i];
        button(c,r,labels[i],i==7,pointer,enabled,i==7?arrow:Rect{});
    }
    const std::wstring count=L"Детали  "+std::to_wstring(appearance.parts.size())+L" / "+std::to_wstring(season::maxFaceParts);
    c.label({953,369,213,24},count.c_str(),1,pale);
    native(c,{953,399,211,7},grayStrip);
    const int used=int(211*appearance.parts.size()/season::maxFaceParts);
    if(used>1)native(c,{953,399,used,7},blueStrip,accent,6);
    workshopPanel(c,{390,610,420,32});
    if(nativeSkin)native(c,{406,617,18,18},orbitIcon);
    c.label({429,617,365,21},L"Правая кнопка мыши — повернуть планету",1,ink,false,true);
}

bool configureTexture(IDirect3DDevice9* d){
    if(d==boundDevice && texture && canvas && canvas->data)return true;
    release();
    canvas=new Canvas;
    if(!canvas->data || FAILED(d->CreateTexture(canvasWidth,canvasHeight,1,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&texture,nullptr))){
        release();return false;
    }
    nativeSkin=loadSpaceSkin(d);
    stevePortrait=loadStevePortrait(d);
    boundDevice=d;
    return true;
}
bool publishTexture(){
    GdiFlush();
    D3DLOCKED_RECT locked{};
    if(FAILED(texture->LockRect(0,&locked,nullptr,0)))return false;
    for(int y=0;y<canvasHeight;y++){
        auto* target=reinterpret_cast<unsigned*>(static_cast<char*>(locked.pBits)+y*locked.Pitch);
        const auto* pixels=canvas->data+y*canvasWidth;
        for(int x=0;x<canvasWidth;x++)target[x]=(pixels[x]&0xffffff)?(0xff000000|pixels[x]):0;
    }
    return SUCCEEDED(texture->UnlockRect(0));
}
}

const wchar_t* regionName(season::Region region){return regionShort[int(region)];}
Point regionPoint(const living::World& world,season::Region region){return terrain3d::seasonPoint(world,region);}
Point surfacePoint(const living::World& world,float lon,float lat,float height){return terrain3d::coastPoint(world,0,0,lon,lat,height);}
Point runnerPoint(const living::World& world){return fauna::seasonRunner(world);}

bool hitRegion(const living::World& world,const Orbit& orbit,ScreenPoint click,Voyage voyage,Region& region){
    const Layout layout(orbit);
    const auto p=layout.local(click);
    float nearest=43.f;
    bool hit=false;
    for(const auto site:sites){
        ScreenPoint projected{};
        if(!pin(world,orbit,site,projected))continue;
        projected=layout.local(projected);
        if(!pinClear(projected,voyage))continue;
        const float distance=pinRect(projected,site).contains(p)?0.f:std::hypot(projected.x-p.x,projected.y-p.y);
        if(distance<nearest){nearest=distance;hit=true;region=site;}
    }
    return hit;
}
static Rect voyageControl(const season::Game& game,const CourseMap& map,Hit hit){
    const auto v=game.view();
    if(!v.evolution)return {};
    if(map.open){
        if(hit.kind==Kind::Surface)return mapBack;
        if(v.voyage==Voyage::Ready){
            if(hit.kind==Kind::Shadow)return mapChoices[0];
            if(hit.kind==Kind::Sunlit)return mapChoices[1];
            if(hit.kind==Kind::Impulse)return mapPrimary;
        }
        if(v.voyage==Voyage::FreePlay){
            if(hit.kind==Kind::Cold)return mapChoices[0];
            if(hit.kind==Kind::Warm)return mapChoices[1];
            if(hit.kind==Kind::SelectStar && map.star!=Star::None && map.star!=v.star)return mapPrimary;
        }
        return {};
    }
    if(hit.kind==Kind::CourseMap && hasCourse(v))return courseButton;
    if(hit.kind==Kind::EditFace && v.chapter!=Chapter::Landing && v.chapter!=Chapter::Epilogue)
        return v.voyage==Voyage::FreePlay?Rect{1020,233,155,33}:faceButton;
    if(hit.kind==Kind::Action && hit.action>=Action::PrepareVoyage && game.can(hit.action))
        return hit.action==Action::ContinuePlanet?continueAction:voyageAction;
    return {};
}

bool voyageBounds(const season::Game& game,const Orbit& orbit,int introStep,const CourseMap& map,Hit hit,ScreenPoint& out){
    const auto r=voyageControl(game,map,hit);
    if(introStep>=0 || r.w==0)return false;
    out=Layout(orbit).display({r.x+r.w*.5f,r.y+r.h*.5f});
    return true;
}

Hit hitHud(const season::Game& game,const Orbit& orbit,Region selected,int introStep,ScreenPoint at,const CourseMap& map){
    const auto p=Layout(orbit).local(at);
    if(introStep>=0){
        if(nextRect.contains(p))return {Kind::IntroNext};
        if(skipRect.contains(p))return {Kind::IntroSkip};
        return {Kind::Blocked};
    }
    constexpr Kind voyageKinds[]={Kind::EditFace,Kind::CourseMap,Kind::Surface,Kind::Shadow,Kind::Sunlit,Kind::Impulse,Kind::Cold,Kind::Warm,Kind::SelectStar};
    for(const auto kind:voyageKinds)if(voyageControl(game,map,{kind}).contains(p))return {kind};
    const auto action=voyageActionFor(game);
    if(action.kind==Kind::Action && voyageControl(game,map,action).contains(p))return action;
    const auto state=game.view();
    if(map.open){
        if(state.voyage==Voyage::Ready){
            const auto planet=orbitPoint(map.course,0.f,map.rotation);
            if(std::hypot(p.x-planet.x,p.y-planet.y)<season_course::readyPlanetRadius)return {Kind::Blocked};
            float distance=13.f;
            Kind closest=Kind::Blocked;
            for(const auto candidate:{Course::Shadow,Course::Sunlit}){
                for(int i=2;i<53;++i){
                    const auto point=orbitPoint(candidate,i/54.f,map.rotation);
                    const float d=std::hypot(point.x-p.x,point.y-p.y);
                    if(d<distance){distance=d;closest=candidate==Course::Shadow?Kind::Shadow:Kind::Sunlit;}
                }
            }
            return {closest};
        }
        if(state.voyage==Voyage::FreePlay){
            for(const auto kind:{Star::Cold,Star::Warm}){
                const auto star=season_course::star(kind,map.rotation);
                if(std::hypot(p.x-star.x,p.y-star.y)<33.f ||
                   (std::abs(p.x-star.x)<71.f && p.y>=star.y+34.f && p.y<star.y+58.f))
                    return {kind==Star::Cold?Kind::Cold:Kind::Warm};
            }
        }
        return {Kind::Blocked};
    }
    if(overviewButton.contains(p))return {Kind::ResetView};
    if(residentButton.contains(p))return {Kind::FollowResident};
    if(game.chapter()==Chapter::Epilogue && !state.evolution){
        for(const auto& b:buttons(game,selected,-1))if(b.bounds.contains(p))return {Kind::Action,b.action};
        return {Kind::Blocked};
    }
    for(int i=0;i<4;i++)if(siteButton(i).contains(p))return {Kind::Region,Action::Advance,sites[i]};
    const auto card=state.voyage==Voyage::Rescued?rescueCard:voyageCard;
    if(state.voyage!=Voyage::None && state.voyage!=Voyage::FreePlay && card.contains(p))
        return {Kind::Blocked};
    for(const auto& b:buttons(game,selected,introStep))if(b.bounds.contains(p))
        return b.enabled?Hit{Kind::Action,b.action}:Hit{Kind::Blocked};
    if(briefing.contains(p)||mapCard.contains(p))return {Kind::Blocked};
    if(game.chapter()==Chapter::Landing){if(landingHints.contains(p))return {Kind::Blocked};}
    else if(state.chapter!=Chapter::Epilogue && statusCard.contains(p))return {Kind::Blocked};
    return {};
}
bool introBounds(const Orbit& orbit,int introStep,bool skip,ScreenPoint& out){
    if(introStep<0 || introStep>2)return false;
    const auto bounds=skip?skipRect:nextRect;
    out=Layout(orbit).display({bounds.x+bounds.w*.5f,bounds.y+bounds.h*.5f});
    return true;
}
bool regionBounds(const Orbit& orbit,Region region,ScreenPoint& out){
    const auto index=int(region);
    if(index<0 || index>=4)return false;
    const auto bounds=siteButton(index);
    out=Layout(orbit).display({bounds.x+bounds.w*.5f,bounds.y+bounds.h*.5f});
    return true;
}
bool actionBounds(const season::Game& game,const Orbit& orbit,Region region,int introStep,Action action,ScreenPoint& out){
    for(const auto& button:buttons(game,region,introStep)){
        if(button.action!=action || !button.enabled)continue;
        const auto bounds=button.bounds;
        out=Layout(orbit).display({bounds.x+bounds.w*.5f,bounds.y+31.f});
        return true;
    }
    return false;
}
bool hasNativeSkin(){return nativeSkin!=nullptr;}

FlightControl flightHit(const Orbit& orbit,const Flight& flight,ScreenPoint point){
    const auto p=Layout(orbit).local(point);
    for(const auto control:flightControls)
        if(flightControl(flight,control).contains(p))return control;
    return FlightControl::None;
}
bool flightBounds(const Orbit& orbit,const Flight& flight,FlightControl control,ScreenPoint& out){
    const auto r=flightControl(flight,control);
    if(!r.w)return false;
    out=Layout(orbit).display({r.x+r.w*.5f,r.y+r.h*.5f});
    return true;
}

EditorAction editorHit(const Orbit& orbit,ScreenPoint click,int tab){
    const auto point=Layout(orbit).local(click);
    for(int i=1;i<int(EA::Panel);++i)
        if(controlRect(EA(i),tab).contains(point))return EA(i);
    return partsPanel(tab).contains(point) || shapePanel.contains(point)?EA::Panel:EA::None;
}
constexpr int handleX[]={52,0,-36},handleY[]={0,-52,-36};
int handleHit(const Orbit& orbit,ScreenPoint marker,ScreenPoint pointer){
    if(marker.x<0)return 0;
    const Layout layout(orbit);
    const auto m=layout.local(marker),p=layout.local(pointer);
    for(int i=0;i<3;++i)
        if(std::hypot(p.x-m.x-handleX[i],p.y-m.y-handleY[i])<=14)return i+1;
    return 0;
}
bool editorBounds(const Orbit& orbit,EditorAction action,ScreenPoint& out,int tab){
    const auto r=controlRect(action,tab);if(!r.w)return false;
    out=Layout(orbit).display({r.x+r.w*.5f,r.y+std::min(28.f,r.h*.5f)});
    return true;
}

static bool drawOverlay(IDirect3DDevice9* d,const Layout& layout,SolarShot shot=SolarShot::None,
                        const UniverseView* universeView=nullptr){
    IDirect3DStateBlock9* state=nullptr;
    if(FAILED(d->CreateStateBlock(D3DSBT_ALL,&state)))return false;
    d->SetVertexShader(nullptr);d->SetPixelShader(nullptr);
    d->SetFVF(D3DFVF_XYZRHW|D3DFVF_TEX1);
    d->SetTexture(0,texture);
    d->SetTextureStageState(0,D3DTSS_COLOROP,D3DTOP_SELECTARG1);
    d->SetTextureStageState(0,D3DTSS_COLORARG1,D3DTA_TEXTURE);
    d->SetTextureStageState(0,D3DTSS_ALPHAOP,D3DTOP_SELECTARG1);
    d->SetTextureStageState(0,D3DTSS_ALPHAARG1,D3DTA_TEXTURE);
    d->SetTextureStageState(0,D3DTSS_TEXCOORDINDEX,0);
    d->SetTextureStageState(0,D3DTSS_TEXTURETRANSFORMFLAGS,D3DTTFF_DISABLE);
    d->SetTextureStageState(1,D3DTSS_COLOROP,D3DTOP_DISABLE);
    d->SetSamplerState(0,D3DSAMP_MAGFILTER,D3DTEXF_LINEAR);
    d->SetSamplerState(0,D3DSAMP_MINFILTER,D3DTEXF_LINEAR);
    d->SetSamplerState(0,D3DSAMP_MIPFILTER,D3DTEXF_NONE);
    d->SetSamplerState(0,D3DSAMP_ADDRESSU,D3DTADDRESS_CLAMP);
    d->SetSamplerState(0,D3DSAMP_ADDRESSV,D3DTADDRESS_CLAMP);
    d->SetRenderState(D3DRS_ALPHABLENDENABLE,TRUE);
    d->SetRenderState(D3DRS_BLENDOP,D3DBLENDOP_ADD);
    d->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_SRCALPHA);
    d->SetRenderState(D3DRS_DESTBLEND,D3DBLEND_INVSRCALPHA);
    d->SetRenderState(D3DRS_ZENABLE,FALSE);
    d->SetRenderState(D3DRS_ZWRITEENABLE,FALSE);
    d->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE);
    d->SetRenderState(D3DRS_FOGENABLE,FALSE);
    d->SetRenderState(D3DRS_SCISSORTESTENABLE,FALSE);
    d->SetRenderState(D3DRS_STENCILENABLE,FALSE);
    d->SetRenderState(D3DRS_ALPHATESTENABLE,FALSE);
    d->SetRenderState(D3DRS_COLORWRITEENABLE,15);
    d->SetRenderState(D3DRS_SRGBWRITEENABLE,FALSE);
    struct OverlayVertex{float x,y,z,rhw,u,v;};
    if(nativeSkin && !chrome.empty()){
        d->SetTexture(0,nativeSkin);
        static std::vector<OverlayVertex> batch;
        batch.clear();
        batch.reserve(chrome.size()*6);
        for(const auto& piece:chrome){
            const auto p=piece.position,a=piece.atlas;
            const auto start=layout.display({float(p.x),float(p.y)});
            const float sx=start.x-.5f,sy=start.y-.5f;
            const float ex=sx+p.w*layout.scale,ey=sy+p.h*layout.scale;
            const float u0=(a.x+.5f)/1024.f,v0=(a.y+.5f)/1024.f;
            const float u1=(a.x+a.w-.5f)/1024.f,v1=(a.y+a.h-.5f)/1024.f;
            const OverlayVertex topLeft{sx,sy,0,1,u0,v0},topRight{ex,sy,0,1,u1,v0};
            const OverlayVertex bottomLeft{sx,ey,0,1,u0,v1},bottomRight{ex,ey,0,1,u1,v1};
            batch.insert(batch.end(),{topLeft,topRight,bottomLeft,bottomLeft,topRight,bottomRight});
        }
        d->DrawPrimitiveUP(D3DPT_TRIANGLELIST,UINT(batch.size()/3),batch.data(),sizeof(OverlayVertex));
    }
    const auto sprite=[&](IDirect3DTexture9* image,Rect rect){
        if(!image || !rect.w)return;
        const auto origin=layout.display({float(rect.x),float(rect.y)});
        const float x=origin.x-.5f,y=origin.y-.5f;
        const float endX=x+rect.w*layout.scale,endY=y+rect.h*layout.scale;
        const OverlayVertex portrait[]={{x,y,0,1,0,0},{endX,y,0,1,1,0},{x,endY,0,1,0,1},{endX,endY,0,1,1,1}};
        d->SetTexture(0,image);
        d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP,2,portrait,sizeof(OverlayVertex));
    };
    if(shot==SolarShot::Contact){
        sprite(captainPortrait,{171,191,146,146});
        sprite(stevePortrait,{883,188,146,146});
    }
    if(shot==SolarShot::CorePortrait)sprite(stevePortrait,{568,92,280,280});
    sprite(stevePortrait,radioPortrait);
    d->SetTexture(0,texture);
    const float x=layout.x-.5f,y=layout.y-.5f,x2=x+canvasWidth*layout.scale,y2=y+canvasHeight*layout.scale;
    const OverlayVertex quad[]={{x,y,0,1,0,0},{x2,y,0,1,1,0},{x,y2,0,1,0,1},{x2,y2,0,1,1,1}};
    const HRESULT result=d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP,2,quad,sizeof(OverlayVertex));
    if(universeView){
        const bool species=!universeView->staffPending && universeView->overlay==UniverseOverlay::PlanetInventory &&
            inventorySpeciesRows(universeView->inventoryTab);
        for(size_t i=0;i<inventoryPortraits.size();++i){
            auto& portrait=inventoryPortraits[i];
            const auto key=species?universeView->inventory[i].artwork:UniverseView::InventoryArtwork{};
            if(!(key==portrait.key)){
                if(portrait.image)portrait.image->Release();
                portrait={key,loadCreationPortrait(d,key.instance,key.group,key.modelGroup)};
            }
            D3DSURFACE_DESC image{};
            if(!portrait.image || FAILED(portrait.image->GetLevelDesc(0,&image)))continue;
            const auto box=inventoryArtwork(i);
            const auto edge=std::max(image.Width,image.Height);
            if(!edge)continue;
            const int w=int(image.Width*box.w/edge),h=int(image.Height*box.h/edge);
            sprite(portrait.image,{box.x+(box.w-w)/2,box.y+(box.h-h)/2,w,h});
        }
    }
    state->Apply();state->Release();
    return SUCCEEDED(result);
}
bool drawHud(IDirect3DDevice9* d,const living::World& world,const season::Game& game,const Orbit& orbit,
             Region region,int introStep,bool show,ScreenPoint pointer,bool pointerDown,const CourseMap& map,bool directFlight){
    if(!show)return true;
    if(!d || !configureTexture(d))return false;
    const Layout layout(orbit);
    const auto now=GetTickCount64();
    const bool mapChanged=map.open!=lastMapOpen || (map.open && map.rotation!=lastMapRotation);
    if(!lastUpload || lastEditor || lastFlight || lastSolar || mapChanged || pointerDown!=lastPointerDown || now-lastUpload>=46){
        canvas->clear();
        chrome.clear();
        radioPortrait={};
        if(introStep>=0)drawIntro(*canvas,introStep,game.view().evolution,{layout.local(pointer),pointerDown},directFlight);
        else if(map.open)drawCourseMap(*canvas,game,map,{layout.local(pointer),pointerDown});
        else drawGame(*canvas,world,game,orbit,region,layout,{layout.local(pointer),pointerDown},map);
        if(!publishTexture())return false;
        lastUpload=now;
        lastEditor=false;
        lastFlight=false;
        lastSolar=false;
        lastPointerDown=pointerDown;
        lastMapOpen=map.open;
        lastMapRotation=map.rotation;
    }
    return drawOverlay(d,layout);
}
bool drawFlightHud(IDirect3DDevice9* d,const Orbit& orbit,const Flight& flight,ScreenPoint pointer,bool pointerDown,bool saveFailed){
    if(!d || !configureTexture(d))return false;
    static Phase lastPhase=Phase::CatchShip;
    static Organ lastOrgan=Organ::None;
    static Star lastStar=Star::None;
    static FlightControl lastHover=FlightControl::None;
    static bool lastSaveFailed=false,lastCanRescue=false;
    const Layout layout(orbit);
    const auto now=GetTickCount64();
    const auto hover=flightHit(orbit,flight,pointer);
    const auto phase=flight.phase();
    const auto organ=flight.organ();
    const auto star=flight.star();
    const bool canRescue=flight.canRescue();
    const bool moving=phase!=Phase::Evolve && phase!=Phase::Rescued;
    if(!lastUpload || !lastFlight || phase!=lastPhase || organ!=lastOrgan || star!=lastStar || hover!=lastHover ||
       saveFailed!=lastSaveFailed || canRescue!=lastCanRescue || pointerDown!=lastPointerDown || (moving && now-lastUpload>=32)){
        canvas->clear();
        chrome.clear();
        radioPortrait={};
        drawFlight(*canvas,flight,{layout.local(pointer),pointerDown},saveFailed);
        if(!publishTexture()){
            lastUpload=0;
            return false;
        }
        lastUpload=now;
        lastEditor=false;
        lastFlight=true;
        lastSolar=false;
        lastPointerDown=pointerDown;
        lastPhase=phase;
        lastOrgan=organ;
        lastStar=star;
        lastHover=hover;
        lastSaveFailed=saveFailed;
        lastCanRescue=canRescue;
    }
    return drawOverlay(d,layout);
}
ScreenPoint solarSteveLocal(const Orbit& orbit,ScreenPoint pointer){
    return Layout(orbit).local(pointer);
}
static void steveDialogue(Canvas& c,const wchar_t* hint,native_solar::SteveView view){
    constexpr const wchar_t* answers[]={L"Что я смогу делать?",L"Что станет с моим телом?",
                                       L"Я готов.",L"Я пока останусь здесь."};
    const auto text=[&](Rect r,const wchar_t* value,bool centered,bool wrap,bool dim){
        const auto old=SelectObject(c.dc,c.fonts[3]);
        const UINT flags=DT_NOPREFIX|(centered?DT_CENTER:0)|(wrap?DT_WORDBREAK:DT_SINGLELINE|DT_VCENTER);
        SetTextColor(c.dc,RGB(4,9,17));
        for(int dy=-2;dy<=2;dy+=2)for(int dx=-2;dx<=2;dx+=2){
            RECT edge{r.x+dx,r.y+dy,r.x+r.w+dx,r.y+r.h+dy};
            DrawTextW(c.dc,value,-1,&edge,flags);
        }
        SetTextColor(c.dc,dim?RGB(166,187,196):RGB(255,255,255));
        RECT face{r.x,r.y,r.x+r.w,r.y+r.h};
        DrawTextW(c.dc,value,-1,&face,flags);
        SelectObject(c.dc,old);
    };
    if(!view.choice)text({80,483,1040,105},hint,true,true,false);
    for(int i=0;i<(view.choice?int(std::size(answers)):1);++i){
        const auto r=native_solar::steveRect(view.choice,i);
        const bool hot=view.hovered==i,down=hot && view.pressed==i;
        const bool visited=view.choice && ((i==0 && view.worldsAsked) || (i==1 && view.bodyAsked));
        const int y=r.y+(down?3:0),h=r.h-(down?3:0);
        const auto rim=hot?RGB(144,255,255):RGB(78,151,178);
        c.rounded({r.x,y,r.w,h},hot?RGB(17,214,215):RGB(29,85,108),rim,h);
        // Follow the curved rim with a narrow reflection and a softer lower glow.
        const float radius=(h-4)*.5f;
        for(int row=2;row<h-2;++row){
            const float dy=row+.5f-h*.5f;
            const int inset=int(h*.5f-std::sqrt(radius*radius-dy*dy)+.5f);
            const float t=dy/radius;
            // t runs from -1 at the top to +1 at the bottom. Keep the highlight
            // just inside the upper rim and flatten it when pressed.
            constexpr float highlightCenter = -.81f;
            constexpr float highlightFalloff = 55.f;
            const float offset = t - highlightCenter;
            const float shine = down ? 0.f : std::exp(-highlightFalloff * offset * offset);
            const float glow=t*t*(down?.35f:1.f);
            const auto color=hot?RGB(3+132*shine,126+70*glow+64*shine,142+62*glow+58*shine):
                                 RGB(6+89*shine,38+36*glow+77*shine,59+39*glow+75*shine);
            c.line(r.x+inset,y+row,r.x+r.w-inset,y+row,color);
        }
        if(view.choice){
            const int cy=y+h/2;
            c.rounded({r.x+13,cy-12,24,24},RGB(16,102,142),RGB(7,33,61),24);
            c.rounded({r.x+17,cy-10,14,8},RGB(167,237,255),rim,8);
        }
        const int inset=view.choice?61:0;
        text({r.x+inset,y,r.w-inset,h},view.choice?answers[i]:L"Продолжить",!view.choice,false,visited && !hot);
    }
}
bool drawSolarHud(IDirect3DDevice9* d,const Orbit& orbit,const wchar_t* goal,const wchar_t* hint,const wchar_t* controls,
                  bool radio,int progress,bool cover,SolarShot shot,native_solar::SteveView steve){
    if(!d || !configureTexture(d))return false;
    if(shot==SolarShot::Contact && !prologueArtAttempted){
        captainPortrait=loadCaptainPortrait(d);
        prologueArtAttempted=true;
    }
    const Layout layout(orbit);
    static std::wstring lastGoal,lastHint,lastControls;
    static bool lastRadio=false,lastCover=false;
    static SolarShot lastShot=SolarShot::None;
    static native_solar::SteveView lastSteve{};
    const bool core=shot==SolarShot::Core || shot==SolarShot::CorePortrait;
    const bool dialogueChanged=core && (steve.choice!=lastSteve.choice || steve.hovered!=lastSteve.hovered ||
        steve.pressed!=lastSteve.pressed || steve.worldsAsked!=lastSteve.worldsAsked || steve.bodyAsked!=lastSteve.bodyAsked);
    static int lastProgress=-1;
    if(!lastUpload || !lastSolar || lastGoal!=goal || lastHint!=hint || lastControls!=controls ||
       lastRadio!=radio || lastProgress!=progress || lastCover!=cover || lastShot!=shot || dialogueChanged){
        canvas->clear();
        chrome.clear();
        radioPortrait={};
        if(core){
            steveDialogue(*canvas,hint,steve);
        }else if(shot==SolarShot::Approach){
            canvas->label({60,517,1080,70},hint,3,RGB(255,255,255),true,true);
            canvas->label({300,613,600,30},controls,1,pale,false,true);
        }else if(shot==SolarShot::Organs){
            canvas->label({295,53,610,39},goal,3,ink,false,true);
            canvas->label({305,98,590,51},hint,1,pale,true,true);
            constexpr const wchar_t* names[]={L"1  ·  Чувствительные глаза",L"2  ·  Атмосферная мембрана"};
            constexpr const wchar_t* uses[]={L"Находят безопасный путь между вспышками",L"Прикрывает корабль от солнечных волн"};
            for(int i=0;i<2;++i){
                const auto card=solarOrgans[i];
                workshopPanel(*canvas,card);
                if(progress==i+1)native(*canvas,{card.x+18,card.y+5,card.w-36,7},blueStrip);
                canvas->label({card.x+16,card.y+20,card.w-32,29},names[i],2,ink,false,true);
                canvas->label({card.x+16,card.y+56,card.w-32,36},uses[i],1,pale,true,true);
            }
            if(progress>0){
                workshopPanel(*canvas,solarGrow);
                canvas->label({solarGrow.x,solarGrow.y+7,solarGrow.w,24},L"Вырасти орган  ·  Enter",1,ink,false,true);
            }
        }else if(shot==SolarShot::Refine){
            workshopPanel(*canvas,solarRefinement);
            canvas->label({394,505,412,30},goal,2,ink,false,true);
            canvas->label({394,542,412,44},hint,1,pale,true,true);
        }else if(shot==SolarShot::StarRoutes){
            canvas->label({268,478,664,29},L"Куда лететь дальше?",2,ink,false,true);
            const wchar_t* names[]={goal,hint};
            const wchar_t* tasks[]={L"Найти сигнал поселения",L"Исследовать спутник"};
            for(int i=0;i<2;++i){
                if(!*names[i])continue;
                const auto card=solarStarRoutes[i];
                workshopPanel(*canvas,card);
                native(*canvas,{card.x+13,card.y+14,32,32},blueDisc);
                canvas->label({card.x+13,card.y+20,32,22},i==0?L"1":L"2",0,ink,false,true);
                canvas->label({card.x+55,card.y+15,card.w-68,25},names[i],2,ink);
                canvas->label({card.x+55,card.y+47,card.w-68,22},tasks[i],1,pale);
            }
            if(!*goal && !*hint)
                canvas->label({268,553,664,26},L"Экипаж не нашёл доступных звёзд.",1,pale,false,true);
        }else if(shot==SolarShot::Chart){
            canvas->label({300,96,600,43},L"Выбери следующую звезду",3,ink,false,true);
            canvas->label({*hint?215:455,354,290,36},goal,2,ink,false,true);
            if(*hint)canvas->label({695,354,290,36},hint,2,ink,false,true);
            canvas->label({455,498,290,30},L"Текущая система",0,pale,false,true);
        }else if(shot!=SolarShot::None){
            const auto speaker=shot==SolarShot::Contact?
                L"СТИВ · ЦЕНТР ГАЛАКТИКИ":
                shot==SolarShot::Fall?L"КАПИТАН · БОРТОВОЙ ЖУРНАЛ":shot==SolarShot::Travel?L"ПОСЛЕ ЭТАПА «КОСМОС»":L"ПРОБУЖДЕНИЕ";
            if(shot==SolarShot::Contact)transmission(*canvas,{220,420,760,156},speaker,goal,hint,personIcon);
            else{
                constexpr Rect subtitle{257,496,686,104};
                workshopPanel(*canvas,subtitle);
                canvas->label({274,503,652,19},speaker,0,pale);
                canvas->label({274,524,652,25},goal,2,ink);
                canvas->label({274,550,652,44},hint,1,ink,true);
            }
            if(shot==SolarShot::Contact){
                workshopPanel(*canvas,{154,176,180,196});
                native(*canvas,{171,338,146,23},plaque);
                canvas->label({171,340,146,19},L"КАПИТАН",0,pale,false,true);
                workshopPanel(*canvas,{866,176,180,196});
                native(*canvas,{883,338,146,23},plaque);
                canvas->label({883,340,146,19},L"СТИВ",0,pale,false,true);
            }
        }else if(radio)transmission(*canvas,cover?Rect{312,248,576,154}:Rect{22,20,510,143},
                                   cover?L"ПРОЛОГ":L"СТИВ · СВЯЗЬ",goal,hint,personIcon,false,!cover);
        else{
            workshopPanel(*canvas,{22,20,470,progress<0?111:128});
            canvas->label({38,29,438,21},shot==SolarShot::UniverseTransition?L"ВСЕЛЕННАЯ":L"ЖИВАЯ ПЛАНЕТА",0,pale);
            canvas->label({38,50,438,28},goal,2,ink);
            canvas->label({38,80,438,44},hint,1,ink,true);
        }
        if(!core && progress>=0 && shot!=SolarShot::Organs){
            constexpr Rect charge{38,129,438,9};
            native(*canvas,charge,grayStrip);
            const int filled=charge.w*std::clamp(progress,0,100)/100;
            if(filled>0)native(*canvas,{charge.x,charge.y,filled,charge.h},blueStrip);
        }
        if(!core && shot!=SolarShot::Approach && *controls){
            native(*canvas,{313,627,574,34},plaque);
            canvas->label({325,634,550,19},controls,0,pale,false,true);
        }
        if(!publishTexture()){lastUpload=0;return false;}
        lastUpload=GetTickCount64();
        lastGoal=goal;
        lastHint=hint;
        lastControls=controls;
        lastRadio=radio;
        lastProgress=progress;
        lastCover=cover;
        lastShot=shot;
        lastSteve=steve;
        lastEditor=false;
        lastFlight=false;
        lastSolar=true;
    }
    if(cover)d->Clear(0,nullptr,D3DCLEAR_TARGET,D3DCOLOR_XRGB(10,17,35),1.f,0);
    return drawOverlay(d,layout,shot);
}
namespace {
constexpr UniverseButton universeButtons[]{
    {UniverseAction::Toggle,{1021,28,153,27},L"Меню"},
    {UniverseAction::Previous,{864,103,39,31},L"‹"},
    {UniverseAction::Next,{1127,103,39,31},L"›"},
    {UniverseAction::EditSpecies,{864,275,145,30},L"Выбрать вид"},
    {UniverseAction::Seed,{1021,275,145,30},L"Заселить"},
    {UniverseAction::ObserveOcean,{1021,538,145,28},L"В океан"},
    {UniverseAction::Settlement,{864,275,302,30},L"К поселению"},
    {UniverseAction::Play,{864,422,302,30},L"Продолжить время"},
    {UniverseAction::Observe,{864,461,145,31},L""},
    {UniverseAction::Scale,{1021,461,145,31},L""},
    {UniverseAction::SowCell,{864,538,145,28},L"Посеять клетки"},
    {UniverseAction::NewGalaxy,{864,528,302,31},L"Создать галактику"},
    {UniverseAction::Terraform,{864,507,302,23},L"Терраформирование"},
    {UniverseAction::Cool,{864,163,49,31},L"−"},
    {UniverseAction::Warm,{1117,163,49,31},L"+"},
    {UniverseAction::ThinAir,{864,218,49,31},L"−"},
    {UniverseAction::ThickenAir,{1117,218,49,31},L"+"},
    {UniverseAction::Drain,{864,273,49,31},L"−"},
    {UniverseAction::AddWater,{1117,273,49,31},L"+"},
    {UniverseAction::StaffOfLife,{864,538,145,28},L"Посох Жизни"},
    {UniverseAction::PlanetBuster,{1021,538,145,28},L"Уничтожить"},
    {UniverseAction::Summary,{864,275,302,30},L"Сводка"},
    {UniverseAction::FreeCamera,{864,538,145,28},L""},
    {UniverseAction::NewPlanet,{864,578,145,28},L"Создать планету"},
    {UniverseAction::EditObserved,{864,578,145,28},L"Редактировать"},
    {UniverseAction::SaveCampaign,{1021,578,145,28},L"Сохранить"},
    {UniverseAction::PlanetInventory,{864,613,302,30},L"Состав планеты"}
};
constexpr Rect universeTab{1020,26,155,31}, universePanel{842,17,340,638};
constexpr Rect staffPanel{859,17,323,174};
int microscopeStatusTop(const UniverseView& view){return view.enabled[size_t(UniverseAction::EditObserved)]?289:255;}
Rect microscopePanel(const UniverseView& view){
    return {859,17,323,microscopeStatusTop(view)+(view.actionStatus.empty()?12:48)-17};
}
constexpr Rect logisticsPanel{21,479,625,100};
constexpr Rect sceneReport(bool microscope){return {21,microscope?548:590,625,65};}
// A report row only fits one line. Shorten the subject before the population change and cause.
void sceneLine(Canvas& c,Rect box,const std::wstring& text,COLORREF color){
    if(text.empty())return;
    auto split=text.find(L" · ");
    if(split!=std::wstring::npos){
        auto old=SelectObject(c.dc,c.fonts[0]);
        RECT full{};
        constexpr UINT measure=DT_SINGLELINE|DT_NOPREFIX|DT_CALCRECT;
        int nameWidth=0;
        if(DrawTextW(c.dc,text.c_str(),-1,&full,measure) && full.right>box.w){
            // Names can contain the delimiter too. Keep the longest suffix that fits.
            constexpr int minimumNameWidth=30;
            while(split!=std::wstring::npos){
                RECT suffix{};
                if(!DrawTextW(c.dc,text.c_str()+split,-1,&suffix,measure))break;
                if(suffix.right+minimumNameWidth<=box.w){
                    nameWidth=box.w-suffix.right;
                    break;
                }
                split=text.find(L" · ",split+1);
            }
        }
        SelectObject(c.dc,old);
        if(nameWidth){
            c.label({box.x,box.y,nameWidth,box.h},text.substr(0,split).c_str(),0,color);
            c.label({box.x+nameWidth,box.y,box.w-nameWidth,box.h},text.c_str()+split,0,color);
            return;
        }
    }
    c.label(box,text.c_str(),0,color);
}
void sceneReports(Canvas& c,Rect report,const UniverseView& view,COLORREF ink,COLORREF gold){
    const Rect top{35,report.y+7,595,26};
    // Watched population events start with a name. Keep ordinary action notices intact.
    if(view.microscope || view.sceneEvent==view.deathReport)
        sceneLine(c,top,view.sceneEvent,ink);
    else if(!view.sceneEvent.empty())c.label(top,view.sceneEvent.c_str(),0,ink);
    if(view.hasSeparateDeathReport())
        sceneLine(c,{35,report.y+33,595,26},view.deathReport,gold);
}
constexpr UniverseButton microscopeButtons[]{
    {UniverseAction::Toggle,{1053,29,111,26},L"Меню"},
    {UniverseAction::Play,{875,187,83,28},L"Продолжить"},
    {UniverseAction::SaveCampaign,{963,187,92,28},L"Сохранить"},
    {UniverseAction::Scale,{1060,187,104,28},L"На орбиту"},
    {UniverseAction::Observe,{875,221,289,28},L"К поверхности"},
    {UniverseAction::EditObserved,{875,255,289,28},L"Редактировать"}
};
std::array<UniverseButton,4> universeMenu(bool inventory){
    return {{
    {UniverseAction::Toggle,{443,213,314,44},L"Продолжить"},
    {UniverseAction::History,{443,265,314,44},L"История"},
    {UniverseAction::PlanetInventory,{443,317,314,44},L"Состав планеты"},
    {UniverseAction::LeaveStage,{443,inventory?382:330,314,44},L"В главное меню"}
    }};
}
constexpr UniverseButton resumeGame{UniverseAction::Toggle,{443,350,314,44},L"Продолжить"};
constexpr UniverseButton cancelExit{UniverseAction::Toggle,{443,350,314,44},L"Отмена"};
struct SaveDialog {
    const wchar_t* heading;
    const wchar_t* message;
    UniverseButton primary;
    const UniverseButton* secondary;
};
SaveDialog saveDialog(const UniverseView& view){
    constexpr Rect row{443,298,314,44};
    using Action=UniverseAction;
    using Overlay=UniverseOverlay;
    switch(view.overlay){
    case Overlay::ConfirmExit:
        if(view.readOnly)return {L"Запись отключена",L"Мир не удалось прочитать. Изменения будут потеряны.",
            {Action::LeaveStage,row,L"Выйти без записи"},&cancelExit};
        return {L"В главное меню",L"Сохранить Вселенную и выйти?",
            {Action::LeaveStage,row,L"Сохранить и выйти"},&cancelExit};
    case Overlay::Saving:case Overlay::SavingExit:
        return {L"Сохраняем Вселенную…",L"Дождитесь окончания записи.",{},nullptr};
    case Overlay::Saved:
        return {L"Вселенная сохранена",L"Можно продолжить игру.",resumeGame,nullptr};
    case Overlay::SaveFailed:case Overlay::ExitFailed:
        return {L"Запись не удалась",view.saveError.c_str(),
            {view.overlay==Overlay::ExitFailed?Action::LeaveStage:Action::SaveCampaign,row,
             view.overlay==Overlay::ExitFailed?L"Повторить и выйти":L"Повторить запись"},&resumeGame};
    default:return {};
    }
}
// All contours stay inside the shared 1200 x 680 HUD canvas.
void enamel(Canvas& c,Rect r,int radius,COLORREF rim,COLORREF light,COLORREF deep){
    c.rounded(r,deep,rim,2*radius);
    const auto brush=SelectObject(c.dc,GetStockObject(DC_BRUSH));
    for(int y=2;y<r.h-2;++y){
        const int dy=std::max(0,radius-std::min(y,r.h-1-y));
        const int inset=radius+1-int(std::sqrt(float((radius-1)*(radius-1)-dy*dy)));
        const float t=float(y)/r.h;
        const float glow=t<.45f?1.f-t*1.85f:.06f+(t-.45f)*.85f;
        const auto channel=[glow](int a,int b){return int(b+(a-b)*glow);};
        SetDCBrushColor(c.dc,RGB(channel(GetRValue(light),GetRValue(deep)),
            channel(GetGValue(light),GetGValue(deep)),channel(GetBValue(light),GetBValue(deep))));
        PatBlt(c.dc,r.x+inset,r.y+y,r.w-2*inset,1,PATCOPY);
    }
    SelectObject(c.dc,brush);
}
void mapText(Canvas& c,Rect r,const std::wstring& text,int font){
    auto old=SelectObject(c.dc,c.mapFonts[font]?c.mapFonts[font]:c.fonts[font]);
    auto draw=[&](int dx,int dy){
        RECT bounds{r.x+dx,r.y+dy,r.x+r.w+dx,r.y+r.h+dy};
        DrawTextW(c.dc,text.c_str(),-1,&bounds,DT_CENTER|DT_SINGLELINE|DT_NOPREFIX|DT_END_ELLIPSIS);
    };
    SetTextColor(c.dc,RGB(1,5,11));
    for(int dx=-2;dx<=2;++dx)for(int dy=-2;dy<=2;++dy)
        if(dx*dx+dy*dy<=4)draw(dx,dy);
    SetTextColor(c.dc,RGB(255,255,255));
    draw(0,0);
    SelectObject(c.dc,old);
}
void drawMapMarker(Canvas& c,ScreenPoint point,const std::wstring& name,bool chosen,bool showLabel){
    if(name.empty() || !showLabel)return;
    const bool outside=point.x<0 || point.x>=mapWidth || point.y<0 || point.y>=mapHeight;
    if(outside && chosen)return;
    const int x=outside?mapWidth/2:int(point.x),y=outside?0:int(point.y);
    const int width=std::clamp(int(name.size())*9+23,87,265);
    const int left=std::clamp(x+11-width/2,4,mapWidth-width-4);
    const bool above=y>140;
    const int top=above?y-68:std::max(76,y+44);
    if(chosen && mapSheet.pixels && above && left==x+11-width/2){
        GdiFlush();
        for(int row=0;row<50;++row)for(int col=0;col<width;++col){
            const int sx=col<14?397+col:col>=width-14?484+col-width:420;
            int source=row>=20 && std::abs(col-width/2)<11?440+col-width/2:sx;
            if(row>=24 && (std::abs(col-width/2)>=11 || (row>=39 && source<432+ (49-row)/3)))continue;
            if(row>=4 && row<20 && col>=12 && col<width-12)source=408;
            const auto pixel=mapSheet.sample(source,310+row);
            if((pixel>>16&255)>15)c.data[(top+row)*canvasWidth+left+col]=pixel;
        }
        mapText(c,{left+4,top+2,width-8,19},name,0);
        return;
    }
    const auto color=chosen?RGB(255,202,54):RGB(102,235,255);
    if(!outside){
        const int base=std::clamp(x+12,left+8,left+width-8);
        const int edge=top+(above?22:0);
        c.shape({{base-5,edge},{x,y+(above?-20:20)},{base+5,edge}},shade,color);
    }
    enamel(c,{left,top,width,23},11,color,chosen?RGB(137,97,14):RGB(35,126,158),shade);
    mapText(c,{left+4,top+3,width-8,19},name,0);
}
void drawMapFrame(Canvas& c,const UniverseView& view){
    GdiFlush();
    const auto* edge=mapSheet.edge(view.universe);
    for(int x=0;x<mapWidth;++x){
        const int sx=MapSheet::dockSource(x,view.universe);
        for(int y=edge[x];y<mapHeight;++y){
            const int offset=mapSheet.universeEdge[sx]-edge[x];
            const int sy=y+offset*(mapHeight-y)/(mapHeight-edge[x]);
            c.data[y*canvasWidth+x]=mapSheet.sample(sx,sy);
        }
    }
    // Only the plaque, counters and circular controls are sampled. Keep the sky and live values out.
    const auto counts=mapCounterBounds(view);
    for(int y=6;y<70;++y)for(int start:{10,counts.x})for(int dest=start;dest<(start==10?275:1129);++dest){
        const int x=dest<counts.x || dest>=825?dest:std::min(824,807+dest-counts.x);
        const bool navigator=(x-42)*(x-42)+(y-38)*(y-38)<=32*32 ||
            (x>=42 && (x-std::min(x,250))*(x-std::min(x,250))+(y-37)*(y-37)<=24*24);
        const int u=x-std::clamp(x,828,1005),v=y-std::clamp(y,30,40);
        const int dx=x-(x<1081?1057:1106),dy=y-34;
        if(!navigator && u*u+v*v>21*21 && dx*dx+dy*dy>21*21)continue;
        int sx=x;
        if(x>=120 && x<223 && y>=21 && y<=50)sx=116;
        if(x>=825 && x<1009 && y>=14 && y<=55)sx=822;
        c.data[y*canvasWidth+dest]=mapSheet.sample(sx,y);
    }
}
void mapPlayIcon(Canvas& c){
    // Retain the glass socket and reuse the forward arrow from the navigator.
    for(int y=-12;y<=12;++y)for(int x=-10;x<=10;++x){
        const auto arrow=mapSheet.sample(246+x,35+y);
        auto& pixel=c.data[(606+y)*canvasWidth+37+x];
        if(std::abs(x)<=8 && std::abs(y)<=10)pixel=mapSheet.sample(37,606+y);
        if((arrow>>16&255)>40)pixel=arrow;
    }
}
void mapActionState(Canvas& c,UniverseAction action,Rect r,bool enabled,bool hot,bool pressed){
    using A=UniverseAction;
    const bool large=mapLarge(action);
    const bool original=action==A::Scale;
    if(!original && enabled && !hot)return;
    GdiFlush();
    const auto socket=mapFace(action,r);
    if(enabled && (action==A::Previous || action==A::Next)){
        // Leave the highlights on the glass navigator untouched.
        for(int y=24;y<=46;++y)for(int x=socket.cx-10;x<=socket.cx+10;++x){
            auto& pixel=c.data[y*canvasWidth+x];
            if((pixel>>16&255)<60)continue;
            const auto tint=[&](int shift,unsigned target){
                const unsigned value=pixel>>shift&255;
                return ((value+target)/2)<<shift;
            };
            pixel=pressed?tint(16,210)|tint(8,128)|tint(0,30):tint(16,255)|tint(8,220)|tint(0,80);
        }
        return;
    }
    for(int y=r.y;y<r.y+r.h;++y)for(int x=r.x;x<r.x+r.w;++x){
        auto& pixel=c.data[y*canvasWidth+x];
        const float distance=std::sqrt(socket.squaredDistance({float(x),float(y)}));
        const bool face=(!large || y<591) && distance<1.14f;
        if(face && original && (!enabled || !hot) && distance>.82f){
            // The supplied Open socket is already selected. Borrow only the idle rim.
            const unsigned idle=mapSheet.sample(x+188,y+1);
            const float mix=std::clamp(std::min((distance-.82f)*15,(1.14f-distance)*18),0.f,1.f);
            const auto blend=[&](int shift){
                return unsigned((idle>>shift&255)*mix+(pixel>>shift&255)*(1-mix))<<shift;
            };
            pixel=blend(16)|blend(8)|blend(0);
        }
        if(face && enabled && hot && !original){
            const float delta=std::abs(distance-1)*socket.ry;
            const float glow=std::clamp(1.f-delta/6,0.f,1.f);
            const float core=std::clamp(1.8f-delta,0.f,1.f);
            const auto channel=[&](int shift,float goldValue,float bright){
                const float base=float(pixel>>shift&255);
                const float lit=base+(goldValue-base)*glow*glow;
                return unsigned(lit+(bright-lit)*core)<<shift;
            };
            pixel=channel(16,255,255)|channel(8,115,235)|channel(0,0,65);
        }
        if(!face && !(large && y>=591))continue;
        if(!enabled){
            const unsigned gray=((pixel>>16&255)+(pixel>>8&255)+(pixel&255))/5;
            pixel=(gray<<16)|(gray<<8)|(gray+20);
        }else if(pressed)pixel=((pixel&0xfcfcfc)>>2)*3;
    }
}
void mapPlaque(Canvas& c,int left,int top,int width){
    GdiFlush();
    for(int y=0;y<48;++y)for(int x=0;x<width;++x){
        const int edge=std::min(x,width-1-x);
        const auto pixel=mapSheet.sample(edge<((y<10 || y>37)?24:16)?273-edge:116,13+y);
        if((pixel&255)>40)c.data[(top+y)*canvasWidth+left+x]=pixel;
    }
}
void drawMapBack(Canvas& c,Rect r,bool hot,bool pressed){
    mapPlaque(c,r.x,r.y,r.w);
    for(int y=0;y<24;++y)for(int x=0;x<20;++x){
        const auto pixel=mapSheet.sample(85+x,24+y);
        if((pixel>>16&255)>55)c.data[(r.y+y+12)*canvasWidth+r.x+14+x]=pixel;
    }
    mapText(c,{r.x+33,r.y+12,r.w-42,25},L"Назад",2);
    if(!hot)return;
    GdiFlush();
    for(int y=r.y;y<r.y+r.h;++y)for(int x=r.x;x<r.x+r.w;++x){
        auto& pixel=c.data[y*canvasWidth+x];
        const int dx=x-std::clamp(x,r.x+24,r.x+r.w-24),dy=y-r.y-24;
        const int distanceSquared=dx*dx+dy*dy;
        // Outside the glass capsule the pixel belongs to the dock underneath.
        if(!pixel || distanceSquared>24*24)continue;
        if(pressed)pixel=((pixel&0xfcfcfc)>>2)*3;
        else{
            if(distanceSquared>=21*21){
                const unsigned light=pixel&255;
                pixel=(light<<16)|((light*4/5)<<8)|(light/4);
            }
        }
    }
}
// Downsample only the dock. The marker and its label stay in the map's projection.
void compactDock(Canvas& c,std::vector<unsigned>& background){
    GdiFlush();
    for(int y=dockTop;y<mapHeight;++y)for(int x=0;x<mapWidth;++x){
        const auto p=dockPoint({float(x)+.5f,float(y)+.5f});
        if(p.y<dockTop+.5f)continue;
        const float sx=std::max(0.f,p.x-.5f),sy=p.y-.5f;
        const int x0=int(sx),y0=int(sy);
        const auto* row=c.data+y0*canvasWidth;
        const auto* next=y0+1<mapHeight?row+canvasWidth:row;
        const unsigned a=row[x0],b=row[x0+1],d=next[x0],e=next[x0+1];
        if(!(a|b|d|e))continue;
        const float u=sx-x0,v=sy-y0;
        const auto channel=[&](int shift){
            const auto component=[&](unsigned pixel){return float(pixel>>shift&255);};
            return unsigned(.5f+(1-v)*((1-u)*component(a)+u*component(b))+
                            v*((1-u)*component(d)+u*component(e)))<<shift;
        };
        background[(y-dockTop)*canvasWidth+x]=channel(16)|channel(8)|channel(0);
    }
    std::copy(background.begin(),background.end(),c.data+dockTop*canvasWidth);
}
void mapHint(Canvas& c,Rect box,const wchar_t* text){
    GdiFlush();
    auto old=SelectObject(c.dc,c.mapFonts[1]?c.mapFonts[1]:c.fonts[1]);
    RECT size{};
    DrawTextW(c.dc,text,-1,&size,DT_CALCRECT|DT_SINGLELINE|DT_NOPREFIX);
    SelectObject(c.dc,old);
    const int width=std::clamp(int(size.right)+42,140,mapWidth-16);
    const int left=std::clamp(box.x+box.w/2-width/2,8,mapWidth-width-8);
    const int top=box.y+6;
    mapPlaque(c,left,top,width);
    mapText(c,{left+12,top+14,width-24,23},text,1);
}
// Keep the navigator's glass highlights at their original thickness on tall dialogs.
void glassPanel(Canvas& c,Rect r,bool hot=false,bool pressed=false){
    GdiFlush();
    constexpr int cap=22;
    for(int y=0;y<r.h;++y){
        const int row=y<cap?y:y>=r.h-cap?48-r.h+y:24;
        for(int x=0;x<r.w;++x){
            const int edge=std::min(x,r.w-1-x);
            const int dx=std::max(0,cap-edge),dy=std::max(0,cap-std::min(y,r.h-1-y));
            const float inset=cap-std::sqrt(float(dx*dx+dy*dy));
            if(inset<0)continue;
            const unsigned base=mapSheet.pixels?mapSheet.sample(edge<((row<10 || row>37)?24:16)?273-edge:116,13+row):0x103656;
            auto& dst=c.data[(r.y+y)*canvasWidth+r.x+x];
            const float rim=std::clamp(2.5f-inset,0.f,1.f);
            const float alpha=std::min(1.f,inset+.5f);
            const unsigned light=hot?0xffc432:0x92dcff;
            const auto channel=[&](int shift){
                const float glass=float(base>>shift&255)*(pressed?.65f:1.f);
                const float color=glass+(float(light>>shift&255)-glass)*rim*(hot?1.f:mapSheet.pixels?.12f:.8f);
                return unsigned(color*alpha+float(dst>>shift&255)*(1-alpha))<<shift;
            };
            dst=channel(16)|channel(8)|channel(0);
        }
    }
}
template<class Control>
void drawMapHud(Canvas& c,const UniverseView& view,const Layout& layout,Control control){
    using A=UniverseAction;
    const auto selected=layout.local(view.chosen.point),hover=layout.local(view.preview.point);
    const bool close=!view.preview.name.empty() && std::abs(selected.x-hover.x)<260 && std::abs(selected.y-hover.y)<130;
    drawMapMarker(c,selected,view.chosen.name,true,!close);
    drawMapMarker(c,hover,view.preview.name,false,true);
    const bool art=mapSheet.pixels;
    const auto counts=mapCounterBounds(view);
    static std::vector<unsigned> background;
    if(art){
        GdiFlush();
        auto* bottom=c.data+dockTop*canvasWidth;
        auto* end=c.data+mapHeight*canvasWidth;
        background.assign(bottom,end);
        std::fill(bottom,end,0u);
        drawMapFrame(c,view);
    }
    else{metal(c,mapName);metal(c,counts);}
    mapText(c,{114,23,114,27},view.title,2);
    mapText(c,{counts.x+10,14,counts.w-20,22},view.location,1);
    mapText(c,{counts.x+10,37,counts.w-20,22},view.species,1);
    for(const auto& b:mapButtons){
        if(!view.shows(b.action) || (!art && b.action==A::MapMedallion))continue;
        const auto a=b.action;
        const bool enabled=view.enabled[size_t(a)],hot=view.hovered==a;
        const auto r=mapBounds(b,view.universe);
        const auto label=a==A::Scale?view.scale.c_str():a==A::SaveCampaign?L"Зап.":a==A::Toggle?L"Меню":
            a==A::Play?(view.playing?L"Ⅱ":L"▶"):b.text;
        const auto face=mapLarge(a)?Rect{r.x,591,r.w,33}:r;
        if(art){
            if(a==A::Play && !view.playing)mapPlayIcon(c);
            if(a==A::Observe)drawMapBack(c,r,hot,hot && view.pressed==a);
            else mapActionState(c,a,r,enabled,hot,hot && view.pressed==a);
        }
        control({a,face,label},enabled);
    }
    if(art)compactDock(c,background);
    if(!view.actionStatus.empty()){
        const auto r=mapNoticeBounds(view);
        glassPanel(c,r);
        const auto old=SelectObject(c.dc,c.fonts[1]);
        // DT_EDITCONTROL also wraps individual names wider than the notice.
        constexpr UINT flags=DT_WORDBREAK|DT_EDITCONTROL|DT_NOPREFIX|DT_CENTER;
        RECT bounds{0,0,r.w-34,0};
        const auto text=view.actionStatus.c_str();
        const int height=DrawTextW(c.dc,text,-1,&bounds,DT_CALCRECT|flags);
        bounds={r.x+17,r.y+std::max(4,(r.h-height)/2),r.x+r.w-17,r.y+r.h-4};
        SetTextColor(c.dc,ink);
        DrawTextW(c.dc,text,-1,&bounds,flags);
        SelectObject(c.dc,old);
    }
}

void pauseChoice(Canvas& c,const UniverseView& view,const UniverseButton& choice,bool primary){
    const bool hot=view.hovered==choice.action;
    const bool pressed=hot && view.pressed==choice.action;
    const auto r=choice.bounds;
    glassPanel(c,r,hot,pressed);
    mapText(c,{r.x+14,r.y+11+(pressed?2:0),r.w-28,28},choice.text,2);
    if(primary && mapSheet.pixels){
        GdiFlush();
        for(int y=0;y<24;++y)for(int x=0;x<20;++x){
            const auto pixel=mapSheet.sample(237+x,24+y);
            if((pixel>>16&255)>55)c.data[(r.y+10+y)*canvasWidth+r.x+18+x]=pixel;
        }
    }
}
void drawPauseWindow(Canvas& c,const UniverseView& view,const SaveDialog& dialog){
    using Overlay=UniverseOverlay;
    const bool menu=view.overlay==Overlay::Menu;
    const bool inventory=view.enabled[size_t(UniverseAction::PlanetInventory)];
    const bool failed=view.overlay==Overlay::SaveFailed || view.overlay==Overlay::ExitFailed || view.readOnly;
    const int top=view.overlay==Overlay::Saved?220:124;
    const int bottom=menu?(inventory?451:399):dialog.primary.text?420:294;
    glassPanel(c,{395,top,410,bottom-top});
    if(mapSheet.pixels){
        // Reuse the pause and save medallions without the surrounding map.
        for(int y=-20;y<=20;++y)for(int x=-20;x<=20;++x){
            if(x*x+y*y>400)continue;
            c.data[(top+y)*canvasWidth+600+x]=menu?mapSheet.sample(37+x,607+y):mapSheet.sample(1057+x,34+y);
        }
    }
    c.label({410,top+32,380,36},menu?L"Вселенная":dialog.heading,3,ink,false,true);
    if(menu){
        for(const auto& choice:universeMenu(inventory))
            if(choice.action!=UniverseAction::PlanetInventory || inventory)
                pauseChoice(c,view,choice,choice.action==UniverseAction::Toggle);
    }else{
        c.label({447,top+73,306,96},dialog.message,2,failed?gold:ink,true,true);
        if(dialog.primary.text)pauseChoice(c,view,dialog.primary,!view.readOnly);
        if(dialog.secondary)pauseChoice(c,view,*dialog.secondary,view.readOnly);
    }
}
constexpr UniverseButton busterMenu[]{
    {UniverseAction::ConfirmBuster,{456,263,288,36},L"Уничтожить планету"},
    {UniverseAction::Toggle,{456,315,288,36},L"Отмена"}
};
constexpr UniverseButton planetButtons[]{
    {UniverseAction::NamePlanet,{864,68,302,29},L""},
    {UniverseAction::TerrainPrevious,{864,106,42,27},L"‹"},
    {UniverseAction::TerrainNext,{1124,106,42,27},L"›"},
    {UniverseAction::Cool,{864,151,42,27},L"−"},
    {UniverseAction::Warm,{1124,151,42,27},L"+"},
    {UniverseAction::ThinAir,{864,186,42,27},L"−"},
    {UniverseAction::ThickenAir,{1124,186,42,27},L"+"},
    {UniverseAction::Drain,{864,221,42,27},L"−"},
    {UniverseAction::AddWater,{1124,221,42,27},L"+"},
    {UniverseAction::OrbitCloser,{864,256,42,27},L"−"},
    {UniverseAction::OrbitFarther,{1124,256,42,27},L"+"},
    {UniverseAction::RaiseTerrain,{864,311,94,28},L"Поднять"},
    {UniverseAction::LowerTerrain,{967,311,94,28},L"Углубить"},
    {UniverseAction::SmoothTerrain,{1070,311,96,28},L"Сгладить"},
    {UniverseAction::BrushSmaller,{864,353,42,27},L"−"},
    {UniverseAction::BrushLarger,{1124,353,42,27},L"+"},
    {UniverseAction::BrushWeaker,{864,388,42,27},L"−"},
    {UniverseAction::BrushStronger,{1124,388,42,27},L"+"},
    {UniverseAction::UndoBrush,{864,435,302,29},L"Отменить мазок"},
    {UniverseAction::Toggle,{864,566,145,30},L"Отмена"},
    {UniverseAction::CommitPlanet,{1021,566,145,30},L"Создать"}
};

constexpr UniverseButton inventoryNavigation[]{
    {UniverseAction::Previous,{330,523,85,33},L"‹"},
    {UniverseAction::InventoryCancelPreview,{330,523,129,33},L"Сбросить"},
    {UniverseAction::Toggle,{510,523,180,33},L"Закрыть"},
    {UniverseAction::Next,{785,523,85,33},L"›"}
};
constexpr UniverseButton libraryCreate{UniverseAction::InventoryCreateSpecies,{728,565,142,33},L"Создать вид"};
constexpr UniverseButton inventoryTabs[]{
    {UniverseAction::InventoryEcology,{462,103,106,33},L"Экосистема"},
    {UniverseAction::InventorySpecies,{575,103,76,33},L"Виды"},
    {UniverseAction::InventoryJournal,{658,103,86,33},L"Журнал"},
    {UniverseAction::InventoryColonies,{751,103,92,33},L"Колонии"},
    {UniverseAction::InventoryIntroduce,{850,103,99,33},L"Добавить"}
};
bool inventoryTabVisible(const UniverseView& view,UniverseAction action){
    return view.inventoryTab!=InventoryTab::Library && (action!=UniverseAction::InventoryIntroduce ||
        view.enabled[size_t(action)] || view.inventoryTab==InventoryTab::Introduce);
}
constexpr Rect inventoryAction(size_t row,InventoryTab tab){
    return {inventorySpeciesRows(tab)?790:727,inventoryFirstRow+inventoryRowHeight*int(row)+4,143,31};
}
constexpr Rect inventoryFind(size_t row){return {659,inventoryFirstRow+inventoryRowHeight*int(row)+4,121,31};}
const wchar_t* controlHint(const UniverseView& view,const UniverseButton& button,bool enabled){
    using A=UniverseAction;
    if(!enabled){
        switch(button.action){
        case A::UndoBrush:return L"Сначала сделайте мазок на планете.";
        case A::CommitPlanet:return L"Введите имя планеты.";
        case A::Previous:case A::Next:
            return view.onSurface?L"Для выбора другой планеты вернитесь на орбиту.":L"Других объектов для выбора нет.";
        case A::NewGalaxy:return view.galaxyUnavailable.c_str();
        case A::Scale:return view.selectStarFirst?L"Сначала выберите звезду.":L"Дождитесь выхода на орбиту.";
        case A::InventoryIntroduce:return view.readOnly?L"Запись отключена. Проверьте сохранение кампании.":L"Выберите каменистую планету на орбите.";
        case A::SaveCampaign:case A::Play:
            return view.readOnly?L"Запись отключена. Проверьте сохранение кампании.":L"Дождитесь завершения перехода.";
        case A::PlanetBuster:return L"Эта планета защищена от уничтожения.";
        default:return L"Дождитесь завершения перехода.";
        }
    }
    switch(button.action){
    case A::Scale:return view.map?L"Вход — Enter · Обзор — WASD или ПКМ · Масштаб — колесо":nullptr;
    case A::Summary:return L"Сводка об известных мирах и их обитателях";
    case A::MapMedallion:case A::Observe:
        if(!view.map)return nullptr;
        return view.universe?L"Назад к звёздам":L"Вернуться во Вселенную";
    case A::Previous:
        if(view.map && view.overlay==UniverseOverlay::None)return view.universe?L"Предыдущая галактика":L"Предыдущая звезда";
        return view.overlay==UniverseOverlay::PlanetInventory?L"Предыдущая страница":L"Предыдущий объект";
    case A::Next:
        if(view.map && view.overlay==UniverseOverlay::None)return view.universe?L"Следующая галактика":L"Следующая звезда";
        return view.overlay==UniverseOverlay::PlanetInventory?L"Следующая страница":L"Следующий объект";
    case A::Cool:return L"Понизить температуру";
    case A::Warm:return L"Повысить температуру";
    case A::ThinAir:return L"Разредить атмосферу";
    case A::ThickenAir:return L"Уплотнить атмосферу";
    case A::Drain:return L"Понизить уровень воды";
    case A::AddWater:return L"Повысить уровень воды";
    case A::TerrainPrevious:return L"Предыдущий рельеф";
    case A::TerrainNext:return L"Следующий рельеф";
    case A::OrbitCloser:return L"Приблизить орбиту";
    case A::OrbitFarther:return L"Отдалить орбиту";
    case A::BrushSmaller:return L"Уменьшить радиус кисти";
    case A::BrushLarger:return L"Увеличить радиус кисти";
    case A::BrushWeaker:return L"Уменьшить силу кисти";
    case A::BrushStronger:return L"Увеличить силу кисти";
    case A::Play:return view.playing?L"Остановить ход времени":L"Возобновить ход времени";
    case A::SaveCampaign:return L"Сохранить игру";
    case A::PlanetBuster:return L"Уничтожение потребует подтверждения";
    case A::NewGalaxy:return L"Создать новую галактику";
    case A::Toggle:
        if(view.overlay!=UniverseOverlay::None)return nullptr;
        return view.map && view.universe?L"Меню · Esc":L"Открыть меню паузы";
    case A::NamePlanet:return view.title.c_str();
    default:return nullptr;
    }
}
}
UniverseAction universeHit(const Orbit& orbit,ScreenPoint pointer,const UniverseView& view,PointerQuery query){
    if(view.staffPending)return UniverseAction::Panel;
    const auto point=universeLayout(orbit,view).local(pointer);
    if(const auto dialog=saveDialog(view);dialog.heading){
        if(dialog.primary.text && dialog.primary.bounds.contains(point))return dialog.primary.action;
        if(dialog.secondary && dialog.secondary->bounds.contains(point))return dialog.secondary->action;
        return UniverseAction::Panel;
    }
    if(view.overlay==UniverseOverlay::Menu){
        const bool inventory=view.enabled[size_t(UniverseAction::PlanetInventory)];
        for(const auto& button:universeMenu(inventory)){
            if(button.action==UniverseAction::PlanetInventory && !inventory)continue;
            if(button.bounds.contains(point))return button.action;
        }
        return UniverseAction::Panel;
    }
    if(view.overlay==UniverseOverlay::ConfirmBuster){
        for(const auto& button:busterMenu)if(button.bounds.contains(point))return button.action;
        return UniverseAction::Panel;
    }
    if(view.overlay==UniverseOverlay::PlanetEditor){
        for(const auto& button:planetButtons)
            if(button.bounds.contains(point))
                return view.resolve(button.action,query);
        return universePanel.contains(point)?UniverseAction::Panel:UniverseAction::None;
    }
    if(view.overlay==UniverseOverlay::Summary)
        return mapHit(point,view,query,mapSheet.edge(view.universe));
    if(view.overlay==UniverseOverlay::PlanetInventory){
        for(const auto& button:inventoryTabs)
            if(inventoryTabVisible(view,button.action) && button.bounds.contains(point))
                return button.action==UniverseAction::InventoryIntroduce?view.resolve(button.action,query):button.action;
        for(const auto& button:inventoryNavigation)
            if(view.enabled[size_t(button.action)] && button.bounds.contains(point))return button.action;
        if(view.inventoryTab==InventoryTab::Library && view.enabled[size_t(libraryCreate.action)] &&
           libraryCreate.bounds.contains(point))return libraryCreate.action;
        for(size_t row=0;row<view.inventory.size();++row){
            if(view.inventory[row].action && inventoryAction(row,view.inventoryTab).contains(point))
                return UniverseAction(size_t(UniverseAction::InventoryRowFirst)+row);
            if(view.inventory[row].find && inventoryFind(row).contains(point))
                return UniverseAction(size_t(UniverseAction::InventoryFindFirst)+row);
        }
        return UniverseAction::Panel;
    }
    if(!view.open)return universeTab.contains(point)?UniverseAction::Toggle:UniverseAction::None;
    if(view.map)return mapHit(point,view,query,mapSheet.edge(view.universe));
    if(((!view.sceneEvent.empty() || !view.deathReport.empty()) && sceneReport(view.microscope).contains(point)) ||
       (!view.communityStocks[0].empty() && logisticsPanel.contains(point)))return UniverseAction::Panel;
    const auto hit=[&](const auto& buttons,Rect panelBounds){
        for(const auto& button:buttons)
            if(view.shows(button.action) && button.bounds.contains(point))return view.resolve(button.action,query);
        return panelBounds.contains(point)?UniverseAction::Panel:UniverseAction::None;
    };
    return view.microscope?hit(microscopeButtons,microscopePanel(view)):hit(universeButtons,universePanel);
}
bool drawUniverse(IDirect3DDevice9* d,const Orbit& orbit,const UniverseView& view){
    if(!d || !configureTexture(d))return false;
    if(!mapSheet.pixels && (view.map || view.overlay==UniverseOverlay::Menu || saveDialog(view).heading)){
        mapSheet.set(loadMapActions());
        if(mapSheet.pixels)lastUpload=0;
    }
    const auto layout=universeLayout(orbit,view);
    std::wstring signature=view.title+L"\n"+view.location+L"\n"+view.system+L"\n"+view.climate+L"\n"+view.species+L"\n"+
        view.wildlifeCensus+L"\n"+view.outcome+L"\n"+view.milestone+L"\n"+view.scale+L"\n"+view.observe+L"\n"+view.section+L"\n"+view.freeCamera+L"\n"+view.details+
        L"\n"+view.sceneEvent+L"\n"+view.deathReport+L"\n"+view.cargo+L"\n"+view.communityStocks[0]+L"\n"+
        view.communityStocks[1]+L"\n"+std::to_wstring(view.cargoStep)+L"\n"+view.actionStatus;
    signature+=wchar_t(1+int(view.hovered));
    signature+=wchar_t(1+int(view.pressed));
    if(view.map){
        signature+=L"\nmap";
        for(const auto* marker:{&view.chosen,&view.preview}){
            const auto point=layout.local(marker->point);
            signature+=L"\n"+marker->name+L" "+std::to_wstring(int(point.x))+L" "+std::to_wstring(int(point.y));
        }
    }
    signature+=view.onSurface?L'1':L'0';
    signature+=view.selectStarFirst?L'1':L'0';
    signature+=view.galaxyUnavailable+L"\n";
    signature+=view.saveError+(view.readOnly?L"1":L"0");
    for(bool enabled:view.enabled)signature+=enabled?L'1':L'0';
    signature+=view.playing?L'1':L'0';
    signature+=view.open?L'1':L'0';
    signature+=view.universe?L'1':L'0';
    signature+=view.terraforming?L'1':L'0';
    signature+=view.microscope?L'1':L'0';
    signature+=view.staffPending?L'1':L'0';
    signature+=L'\n'+std::to_wstring(view.staffProgress);
    signature+=wchar_t(L'0'+int(view.overlay));
    signature+=wchar_t(L'0'+int(view.inventoryTab));
    for(const auto& label:view.terrain)signature+=label+L'\n';
    for(const auto& label:view.planetEditor)signature+=label+L'\n';
    for(const auto& row:view.inventory){
        signature+=row.name+L'\n'+row.status+L'\n';
        if(row.action)signature+=row.action;
        signature+=L'\n';
        if(row.find)signature+=row.find;
        signature+=L'\n';
        signature+=row.artwork.instance?L'1':L'0';
    }
    signature+=wchar_t(L'0'+int(view.brush));
    signature+=view.namingPlanet?L'1':L'0';
    static std::wstring lastUniverseSignature;
    static ULONGLONG universeUpload=0;
    if(!lastUpload || lastUpload!=universeUpload || lastUniverseSignature!=signature){
        canvas->clear();chrome.clear();radioPortrait={};
        const wchar_t* hint=nullptr;
        Rect hintBox{};
        bool unavailable=false;
        const auto control=[&](const UniverseButton& choice,bool enabled=true,bool selected=false){
            const bool hot=choice.action==view.hovered;
            const bool down=hot && enabled && view.pressed==choice.action;
            auto r=choice.bounds;
            if(down){r.y+=2;r.h-=2;}
            const auto rim=selected?gold:hot?ink:enabled?RGB(115,182,222):RGB(80,103,123);
            const auto top=!enabled?RGB(64,83,101):down?RGB(21,78,114):hot?RGB(60,203,226):RGB(54,119,165);
            const bool atlasButton=view.map && view.overlay==UniverseOverlay::None && mapSheet.pixels &&
                (choice.action!=UniverseAction::Scale || view.universe);
            if(!atlasButton)enamel(*canvas,r,r.h/2,rim,top,enabled?RGB(4,38,70):RGB(21,34,48));
            if(selected)canvas->path({{r.x+13,r.y+r.h-5},{r.x+r.w-13,r.y+r.h-5}},2,gold);
            const int width=r.w-12;
            int size=view.map && mapLarge(choice.action)?1:2;
            bool clipped=false;
            for(;size>=0;--size){
                auto old=SelectObject(canvas->dc,canvas->fonts[size]);
                RECT measured{};
                DrawTextW(canvas->dc,choice.text,-1,&measured,DT_CALCRECT|DT_SINGLELINE|DT_NOPREFIX);
                SelectObject(canvas->dc,old);
                if(measured.right<=width && measured.bottom<=r.h-4)break;
                if(!size){clipped=measured.right>width;break;}
            }
            const int height=size==2?24:size==1?20:18;
            if(!atlasButton)canvas->label({r.x+6,r.y+(r.h-height)/2,width,height},choice.text,size,
                          selected?gold:enabled?ink:pale,false,true);
            if(hot){
                hint=controlHint(view,choice,enabled);
                if(!hint && clipped)hint=choice.text;
                unavailable=!enabled;
                const int left=std::clamp(r.x+r.w/2-169,8,(view.map?mapWidth:canvasWidth)-346);
                const int top=view.map && mapLarge(choice.action)?436:r.y>=78?r.y-70:r.y+r.h+8;
                hintBox={left,top,338,62};
                if(view.map && !view.actionStatus.empty()){
                    const auto notice=mapNoticeBounds(view);
                    if(left<notice.x+notice.w && top<notice.y+notice.h && top+hintBox.h>notice.y)
                        hintBox.y=notice.y-hintBox.h-6;
                }
            }
        };
        if(view.staffPending){
            workshopPanel(*canvas,staffPanel);
            canvas->label({875,31,289,24},L"ПОСОХ ЖИЗНИ",1,gold);
            canvas->label({875,59,289,27},view.title.c_str(),2,ink);
            canvas->label({875,90,289,45},view.outcome.c_str(),0,ink,true);
            constexpr Rect track{875,147,234,12};
            const int progress=std::clamp(view.staffProgress,0,100);
            native(*canvas,track,grayStrip);
            const auto filled=track.w*progress/100;
            if(filled)native(*canvas,{track.x,track.y,filled,track.h},blueStrip);
            const auto percent=std::to_wstring(progress)+L"%";
            canvas->label({1116,144,48,20},percent.c_str(),0,pale,false,true);
        }else if(const auto dialog=saveDialog(view);dialog.heading || view.overlay==UniverseOverlay::Menu){
            drawPauseWindow(*canvas,view,dialog);
        }else if(view.overlay==UniverseOverlay::ConfirmBuster){
            workshopPanel(*canvas,{417,144,366,245});
            canvas->label({440,166,320,28},view.title.c_str(),2,ink,false,true);
            canvas->label({440,207,320,43},L"Планета и вся жизнь на ней исчезнут.",0,ink,true,true);
            for(const auto& button:busterMenu)control(button);
        }else if(view.overlay==UniverseOverlay::PlanetEditor){
            workshopPanel(*canvas,universePanel);
            canvas->label({864,31,302,26},L"РЕДАКТОР ПЛАНЕТЫ",1,gold);
            for(unsigned row=0;row<view.planetEditor.size();++row){
                constexpr int top[]{109,259,356,391};
                canvas->label({911,top[row],208,24},view.planetEditor[row].c_str(),1,ink,false,true);
            }
            for(unsigned row=0;row<view.terrain.size();++row)
                canvas->label({911,154+int(row)*35,208,24},view.terrain[row].c_str(),1,ink,false,true);
            for(const auto& button:planetButtons){
                const bool enabled=view.enabled[size_t(button.action)];
                const bool selected=button.action==view.brush ||
                    (button.action==UniverseAction::NamePlanet && view.namingPlanet);
                const auto text=button.action==UniverseAction::NamePlanet?view.title.c_str():button.text;
                control({button.action,button.bounds,text},enabled,selected);
            }
            canvas->label({864,479,302,25},view.location.c_str(),0,pale,false,true);
            canvas->label({864,509,302,48},view.outcome.c_str(),0,gold,true,true);
            native(*canvas,{169,620,494,33},plaque);
            canvas->label({175,627,482,22},L"ЛКМ — кисть · ПКМ — вращение · Колесо — масштаб",1,pale,false,true);
        }else if(view.overlay==UniverseOverlay::Summary){
            enamel(*canvas,{200,42,800,596},40,pale,RGB(43,90,132),RGB(6,27,47));
            canvas->label({232,74,52,40},L"✦",3,gold,false,true);
            canvas->label({298,68,645,23},(view.universe || view.selectStarFirst)?L"СВОДКА ГАЛАКТИКИ":L"СВОДКА СИСТЕМЫ",1,gold);
            canvas->label({298,92,645,33},view.title.c_str(),2,ink);
            canvas->label({241,142,718,422},view.details.c_str(),1,ink,true);
            control(closeSummary);
        }else if(view.overlay==UniverseOverlay::PlanetInventory){
            workshopPanel(*canvas,{236,85,728,522});
            const bool library=view.inventoryTab==InventoryTab::Library;
            canvas->label({inventoryLeft,107,library?inventoryContentWidth:193,30},view.title.c_str(),2,ink);
            for(size_t i=0;i<std::size(inventoryTabs);++i){
                const auto& button=inventoryTabs[i];
                if(!inventoryTabVisible(view,button.action))continue;
                const bool selected=size_t(view.inventoryTab)==i;
                control(button,button.action!=UniverseAction::InventoryIntroduce || view.enabled[size_t(button.action)],selected);
            }
            canvas->label({inventoryLeft,142,inventoryContentWidth,22},view.location.c_str(),0,pale);
            canvas->label({inventoryLeft,166,inventoryContentWidth,21},view.details.c_str(),0,pale);
            const bool colonies=view.inventoryTab==InventoryTab::Colonies;
            for(size_t i=0;i<view.inventory.size();++i){
                const auto& row=view.inventory[i];
                const int y=inventoryFirstRow+inventoryRowHeight*int(i);
                const bool branch=colonies && !row.status.empty();
                const int left=inventoryLeft+(branch?28:row.artwork.instance?58:0);
                if(branch){
                    const int stem=inventoryLeft+7;
                    canvas->line(stem,i?y-inventoryRowHeight+13:190,stem,y+13,pale);
                    canvas->line(stem,y+13,left-5,y+13,pale);
                }
                const int right=row.find?inventoryFind(i).x-10:
                    row.action?inventoryAction(i,view.inventoryTab).x-10:inventoryLeft+inventoryContentWidth;
                const int width=right-left;
                if(view.inventoryTab==InventoryTab::Journal){
                    canvas->journalEntry({left,y+2,width,45},row.name,ink);
                }else{
                    canvas->label({left,y,width,23},row.name.c_str(),1,ink);
                    canvas->label({left,y+22,width,29},row.status.c_str(),0,pale,true);
                }
                if(row.action)control({UniverseAction(size_t(UniverseAction::InventoryRowFirst)+i),inventoryAction(i,view.inventoryTab),row.action});
                if(row.find)control({UniverseAction(size_t(UniverseAction::InventoryFindFirst)+i),inventoryFind(i),row.find});
            }
            for(const auto& button:inventoryNavigation){
                if(!view.enabled[size_t(button.action)])continue;
                if(library && button.action==UniverseAction::Toggle)
                    control({button.action,button.bounds,L"Назад"});
                else control(button);
            }
            const bool create=library && view.enabled[size_t(libraryCreate.action)];
            if(create)control(libraryCreate);
            canvas->label({416,527,87,22},view.outcome.c_str(),0,pale,false,true);
            canvas->label({inventoryLeft,566,create?libraryCreate.bounds.x-inventoryLeft-12:inventoryContentWidth,33},
                view.milestone.c_str(),0,gold,true);
        }else if(!view.open){
            control({UniverseAction::Toggle,universeTab,L"Вселенная"});
        }else if(view.map){
            drawMapHud(*canvas,view,layout,control);
        }else if(view.microscope){
            workshopPanel(*canvas,microscopePanel(view));
            canvas->label({875,30,170,21},L"ЖИЗНЬ В ОКЕАНЕ",0,pale);
            canvas->label({875,46,289,18},view.system.c_str(),0,pale);
            canvas->label({875,62,289,27},view.title.c_str(),2,ink);
            canvas->label({875,90,289,38},view.outcome.c_str(),0,ink,true);
            canvas->label({875,130,289,23},view.species.c_str(),0,pale);
            canvas->label({875,155,289,26},view.milestone.c_str(),0,ink,true);
            for(const auto& button:microscopeButtons){
                const bool enabled=view.enabled[size_t(button.action)];
                if(!view.shows(button.action))continue;
                const auto* label=button.action==UniverseAction::Play && view.playing?L"Пауза":button.text;
                control({button.action,button.bounds,label},enabled);
            }
            if(!view.actionStatus.empty())
                canvas->label({875,microscopeStatusTop(view),289,38},view.actionStatus.c_str(),0,gold,true);
            native(*canvas,{370,627,460,34},plaque);
            canvas->label({380,635,440,20},L"ЛКМ — выбрать клетку · ПКМ — осмотр · Колесо — масштаб",0,pale,false,true);
        }else{
            workshopPanel(*canvas,universePanel);
            canvas->label({864,31,154,24},L"ВСЕЛЕННАЯ",1,ink);
            canvas->label({864,61,302,24},view.location.c_str(),1,pale,false,true);
            canvas->label({864,83,302,20},view.system.c_str(),0,pale,false,true);
            canvas->label({909,105,212,30},view.title.c_str(),2,ink,false,true);
            if(view.terraforming){
                for(int row=0;row<3;++row)
                    canvas->label({920,165+55*row,190,28},view.terrain[row].c_str(),1,ink,false,true);
            }else{
                canvas->label({864,147,302,39},view.climate.c_str(),1,pale,true);
                canvas->label({864,229,302,39},view.species.c_str(),1,ink,true);
            }
            canvas->label({864,197,302,22},view.wildlifeCensus.c_str(),0,pale);
            canvas->label({864,320,302,45},view.outcome.c_str(),1,ink,true);
            canvas->label({864,369,302,44},view.milestone.c_str(),0,pale,true);
            for(const auto& button:universeButtons){
                if(!view.shows(button.action))continue;
                const bool enabled=view.enabled[size_t(button.action)];
                const auto label=button.action==UniverseAction::Observe?view.observe.c_str():
                    button.action==UniverseAction::FreeCamera?view.freeCamera.c_str():
                    button.action==UniverseAction::Scale?view.scale.c_str():
                    button.action==UniverseAction::Terraform && view.terraforming?L"Готово":
                    button.action==UniverseAction::Play && view.playing?L"Пауза":button.text;
                control({button.action,button.bounds,label},enabled,button.action==UniverseAction::Terraform && view.terraforming);
            }
        }
        if(view.open && !view.staffPending && view.overlay==UniverseOverlay::None){
            if(!view.sceneEvent.empty() || !view.deathReport.empty()){
                const auto report=sceneReport(view.microscope);
                workshopPanel(*canvas,report);
                sceneReports(*canvas,report,view,ink,gold);
            }
            if(!view.communityStocks[0].empty()){
                workshopPanel(*canvas,logisticsPanel);
                canvas->label({39,492,185,49},view.communityStocks[0].c_str(),0,ink,true);
                canvas->label({445,492,185,49},view.communityStocks[1].c_str(),0,ink,true);
                native(*canvas,{226,530,208,6},grayStrip);
                if(!view.cargo.empty()){
                    const int x=226+int(std::min(view.cargoStep,16u))*12;
                    native(*canvas,{x,525,16,16},blueStrip);
                    canvas->label({225,495,211,24},view.cargo.c_str(),0,pale,false,true);
                }
            }
        }
        if(hint && *hint && view.map && view.overlay==UniverseOverlay::None && mapSheet.pixels){
            mapHint(*canvas,hintBox,hint);
        }else if(hint && *hint){
            canvas->rounded(hintBox,RGB(5,23,43),unavailable?gold:pale,24);
            canvas->label({hintBox.x+12,hintBox.y+9,hintBox.w-24,45},hint,1,unavailable?gold:ink,true,true);
        }
        if(!publishTexture()){lastUpload=0;return false;}
        lastUpload=universeUpload=GetTickCount64();
        lastUniverseSignature=std::move(signature);
        lastSolar=lastFlight=lastEditor=false;
    }
    return drawOverlay(d,layout,SolarShot::None,&view);
}
int solarOrganHit(const Orbit& orbit,ScreenPoint pointer){
    const auto p=Layout(orbit).local(pointer);
    for(int i=0;i<2;++i)if(solarOrgans[i].contains(p))return i+1;
    return solarGrow.contains(p)?-1:0;
}
int solarStarRouteHit(const Orbit& orbit,ScreenPoint pointer){
    const auto p=Layout(orbit).local(pointer);
    for(int i=0;i<2;++i)if(solarStarRoutes[i].contains(p))return i+1;
    return 0;
}
bool solarRefineHit(const Orbit& orbit,ScreenPoint pointer){
    return solarRefinement.contains(Layout(orbit).local(pointer));
}
bool drawEditorHud(IDirect3DDevice9* d,const Orbit& orbit,const season::Appearance& appearance,int adding,int selectedPart,bool canUndo,bool symmetry,bool playing,int tab,ScreenPoint marker,
                   ScreenPoint pointer,bool pointerDown,bool evolution){
    if(!d || !configureTexture(d))return false;
    const Layout layout(orbit);
    const auto now=GetTickCount64();
    if(!lastUpload || !lastEditor || pointerDown!=lastPointerDown || now-lastUpload>=46){
        canvas->clear();
        chrome.clear();
        radioPortrait={};
        if(marker.x>=0){
            const auto p=layout.local(marker);
            if(tab!=3){
                const int x=int(p.x),y=int(p.y);
                constexpr COLORREF colors[]={RGB(90,225,199),RGB(111,187,255),gold};
                for(int i=0;i<3;++i){
                    const int dx=handleX[i],dy=handleY[i],ex=x+dx,ey=y+dy;
                    canvas->path({{x+dx/3,y+dy/3},{ex,ey}},5,RGB(21,43,58));
                    canvas->path({{x+dx/3,y+dy/3},{ex,ey}},3,colors[i]);
                    if(i==0)canvas->shape({{ex+8,ey},{ex-6,ey-7},{ex-6,ey+7}},colors[i],shade);
                    else if(i==1)canvas->shape({{ex,ey-8},{ex-7,ey+6},{ex+7,ey+6}},colors[i],shade);
                    else canvas->rounded({ex-7,ey-7,15,15},colors[i],shade,15);
                }
            }
            for(int dx:{-1,1})for(int dy:{-1,1}){
                const int x=int(p.x)+dx*23,y=int(p.y)+dy*23;
                canvas->path({{x-dx*8,y},{x,y},{x,y-dy*8}},2,gold);
            }
        }
        drawEditor(*canvas,appearance,adding,selectedPart,canUndo,symmetry,playing,tab,{layout.local(pointer),pointerDown},evolution);
        if(!publishTexture())return false;
        lastUpload=now;
        lastEditor=true;
        lastFlight=false;
        lastSolar=false;
        lastPointerDown=pointerDown;
    }
    return drawOverlay(d,layout);
}
void release(){
    for(auto& portrait:inventoryPortraits){
        if(portrait.image)portrait.image->Release();
        portrait={};
    }
    if(texture)texture->Release();
    if(stevePortrait)stevePortrait->Release();
    stevePortrait=nullptr;
    if(captainPortrait)captainPortrait->Release();
    captainPortrait=nullptr;
    prologueArtAttempted=false;
    if(nativeSkin)nativeSkin->Release();
    texture=nullptr;
    nativeSkin=nullptr;
    mapSheet={};
    chrome.clear();
    radioPortrait={};
    delete canvas;
    canvas=nullptr;
    boundDevice=nullptr;
    lastUpload=0;
    lastEditor=false;
    lastFlight=false;
    lastSolar=false;
    lastPointerDown=false;
    lastMapOpen=false;
    lastMapRotation=0.f;
}
}
