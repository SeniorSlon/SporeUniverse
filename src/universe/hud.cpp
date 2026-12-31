#include "camera.h"
#include "world.h"
#include "surface_tools.h"
#include "generation.h"
#include "inventory.h"
#include "commands.h"
#include "hud.h"
#include "persistence.h"

namespace native_galaxy::detail {
std::optional<std::pair<uint32_t,uint32_t>> regionalContact(uint32_t galaxy){
    for(const auto& [a,b]:contacts){
        const auto first=worldsByPlanetId.find(a),second=worldsByPlanetId.find(b);
        if(first!=worldsByPlanetId.end() && second!=worldsByPlanetId.end() && !first->second.destroyed && !second->second.destroyed &&
           first->second.galaxy==galaxy && second->second.galaxy==galaxy)
            return std::pair{a,b};
    }
    return {};
}
std::wstring mapSummary(uint32_t galaxy,const cStarRecord* star){
    unsigned surveyed=0,inhabited=0,space=0,listed=0,playerColonies=0;
    std::set<uint32_t> surveyedStarIDs;
    std::wstring inhabitants,colonyRoute;
    std::set<uint32_t> lineages;
    for(const auto& [key,world]:worldsByPlanetId){
        if(world.destroyed || world.galaxy!=galaxy || (star && systemID(key)!=star->mKey.internalValue))continue;
        ++surveyed;
        surveyedStarIDs.insert(systemID(key));
        if(!world.population.count)continue;
        ++inhabited;
        space+=world.lineage.stage==evolution::Stage::Space;
        lineages.insert(world.lineage.founder);
        if(const auto origin=worldsByPlanetId.find(world.lineage.founder);
           key!=world.lineage.founder && origin!=worldsByPlanetId.end() && world.playerColony){
            if(!playerColonies)colonyRoute=origin->second.name+L" → "+world.name;
            ++playerColonies;
        }
        if(star && listed<4){
            ++listed;
            inhabitants+=L"\n"+world.name+L" · "+assetName(world.species)+L" · "+stageName(world.lineage.stage);
        }
    }
    std::wstring result=star?L"Известных каменистых миров: ":L"Обследованных систем: "+std::to_wstring(surveyedStarIDs.size())+
        L"\nИзвестных каменистых миров: ";
    result+=std::to_wstring(surveyed)+L" · населено: "+std::to_wstring(inhabited)+L" · освоили космос: "+std::to_wstring(space);
    if(playerColonies)
        result+=L"\nКолонии твоих линий: "+std::to_wstring(playerColonies)+L" · "+colonyRoute;
    if(star){
        if(auto* manager=Simulator::cStarManager::Get()){
            const auto empire=manager->mEmpires.find(star->mEmpireID);
            if(empire!=manager->mEmpires.end() && empire->second){
                unsigned settled=0;
                for(const auto& system:empire->second->mStars)
                    if(system)for(const auto& planet:system->mPlanets)
                        if(planet && !planet->IsDestroyed() && planet->mTechLevel==Simulator::TechLevel::Empire)++settled;
                result+=L"\nДержава Spore: "+wide(empire->second->mEmpireName)+L" · систем: "+
                    std::to_wstring(empire->second->mStars.size())+L" · известных колоний: "+std::to_wstring(settled);
            }
        }
        if(!surveyed)result+=L"\nОткрой систему, чтобы узнать её обитателей.";
        result+=inhabitants;
        if(inhabited>listed)result+=L"\nИ ещё "+std::to_wstring(inhabited-listed)+L" населённых миров.";
    }
    const World* first=nullptr;
    const World* second=nullptr;
    const World* galaxyFirst=nullptr;
    const World* galaxySecond=nullptr;
    unsigned links=0,galaxyLinks=0;
    for(const auto& [a,b]:contacts){
        const auto& left=worldsByPlanetId.at(a);
        const auto& right=worldsByPlanetId.at(b);
        if(left.destroyed || right.destroyed || left.galaxy!=galaxy || right.galaxy!=galaxy)continue;
        ++galaxyLinks;
        if(!galaxyFirst){galaxyFirst=&left;galaxySecond=&right;}
        if(star && !lineages.count(a) && !lineages.count(b))continue;
        ++links;
        if(!first){first=&left;second=&right;}
    }
    result+=L"\nЗафиксированных обменов исследованиями: "+std::to_wstring(links);
    if(!first && galaxyFirst){
        result+=L" · в галактике: "+std::to_wstring(galaxyLinks);
        first=galaxyFirst;
        second=galaxySecond;
    }
    if(!first)return result;
    result+=L"\n\nРадиосводка первого контакта линий";
    result+=L"\n"+first->name+L"  «Принимаете сигнал? Мы передаём результаты исследований.»";
    result+=L"\n"+second->name+L"  «Получили. Отправляем наши данные в ответ.»";
    return result+L"\nЭффект в симуляции — бонус к развитию. Торговые сделки не учитываются.";
}
std::wstring census(const World& world){
    auto value=std::to_wstring(world.population.count)+L" особей";
    const int change=world.generation || !world.population.count?world.lastPopulationChange:0;
    if(change)value+=L" ("+std::wstring(change>0?L"+":L"")+std::to_wstring(change)+L")";
    return value;
}
std::wstring planetGoal(const World& world){
    using evolution::Stage;
    using evolution::Requirement;
    const auto& lineage=world.lineage;
    const auto& p=world.population;
    if(world.flight){
        const auto target=worldsByPlanetId.find(world.flight->destination);
        const auto progress=unsigned(expedition::progress(*world.flight,elapsed/evolution::generationSeconds)*100.f);
        return L"Экспедиция · "+(target==worldsByPlanetId.end()?std::wstring(L"другая система"):target->second.name)+
            L" · в пути "+std::to_wstring(progress)+L"%";
    }
    if(lineage.settlements && p.count){
        if(world.playerFounded){
            const auto descendant=std::find_if(worldsByPlanetId.begin(),worldsByPlanetId.end(),[&](const auto& entry){
                const auto& [id,candidate]=entry;
                return id!=lineage.founder && candidate.playerColony && candidate.lineage.founder==lineage.founder &&
                    !candidate.destroyed && candidate.population.count;
            });
            if(descendant!=worldsByPlanetId.end())return L"Колония твоей линии · "+descendant->second.name+L".";
        }
        return L"Потомки основали колонию в другой системе.";
    }
    if(!p.count)return canIntroduce(world,true)?L"Посей клетки или подсели наземный вид.":
        L"Добавь воды для клеток или подсели наземный вид.";
    auto conditions=world.climate;
    if(lineage.stage==Stage::Cell)conditions.atmosphere=std::max(conditions.atmosphere,.56f);
    const auto bonus=lineage.fromCell && lineage.stage<Stage::Civilization?0u:std::min(4u,lineage.exchanges);
    const auto flora=availableFlora(world);
    const auto suitability=ecology::habitat(conditions,p.traits,flora+bonus);
    switch(evolution::habitatRequirement(lineage.stage,world.water,world.climate.atmosphere,flora,suitability)){
    case Requirement::Water:return L"Для развития нужно больше воды.";
    case Requirement::Atmosphere:return L"Для развития нужна более плотная атмосфера.";
    case Requirement::Flora:return L"Для развития нужны растения или более подходящий климат.";
    case Requirement::Met:break;
    }
    if(lineage.stage==Stage::Tribe || lineage.stage==Stage::Civilization){
        if(world.water<.18f)return L"Снабжение остановлено · для урожая нужна вода.";
        if(world.climate.atmosphere<.36f)return L"Снабжение остановлено · нужна более плотная атмосфера.";
        if(lineage.stage==Stage::Tribe && !world.society.foodDeliveries)
            return L"Следующий этап откроется после доставки продовольствия.";
        if(lineage.stage==Stage::Civilization && !world.society.materialDeliveries)
            return L"Выход в космос начнётся после доставки материалов.";
    }
    if(suitability<evolution::viableHabitat)return L"Для роста популяции подбери температуру и атмосферу.";
    if(lineage.stage==Stage::Space){
        if(leadingPopulation(world)<evolution::settlementPopulation)
            return L"Экспедиция · Нужно "+std::to_wstring(evolution::settlementPopulation)+L" особей в ведущей линии.";
        if(world.playerFounded && lineage.progress<evolution::expeditionReadiness)
            return L"Экспедиция · Подготовка "+std::to_wstring(lineage.progress)+L"%. Продолжи разведку.";
        return world.playerFounded?L"Экспедиция · Ищет мир, где сможет подготовить атмосферу.":
            L"Экспедиция · Ищет пригодный мир в разведанных системах.";
    }
    const auto minimum=evolution::stagePopulation[unsigned(lineage.stage)];
    if(leadingPopulation(world)<minimum)
        return L"Для развития нужно "+std::to_wstring(minimum)+L" особей в ведущей линии.";
    const auto next=Stage(unsigned(lineage.stage)+1);
    return std::wstring(L"Следующий этап · ")+stageName(next)+L" "+std::to_wstring(
        evolution::progressPercent(lineage.stage,lineage.progress))+L"%";
}
void refresh(SpaceContext context){
    view={};
    view.overlay=overlay;
    view.readOnly=saveBlocked;
    if(overlay==season_view::UniverseOverlay::SaveFailed || overlay==season_view::UniverseOverlay::ExitFailed)
        view.saveError=notice;
    view.open=open;
    view.microscope=viewingColony;
    view.playing=playing;
    view.universe=universeOpen;
    view.section=universeOpen?L"КАРТА ВСЕЛЕННОЙ":L"ЗАРОЖДЕНИЕ ЖИЗНИ";
    view.enabled[size_t(UniverseAction::Toggle)]=true;
    if(!open)return;
    const auto allow=[](UniverseAction action,bool enabled){view.enabled[size_t(action)]=enabled;};
    auto* record=selectedRecord();
    const World* stored=selectedWorld();
    const bool map=context==SpaceContext::Galaxy;
    view.map=map && !viewingColony;
    const World local=record && !stored?snapshot(*record):World{};
    const World* world=stored?stored:(record?&local:nullptr);
    previousContext=context;
    if(!map && world){
        view.sceneEvent=viewingColony?world->oceanEvent:world->sceneEvent;
        if(usesLogistics(civicPopulation(*world)) && world->society.founded && !viewingColony){
            const auto& state=world->society;
            constexpr const wchar_t* names[]{L"Хранилище",L"Мастерская"};
            for(unsigned i=0;i<state.communities.size();++i){
                const auto& site=state.communities[i];
                view.communityStocks[i]=std::wstring(names[i])+L"\nЕда "+std::to_wstring(site.food)+
                    L" · материалы "+std::to_wstring(site.materials);
            }
            if(state.shipment.cargo!=society::Cargo::None){
                view.cargo=std::wstring(cargoName(state.shipment.cargo))+L" · "+std::to_wstring(state.shipment.amount);
                constexpr unsigned routeSteps=16;
                const auto phase=unsigned(std::clamp(elapsed/evolution::generationSeconds,0.f,1.f)*routeSteps);
                view.cargoStep=state.shipment.from==society::granary?phase:routeSteps-phase;
            }
        }
    }
    if(planetDraft){
        const auto& draft=*planetDraft;
        const auto& design=draft.design;
        constexpr const wchar_t* terrains[]{L"Континенты",L"Архипелаг",L"Горный мир",L"Пустыня"};
        const auto percent=[](float value){return std::to_wstring(int(std::lround(value*100.f)))+L"%";};
        view.title=design.name.empty()?L"Имя планеты":design.name;
        if(draft.naming)view.title+=L"│";
        view.namingPlanet=draft.naming;
        view.terrain={L"Температура "+percent(design.temperature),L"Атмосфера "+percent(design.atmosphere),
            L"Вода "+percent(design.water)};
        view.planetEditor={terrains[unsigned(design.terrain)],L"Внешняя орбита "+percent(design.orbit),
            L"Радиус "+std::to_wstring(int(std::lround(draft.radius*57.29578f)))+L"°",L"Сила "+percent(draft.strength)};
        view.location=L"Мазки  "+std::to_wstring(design.brushes.size())+L" / "+std::to_wstring(planet_design::maxBrushes);
        view.outcome=draft.message;
        constexpr UniverseAction tools[]{UniverseAction::RaiseTerrain,UniverseAction::LowerTerrain,UniverseAction::SmoothTerrain};
        view.brush=tools[unsigned(draft.brush)];
        for(const auto action:{UniverseAction::NamePlanet,UniverseAction::TerrainPrevious,UniverseAction::TerrainNext,
            UniverseAction::RaiseTerrain,UniverseAction::LowerTerrain,UniverseAction::SmoothTerrain,
            UniverseAction::Cool,UniverseAction::Warm,UniverseAction::ThinAir,UniverseAction::ThickenAir,
            UniverseAction::Drain,UniverseAction::AddWater,UniverseAction::BrushSmaller,UniverseAction::BrushLarger,
            UniverseAction::BrushWeaker,UniverseAction::BrushStronger,UniverseAction::OrbitCloser,UniverseAction::OrbitFarther})
            allow(action,true);
        allow(UniverseAction::CommitPlanet,design.name.find_first_not_of(L" \t")!=std::wstring::npos);
        allow(UniverseAction::UndoBrush,!draft.strokeStarts.empty());
        return;
    }
    const bool surface=context==SpaceContext::Planet;
    if(surface)view.section.clear();
    if(!map){
        if(const auto* system=Simulator::GetActiveStarRecord();system && !system->mName.empty())
            view.system=wide(system->mName);
    }
    if(landingTarget){
        view.location=L"Спуск на поверхность";
        view.title=world?world->name:L"Выбранная планета";
        view.outcome=L"Spore загружает выбранную планету…";
        view.enabled[size_t(UniverseAction::Toggle)]=false;
        return;
    }
    if(surfaceToolPending()){
        view.location=L"Терраформирование до T3";
        view.title=world?world->name:L"Выбранная планета";
        view.staffPending=true;
        view.staffProgress=int(galaxy_stage::staffProgress(GetTickCount64(),staffStarted,staffStarted+staffPresentationMs));
        view.enabled[size_t(UniverseAction::Toggle)]=false;
        return;
    }
    view.location=map?L"Звёздная карта":surface && world && world->lineage.stage==evolution::Stage::Cell?
        L"Жизнь в океане":surface?L"Наблюдение на поверхности":L"Миры звёздной системы";
    view.title=map?(starIndex<nearbyStars.size()?wide(nearbyStars[starIndex]->mName):L"Обзор звёзд"):
        (world?world->name:L"Нет доступных миров");
    if(universeOpen){
        view.location=L"Открыто галактик: "+std::to_wstring(galaxies.size());
        view.title=universeSelection<galaxies.size()?galaxies[universeSelection].name:L"Вселенная";
    }
    view.onSurface=surface && !universeOpen;
    const bool multiple=universeOpen?galaxies.size()>1:!surface &&
        (map?nearbyStars.size()>1:worlds.size()>1);
    allow(UniverseAction::Previous,multiple);
    allow(UniverseAction::Next,multiple);
    const bool landable=record && rocky(*record);
    const bool canEdit=!map && !surface && world && landable && !saveBlocked;
    const bool canTerraform=!map && (!surface || borrowedSurface) && world && landable && !saveBlocked &&
        !liftDeadline;
    if(!canTerraform)terraforming=false;
    view.terraforming=terraforming;
    allow(UniverseAction::PlanetInventory,!map && !viewingColony && record && !liftDeadline);
    allow(UniverseAction::Terraform,canTerraform);
    allow(UniverseAction::FreeCamera,borrowedSurface && surface && !terraforming && !liftDeadline);
    view.freeCamera=surfaceFlight?L"Обзор планеты":L"Свободная камера";
    const auto calculate=(terraforming || (world && world->staffOfLife))?spore_sdk::nativeTScore():nullptr;
    auto* terra=canTerraform && terraforming?Simulator::cTerraformingManager::Get():nullptr;
    // An existing T3 habitat needs no climate conversion.
    const bool staffAvailable=terra && (calculate || terra->GetTScore(record)>=staffTScore);
    allow(UniverseAction::StaffOfLife,staffAvailable);
    allow(UniverseAction::PlanetBuster,canTerraform && terraforming);
    allow(UniverseAction::NewPlanet,context==SpaceContext::SolarSystem && !viewingColony && !saveBlocked && !liftDeadline);
    if(terraforming){
        const auto percent=[](float value){return std::to_wstring(int(std::lround(value*100.f)))+L"%";};
        view.terrain={L"Температура  "+percent(world->climate.temperature),
            L"Атмосфера  "+percent(world->climate.atmosphere),L"Вода  "+percent(world->water)};
        const bool canScore=!world->staffOfLife || calculate;
        const bool canAdjust=canScore || world->water<=0.f;
        allow(UniverseAction::Cool,canAdjust && world->climate.temperature>0.f);
        allow(UniverseAction::Warm,canAdjust && world->climate.temperature<1.f);
        allow(UniverseAction::ThinAir,canAdjust && world->climate.atmosphere>0.f);
        allow(UniverseAction::ThickenAir,canAdjust && world->climate.atmosphere<1.f);
        allow(UniverseAction::Drain,world->water>0.f && (canScore || galaxy_stage::terraformStep(world->water,false)<=0.f));
        allow(UniverseAction::AddWater,canScore && world->water<1.f);
    }
    allow(UniverseAction::Observe,map || (!surface && landable));
    allow(UniverseAction::MapMedallion,view.map);
    view.observe=universeOpen?L"Назад к звёздам":map?L"Во Вселенную":landable?L"К поверхности":L"";
    allow(UniverseAction::Summary,map);
    if(viewingColony)view.observe.clear();
    else if(!map && !surface && world && world->population.count && world->lineage.stage==evolution::Stage::Cell){
        allow(UniverseAction::Observe,true);
        view.observe=L"Рассмотреть клетки";
    }
    if(borrowedSurface && surface){
        allow(UniverseAction::Observe,!liftDeadline);
        view.observe=(focusingCreature() || galaxy_wildlife_view::cameraActive() ||
            (populationView && galaxy_surface::cameraActive()))?L"Общий вид":L"К существам";
        allow(UniverseAction::Settlement,!terraforming && !liftDeadline &&
            record && record->mTechLevel>=Simulator::TechLevel::Tribe);
    }
    if(universeOpen){
        if(saveBlocked)view.galaxyUnavailable=L"Запись отключена. Проверьте сохранение кампании.";
        else if(galaxies.size()>=galaxySaveCapacity)view.galaxyUnavailable=L"Достигнут предел галактик в этой кампании.";
        else if(galaxyRoots.empty())view.galaxyUnavailable=L"Нет свободных звёзд для новой галактики.";
        allow(UniverseAction::NewGalaxy,view.galaxyUnavailable.empty());
    }
    allow(UniverseAction::SaveCampaign,!saveBlocked && !landingTarget && !liftDeadline);
    allow(UniverseAction::SowCell,canEdit && !terraforming && canIntroduce(*world,true));
    view.selectStarFirst=map && !universeOpen && starIndex>=nearbyStars.size();
    allow(UniverseAction::Scale,!liftDeadline && !view.selectStarFirst);
    view.scale=universeOpen?L"Открыть галактику":surface?L"На орбиту":map?L"Открыть систему":L"К звёздам";
    allow(UniverseAction::EditSpecies,canEdit && !terraforming && canIntroduce(*world,false));
    allow(UniverseAction::Seed,canEdit && !terraforming && species.instanceID && canIntroduce(*world,false));
    allow(UniverseAction::ObserveOcean,!map && !surface && !terraforming && world &&
        world->lineage.stage!=evolution::Stage::Cell && selection::leader(world->ecosystem,true));
    const World* selfSufficient=nullptr;
    for(const auto& [key,catalogued]:worldsByPlanetId){
        if(catalogued.playerExpansion)selfSufficient=&catalogued;
    }
    allow(UniverseAction::Play,!saveBlocked);
    if(!map && world && world->foodWeb && !terraforming){
        const auto& web=*world->foodWeb;
        view.wildlifeCensus=L"Корм: "+std::to_wstring(web.plants)+L" · Травоядные: "+
            std::to_wstring(web.herbivores)+L" · Хищники: "+std::to_wstring(web.predators);
    }
    if(!map && world){
        const auto& climate=world->climate;
        if(world->population.count && world->water<.25f)view.climate=L"Мало воды";
        if(world->species.instanceID){
            if(world->lineage.fromCell){
                view.species=world->population.count?L"Океан: "+std::to_wstring(selection::population(world->ecosystem,true))+
                    L" · Суша: "+std::to_wstring(selection::population(world->ecosystem,false)):L"Линии вымерли";
            }else view.species=assetName(world->species);
            if(!viewingColony && species.instanceID && species!=world->species)view.species+=L"   ·   Выбран другой вид";
        }else if(species.instanceID)view.species=L"Готов к заселению: "+assetName(species);
        const auto& p=world->population;
        if(!world->species.instanceID && world->foodWeb)view.outcome=L"Дикая экосистема · см. состав планеты в меню";
        else if(!world->species.instanceID)view.outcome=surface?L"Местные виды пока не обнаружены.":
            L"Жизнь ещё не появилась. Можно посеять её в этом мире.";
        else if(!p.count)view.outcome=L"Популяция исчезла · "+census(*world);
        else{
            const auto quality=ecology::habitat(climate,p.traits,world->plants);
            const auto shown=galaxy_surface::shownStage();
            const bool waiting=borrowedSurface && record && needsPopulationView(*world,*record) && !shown;
            view.outcome=waiting?(populationUnavailable?populationFailure(*populationUnavailable):
                populationView?L"Существа пока вне поля зрения.":L"Ищем место обитания…"):
                std::wstring(stageName(world->lineage.stage))+L" · "+census(*world)+
                L" · Поколение "+std::to_wstring(world->generation)+L"\n"+
                (world->lineage.stage==evolution::Stage::Cell && world->water<.25f?L"Мало воды для развития":
                quality<.28f?L"Среда губительна":p.adaptations?L"Потомки приспособились":L"Популяция развивается");
        }
    }else view.outcome=map?L"Выбери звезду на карте и приблизь её колёсиком.":L"В этой системе пока нет доступных миров.";
    if(surface && borrowedSurface && record){
        if(populationView && galaxy_surface::shownStage() &&
           (galaxy_surface::cameraActive() || nativeStage(*record)<evolution::Stage::Tribe)){
            view.outcome=L"На поверхности: посеянные существа";
        }else if(!world || nativeStage(*record)>=evolution::Stage::Tribe || !needsPopulationView(*world,*record)){
            auto resident=nativeSpecies(*record);
            if(focusingCreature()){
                if(auto* animal=nativeCreature({*wildlifeSubject,focusKind==FocusKind::Citizen})){
                    resident=creatureKey(animal->GetModelKey());
                    if(!resident.instanceID)resident=creatureKey(animal->mSpeciesKey);
                }
            }
            const auto displayed=world && world->population.count && !focusingCreature()?world->species:resident;
            view.species=displayed.instanceID?assetName(displayed):L"Жители пока не обнаружены";
            view.outcome=world && world->population.count?L"":std::wstring(L"Этап местных жителей: ")+stageName(nativeStage(*record));
        }
        if(world && world->population.count)
            view.outcome+=(view.outcome.empty()?std::wstring():std::wstring(L"\n"))+L"Этап популяции: "+stageName(world->lineage.stage)+L" · "+
                census(*world);
        else if(world && world->species.instanceID)
            view.outcome+=L"\nПопуляция исчезла · "+census(*world);
        if(world && abandonedSettlement(*world,*record))
            view.outcome=std::wstring(nativeStage(*record)>=evolution::Stage::Civilization?
                L"Заброшенный город":L"Заброшенное поселение")+
                (world->population.count?L"\nНа планете остались другие формы жизни.":L"\nПопуляция вымерла.");
    }
    if(surface && galaxy_surface::active())view.climate=viewingColony?
        L"ПКМ — сдвиг   ·   Колесо — масштаб":L"ПКМ — осмотр   ·   Колесо — масштаб";
    if(populationView && galaxy_surface::cameraActive())view.location=L"Наблюдение за популяцией";
    if(const auto plant=galaxy_wildlife_view::focusedPlant();plant.instanceID){
        view.location=L"Наблюдение за растением";
        view.species=assetName(plant,L"Растение");
        view.climate=L"ПКМ — осмотр   ·   Колесо — масштаб";
    }else if(const auto focused=galaxy_wildlife_view::focusedAnimal();focused && world && world->wildlifeHabitat){
        const auto& actors=world->wildlifeHabitat->population.animals;
        const auto animal=std::find_if(actors.begin(),actors.end(),[&](const auto& actor){return actor.id==*focused;});
        if(animal!=actors.end()){
            constexpr const wchar_t* activities[]{L"бродит",L"ищет корм",L"питается",L"охотится",L"убегает",L"ищет пару"};
            view.location=std::wstring(L"Поведение: ")+activities[unsigned(animal->behavior)];
            view.species=assetName(world->faunaRoster[animal->species]);
        }
    }else if(wildlifeSubject){
        constexpr const wchar_t* names[]{L"Дикие существа",L"Житель поселения",L"Племя",L"Город",L"Гнездо стада"};
        view.location=focusKind==FocusKind::City && record && record->mTechLevel==Simulator::TechLevel::Empire?
            L"Космическая колония":names[unsigned(focusKind)];
        if(world && record && abandonedSettlement(*world,*record)){
            if(focusKind==FocusKind::City)view.location=L"Заброшенный город";
            if(focusKind==FocusKind::Tribe)view.location=L"Заброшенное поселение";
        }
        view.climate=L"ПКМ — осмотр   ·   Колесо — масштаб";
    }
    if(planetOverview){
        view.location=L"Обзор планеты";
        view.climate=L"Удерживай ПКМ для вращения\nКолесо — масштаб";
    }
    if(surfaceFlight){
        view.location=L"Свободный полёт над планетой";
        view.climate=L"ПКМ — взгляд · WASD — полёт\nE/Q — высота · Колесо — скорость";
    }
    if(canEdit && !terraforming && species.instanceID){
        if(!view.species.empty())view.species+=L"\n";
        view.species+=L"К заселению: "+assetName(species);
    }
    if(surface && borrowedSurface && !terraforming && !planetOverview && !surfaceFlight)
        view.climate+=L"\nЛКМ по жителю — выбор";
    if(liftDeadline)view.outcome=leaveAfterLift?L"Вселенная сохранена. Выходим на орбиту…":L"Возвращаемся на орбиту…";
    if(map)view.climate=L"WASD или ПКМ — обзор · Колесо — масштаб";
    if(universeOpen)view.outcome=L"Приблизь галактику колёсиком или выбери её и нажми Enter.";
    else if(map && !regionalNotice.empty())view.actionStatus=regionalNotice;
    else if(map)
        if(const auto link=regionalContact(activeGalaxy))
            view.actionStatus=L"Обмен исследованиями · "+worldsByPlanetId.at(link->first).name+L" и "+worldsByPlanetId.at(link->second).name+L".";
    if(view.map && !universeOpen){
        view.location=L"Звёзд на карте: "+std::to_wstring(nearbyStars.size());
        view.species=L"Колесо — масштаб";
    }
    if(!map && landable && world)view.milestone=planetGoal(*world);
    else if(!record || map)view.milestone=selfSufficient?L"Самостоятельная жизнь. Потомки с "+
        selfSufficient->name+L" основали колонию.":L"Посей жизнь и помоги её потомкам заселить другой мир.";
    if(universeOpen)view.species=L"Известные космические расы: "+std::to_wstring(knownSpaceSpecies(worldsByPlanetId));
    if(record && !surface && record->mType==Simulator::PlanetType::GasGiant){
        view.climate=L"Газовый гигант";
        view.species.clear();
        view.outcome=L"Доступен для осмотра с орбиты.";
    }else if(record && !surface && record==Simulator::GetPlayerHomePlanet())
        view.climate=L"Родная планета капитана";
    if(viewingColony && world){
        const auto aquatic=selection::population(world->ecosystem,true);
        const auto land=selection::population(world->ecosystem,false);
        const auto* surfaceRecord=selectedRecord();
        allow(UniverseAction::Observe,surfaceRecord && rocky(*surfaceRecord) && land>0);
        view.outcome=L"Клетки: "+std::to_wstring(aquatic)+L" · "+std::to_wstring(selection::living(world->ecosystem,true))+
            L" линий\nПитательные вещества: "+std::to_wstring(world->oceanFood)+
            L" · съедено "+std::to_wstring(world->oceanMeal);
        const auto leader=world->playerHerd?world->playerHerd:selection::leader(world->ecosystem);
        view.species=land && leader?std::wstring(L"На суше: ")+stageName(world->ecosystem.branches[*leader].stage)+
            L" · "+std::to_wstring(land)+L" особей":L"Потомки клеток пока в океане";
        if(const auto leader=selection::leader(world->ecosystem,true)){
            const auto& branch=world->ecosystem.branches[unsigned(*leader)];
            view.milestone=L"Выход на сушу: "+std::to_wstring(std::min(100u,
                branch.progress*100u/evolution::emergenceProgress))+L"%";
            if(world->water<evolution::emergenceWater)view.milestone+=L" · Мало воды";
            else if(world->climate.atmosphere<evolution::emergenceAtmosphere)view.milestone+=L" · Мало воздуха";
            else if(branch.count<evolution::emergencePopulation)
                view.milestone+=L" · Мало особей";
            else if(land>=selection::introductionCapacity)view.milestone+=L" · Конкуренция";
        }
    }
    if(!saveBlocked && observedPlanet && observedPlanet==selected && !terraforming && !liftDeadline){
        const bool resident=observedResident && surface && borrowedSurface && nativeCreature(*observedResident);
        allow(UniverseAction::EditObserved,editableObservedBranch() || resident);
    }
    if(!calculate && ((terraforming && !staffAvailable) || (world && world->staffOfLife)))
        view.location=L"T-уровень недоступен · "+view.location;
    else if(world && world->staffOfLife &&
            spore_sdk::tScore(world->climate.atmosphere,world->climate.temperature,calculate)>=staffTScore)
        view.location+=L" · T3";
    const auto now=GetTickCount64();
    if(lastNotice!=notice){
        lastNotice=notice;
        constexpr ULONGLONG noticeDurationMs=6000;
        noticeExpires=now+noticeDurationMs;
    }
    if(view.saveError.empty() && now>=noticeExpires){notice.clear();lastNotice.clear();}
    if(saveBlocked)view.outcome=L"Не удалось прочитать сохранение. Запись отключена.";
    if(!notice.empty()){
        if(viewingColony)view.actionStatus=notice;
        else if(surface && borrowedSurface && !liftDeadline)view.milestone=notice;
        else if(!liftDeadline)view.outcome=notice;
    }
    if(planetOnlyNotice!=notice)planetOnlyNotice.clear();
    const bool preferRegion=!universeOpen && !regionalNotice.empty() && !planetOnlyNotice.empty();
    if(view.map && (saveBlocked || !view.saveError.empty() || (!notice.empty() && !preferRegion)))
        view.actionStatus=view.outcome;
    if(terraforming && record && notice.empty()){
        if(!terra)view.milestone=L"Посох Жизни пока недоступен. Повторите после загрузки планеты.";
        else if(!staffAvailable)view.milestone=L"Для Посоха Жизни нужен расчёт T-уровня. Проверьте версию Spore.";
        else if(!surface)view.milestone=L"Посох Жизни применится после посадки. Уничтожение — с орбиты.";
    }
    if(overlay==season_view::UniverseOverlay::PlanetInventory && record && inventoryWorld==record->mKey.internalValue){
        constexpr auto pageSize=season_view::planetInventoryPageSize;
        const size_t pages=std::max(size_t(1),(planetInventory.size()+pageSize-1)/pageSize);
        const bool library=inventoryTab==InventoryTab::Library;
        const auto planetName=world?world->name:worldName(*record);
        view.title=library?L"Выбрать вид":planetName;
        view.location=library?L"Наземные виды · "+planetName:
            view.system.empty()?L"Состав планеты":L"Система «"+view.system+L"» · Состав планеты";
        view.inventoryTab=inventoryTab;
        view.milestone=inventoryFeedback;
        if(view.milestone.empty() && inventoryTab==InventoryTab::Species)
            view.milestone=surface?L"Чтобы добавить новый вид, поднимись на орбиту.":
                L"Здесь показаны виды планеты. Чтобы добавить вид, открой вкладку «Добавить».";
        if(view.milestone.empty() && inventoryTab==InventoryTab::Introduce)
            view.milestone=L"Выбери устойчивость и сохрани копию вида в редакторе.";
        if(view.milestone.empty() && library)
            view.milestone=L"Выбор подготовит вид. Чтобы заселить планету, нажми «Заселить» на орбите.";
        const auto percent=[](float value){return std::to_wstring(int(std::lround(value*100.f)))+L"%";};
        if(world)view.details=L"Температура "+percent(world->climate.temperature)+L" · атмосфера "+
            percent(world->climate.atmosphere)+L" · вода "+percent(world->water);
        if(world && world->foodWeb && inventoryTab==InventoryTab::Ecology)
            view.details+=L" · запасы "+std::to_wstring(world->foodWeb->supplies)+L"/"+std::to_wstring(food::maximumSupplies);
        if(inventoryTab==InventoryTab::Colonies){
            const auto founder=world?worldsByPlanetId.find(world->lineage.founder):worldsByPlanetId.end();
            view.details=founder==worldsByPlanetId.end()?L"Исходный мир неизвестен":L"Исходный мир: "+founder->second.name;
            view.milestone=L"Ветви показывают колонии одной линии.";
        }
        if(planetInventory.empty())view.inventory.front().name=library?L"Нет доступных видов. Можно создать свой.":
            inventoryTab==InventoryTab::Colonies?L"У этой линии пока нет колоний.":
            inventoryTab==InventoryTab::Journal?
            L"В журнале этого мира пока нет событий.":L"Зарегистрированных видов и поселений нет.";
        for(size_t row=0;row<pageSize && inventoryPage*pageSize+row<planetInventory.size();++row){
            const auto& entry=planetInventory[inventoryPage*pageSize+row];
            auto& shown=view.inventory[row];
            shown={entry.name,entry.status,nullptr};
            if(entry.artwork.instanceID){
                const auto group=entry.artwork.typeID==TypeIDs::flr?GroupIDs::FloraModels:
                    entry.artwork.typeID==TypeIDs::cll?GroupIDs::CellModels:GroupIDs::CreatureModels;
                shown.artwork={entry.artwork.instanceID,entry.artwork.groupID,group};
            }
            const auto actions=currentInventoryActions(entry);
            shown.action=actions.primary.label;
            shown.find=actions.secondary.label;
        }
        view.outcome=pages>1?std::to_wstring(inventoryPage+1)+L" / "+std::to_wstring(pages):L"";
        allow(UniverseAction::Previous,inventoryPage>0);
        allow(UniverseAction::Next,inventoryPage+1<pages);
        allow(UniverseAction::InventoryCancelPreview,inventoryPreview.has_value());
        allow(UniverseAction::InventoryIntroduce,!library && !saveBlocked && context==SpaceContext::SolarSystem && rocky(*record));
        allow(UniverseAction::InventoryCreateSpecies,library && !saveBlocked);
    }
    if(overlay==season_view::UniverseOverlay::Summary){
        const auto id=universeOpen && universeSelection<galaxies.size()?galaxies[universeSelection].root:activeGalaxy;
        const auto* star=!universeOpen && starIndex<nearbyStars.size()?nearbyStars[starIndex].get():nullptr;
        view.details=mapSummary(id,star);
        view.details+=L"\n\nВся кампания · "+view.milestone;
    }
}
Orbit layout(float width,float height){
    Orbit orbit;
    orbit.width=width;orbit.height=height;
    return orbit;
}
}
