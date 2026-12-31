#include "camera.h"
#include "world.h"
#include "wildlife.h"
#include "surface_tools.h"
#include "editor.h"
#include "generation.h"
#include "navigation.h"
#include "persistence.h"

namespace native_galaxy::detail {
const wchar_t* stageName(evolution::Stage stage){
    constexpr const wchar_t* names[]{L"Клетка",L"Существо",L"Племя",L"Цивилизация",L"Космос"};
    return names[unsigned(stage)];
}
ResourceKey founderCreature(evolution::Seed seed){
    selection::Branch branch;
    branch.seed=seed;
    return galaxy_surface::landModel(branch);
}
using expedition::systemID;
const Math::Vector3* systemPosition(uint32_t id){
    const auto key=systemID(id);
    if(const auto it=systemPositions.find(key);it!=systemPositions.end())return &it->second;
    const auto* star=starById(key);
    return star?&systemPositions.try_emplace(key,star->mPosition).first->second:nullptr;
}
float systemDistanceSquared(uint32_t first,uint32_t second){
    const auto* a=systemPosition(first);
    const auto* b=systemPosition(second);
    if(!a || !b)return std::numeric_limits<float>::infinity();
    const auto delta=*a-*b;
    return delta.Dot(delta);
}
unsigned leadingPopulation(const World& world){
    const auto lead=world.playerHerd?world.playerHerd:selection::leader(world.ecosystem);
    return world.lineage.fromCell && lead?world.ecosystem.branches[*lead].count:world.population.count;
}
void populationEvent(World& world,std::wstring subject,unsigned gained,unsigned lost,const wchar_t* cause){
    if(lost)publishDeath(world,subject+L" · погибло "+std::to_wstring(lost)+L" · "+cause+L".");
    if(gained)publishEvent(world,subject+L" · прирост +"+std::to_wstring(gained)+L".");
}
const wchar_t* branchLoss(selection::LossCause cause){
    switch(cause){
    case selection::LossCause::ResourceCompetition:return L"конкуренция за ресурсы среды";
    case selection::LossCause::Climate:return L"непригодный климат";
    case selection::LossCause::OceanLoss:return L"нехватка воды";
    }
    return L"причина неизвестна";
}
const wchar_t* cargoName(society::Cargo cargo){
    return cargo==society::Cargo::Food?L"продовольствие":L"материалы";
}
void feedSeededCreatures(World& world){
    world.landFed=false;
    if(!world.foodWeb || (!world.playerFounded && !world.lineage.fromCell))return;
    using evolution::Stage;
    unsigned creatures=0;
    if(world.lineage.fromCell){
        for(const auto& branch:world.ecosystem.branches)
            if(branch.stage==Stage::Creature)creatures+=branch.count;
    }else if(world.lineage.stage==Stage::Creature)creatures=world.population.count;
    if(!creatures)return;
    const auto foraging=food::forage(world.foodWeb->plants,creatures);
    if(world.plantStocks)species_habitat::graze(*world.plantStocks,foraging.eaten);
    world.landFed=foraging.eaten!=0;
    if(world.landFed)publishEvent(world,L"Наземные существа съели корма: "+std::to_wstring(foraging.eaten)+L".");
    if(!foraging.deaths)return;
    if(world.lineage.fromCell){
        unsigned seen=0,assigned=0;
        for(auto& branch:world.ecosystem.branches){
            if(branch.stage!=Stage::Creature)continue;
            seen+=branch.count;
            const auto losses=foraging.deaths*seen/creatures;
            branch.count-=losses-assigned;
            assigned=losses;
        }
    }
    world.population.count-=foraging.deaths;
    populationEvent(world,L"Наземные существа",0,foraging.deaths,L"голод");
}
void syncObservedFlora(uint32_t planet,const World& world){
    if(!world.plantStocks || !borrowedSurface || selected!=planet)return;
    auto* record=Simulator::GetActivePlanetRecord();
    if(!record || record->mKey.internalValue!=planet)return;
    const auto plants=livingFlora(world);
    if(plants.size()==record->mPlantSpecies.size() &&
       std::equal(plants.begin(),plants.end(),record->mPlantSpecies.begin()))return;
    if(plants.empty())record->mPlantSpecies.clear();
    else record->mPlantSpecies.assign(plants.data(),plants.data()+plants.size());
}
CivicPopulation civicPopulation(const World& world){
    using evolution::Stage;
    if(!world.lineage.fromCell)return {world.lineage.stage,world.population.count,{}};
    if(world.playerHerd){
        const auto& branch=world.ecosystem.branches[*world.playerHerd];
        return {branch.stage,branch.count,world.playerHerd};
    }
    CivicPopulation result;
    for(unsigned slot=0;slot<world.ecosystem.branches.size();++slot){
        const auto& branch=world.ecosystem.branches[slot];
        if(branch.count && (branch.stage==Stage::Tribe || branch.stage==Stage::Civilization) &&
           std::pair{branch.stage,branch.count}>std::pair{result.stage,result.count})
            result={branch.stage,branch.count,slot};
    }
    return result;
}
bool usesLogistics(CivicPopulation population){
    return population.count && (population.stage==evolution::Stage::Tribe || population.stage==evolution::Stage::Civilization);
}
void cancelIdleShipment(World& world){
    if(world.society.shipment.cargo==society::Cargo::None || usesLogistics(civicPopulation(world)))return;
    world.society.shipment={};
    publishEvent(world,L"Доставка отменена: снабжение поселений завершилось.");
}
void advance(){
    const bool discovered=surveyNextSystem();
    if(std::none_of(worldsByPlanetId.begin(),worldsByPlanetId.end(),[](const auto& entry){
        const auto& world=entry.second;
        return world.flight || (!world.destroyed && (world.population.count || world.foodWeb ||
            world.society.shipment.cargo!=society::Cargo::None ||
            (world.lineage.fromCell && ((world.water>0.f && world.oceanFood<ocean::maximumFood) ||
                                       (world.water<=0.f && world.oceanFood)))));
    })){
        if(discovered)save();
        return;
    }
    std::wstring event;
    std::optional<unsigned> visualEvolution;
    bool emergedInView=false,extinctInView=false,returnedToOcean=false;
    for(auto& [key,world]:worldsByPlanetId){
        if(world.destroyed)continue;
        world.oceanEvent.clear();
        if(world.foodWeb){
            auto& web=*world.foodWeb;
            const auto before=web;
            food::Changes changes;
            if(world.wildlifeHabitat){
                const float elapsed=world.wildlifeAdvanced-evolution::generationSeconds;
                if(elapsed<0.f)advanceManagedWildlife(world,-elapsed);
                world.wildlifeAdvanced=std::max(0.f,elapsed);
                changes=std::exchange(world.wildlifeChanges,{});
                world.wildlifeEventReported.fill(false);
            }else{
                changes=food::advance(web,foodConditions(world),!world.plantStocks);
                if(world.plantStocks)species_habitat::graze(*world.plantStocks,changes.grazed);
            }
            if(world.plantStocks){
                std::array<species_habitat::PlantChanges,species_habitat::maximumPlantSpecies> plants{};
                const auto total=species_habitat::advance(*world.plantStocks,foodConditions(world),&plants);
                changes.plantGrowth+=total.growth;
                changes.plantDeaths+=total.deaths;
                for(size_t slot=0;slot<world.floraRoster.size();++slot){
                    const auto& change=plants[slot];
                    if(!change.deaths && !change.growth)continue;
                    const auto name=L"«"+assetName(world.floraRoster[slot],L"Растение")+L"»";
                    if(change.deaths)
                        publishDeath(world,name+L" · потеря биомассы "+std::to_wstring(change.deaths)+L" · условия ограничили рост.");
                    if(change.growth)
                        publishEvent(world,name+L" · прирост биомассы "+std::to_wstring(change.growth)+L".");
                }
                web.plants=species_habitat::biomass(*world.plantStocks);
            }
            world.foodReport=L"Съедено растений: "+std::to_wstring(changes.grazed)+L" · добыча: "+
                std::to_wstring(changes.hunted)+L" · родилось: "+
                std::to_wstring(changes.herbivoreBirths+changes.predatorBirths)+L" · погибло: "+
                std::to_wstring(changes.herbivoreDeaths+changes.predatorDeaths+changes.hunted);
            if(!world.wildlifeHabitat){
                if(!world.plantStocks)
                    populationEvent(world,L"Растения",changes.plantGrowth,changes.plantDeaths,L"условия ограничивают растительность");
                populationEvent(world,L"Травоядные",changes.herbivoreBirths,changes.herbivoreDeaths,
                    !changes.herbivoreHabitatLoss?L"нехватка корма":changes.herbivoreDeaths==changes.herbivoreHabitatLoss?
                    L"предел вместимости среды":L"предел вместимости среды и нехватка корма");
                populationEvent(world,L"Травоядные",0,changes.hunted,L"охота хищников");
                populationEvent(world,L"Хищники",changes.predatorBirths,changes.predatorDeaths,
                    !changes.predatorHabitatLoss?L"нехватка добычи":changes.predatorDeaths==changes.predatorHabitatLoss?
                    L"предел вместимости среды":L"предел вместимости среды и нехватка добычи");
                if(before.herbivores && !web.herbivores)addJournal(world,L"Травоядные исчезли из пищевой сети.");
                if(before.predators && !web.predators)addJournal(world,L"Хищники исчезли из пищевой сети.");
                if(before.plants && !web.plants)addJournal(world,L"Запас растительности исчерпан.");
            }
        }
        const auto aquatic=world.lineage.fromCell?selection::population(world.ecosystem,true):0u;
        world.oceanMeal=world.lineage.fromCell?ocean::advance(world.oceanFood,aquatic,world.water,world.climate.temperature):0u;
        if(world.oceanMeal)publishEvent(world,L"Клетки поглотили питательных веществ: "+std::to_wstring(world.oceanMeal)+L".");
        cancelIdleShipment(world);
        auto& p=world.population;
        const auto previousPopulation=p.count;
        const auto previousStage=world.lineage.stage;
        const auto previousProgress=world.lineage.progress;
        feedSeededCreatures(world);
        syncObservedFlora(key,world);
        if(!previousPopulation)continue;
        const auto social=civicPopulation(world);
        const auto civic=society::advance(world.society,social.stage,social.count,
            availableFlora(world),world.water,world.climate.atmosphere);
        if(civic.founded)publishEvent(world,L"Появились два поселения. Началось снабжение.");
        if(civic.dispatched.cargo!=society::Cargo::None)
            publishEvent(world,std::wstring(L"Отправлен груз · ")+cargoName(civic.dispatched.cargo)+
                L" +"+std::to_wstring(civic.dispatched.amount)+L".");
        if(civic.delivered.cargo!=society::Cargo::None)
            publishEvent(world,std::wstring(L"Поселение получило ")+cargoName(civic.delivered.cargo)+
                L" +"+std::to_wstring(civic.delivered.amount)+L".");
        if(civic.populationLoss){
            if(social.branch)world.ecosystem.branches[*social.branch].count-=civic.populationLoss;
            p.count-=civic.populationLoss;
            populationEvent(world,stageName(social.stage),0,civic.populationLoss,L"голод в поселении");
        }
        const bool progressReady=!usesLogistics(social) || civic.progressReady;
        bool evolved;
        if(world.lineage.fromCell){
            if(world.playerHerd && world.landFed){
                auto& herd=world.ecosystem.branches[*world.playerHerd];
                herd.temperature+=std::clamp(world.climate.temperature-herd.temperature,-.025f,.025f);
            }
            const auto changes=selection::advance(world.ecosystem,world.climate,availableFlora(world),world.water,
                ocean::selectionFood(world.oceanFood,world.water),world.playerHerd);
            for(unsigned i=0;i<world.ecosystem.branches.size();++i){
                const auto& change=changes.branches[i];
                if(!change.births && !change.deaths)continue;
                const auto& branch=world.ecosystem.branches[i];
                const bool cell=branch.stage==evolution::Stage::Cell;
                const auto model=cell?galaxy_surface::cellModel(branch):galaxy_surface::landModel(branch);
                populationEvent(world,assetName(model,cell?L"Клетки":L"Наземные существа"),
                    change.births,change.deaths,branchLoss(change.cause));
                if(cell && selected==key && viewingColony){
                    const auto watched=observedPlanet==key && observedBranch?observedBranch:selection::leader(world.ecosystem,true);
                    if(watched==i)world.oceanEvent=world.sceneEvent;
                }
            }
            const bool tribeReady=!civic.populationLoss && world.society.foodDeliveries>0 &&
                world.water>=.18f && world.climate.atmosphere>=.36f;
            const bool industryReady=social.stage==evolution::Stage::Civilization && civic.progressReady;
            const bool emerged=selection::develop(world.ecosystem,world.climate,availableFlora(world),world.water,
                world.lineage.exchanges,tribeReady,industryReady);
            if(emerged){
                if(!world.foodWeb)world.foodWeb=food::initial(world.plants,1);
                publishEvent(world,L"Клеточная линия вышла на сушу.");
            }
            emergedInView=emergedInView || (emerged && viewingColony && selected==key);
            p.count=selection::population(world.ecosystem);
            if(world.playerHerd && !world.ecosystem.branches[*world.playerHerd].count)world.playerHerd.reset();
            const auto leader=world.playerHerd?world.playerHerd:selection::leader(world.ecosystem);
            if(!leader){
                world.lastPopulationChange=-int(previousPopulation);
                world.lineage.progress=0;
                if(viewingColony && selected==key){
                    extinctInView=true;
                    event=world.name+L" · Все линии вымерли.";
                }
                ++world.generation;
                cancelIdleShipment(world);
                continue;
            }
            const auto& branch=world.ecosystem.branches[*leader];
            if(world.playerFounded && !world.playerHerd && branch.stage!=evolution::Stage::Cell)
                world.playerHerd=leader;
            syncLeader(world);
            ++world.lineage.turns;
            returnedToOcean=returnedToOcean || (borrowedSurface && selected==key &&
                previousStage!=evolution::Stage::Cell && branch.stage==evolution::Stage::Cell);
            evolved=previousStage<branch.stage;
            if(selected==key && world.playerHerd && !viewingColony &&
               (borrowedSurface || Simulator::GetCurrentContext()==SpaceContext::SolarSystem) &&
               (evolved || (previousStage==evolution::Stage::Creature &&
                branch.progress>=evolution::stageProgress[unsigned(evolution::Stage::Creature)]/2 &&
                previousProgress<evolution::stageProgress[unsigned(evolution::Stage::Creature)]/2)))visualEvolution=leader;
        }else{
            evolution::GenerationChanges changes;
            evolved=evolution::advance(world.lineage,p,world.climate,availableFlora(world),world.water,
                progressReady?evolution::SettlementProgress::Ready:evolution::SettlementProgress::Blocked,&changes);
            const auto& change=changes.population;
            populationEvent(world,stageName(previousStage),change.births,change.deaths,
                change.loss==ecology::LossCause::HabitatStress?L"неподходящие условия среды":L"предел вместимости среды");
            populationEvent(world,stageName(previousStage),0,changes.waterDeaths,L"нехватка воды");
        }
        world.lastPopulationChange=int(p.count)-int(previousPopulation);
        ++world.generation;
        if(evolved){
            publishEvent(world,std::wstring(L"Достигнут этап «")+stageName(world.lineage.stage)+L"».");
            if(selected==key)event=world.name+L" · "+stageName(world.lineage.stage);
            else if(world.galaxy==activeGalaxy)regionalNotice=world.name+L" · "+stageName(world.lineage.stage);
            if(world.lineage.stage==evolution::Stage::Creature){
                trace("atlas-cell-evolved-to-creature");
            }else if(world.lineage.stage==evolution::Stage::Tribe)trace("atlas-tribe-emerged");
            else if(world.lineage.stage==evolution::Stage::Civilization)trace("atlas-civilization-emerged");
            else trace("atlas-space-emerged");
        }
        cancelIdleShipment(world);
    }
    using galaxy_stage::ExpeditionNotice;
    expedition::Routes routes;
    struct CancelledLanding { World& origin; World& destination; };
    std::vector<CancelledLanding> occupied;
    for(auto& [origin,first]:worldsByPlanetId){
        if(!first.flight)continue;
        const auto id=first.flight->destination;
        const auto target=worldsByPlanetId.find(id);
        const auto outcome=routes.resume(first,leadingPopulation(first),
            target==worldsByPlanetId.end()?nullptr:&target->second,availableFlora);
        using expedition::Outcome;
        if(outcome==Outcome::Travelling)continue;
        if(outcome!=Outcome::Settled && outcome!=Outcome::AtmospherePrepared){
            const bool inhabited=outcome==Outcome::ConditionsChanged && target->second.population.count;
            const auto cancelled=outcome==Outcome::OriginLost?L"Экспедиция отменена · отправитель больше не может её поддерживать.":
                outcome==Outcome::TargetLost?L"Экспедиция отменена · цель недоступна.":
                inhabited?occupiedNotice(target->second.name,ExpeditionNotice::Journal):
                L"Экспедиция отменена · условия на "+target->second.name+L" изменились.";
            publishEvent(first,cancelled);
            if(target!=worldsByPlanetId.end())publishEvent(target->second,cancelled);
            if(inhabited)occupied.push_back({first,target->second});
            else if(first.galaxy==activeGalaxy)regionalNotice=cancelled;
            trace("atlas-expedition-aborted");
            continue;
        }
        auto& world=target->second;
        const bool prepared=outcome==Outcome::AtmospherePrepared;
        const auto expansion=L"Экспедиция из "+first.name+
            (prepared?L" подготовила атмосферу и заселила ":L" заселила ")+world.name+L".";
        publishEvent(first,expansion);
        publishEvent(world,expansion);
        if(first.galaxy==activeGalaxy)regionalNotice=expansion;
        if(selected==origin || selected==id)event=expansion;
        if(prepared)trace("atlas-expedition-atmosphere-prepared");
        if(world.playerColony)trace("atlas-player-lineage-expanded");
        trace("atlas-autonomous-colony");
    }
    auto a=diplomacyCursor?worldsByPlanetId.upper_bound(*diplomacyCursor):worldsByPlanetId.begin();
    size_t remaining=worldsByPlanetId.size();
    unsigned processed=0;
    for(;remaining && processed<diplomacyBudget;--remaining,++a){
        if(a==worldsByPlanetId.end())a=worldsByPlanetId.begin();
        diplomacyCursor=a->first;
        auto& first=a->second;
        if(first.destroyed || first.lineage.stage!=evolution::Stage::Space || !first.population.count)continue;
        ++processed;
        auto closest=worldsByPlanetId.end();
        float distance=std::numeric_limits<float>::infinity();
        for(auto b=worldsByPlanetId.begin();b!=worldsByPlanetId.end();++b){
            auto& second=b->second;
            if(second.destroyed || !evolution::localContact(first.lineage,second.lineage,leadingPopulation(first),leadingPopulation(second),
                systemID(a->first),systemID(b->first),first.galaxy==second.galaxy))continue;
            const auto pair=std::minmax(first.lineage.founder,second.lineage.founder);
            if(contacts.count({pair.first,pair.second}))continue;
            const auto candidate=systemDistanceSquared(a->first,b->first);
            if(candidate<distance){distance=candidate;closest=b;}
        }
        if(closest!=worldsByPlanetId.end()){
            auto& second=closest->second;
            const auto pair=std::minmax(first.lineage.founder,second.lineage.founder);
            contacts.emplace(pair.first,pair.second);
            ++first.lineage.exchanges;++second.lineage.exchanges;
            const auto exchange=first.name+L" и "+second.name+L" обменялись исследованиями.";
            publishEvent(first,exchange);
            publishEvent(second,exchange);
            if(first.galaxy==activeGalaxy)regionalNotice=exchange;
            trace("atlas-local-contact");
        }
        if(const auto destination=routes.launch(a->first,first,leadingPopulation(first),worldsByPlanetId,
                                                availableFlora,systemDistanceSquared)){
            auto& world=worldsByPlanetId.at(*destination);
            const auto departure=L"Экспедиция из "+first.name+L" направилась к "+world.name+L".";
            publishEvent(first,departure);
            publishEvent(world,departure);
            if(first.galaxy==activeGalaxy)regionalNotice=departure;
            trace("atlas-expedition-launched");
        }
    }
    // Keep the reason visible for this turn even if the sender launches again.
    // Both journals retain names up to the input limit and the order of all events.
    bool regionalCancellation=false;
    for(auto [origin,destination]:occupied){
        origin.sceneEvent=destination.sceneEvent=occupiedNotice(destination.name,ExpeditionNotice::Orbit);
        if(origin.galaxy==activeGalaxy){
            regionalNotice=occupiedNotice(destination.name,ExpeditionNotice::Journal);
            regionalCancellation=true;
        }
    }
    const auto* viewed=viewingColony?selectedWorld():nullptr;
    const bool oceanEmpty=viewed && !selection::leader(viewed->ecosystem,true);
    if(oceanEmpty || extinctInView){
        if(viewed && !viewed->population.count)event=viewed->name+L" · Океанские линии вымерли.";
    }else if(emergedInView){
        event=L"Одна из океанских линий вышла на сушу.";
    }else if(returnedToOcean)navigate(false);
    if(!event.empty()){
        // The last planet remains selected on the star map. Its six-second notification
        // must not hide a cancellation that can be replaced as soon as the next turn.
        planetOnlyNotice=regionalCancellation?event:std::wstring{};
        notice=std::move(event);
    }
    trace("atlas-generation");
    if(!save())return;
    if(visualEvolution){openEditor(*visualEvolution);return;}
    if(emergedInView && viewed){
        const auto lead=viewed->playerHerd?viewed->playerHerd:selection::leader(viewed->ecosystem);
        if(lead && viewed->ecosystem.branches[*lead].stage==evolution::Stage::Creature &&
           !viewed->ecosystem.branches[*lead].landModel.instance)openEditor(*lead);
    }
}
bool canIntroduce(const World& world,bool aquatic){
    if(aquatic && !galaxy_stage::canObserveCells(world.water,1))return false;
    return world.lineage.fromCell?selection::canIntroduce(world.ecosystem,aquatic):
        aquatic || world.population.count<=selection::habitatCapacity;
}
void prepareEcosystem(World& world,uint32_t planet){
    if(!world.lineage.fromCell){
        world.playerHerd.reset();
        world.ecosystem=selection::residentEcosystem(world.population,world.lineage,
            {world.species.instanceID,world.species.typeID,world.species.groupID},world.cell,planet);
        world.lineage.fromCell=true;
    }
}
bool introduce(World& world,selection::Branch branch,uint32_t planet){
    prepareEcosystem(world,planet);
    if(!selection::introduce(world.ecosystem,branch))return false;
    world.population.count=selection::population(world.ecosystem);
    syncLeader(world);
    return true;
}
}
