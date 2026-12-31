#include "../src/universe/map_hud.h"
#include "../src/universe/inventory.h"
#include "../src/universe/hud.h"
#include <iostream>

using namespace native_galaxy::detail;

bool checkExpeditionGoal(){
    World world;
    world.lineage.stage=evolution::Stage::Space;
    world.lineage.progress=40;
    world.playerFounded=true;
    world.climate={.5f,.40f};
    const auto goal=[&](unsigned count){return expeditionGoal(world,count,0);};
    if(goal(69)!=L"Экспедиция · Нужно 70 особей в ведущей линии." ||
       goal(70)!=L"Ищем пригодный мир. Смена атмосферы 40%\nНужно 80 особей" ||
       goal(75)!=goal(70) || goal(79)!=goal(70) ||
       goal(80)!=L"Поиск пригодного мира\nПодготовка смены атмосферы · 40%")return false;
    world.climate.atmosphere=.3f;
    if(goal(80)!=L"Ищем пригодный мир. Смена атмосферы 40%\nНужно 72% пригодности среды" ||
       goal(75)!=L"Ищем пригодный мир. Смена атмосферы 40%\nНужно 80 особей и 72% пригодности среды")return false;
    world.climate.atmosphere=0.f;
    if(goal(75)!=L"Ищем пригодный мир. Смена атмосферы 40%\nНужно 80 особей и 72% пригодности среды")return false;
    world.climate.atmosphere=.3f;
    world.lineage.exchanges=4;
    if(goal(80)!=L"Поиск пригодного мира\nПодготовка смены атмосферы · 40%")return false;
    world.lineage.fromCell=true;
    world.population.count=99;
    world.climate.atmosphere=.6f;
    world.lineage.exchanges=0;
    if(goal(79)!=L"Поиск пригодного мира\nПодготовка смены атмосферы · 40%")return false;
    world.climate.atmosphere=.40f;
    if(goal(80)!=L"Ищем пригодный мир. Смена атмосферы 40%\nНужно 80 особей")return false;
    world.lineage.progress=evolution::expeditionReadiness;
    if(goal(70)!=L"Поиск мира для колонии\nСмена атмосферы доступна.")return false;
    world.playerFounded=false;
    return goal(70)==L"Экспедиция · Ищет пригодный мир в разведанных системах.";
}

int main(){
    if(!checkExpeditionGoal()){
        std::cerr<<"Expedition hint disagrees with dispatch or atmosphere preparation\n";
        return 1;
    }
    using A=season_view::UniverseAction;
    using Query=season_view::PointerQuery;
    season_view::UniverseView hud{};
    hud.enabled[size_t(A::Observe)]=true;
    hud.enabled[size_t(A::SowCell)]=true;
    if(hud.shows(A::Observe) || !hud.shows(A::SowCell) || hud.shows(A::NewGalaxy)){
        std::cerr<<"Empty navigation or a galaxy control occupied a planet socket\n";
        return 1;
    }
    hud.universe=true;
    if(hud.shows(A::SowCell) || !hud.shows(A::NewGalaxy) ||
       hud.resolve(A::NewGalaxy,Query::Hover)!=A::NewGalaxy ||
       hud.resolve(A::NewGalaxy,Query::Activate)!=A::Panel){
        std::cerr<<"A disabled galaxy control lost its hint or accepted a click\n";
        return 1;
    }
    hud.enabled[size_t(A::NewGalaxy)]=true;
    if(hud.resolve(A::NewGalaxy,Query::Activate)!=A::NewGalaxy)return 1;
    hud={};
    hud.microscope=true;
    hud.enabled[size_t(A::Observe)]=true;
    if(hud.shows(A::EditObserved) || !hud.shows(A::SaveCampaign) || !hud.shows(A::Observe))return 1;
    hud={};
    hud.map=hud.open=hud.universe=true;
    std::map<uint32_t,World> catalogue;
    auto& first=catalogue[1];
    first.lineage.stage=evolution::Stage::Space;
    first.population.count=42;
    first.species=ResourceKey(17,TypeIDs::crt,1);
    catalogue[2]=first;
    catalogue[2].galaxy=42;
    catalogue[3]=first;
    catalogue[3].species.groupID=2;
    catalogue[4]=first;
    catalogue[4].species.instanceID=18;
    catalogue[4].destroyed=true;
    catalogue[5]=first;
    catalogue[5].species.instanceID=19;
    catalogue[5].population.count=0;
    catalogue[6]=first;
    catalogue[6].species.instanceID=20;
    catalogue[6].lineage.stage=evolution::Stage::Civilization;
    if(knownSpaceSpecies(catalogue)!=2 || knownSpaceSpecies({})!=0)return 1;
    hud.species=L"Известные космические расы: 100";
    const auto threeDigits=season_view::mapCounterBounds(hud);
    hud.species=L"Известные космические расы: 4294967295";
    const auto tenDigits=season_view::mapCounterBounds(hud);
    if(tenDigits.w<threeDigits.w+70 || tenDigits.x+tenDigits.w!=threeDigits.x+threeDigits.w)return 1;
    hud.species.clear();
    hud.observe=L"Назад к звёздам";
    hud.enabled.fill(true);
    season_view::MapSheet sheet;
    std::vector<unsigned> artworkPixels(1143*651);
    std::fill(artworkPixels.begin()+611*1143,artworkPixels.end(),0xff);
    artworkPixels[498*1143+148]=0xff;
    artworkPixels[510*1143+986]=0xff;
    sheet.set(artworkPixels);
    auto actionAt=[&](float x,float y){
        const ScreenPoint displayed{568+(x-568)*.82f,639+(y-639)*.82f};
        return season_view::mapHit(displayed,hud,Query::Activate,sheet.edge(hud.universe));
    };
    if(actionAt(620,566)!=A::NewGalaxy || actionAt(760,566)==A::NewGalaxy ||
       actionAt(748,566)!=A::NewGalaxy || actionAt(618,566)==A::NewGalaxy ||
       actionAt(496,512)!=A::Scale || actionAt(869,540)!=A::Summary)return 1;
    hud.universe=false;
    if(actionAt(675,540)!=A::Summary || actionAt(869,540)==A::Summary)return 1;
    hud.universe=true;
    for(int x:{147,148,149,184,986}){
        if(sheet.universeEdge[x]!=606 ||
           season_view::mapHit({float(x),550},hud,Query::Activate,sheet.edge(true))!=A::None)return 1;
    }
    for(ScreenPoint size: {ScreenPoint{960,540},ScreenPoint{1280,720},ScreenPoint{2560,1080},ScreenPoint{1024,768}}){
        Orbit screen{};
        screen.width=size.x;
        screen.height=size.y;
        auto hit=[&](float x,float y,Query query=Query::Activate,bool artwork=true){
            const float scale=std::min(size.x/1200.f,size.y/680.f);
            const auto point=season_view::universeLayout(screen,hud).local({size.x/2+(x-600)*scale,size.y/2+(y-340)*scale});
            return season_view::mapHit(point,hud,query,artwork?sheet.edge(hud.universe):nullptr);
        };
        if(hit(1093,476)!=A::None || hit(525,605)!=A::Scale || hit(525,640)!=A::Scale ||
           hit(1110,38)!=A::SaveCampaign || hit(1160,38)!=A::Toggle || hit(40,640)!=A::Play ||
           hit(862,600)!=A::Summary || hit(44,40)!=A::MapMedallion ||
           hit(125,648)!=A::Observe || hit(251,648)==A::Observe || hit(700,615)!=A::NewGalaxy){
            std::cerr<<"Map controls and camera area disagree at height "<<size.y<<"\n";
            return 1;
        }
        if(hit(44,40,Query::Activate,false)!=A::Panel || hit(125,648,Query::Activate,false)!=A::Observe ||
           hit(525,605,Query::Activate,false)!=A::None || hit(700,615,Query::Hover,false)!=A::None ||
           hit(862,600,Query::Activate,false)!=A::None || hit(722,640,Query::Activate,false)!=A::NewGalaxy ||
           hit(1150,660,Query::Activate,false)!=A::None || hit(1150,660)!=A::Panel){
            std::cerr<<"Missing map artwork left an invisible control or blocked the camera\n";
            return 1;
        }
        hud.enabled[size_t(A::NewGalaxy)]=false;
        if(hit(700,615)!=A::Panel || hit(700,615,Query::Hover)!=A::NewGalaxy)return 1;
        hud.universe=false;
        if(hit(700,615)!=A::Summary || hit(898,590)!=A::None || hit(525,605)!=A::Scale)return 1;
        hud.overlay=season_view::UniverseOverlay::Summary;
        if(hit(525,605)!=A::Toggle || hit(700,615)!=A::Panel)return 1;
        hud.overlay=season_view::UniverseOverlay::None;
        hud.universe=hud.enabled[size_t(A::NewGalaxy)]=true;
    }
    // Windows can resize the client while D3D keeps a 1920x1080 back buffer.
    const season_view::MapViewport viewport{1920,1080};
    Orbit frame{};
    frame.width=viewport.width;frame.height=viewport.height;
    const auto layout=season_view::universeLayout(frame,hud);
    for(ScreenPoint client:{ScreenPoint{1920,1080},ScreenPoint{2559,1369},ScreenPoint{1904,1075}}){
        for(ScreenPoint point:{ScreenPoint{1106,34},ScreenPoint{119,612},ScreenPoint{510,580},ScreenPoint{215,364}}){
            const auto onFrame=layout.display(point);
            const ScreenPoint mouse{onFrame.x*client.x/frame.width,onFrame.y*client.y/frame.height};
            const auto local=layout.local(viewport.fromClient(mouse,client.x,client.y));
            if(std::abs(local.x-point.x)>.01f || std::abs(local.y-point.y)>.01f)return 1;
            const auto expected=point.x==1106?A::Toggle:point.x==119?A::Observe:point.x==510?A::Scale:A::None;
            if(season_view::mapHit(local,hud,Query::Activate,sheet.edge(true))!=expected)return 1;
        }
    }
    if(viewport.ready(0,1080) || viewport.ready(1920,0) || season_view::MapViewport{}.ready(1920,1080) ||
       !viewport.ready(2559,1369))return 1;
    if(viewport.fromClient({12,34},0,0).x!=12 || season_view::MapViewport{}.fromClient({12,34},960,540).y!=34)return 1;
    InventoryEntry seed{};
    seed.seedChoice=ResourceKey(42);
    const auto library=inventoryActions(seed,InventoryTab::Library,{},false);
    const auto differentTab=inventoryActions(seed,InventoryTab::Journal,{},false);
    const auto locked=inventoryActions(seed,InventoryTab::Library,{},true);
    if(library.primary.command!=RowCommand::ChooseSpecies || library.secondary.command!=RowCommand::EditSeed ||
       differentTab.primary.command!=RowCommand::None || locked.primary.label || locked.secondary.label ||
       locked.primary.command!=RowCommand::None || locked.secondary.command!=RowCommand::None){
        std::cerr<<"Inventory library actions did not follow tab and save state\n";
        return 1;
    }
    InventoryEntry herd{};
    herd.task=InventoryTask::Relocate;
    herd.wildlife={7,TypeIDs::crt,0};
    const auto preview=inventoryActions(herd,InventoryTab::Ecology,InventoryTask::Relocate,false);
    if(preview.primary.command!=RowCommand::ApplyTask || std::wstring_view(preview.primary.label)!=L"Применить" ||
       preview.secondary.command!=RowCommand::Observe){
        std::cerr<<"Inventory preview lost confirmation or observation action\n";
        return 1;
    }
}
