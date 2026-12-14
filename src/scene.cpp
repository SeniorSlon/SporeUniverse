#include "scene.h"
#include "space_skin.h"
#include "terrain3d.h"
#include "fauna.h"
#include <DirectXMath.h>
#include <cstring>
#include <cmath>
using namespace DirectX;
using namespace living;
namespace {
XMMATRIX matrix(const D3DMATRIX& m){XMFLOAT4X4 f;std::memcpy(&f,&m,sizeof f);return XMLoadFloat4x4(&f);}
void store(D3DMATRIX& m,FXMMATRIX x){XMFLOAT4X4 f;XMStoreFloat4x4(&f,x);std::memcpy(&m,&f,sizeof f);}
constexpr int tw=1024,th=640;
struct Canvas {
 HDC dc; HBITMAP bitmap; HGDIOBJ original; unsigned* bits{};
 Canvas(){dc=CreateCompatibleDC(nullptr);BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
   info.bmiHeader.biWidth=tw;info.bmiHeader.biHeight=-th;info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;
   bitmap=CreateDIBSection(dc,&info,DIB_RGB_COLORS,(void**)&bits,nullptr,0);original=SelectObject(dc,bitmap);
   if(bits)std::memset(bits,0,tw*th*4);SetBkMode(dc,TRANSPARENT);}
 ~Canvas(){SelectObject(dc,original);DeleteObject(bitmap);DeleteDC(dc);}
 void label(int x,int y,const std::wstring& s,int sz=17,COLORREF col=RGB(241,249,250),bool bold=false){
   auto f=CreateFontW(-sz,0,0,0,bold?670:450,0,0,0,DEFAULT_CHARSET,0,0,ANTIALIASED_QUALITY,0,L"Segoe UI");
   auto old=SelectObject(dc,f);SetTextColor(dc,col);TextOutW(dc,x,y,s.c_str(),int(s.size()));SelectObject(dc,old);DeleteObject(f);}
};
const wchar_t* worlds[]={L"Колыбель",L"Пелагея",L"Кремень"};
const wchar_t* shores[]={L"Дельта",L"Стоянка экипажа",L"Ледник",L"Красный мыс"};
const wchar_t* cargo[]={L"мастера",L"провизия",L"руда"};
const wchar_t* objectives[]={L"Освой новый берег",L"Выбери орган живой планеты",L"Сведи обитаемые берега",L"Открой обмен между мирами",L"Помоги жителям построить порты",L"Отпусти соседний мир",L"Дождись самостоятельного рейса",L"Живое созвездие основано",L"Найди второго участника союза",L"Свяжи верфь с глубиной материка",L"Нанеси коридор на карту",L"Выведи жителей из полосы мороза",L"Найди научный корабль",L"Верни жизнь на промёрзший берег",L"Открой гавань для первого рейса",L"Помоги второму миру"};
const wchar_t* events[]={L"Посадка экипажа",L"Проложена дорога",L"Эволюция тела",L"Встреча миров",L"Переправа",L"Порт открыт",L"Первый вылет",L"Груз доставлен",L"Открытие экспедиции",L"Коридор нанесён на карту",L"Орбитальная зима",L"Эвакуация",L"Корабль спасён",L"Берег засеян",L"Гавань открыта",L"Соседний мир спасён"};
std::wstring n(int v){return std::to_wstring(v);}
std::wstring manifest(const Crossing& a){return std::wstring(worlds[a.from])+L" → "+worlds[a.to]+L"   "+cargo[a.kind]+L" ×"+n(a.amount);}
std::wstring hint(const World& w){
 const auto& c=w.communities[0];const auto& other=w.communities[w.target];const auto& r=w.routes[w.target];
 if(w.party.active)return manifest(w.party)+L"    "+n(int(w.party.progress*100))+L"%   ·   V следить";
 if(w.assistancePending()){
  std::wstring coast=L"Свой берег "+n(w.dockHome+1)+L" · ";
  if(!w.assistanceReady() && w.selected!=w.dockHome)return L"Выбери берег переправы ["+n(w.dockHome+1)+L"], чтобы подготовить его";
  if(!w.assistanceReady()){
   if(w.adaptation==1)return coast+L"T  Нагрей парус, чтобы вывести соседа к свету";
   return coast+(w.heat(0,w.dockHome)<.34f ? L"T  Согрей берег для переселенцев" : L"R  Напои корни, чтобы удержать переправу");
  }
  if(w.adaptation==1)return L"Пробел  Буксировать мир к свету    "+n(int(w.assistance.progress*100))+L"%";
  return L"Пробел  Удерживать корни    Переправилось "+n(int(3*w.assistance.progress))+L"/3";
 }
 if(w.flight.active)return manifest(w.flight)+L"    "+n(int(w.flight.progress*100))+L"%   ·   V следить";
 switch(w.objective()){
 case 0: if(c.destination>=0)return std::wstring(c.construction<1?L"Разведчики прокладывают дорогу":L"Поселенцы идут на новый берег")+L"   ·   Z к поверхности";
 return L"Дождь в дельте [1, R] или отогрей ледник [3, T]";
 case 1:return L"M   Выбери парус для движения или корни для переправы";
 case 2:return w.withinContactRange()?L"Выбери берег "+n(c.shore+1)+L", удерживай Q для разворота и нажми B":L"Tab   Выбери соседа     W   Плыть к нему     V   Осмотреть";
 case 3:if(!w.docked)return L"W   Подойди к соседу и соедини берега [B]";
 if(!(r.missions&1))return L"E   Отправь мастеров для совместной экспедиции";
 if(w.fieldStatus(w.target)==2 && r.importsAway>=8 && r.importsHome>=10)return w.target==1?L"Группа ищет живую культуру на берегу Пелагеи · V, Z осмотреть":L"Группа ищет базальт для защиты кораблей · V, Z осмотреть";
 {bool home=w.fieldStatus(w.target)==3 || (r.importsHome<10 && r.importsAway>=4);int kind=home?3-w.homeExport(w.target):w.homeExport(w.target);
 return std::wstring(home?L"Домой для верфи   ":L"Соседу для экспедиции   ")+cargo[kind]+(kind==1?L" [F]   ":L" [G]   ")+n(home?r.importsHome:r.importsAway)+L"/"+n(home?10:8);}
 case 4:if(!w.docked && (r.importsHome<w.requiredImports(0,w.target)||r.importsAway<w.requiredImports(w.target,w.target)))return L"Вернись к соседу для обмена [W, Q, B]";
 if(r.importsHome<w.requiredImports(0,w.target))return std::wstring(L"Доставь домой ")+(w.target==1?L"провизию [F]   ":L"руду [G]   ")+n(r.importsHome)+L"/"+n(w.requiredImports(0,w.target));
 if(r.importsAway<w.requiredImports(w.target,w.target))return std::wstring(L"Отправь соседу ")+(w.target==1?L"руду [G]   ":L"провизию [F]   ")+n(r.importsAway)+L"/"+n(w.requiredImports(w.target,w.target));
 if(!(c.roads&(1<<(w.target==1?0:2))))return w.target==1?L"Увлажни дельту [1, R] и проложи дорогу [C]":L"Подготовь ледник [3, T, R] и проложи дорогу [C]";
 return L"Верфи   "+n(int(c.portWork*100))+L"% дома    "+n(int(other.portWork*100))+L"% у соседа   ·   J журнал";
 case 5:return w.surveyReady(w.target)?L"X   Разомкни берега и освободи путь кораблю":L"X   Расцепись с соседом, затем нанеси орбиту на карту [S, Q, B]";
 case 11:if(w.storm.refuge>=0)return L"Эвакуация   "+n(int(w.storm.evacuation*100))+L"%   ·   X отойди, W к аварийному судну";
 return L"Отогрей нагорье [3] или укрытый мыс [4]   ·   T, R, C";
 case 12:return w.docked?L"X   Разомкни берега, чтобы идти на помощь":L"W   К аварийному судну     V   Осмотреть     G   Установить щит";
 case 13:if(w.sunwardDistance()>3.5f)return L"W   Войди в тёплое течение, чтобы культура прижилась";
 return L"Верни тепло и воду на берег "+n(w.storm.coast+1)+L"   ·   T, R, E   вернуть культуру";
 case 14:if(w.storm.seedLoads<2)return L"Собрано урожаев   "+n(w.storm.seedLoads)+L"/2   ·   Держи берег тёплым и влажным";
 return w.docked?L"E   Отправь первый урожай пострадавшему соседу":w.withinContactRange()?L"Выбери заселённый берег "+n(c.shore+1)+L"   ·   Q, B   открыть переправу":L"Tab   Выбери получателя урожая     W   Курс к нему";

 case 8:return L"Tab   Наведи курс на второй мир     W   Сблизиться";
 case 9:return w.target==1?L"Дельта [1] · вызови дождь [R] и направь разведчиков [C]":L"Ледник [3] · отогрей [T], вызови дождь [R] и проложи дорогу [C]";
 case 10:if(w.targetDistance()<6 || w.targetDistance()>12)return L"S   Выйди на орбиту съёмки, чтобы проложить путь корабля";
 return L"Выбери берег "+n(w.surveyShore(w.target)+1)+L"   ·   Удерживай Q и нажми B для съёмки";
 case 6:if(w.targetDistance()<4.2f)return L"S   Дай грузовому кораблю место для взлёта";
 if(w.targetDistance()>16)return L"W   Верни соседний порт в дальность полёта";
 if(c.portShore>=0 && (!w.habitat(0,c.portShore)||w.water(0,c.portShore)<.25f))return L"Пересох причал   ·   Берег "+n(c.portShore+1)+L"   R   Вызвать дождь";
 return L"Диспетчеры сверяют запасы двух портов   ·   V осмотреть соседа";
 default:return L"J   История созвездия     Tab   Следующий мир";
 }
}
float scale(float width,float height){return std::clamp(std::min(width/1080.f,height/720.f),.56f,1.8f);}
struct V{float x,y,z,rhw,u,v;};
void sprite(IDirect3DDevice9* d,float x,float y,float width,float height,int sx,int sy,int sw,int sh,int texH){
 V points[4];for(int i=0;i<4;i++){int u=i&1,v=i>>1;points[i]={x+u*width-.5f,y+v*height-.5f,0,1,(sx+.5f+u*(sw-1))/1024.f,(sy+.5f+v*(sh-1))/float(texH)};}
 d->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP,2,points,sizeof(V));
}
struct Action {int key;const wchar_t* name;};
std::array<Action,5> actions(int phase){
 if(phase<2)return {{{'R',L"R  Дождь"},{'T',L"T  Солнце"},{'C',L"C  Дорога"},{'M',L"M  Орган"},{'Z',L"Z  Берег"}}};
 if(phase==15)return {{{'R',L"R  Дождь"},{'T',L"T  Солнце"},{VK_SPACE,L"Орган"},{'Z',L"Z  Берег"},{'V',L"V  Вид"}}};
 if(phase==11)return {{{'R',L"R  Дождь"},{'T',L"T  Солнце"},{'C',L"C  Укрыть"},{'Z',L"Z  Берег"},{'V',L"V  Вид"}}};
 if(phase==12)return {{{'X',L"X  Отход"},{'W',L"W  Курс"},{'G',L"G  Щит"},{'V',L"V  Судно"},{'Z',L"Z  Зум"}}};
 if(phase==14)return {{{VK_TAB,L"Tab  Мир"},{'W',L"W  Курс"},{'Q',L"Q  Берег"},{'B',L"B  Мост"},{'E',L"E  Урожай"}}};
 if(phase==13)return {{{'W',L"W  Курс"},{'T',L"T  Солнце"},{'R',L"R  Дождь"},{'E',L"E  Посев"},{'Z',L"Z  Берег"}}};
 if(phase==10)return {{{'S',L"S  Отход"},{'Q',L"Q  Берег"},{'B',L"B  Карта"},{'Z',L"Z  Зум"},{'V',L"V  Вид"}}};
 if(phase==9)return actions(0);
 if(phase==2 || phase==6 || phase==7 || phase==8)return {{{VK_TAB,L"Tab  Цель"},{'W',L"W  Курс"},{'Q',L"Q  Берег"},{'B',L"B  Мост"},{'V',L"V  Вид"}}};
 return {{{'E',L"E  Люди"},{'F',L"F  Еда"},{'G',L"G  Руда"},{'X',L"X  Отход"},{'V',L"V  Вид"}}};
}
}
void Orbit::layout(const World& w,int focus,bool editor){
 int body=focus==1?w.target:0;
 float t=std::clamp((zoom-1)/2.4f,0.f,1.f),r=w.radius(body);
 int slot=body?w.communities[body].shore:w.selected;
 float a=w.angleOf(body,slot);auto center=w.position(body);
 auto point=followResident && focus<2?fauna::workerPosition(w,body):terrain3d::coastPoint(w,body,slot);
 if(followResident && focus<2)a=std::atan2(point[1]-center[1],point[0]-center[0]);
 XMVECTOR origin=XMVectorSet(center[0],center[1],0,0),ground=XMVectorSet(point[0],point[1],point[2],0);
 XMVECTOR pivot=XMVectorLerp(origin,ground,t);
 float distance=(editor?3.65f:4.35f)*r*(1-(followResident?.944f:.90f)*t);
 if(focus==3 && w.storm.active && !w.storm.shielded){
    auto skiff=terrain3d::rescuePoint(w);pivot=XMVectorSet(skiff[0],skiff[1],skiff[2],0);distance=.95f-.42f*t;
 }else if(focus==2 && (w.party.active||w.flight.active)){
    auto ship=terrain3d::vesselPoint(w,w.flight.active);pivot=XMVectorSet(ship[0],ship[1],ship[2],0);distance=.73f/(1+t*.85f);
 }else if(w.docked && t<1){
    auto other=w.position(body?0:w.target);float b=(1-t)*.48f;
    pivot=XMVectorLerp(pivot,XMVectorSet(other[0],other[1],0,0),b);distance+=(1-t)*1.8f;
 }
 float az=yaw+t*(a+2.52f),el=pitch*(1-.34f*t);
 if((w.docked||focus==2) && t<1)az+=wrap(w.targetBearing()+pi*.5f+1.36f)*(1-t);
 auto offset=XMVectorSet(std::cos(az)*std::cos(el),std::sin(az)*std::cos(el),std::sin(el),0);
 if(t>.05f && focus<2){auto normal=XMVector3Normalize(XMVectorSubtract(ground,origin));float outward=XMVectorGetX(XMVector3Dot(offset,normal));
 offset=XMVector3Normalize(XMVectorAdd(offset,XMVectorScale(normal,std::max(0.f,.46f-outward)*t)));}
 auto pos=XMVectorAdd(pivot,XMVectorScale(offset,distance));XMFLOAT3 xyz{};
 XMStoreFloat3(&xyz,pos);eye[0]=xyz.x;eye[1]=xyz.y;eye[2]=xyz.z;XMStoreFloat3(&xyz,pivot);target[0]=xyz.x;target[1]=xyz.y;target[2]=xyz.z;
 auto vertical=XMVectorSet(0,0,1,0);
 if(focus<2)vertical=XMVector3Normalize(XMVectorLerp(vertical,XMVector3Normalize(XMVectorSubtract(ground,origin)),t*.96f));
 if(std::abs(XMVectorGetX(XMVector3Dot(vertical,offset)))>.98f)vertical=XMVectorSet(0,0,1,0);
 XMStoreFloat3(&xyz,vertical);up[0]=xyz.x;up[1]=xyz.y;up[2]=xyz.z;
 store(view,XMMatrixLookAtRH(pos,pivot,vertical));store(projection,XMMatrixPerspectiveFovRH(.82f,width/std::max(1.f,height),.018f,130.f));
}
ScreenPoint Orbit::project(float x,float y,float z)const{
 auto q=XMVector3TransformCoord(XMVectorSet(x,y,z,1),matrix(view)*matrix(projection));
 if(XMVectorGetZ(q)<0 || XMVectorGetZ(q)>1)return {-10000,-10000};
 return {(1+XMVectorGetX(q))*.5f*width,(1-XMVectorGetY(q))*.5f*height};
}
int Orbit::hitCoast(const World& w,ScreenPoint p)const{
 float best=height*.16f;int index=-1;
 for(int s=0;s<4;s++){float a=w.shoreAngle(s);
 if((eye[0]-w.x)*std::cos(a)+(eye[1]-w.y)*std::sin(a)+eye[2]*.24f<.8f)continue;
 auto q=project(w.x+std::cos(a)*.94f,w.y+std::sin(a)*.94f,.24f);
 float d=std::hypot(p.x-q.x,p.y-q.y);if(d<best){best=d;index=s;}}
 return index;
}
int Scene::hitButton(ScreenPoint p,bool editor)const{
 float k=scale(camera.width,camera.height);
 float x=(p.x-camera.width*.5f)/k,y=(p.y-camera.height)/k;
 if(editor)return y>=-135 && y<-62 && std::abs(x)<238?(x<0?'1':'2'):0;
 if(y>=-65 && y<-13 && x>=-239 && x<236)return actions(phase)[int((x+239)/95)].key;
 return 0;
}
void Scene::release(){if(texture)texture->Release();if(skin)skin->Release();texture=skin=nullptr;triedSkin=false;signature.clear();}
bool Scene::drawHUD(IDirect3DDevice9* d,const World& w,bool editor,bool show,const std::wstring& notice){
 if(!d)return false;
 D3DVIEWPORT9 vp{};d->GetViewport(&vp);camera.width=float(vp.Width);camera.height=float(vp.Height);
 if(!show && !editor)return true;
 if(!triedSkin){skin=loadSpaceSkin(d);triedSkin=true;}
 if(!texture && FAILED(d->CreateTexture(tw,th,1,0,D3DFMT_A8R8G8B8,D3DPOOL_MANAGED,&texture,nullptr)))return false;
 phase=w.objective();auto now=GetTickCount64();float W=camera.width,H=camera.height,k=scale(W,H);
 if(signature.empty() || now-updated>=200){
 Canvas c;if(!c.bits)return false;
 constexpr COLORREF white=RGB(251,253,255),blue=RGB(170,227,255),gold=RGB(255,225,139);
 auto label=[&](int x,int y,const std::wstring& str,int size,COLORREF color,bool bold=false){c.label(x+1,y+2,str,size,RGB(12,28,43),bold);c.label(x,y,str,size,color,bold);};
 std::wstring trait=w.adaptation==1?L"Солнечный парус":w.adaptation==2?L"Ходячие корни":n(w.dna)+L" ДНК";
 label(16,81,L"ЖИВАЯ ПЛАНЕТА   ·   "+trait,14,blue,true);
 label(15,102,objectives[phase],21,white,true);
 auto& home=w.communities[0];auto& local=w.communities[focus==1?w.target:0];
 label(14,132,std::wstring(worlds[focus==1?w.target:0])+L"   ·   "+n(local.population)+L" жит.    "+n(int(local.food))+L" еды    "+n(int(local.ore))+L" руды",15,white);
 label(12,178,notice.empty()?hint(w):notice,18,gold,true);
 auto buttons=actions(phase);for(int i=0;i<5;i++)label(8+i*95,215,buttons[i].name,16,white,true);
 label(5,254,std::wstring(shores[w.selected])+L"   ["+n(w.selected+1)+L"/4]    Вода "+n(int(w.water(0,w.selected)*100))+L"%    Тепло "+n(int(w.heat(0,w.selected)*100))+L"%    L  Житель",14,blue);
 label(4,282,std::wstring(L"Цель   ")+worlds[w.target]+L"  ·  "+n(int(w.targetDistance()*10)/10)+L" рад.",16,white,true);
 label(12,318,L"1   Солнечный парус",19,white,true);label(12,344,L"Быстрое сближение",15,blue);
 label(249,318,L"2   Ходячие корни",19,white,true);label(249,344,L"Больше места для груза",15,blue);
 int offset=std::clamp(journalOffset,0,std::max(0,int(w.history.size())-1));
 label(10,378,L"ХРОНИКА СОЗВЕЗДИЯ    ↑ ↓     J",17,gold,true);
 int line=0;for(auto it=w.history.rbegin()+offset;it!=w.history.rend() && line<6;++it,++line){
 auto& e=*it;std::wstring row=n(int(e.time)/60)+L" мин   "+events[e.type]+L" · "+worlds[e.to];
 if(e.type==Exchange || e.type==Arrival || e.type==Departure)row+=L" · "+std::wstring(cargo[e.kind])+L" ×"+n(e.amount);
 else if(e.type==Evolution)row+=e.kind==1?L" · парус":L" · корни";
 else if(e.type==Road||e.type==Evacuation)row+=L" · "+std::wstring(shores[e.kind]);
 else if(e.type==Discovery)row+=e.from==1?L" · живая культура":L" · базальтовый щит";
 label(10,406+line*23,row,16,white);}
 if(camera.followResident && camera.zoom>2.f && focus<2){
    const auto& town=w.communities[focus==1?w.target:0];
    std::wstring activity;
    if(w.storm.active && focus==0)activity=w.storm.evacuated?L"Семья из замёрзшего порта":L"Эвакуация с берега";
    else if(town.destination>=0)activity=town.construction<1?L"Разведчики прокладывают дорогу":L"Семья переселяется";
    else activity=town.workKind==1?L"Добытчик провизии":L"Добытчик руды";
    label(4,542,activity+L" · "+worlds[focus==1?w.target:0],16,white,true);
 }
 const wchar_t* subtitles[]={L"",L"В центре галактики Стив предложил тебе ещё одну эволюцию.",L"Пусть жители этих миров однажды сами полетят друг к другу.",L"Ты стал планетой. А первым поселением станет твой прежний экипаж."};
 if(intro){label(10,563,subtitles[intro],22,white,true);label(10,596,L"Enter   Пропустить вступление",14,blue);}
 GdiFlush();D3DLOCKED_RECT lock{};
 if(SUCCEEDED(texture->LockRect(0,&lock,nullptr,0))){
 for(int y=0;y<th;y++){auto dst=(unsigned*)((char*)lock.pBits+y*lock.Pitch);for(int x=0;x<tw;x++){unsigned a=c.bits[y*tw+x]&0xffffff;dst[x]=a?(0xff000000|a):0;}}
 texture->UnlockRect(0);signature=L"drawn";updated=now;}
 }
 IDirect3DStateBlock9* state=nullptr;if(FAILED(d->CreateStateBlock(D3DSBT_ALL,&state)))return false;
 d->SetVertexShader(nullptr);d->SetPixelShader(nullptr);d->SetFVF(D3DFVF_XYZRHW|D3DFVF_TEX1);
 d->SetTexture(0,texture);d->SetTextureStageState(0,D3DTSS_COLOROP,D3DTOP_SELECTARG1);d->SetTextureStageState(0,D3DTSS_COLORARG1,D3DTA_TEXTURE);
 d->SetTextureStageState(0,D3DTSS_ALPHAOP,D3DTOP_SELECTARG1);d->SetTextureStageState(0,D3DTSS_ALPHAARG1,D3DTA_TEXTURE);
 d->SetTextureStageState(1,D3DTSS_COLOROP,D3DTOP_DISABLE);d->SetTextureStageState(0,D3DTSS_TEXCOORDINDEX,0);d->SetTextureStageState(0,D3DTSS_TEXTURETRANSFORMFLAGS,D3DTTFF_DISABLE);
 d->SetRenderState(D3DRS_CULLMODE,D3DCULL_NONE);d->SetRenderState(D3DRS_ZENABLE,FALSE);d->SetRenderState(D3DRS_ZWRITEENABLE,FALSE);
 d->SetRenderState(D3DRS_SCISSORTESTENABLE,FALSE);d->SetRenderState(D3DRS_ALPHATESTENABLE,FALSE);d->SetRenderState(D3DRS_STENCILENABLE,FALSE);
 d->SetRenderState(D3DRS_LIGHTING,FALSE);d->SetRenderState(D3DRS_FOGENABLE,FALSE);d->SetRenderState(D3DRS_COLORWRITEENABLE,15);
 d->SetRenderState(D3DRS_ALPHABLENDENABLE,TRUE);d->SetRenderState(D3DRS_BLENDOP,D3DBLENDOP_ADD);
 d->SetRenderState(D3DRS_SRCBLEND,D3DBLEND_SRCALPHA);d->SetRenderState(D3DRS_DESTBLEND,D3DBLEND_INVSRCALPHA);
 d->SetSamplerState(0,D3DSAMP_MINFILTER,D3DTEXF_LINEAR);d->SetSamplerState(0,D3DSAMP_MAGFILTER,D3DTEXF_LINEAR);
 auto art=[&](float x,float y,float dw,float dh,int sx,int sy,int sw,int sh){if(!skin)return;d->SetTexture(0,skin);sprite(d,x,y,dw*k,dh*k,sx,sy,sw,sh,1024);};
 auto ink=[&](float x,float y,int sy,int w,int h){d->SetTexture(0,texture);sprite(d,x,y,w*k,h*k,0,sy,w,h,th);};
 auto plaque=[&](float x,float y,float w,float h){art(x,y,w,h,0,0,275,82);};
 if(intro){ink(W*.5f-338*k,H-96*k,555,720,67);}
 else{
  plaque(10*k,9*k,383,91);ink(16*k,14*k,76,372,78);
  art(W-217*k,12*k,209,40,0,0,275,82);ink(W-204*k,18*k,278,197,29);
  // Orbit positions come directly from the simulation. The discs are the space HUD's own icons.
  art(W-117*k,61*k,98,76,0,0,275,82);
  for(int id=0;id<3;id++){auto pos=w.position(id);float px=W-69*k+std::clamp(pos[0]*2.3f,-40.f,40.f)*k,py=98*k-std::clamp(pos[1]*2.3f,-28.f,28.f)*k;
    int icon=id==0?938:id==1?812:811;int iy=id==0?375:id==1?469:432;int size=id==w.target?13:10;
    art(px-size*k*.5f,py-size*k*.5f,size,size,icon-16,iy-16,32,32);}
  if(w.storm.active && !w.storm.restored){
    auto location=w.storm.shielded?w.sunwardPosition():w.rescuePosition();float px=W-69*k+std::clamp(location[0]*2.3f,-40.f,40.f)*k,py=98*k-std::clamp(location[1]*2.3f,-28.f,28.f)*k;
    art(px-7*k,py-7*k,14,14,869,397,33,34);}
  if(camera.followResident && camera.zoom>2.f && focus<2)ink(20*k,103*k,538,380,25);
  if(journal){plaque(12*k,113*k,390,188);ink(20*k,119*k,374,377,172);}
  if(editor){for(int i=0;i<2;i++)plaque(W*.5f+(i*237-237)*k,H-136*k,234,70);
    ink(W*.5f-229*k,H-127*k,311,460,55);}
  else{for(int i=0;i<5;i++)art(W*.5f+(-239+i*95)*k,H-62*k,94,43,708,113,76,39);
    ink(W*.5f-236*k,H-55*k,209,475,35);}
  float y=editor?H-174*k:H-101*k;
  ink(W*.5f-280*k,y,174,615,30);
  ink(12*k,H-28*k,250,403,26);
 }
 state->Apply();state->Release();return true;
}