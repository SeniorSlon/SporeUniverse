#include "../src/universe/map_hud.h"
#include "../src/universe/inventory.h"
#include "../src/universe/hud.h"
#include "../src/universe/wildlife.h"
#include <iostream>

using namespace native_galaxy::detail;

bool checkCellStatus(){
    World world;
    world.lineage.fromCell=true;
    world.lineage.stage=evolution::Stage::Cell;
    world.ecosystem=selection::found(evolution::Seed::Ocean,1);
    world.climate={.5f,0.f};
    world.water=.6f;
    for(unsigned turn=0;turn<5;++turn){
        ocean::advance(world.oceanFood,selection::population(world.ecosystem,true),world.water,world.climate.temperature);
        selection::advance(world.ecosystem,world.climate,0,world.water,ocean::selectionFood(world.oceanFood,world.water));
        selection::develop(world.ecosystem,world.climate,0,world.water,0);
    }
    const auto lead=selection::leader(world.ecosystem,true);
    if(!lead)return false;
    auto& branch=world.ecosystem.branches[*lead];
    world.population.count=selection::population(world.ecosystem);
    world.population.traits=selection::traits(branch);
    const auto status=[&]{return std::wstring(populationStatus(world));};
    if(world.population.count!=52 || status()!=L"Клетки могут жить в океане" ||
       emergenceGoal(world,branch.count,1.f)!=L"Для выхода на сушу нужно 32% воздуха.")return false;
    world.water=.05f;
    if(status()!=L"Среда губительна" || emergenceGoal(world,branch.count,1.f)!=L"Для выхода на сушу нужно 25% воды.")return false;
    world.water=.6f;
    world.climate={.8f,evolution::emergenceAtmosphere};
    const auto climate=evolution::populationClimate(evolution::Stage::Cell,world.climate);
    const auto suitability=ecology::habitat(climate,world.population.traits,0);
    if(status()!=L"Клетки могут жить в океане" ||
       emergenceGoal(world,branch.count,suitability)!=L"Выход на сушу · ведущей линии не подходит температура.")return false;
    world.climate.temperature=world.population.traits.temperature;
    const auto goal=[&]{
        const auto habitat=evolution::populationClimate(evolution::Stage::Cell,world.climate);
        return emergenceGoal(world,branch.count,ecology::habitat(habitat,world.population.traits,0));
    };
    branch.count=evolution::emergencePopulation-1;
    world.population.count=selection::population(world.ecosystem);
    if(goal()!=L"Для выхода на сушу нужно 30 особей в ведущей линии.")return false;
    ++branch.count;
    ++world.population.count;
    if(goal()!=L"Выход на сушу · 0%")return false;
    world.lineage.progress=branch.progress=6;
    if(goal()!=L"Выход на сушу · 26%")return false;
    world.lineage.progress=branch.progress=0;
    // Starting at whole percentages, repeated terrain edits can stop just below a displayed threshold.
    world.lineage.settlements=1;
    if(showSettlementGoal(world))return false;
    world.climate.atmosphere=.82f;
    for(int i=0;i<5;++i)world.climate.atmosphere=galaxy_stage::terraformStep(world.climate.atmosphere,false);
    if(world.climate.atmosphere>=evolution::emergenceAtmosphere ||
       goal()!=L"Для выхода на сушу добавь воздуха. Сейчас чуть меньше 32%.")return false;
    world.climate.atmosphere=evolution::emergenceAtmosphere;
    if(goal()!=L"Выход на сушу · 0%")return false;
    world.water=.65f;
    for(int i=0;i<4;++i)world.water=galaxy_stage::terraformStep(world.water,false);
    if(world.water>=evolution::emergenceWater ||
       goal()!=L"Для выхода на сушу добавь воды. Сейчас чуть меньше 25%.")return false;
    world.water=evolution::emergenceWater;
    if(goal()!=L"Выход на сушу · 0%")return false;
    world.lineage.stage=evolution::Stage::Creature;
    if(!showSettlementGoal(world))return false;
    world.climate={world.population.traits.temperature,0.f};
    return status()==L"Среда губительна";
}

bool checkSceneEvents(){
    season_view::UniverseView panel;
    World first,second;
    first.sceneEvent=first.deathReport=L"Клетки · погибло 2 · нехватка воды.";
    sceneEvents(panel,first);
    if(panel.sceneEvent!=first.deathReport || panel.deathReport!=first.deathReport || panel.hasSeparateDeathReport())return false;

    first.sceneEvent=L"Растения · прирост +4.";
    sceneEvents(panel,first);
    if(panel.sceneEvent!=first.sceneEvent || panel.deathReport!=first.deathReport || !panel.hasSeparateDeathReport())return false;

    second.sceneEvent=L"Экспедиция прибыла.";
    sceneEvents(panel,second);
    if(panel.sceneEvent!=second.sceneEvent || !panel.deathReport.empty() || panel.hasSeparateDeathReport())return false;
    second.deathReport=L"На суше погибло животное.";
    sceneEvents(panel,second);
    if(panel.deathReport!=second.deathReport)return false;

    panel.microscope=true;
    first.oceanEvent=first.deathReport;
    sceneEvents(panel,first);
    if(panel.sceneEvent!=first.oceanEvent || panel.deathReport!=first.deathReport || panel.hasSeparateDeathReport())return false;
    first.oceanEvent=L"Клетки · прирост +3.";
    sceneEvents(panel,first);
    if(panel.sceneEvent!=first.oceanEvent || panel.deathReport!=first.deathReport || !panel.hasSeparateDeathReport())return false;
    panel.microscope=false;
    sceneEvents(panel,first);
    if(panel.sceneEvent!=first.sceneEvent || panel.deathReport!=first.deathReport || !panel.hasSeparateDeathReport())return false;

    panel.microscope=true;
    first.oceanEvent=L"Другая линия · погибло 3 · нехватка воды.";
    sceneEvents(panel,first);
    if(panel.sceneEvent!=first.oceanEvent || panel.deathReport!=first.deathReport || !panel.hasSeparateDeathReport())return false;
    // The watched cell event is transient, the last loss survives a reload.
    first.oceanEvent.clear();
    sceneEvents(panel,first);
    if(!panel.sceneEvent.empty() || panel.deathReport!=first.deathReport || !panel.hasSeparateDeathReport())return false;
    sceneEvents(panel,World{});
    return panel.sceneEvent.empty() && panel.deathReport.empty() && !panel.hasSeparateDeathReport();
}

bool checkFoodForecast(){
    World world;
    world.climate={.5f,.65f};
    world.water=.6f;
    world.foodWeb=food::initial(2,1);
    world.lineage.stage=evolution::Stage::Creature;
    world.population.count=12;
    auto next=*world.foodWeb;
    const auto wild=forecastWildlife(world,next);
    if(next.plants!=43)return false;
    world.playerFounded=true;
    next=*world.foodWeb;
    const auto total=forecastWildlife(world,next);
    if(next.plants!=42 || total.grazed!=wild.grazed+1)return false;
    // At 37 plants, feeding before growth would reduce growth by one.
    for(unsigned plants:{36u,37u}){
        auto restored=*world.foodWeb;
        restored.plants=plants;
        if(!food::intervene(restored,food::Intervention::RestorePlants))return false;
        auto expected=restored;
        food::advance(expected,foodConditions(world));
        food::forage(expected.plants,12);
        forecastWildlife(world,restored);
        if(!(restored==expected) || restored.plants!=(plants==36?102u:104u) || world.foodWeb->plants!=36)return false;
    }
    world.playerFounded=false;
    world.lineage.fromCell=true;
    auto& branches=world.ecosystem.branches;
    branches[0].stage=evolution::Stage::Creature;
    branches[0].count=7;
    branches[1].stage=evolution::Stage::Creature;
    branches[1].count=6;
    branches[2].stage=evolution::Stage::Cell;
    branches[2].count=24;
    next=*world.foodWeb;
    forecastWildlife(world,next);
    if(next.plants!=41)return false;
    world.wildlifeHabitat.emplace();
    world.wildlifeAdvanced=evolution::generationSeconds;
    next=food::initial(2,0);
    forecastWildlife(world,next);
    if(next.plants!=34)return false;
    world.plantStocks.emplace();
    auto stocks=*world.plantStocks;
    stocks[0].biomass=18;
    auto grown=stocks;
    species_habitat::advance(grown,foodConditions(world));
    next={18};
    forecastWildlife(world,next,nullptr,nullptr,&stocks);
    if(next.plants!=species_habitat::biomass(grown)-2 || stocks[0].biomass!=18)return false;
    next={};
    return forecastWildlife(world,next).grazed==0 && !next.plants && world.population.count==12;
}

bool checkSpeciesIntroduction(){
    season_view::UniverseView panel{};
    panel.inventoryTab=InventoryTab::Species;
    const auto check=[&](SpaceContext context,bool landable,bool enabled,const wchar_t* expected){
        panel.milestone.clear();
        speciesIntroduction(panel,context,landable);
        return panel.enabled[size_t(UniverseAction::InventoryIntroduce)]==enabled && panel.milestone==expected;
    };
    if(!check(SpaceContext::SolarSystem,true,true,L"Здесь показаны виды планеты. Чтобы добавить вид, открой вкладку «Добавить».") ||
       !check(SpaceContext::SolarSystem,false,false,L"Чтобы добавить вид, выбери каменистую планету.") ||
       !check(SpaceContext::Galaxy,true,false,L"Открой состав каменистой планеты на орбите.") ||
       !check(SpaceContext::None,true,false,L"Открой состав каменистой планеты на орбите.") ||
       !check(SpaceContext::Planet,true,false,L"Чтобы добавить новый вид, поднимись на орбиту."))return false;
    panel.readOnly=true;
    if(!check(SpaceContext::SolarSystem,true,false,L"Запись отключена. Проверь сохранение кампании."))return false;
    panel.readOnly=false;
    panel.milestone=L"Состав сохранён.";
    for(bool landable:{true,false}){
        speciesIntroduction(panel,SpaceContext::SolarSystem,landable);
        if(panel.milestone!=L"Состав сохранён." ||
           panel.enabled[size_t(UniverseAction::InventoryIntroduce)]!=landable)return false;
    }
    panel.inventoryTab=InventoryTab::Ecology;
    if(!check(SpaceContext::SolarSystem,true,true,L""))return false;
    panel.inventoryTab=InventoryTab::Library;
    return check(SpaceContext::SolarSystem,true,false,L"");
}

int main(){
    if(!checkCellStatus()){
        std::cerr<<"Orbit must separate ocean survival from the requirements for reaching land\n";
        return 1;
    }
    if(!checkSceneEvents()){
        std::cerr<<"The second event must show only the selected world's last distinct loss\n";
        return 1;
    }
    if(!checkFoodForecast()){
        std::cerr<<"Food forecast disagrees with generation order or changed the planet\n";
        return 1;
    }
    const auto plantHint=[](SpaceContext context,bool blocked=false,bool rockyPlanet=true){
        return std::wstring_view(emptyPlantHint(context,blocked,rockyPlanet));
    };
    if(plantHint(SpaceContext::SolarSystem)!=L"«Добавить» → «Добавить растение»." ||
       plantHint(SpaceContext::Planet)!=L"Поднимись на орбиту. «Добавить» → «Добавить растение»." ||
       plantHint(SpaceContext::SolarSystem,true)!=L"Запись отключена. Проверь сохранение." ||
       plantHint(SpaceContext::SolarSystem,false,false)!=L"Выбери каменистую планету." ||
       plantHint(SpaceContext::Galaxy)!=L"Открой состав планеты на орбите." ||
       plantHint(SpaceContext::None)!=plantHint(SpaceContext::Galaxy)){
        std::cerr<<"Empty plant hint does not follow the available inventory route\n";
        return 1;
    }
    if(!checkSpeciesIntroduction()){
        std::cerr<<"Species hint or introduction availability disagrees with planet inventory\n";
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
