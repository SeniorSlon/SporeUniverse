#include "camera.h"
#include "world.h"
#include "wildlife.h"
#include "surface_tools.h"
#include "editor.h"
#include "generation.h"
#include "navigation.h"
#include "inventory.h"
#include "persistence.h"

namespace native_galaxy::detail {
bool canManageFoodWeb(const cPlanetRecord& record,const World& world){
    return !saveBlocked && rocky(record) && !world.destroyed && world.foodWeb &&
        Simulator::GetCurrentContext()==SpaceContext::SolarSystem;
}
std::optional<HerdTransfer> planHerdTransfer(const World& origin,const World& destination,unsigned count){
    HerdTransfer move{origin.wildlifeHabitat->population,destination.wildlifeHabitat->population,
        destination.faunaRoster,destination.faunaProfiles};
    const auto speciesAtDestination=[&](unsigned index)->std::optional<unsigned>{
        if(index>=origin.faunaRoster.size() || !origin.faunaRoster[index].instanceID)return {};
        const auto& key=origin.faunaRoster[index];
        const auto profile=origin.faunaProfiles[index];
        for(unsigned slot=0;slot<move.fauna.size();++slot)
            if(move.fauna[slot]==key && move.profiles[slot]==profile)return slot;
        if(move.fauna.size()>=nativeSpeciesCapacity)return {};
        move.profiles[move.fauna.size()]=profile;
        move.fauna.push_back(key);
        return unsigned(move.fauna.size()-1);
    };
    if(!wildlife::transplantHerbivores(move.origin,move.destination,count,speciesAtDestination))return {};
    return move;
}
std::optional<InventoryPreview> planInventoryTask(cPlanetRecord& record,const World& world,InventoryTask task){
    if(!canManageFoodWeb(record,world))return {};
    InventoryPreview planned{task,*world.foodWeb,*world.foodWeb,{},{},{},{}};
    if(task!=InventoryTask::Relocate){
        const auto intervention=task==InventoryTask::RestorePlants?food::Intervention::RestorePlants:food::Intervention::Adapt;
        if(!food::intervene(planned.after,intervention))return {};
        if(task==InventoryTask::RestorePlants && world.plantStocks){
            planned.plants=world.plantStocks;
            auto remaining=planned.after.plants-planned.before.plants;
            for(auto& stock:*planned.plants){
                if(!stock.biomass)continue;
                const auto increase=std::min(remaining,food::excess(species_habitat::maximumPlantBiomass,stock.biomass));
                stock.biomass+=increase;
                remaining-=increase;
            }
            planned.after.plants-=remaining;
            if(planned.after.plants==planned.before.plants)return {};
        }
        const auto conditions=foodConditions(world);
        if(task==InventoryTask::Adapt && food::suitability(conditions,planned.before.adaptation)>=
            food::suitability(conditions,planned.after.adaptation))return {};
        return planned;
    }
    float bestHabitat=-1.f;
    for(const auto& choice:worlds){
        if(choice.id==record.mKey.internalValue || !choice.record || !rocky(*choice.record))continue;
        const auto candidate=worldsByPlanetId.find(choice.id);
        if(candidate==worldsByPlanetId.end() || candidate->second.destroyed || candidate->second.galaxy!=world.galaxy || !candidate->second.foodWeb)continue;
        const auto conditions=foodConditions(candidate->second);
        const auto& target=*candidate->second.foodWeb;
        const float habitat=food::suitability(conditions,target.adaptation);
        if(habitat<=bestHabitat)continue;
        auto origin=planned.before,destination=target;
        const auto moved=food::relocate(origin,destination,conditions);
        if(!moved)continue;
        std::optional<HerdTransfer> herd;
        if(world.wildlifeHabitat){
            if(candidate->second.wildlifeHabitat)herd=planHerdTransfer(world,candidate->second,moved);
            else{
                auto modeled=candidate->second;
                if(!target.herbivores && !target.predators)modeled.wildlifeHabitat.emplace();
                else if(!establishManagedWildlife(modeled,*choice.record,{0.f,0.f,1.f}))continue;
                herd=planHerdTransfer(world,modeled,moved);
                if(herd)herd->provisionalDestination=true;
            }
            if(!herd)continue;
        }
        planned.herd=std::move(herd);
        planned.after=origin;
        planned.destination=choice.id;
        planned.destinationBefore=target;
        planned.destinationAfter=destination;
        bestHabitat=habitat;
    }
    return planned.destination?std::optional<InventoryPreview>{planned}:std::nullopt;
}
std::wstring foodOutcome(unsigned current,unsigned projected){
    return std::to_wstring(current)+L" → "+std::to_wstring(projected);
}
void fillFoodInventory(cPlanetRecord& record,const World* world){
    if(!world || !world->foodWeb){
        planetInventory.push_back({L"Пищевая цепь пока отсутствует",
            rocky(record)?L"Посох Жизни создаст её после посадки.":L"",{},{}});
        return;
    }
    const auto& state=*world->foodWeb;
    const auto conditions=foodConditions(*world);
    auto forecast=state;
    const auto changes=forecastWildlife(*world,forecast);
    auto previewForecast=inventoryPreview?inventoryPreview->after:forecast;
    if(inventoryPreview)forecastWildlife(*world,previewForecast,inventoryPreview->herd?&inventoryPreview->herd->origin:nullptr,
        nullptr,inventoryPreview->plants?&*inventoryPreview->plants:nullptr);
    const auto text=[&](unsigned current,unsigned next,unsigned proposed,const std::wstring& reason){
        return inventoryPreview?L"Прогноз с действием · "+foodOutcome(next,proposed):
            L"За поколение · "+foodOutcome(current,next)+L" · "+reason;
    };
    const auto context=Simulator::GetCurrentContext();
    const auto restore=planInventoryTask(record,*world,InventoryTask::RestorePlants);
    auto plants=text(state.plants,forecast.plants,previewForecast.plants,L"съедят "+std::to_wstring(changes.grazed)+L" ед.");
    if(restore)plants+=L" · "+std::to_wstring(food::cost(food::Intervention::RestorePlants))+L" запаса";
    else if(world->plantStocks && !state.plants){
        plants+=L" · ";
        plants+=emptyPlantHint(context,saveBlocked,rocky(record));
    }
    else if(state.plants==food::maximumPlants)plants+=L" · запас корма полон";
    else if(state.supplies<food::cost(food::Intervention::RestorePlants))plants+=L" · мало запасов";
    planetInventory.push_back({L"Кормовые растения · "+std::to_wstring(state.plants)+L" ед.",std::move(plants),{},{},
        restore?std::optional{InventoryTask::RestorePlants}:std::nullopt});
    planetInventory.push_back({L"Травоядные · "+std::to_wstring(state.herbivores),
        text(state.herbivores,forecast.herbivores,previewForecast.herbivores,
            L"накормлено "+std::to_wstring(changes.fedHerbivores)+L" из "+std::to_wstring(state.herbivores)),{},{}});
    planetInventory.push_back({L"Хищники · "+std::to_wstring(state.predators),
        text(state.predators,forecast.predators,previewForecast.predators,
            L"добыча "+std::to_wstring(changes.hunted)),{},{}});
    const auto adapt=planInventoryTask(record,*world,InventoryTask::Adapt);
    const auto quality=[&](const food::State& population){
        return unsigned(std::lround(food::suitability(conditions,population.adaptation)*100.f));
    };
    auto adaptationText=std::wstring(L"Устойчивость к температуре · ")+
        std::to_wstring(food::cost(food::Intervention::Adapt))+L" запаса";
    if(inventoryPreview && inventoryPreview->task==InventoryTask::Adapt)
        adaptationText+=L" · пригодность "+foodOutcome(quality(state),quality(inventoryPreview->after))+L"%";
    else if(state.adaptation==food::maximumAdaptation)adaptationText=L"Достигнут предел адаптации.";
    else if(state.supplies<food::cost(food::Intervention::Adapt))
        adaptationText=L"Нужно "+std::to_wstring(food::cost(food::Intervention::Adapt))+L" запаса.";
    else if(!state.herbivores && !state.predators)adaptationText=L"Животные пока отсутствуют.";
    else if(food::suitability(conditions,state.adaptation)>=food::suitability(conditions,state.adaptation+1))
        adaptationText=L"Дальнейшая адаптация к температуре здесь не изменит прогноз.";
    planetInventory.push_back({L"Адаптация · "+std::to_wstring(state.adaptation)+L"/"+std::to_wstring(food::maximumAdaptation),
        std::move(adaptationText),{},{},
        adapt?std::optional{InventoryTask::Adapt}:std::nullopt});
    const auto relocation=planInventoryTask(record,*world,InventoryTask::Relocate);
    const auto transfer=relocation && relocation->destination?worldsByPlanetId.find(*relocation->destination):worldsByPlanetId.end();
    auto transferText=std::wstring(L"В этой системе нет подходящей цели с кормом и свободным местом.");
    if(transfer!=worldsByPlanetId.end()){
        const auto count=relocation->before.herbivores-relocation->after.herbivores;
        transferText=transfer->second.name+L" · особей "+std::to_wstring(count)+L" · "+
            std::to_wstring(food::relocationCost)+L" запаса";
        if(inventoryPreview && inventoryPreview->task==InventoryTask::Relocate){
            auto before=relocation->destinationBefore,after=relocation->destinationAfter;
            forecastWildlife(transfer->second,before);
            forecastWildlife(transfer->second,after,inventoryPreview->herd?&inventoryPreview->herd->destination:nullptr,
                inventoryPreview->herd?&inventoryPreview->herd->profiles:nullptr);
            transferText=transfer->second.name+L" · в следующем поколении "+foodOutcome(before.herbivores,after.herbivores)+L" травоядных";
        }
    }else if(state.supplies<food::relocationCost)transferText=L"Нужно "+std::to_wstring(food::relocationCost)+L" запаса.";
    if(context!=SpaceContext::SolarSystem)transferText=L"Переселение доступно с орбиты.";
    planetInventory.push_back({L"Переселение травоядных",std::move(transferText),{},{},
        relocation?std::optional{InventoryTask::Relocate}:std::nullopt});
    planetInventory.push_back({L"Последнее поколение",
        world->foodReport.empty()?L"Данные появятся после хода симуляции.":world->foodReport,{},{}});
}
void fillPlanetInventory(cPlanetRecord& record){
    planetInventory.clear();
    const auto* world=selectedWorld();
    if(inventoryTab==InventoryTab::Library){
        std::set<uint32_t> listed;
        const auto add=[&](ResourceKey resource){
            const auto key=creatureKey(resource);
            if(!key.instanceID || !listed.insert(key.instanceID).second)return;
            InventoryEntry row{};
            row.name=assetName(key);
            row.status=key==species?L"Выбран для заселения":dietLabel(key);
            row.copySource=row.seedChoice=row.artwork=key;
            planetInventory.push_back(std::move(row));
        };
        add(species);
        if(world){
            add(world->species);
            for(const auto& key:world->faunaRoster)add(key);
        }
        for(const auto& key:record.mAnimalSpecies)add(key);
        for(const auto& saved:creations(EditorVisit{}))add({saved.instance,saved.type,saved.group});
        std::stable_sort(planetInventory.begin(),planetInventory.end(),[](const auto& first,const auto& second){
            return first.name<second.name;
        });
        return;
    }
    if(inventoryTab==InventoryTab::Ecology){
        fillFoodInventory(record,world);
        return;
    }
    if(inventoryTab==InventoryTab::Journal){
        if(world)for(auto event=world->journal.rbegin();event!=world->journal.rend();++event)
            planetInventory.push_back({*event,L"",{},{}});
        return;
    }
    if(inventoryTab==InventoryTab::Colonies){
        if(world && world->lineage.founder){
            for(const auto& [id,colony]:worldsByPlanetId){
                if(id==world->lineage.founder || colony.lineage.founder!=world->lineage.founder)continue;
                const auto* star=starById(systemID(id));
                auto status=star && !star->mName.empty()?L"Система «"+wide(star->mName)+L"» · ":std::wstring{};
                status+=colony.destroyed?L"уничтожена":colony.population.count?
                    std::to_wstring(colony.population.count)+L" особей":L"нет жителей";
                if(id==record.mKey.internalValue)status+=L" · текущий мир";
                planetInventory.push_back({colony.name,std::move(status),{},{}});
            }
            std::sort(planetInventory.begin(),planetInventory.end(),[](const auto& a,const auto& b){return a.name<b.name;});
        }
        return;
    }
    const bool compositionEditable=!saveBlocked && Simulator::GetCurrentContext()==SpaceContext::SolarSystem && rocky(record);
    if(inventoryTab==InventoryTab::Introduce){
        if(!compositionEditable)return;
        using Kind=CompositionEdit::Kind;
        using Profile=species_habitat::Profile;
        for(const auto kind:{Kind::Plant,Kind::Animal})
            for(const auto profile:{Profile::Standard,Profile::Hardy,Profile::Synthetic}){
                InventoryEntry entry{};
                entry.name=kind==Kind::Plant?L"Добавить растение":L"Добавить животное";
                entry.status=profileName(profile);
                entry.composition=CompositionEdit{kind,profile,{},{}};
                planetInventory.push_back(std::move(entry));
            }
        return;
    }
    if(world && world->lineage.fromCell){
        const auto& branches=world->ecosystem.branches;
        for(size_t i=0;i<branches.size();++i){
            const auto& branch=branches[i];
            if(!branch.count)continue;
            const bool cell=branch.stage==evolution::Stage::Cell;
            const auto key=cell?galaxy_surface::cellModel(branch):galaxy_surface::landModel(branch);
            planetInventory.push_back({assetName(key,cell?L"Клеточная линия":L"Наземная линия"),
                std::wstring(stageName(branch.stage))+L" · "+std::to_wstring(branch.count)+L" особей · скорость "+
                std::to_wstring(branch.speed)+L" · атака "+std::to_wstring(branch.attack),unsigned(i),{},{},{},{},key});
        }
    }else if(world && world->population.count && world->species.instanceID){
        const auto key=creatureKey(world->species);
        planetInventory.push_back({assetName(world->species),std::wstring(stageName(world->lineage.stage))+
            L" · "+std::to_wstring(world->population.count)+L" особей на планете"+
            (world->population.adaptations?L" · приспособились":L" · развивается"),{},key,{},{},{},world->species});
    }
    size_t plants=0;
    const auto flora=planetFlora(record,world);
    const bool plantEditing=canEditPlant(record);
    for(size_t slot=0;slot<flora.size();++slot){
        auto key=flora[slot];
        if(!key.instanceID)continue;
        key.typeID=TypeIDs::flr;
        const auto source=plantEditing?plantAsset(key):ResourceKey{};
        ++plants;
        const auto fallback=L"Растение "+std::to_wstring(plants);
        auto description=std::wstring(L"Кормовое растение");
        if(world && world->plantStocks){
            const auto& stock=(*world->plantStocks)[slot];
            description=std::wstring(profileName(stock.profile))+L" · биомасса "+std::to_wstring(stock.biomass);
        }
        const auto observable=world && world->plantStocks && !(*world->plantStocks)[slot].biomass?ResourceKey{}:key;
        planetInventory.push_back({assetName(key,fallback.c_str()),std::move(description),
            {},source,{},observable,source.instanceID?std::optional<size_t>{slot}:std::nullopt,key});
    }
    size_t animals=0;
    const auto fauna=planetFauna(record,world);
    for(size_t slot=0;slot<fauna.size();++slot){
        const auto& key=fauna[slot];
        if(!key.instanceID)continue;
        ++animals;
        const auto fallback=L"Животное "+std::to_wstring(animals);
        auto description=std::wstring(dietLabel(key));
        if(world){
            const auto sighting=recentWildlife(*world,key);
            if(!sighting.empty())description+=L" · "+sighting;
            if(slot<world->faunaProfiles.size())
                description+=std::wstring(L" · ")+profileName(world->faunaProfiles[slot]);
        }
        const ResourceKey artwork{key.instanceID,TypeIDs::crt,key.groupID};
        const auto source=creatureKey(key);
        const auto observable=world && world->wildlifeHabitat && !findLivingWildlifeSpecies(*world,key)?ResourceKey{}:key;
        InventoryEntry entry{assetName(key,fallback.c_str()),std::move(description),{},source,{},observable,{},artwork};
        const CompositionEdit replacement{CompositionEdit::Kind::Animal,
            world?world->faunaProfiles[slot]:species_habitat::Profile::Standard,slot,source};
        if(!saveBlocked && source.instanceID && slot<nativeSpeciesCapacity && canEditComposition(replacement))
            entry.composition=replacement;
        planetInventory.push_back(std::move(entry));
    }
    size_t cities=0;
    for(const auto* civ:record.mCivData)if(civ)cities+=civ->mCities.size();
    if(cities || !record.mTribeData.empty()){
        const auto residents=nativeSpecies(record);
        if(residents.instanceID)
            planetInventory.push_back({assetName(residents),L"Жители поселений Spore",{},residents,{},{},{},residents});
        planetInventory.push_back({L"Поселения",L"Племён: "+std::to_wstring(record.mTribeData.size())+
            L" · городов: "+std::to_wstring(cities),{},{}});
    }
}
void openPlanetInventory(cPlanetRecord& record){
    inventoryFeedback.clear();
    if(!saveBlocked && Simulator::GetCurrentContext()==SpaceContext::SolarSystem){
        const auto entry=worldsByPlanetId.find(record.mKey.internalValue);
        if(entry!=worldsByPlanetId.end()){
            auto& stored=entry->second;
            if(stored.staffOfLife && (stored.floraRoster.empty() || stored.faunaRoster.empty()) &&
               !restoreStaffHabitat(record,stored,&inventoryFeedback,StaffRestore::SaveInventory))
                trace("atlas-inventory-staff-restore-failed");
        }
    }
    const auto* world=selectedWorld();
    inventoryTab=world && world->foodWeb?InventoryTab::Ecology:InventoryTab::Species;
    inventoryWorld=record.mKey.internalValue;
    inventoryPage=0;
    inventoryPreview.reset();
    fillPlanetInventory(record);
    overlay=season_view::UniverseOverlay::PlanetInventory;
    trace("atlas-planet-inventory-open");
}
void closePlanetInventory(){
    overlay=season_view::UniverseOverlay::None;
    planetInventory.clear();
    inventoryWorld.reset();
    inventoryPreview.reset();
    inventoryFeedback.clear();
}
void restoreInventory(const InventoryReturn& state,const std::wstring& feedback){
    auto* record=selectedRecord();
    if(!record || record->mKey.internalValue!=state.planet)return;
    inventoryWorld=state.planet;
    inventoryTab=state.tab;
    inventoryPreview.reset();
    inventoryFeedback=feedback;
    fillPlanetInventory(*record);
    constexpr auto pageSize=season_view::planetInventoryPageSize;
    const auto pages=std::max(size_t(1),(planetInventory.size()+pageSize-1)/pageSize);
    inventoryPage=std::min(state.page,pages-1);
    overlay=season_view::UniverseOverlay::PlanetInventory;
}
void applyInventoryTask(cPlanetRecord& record,InventoryTask task){
    auto* world=editWorld();
    if(!world)return;
    auto planned=planInventoryTask(record,*world,task);
    if(!planned){
        inventoryPreview.reset();
        inventoryFeedback=L"Действие больше недоступно. Проверьте условия и запасы.";
    }else if(!inventoryPreview || !(planned.value()==*inventoryPreview)){
        inventoryPreview=planned;
        inventoryFeedback=L"Сравните прогнозы. Примените действие или сбросьте выбор.";
        trace("atlas-ecology-preview-open");
    }else{
        auto* destination=planned->destination?&worldsByPlanetId.at(*planned->destination):nullptr;
        auto before=*world;
        auto destinationBefore=destination?std::optional{*destination}:std::nullopt;
        std::wstring message;
        if(destination){
            const auto moved=planned->before.herbivores-planned->after.herbivores;
            message=L"Переселено "+std::to_wstring(moved)+L" травоядных · "+destination->name;
            publishEvent(*destination,L"Травоядные прибыли с "+world->name+L" · "+std::to_wstring(moved));
            destination->foodWeb=planned->destinationAfter;
            if(planned->herd){
                auto& movedHerd=*planned->herd;
                world->wildlifeHabitat->population=std::move(movedHerd.origin);
                if(movedHerd.provisionalDestination){
                    destination->wildlifeHabitat.emplace();
                    destination->wildlifeHabitat->center={0.f,0.f,1.f};
                    destination->provisionalWildlifeGround=true;
                }
                destination->wildlifeHabitat->population=std::move(movedHerd.destination);
                destination->faunaRoster=std::move(movedHerd.fauna);
                destination->faunaProfiles=movedHerd.profiles;
            }else syncManagedWildlife(*destination);
        }else if(task==InventoryTask::RestorePlants){
            message=L"Кормовые растения восстановлены · +"+std::to_wstring(planned->after.plants-planned->before.plants)+L" ед.";
        }else message=L"Температурная устойчивость повышена · уровень "+std::to_wstring(planned->after.adaptation);
        publishEvent(*world,message);
        world->foodWeb=planned->after;
        if(planned->plants)world->plantStocks=std::move(planned->plants);
        syncManagedWildlife(*world);
        if(save()){
            trace(destination?"atlas-herd-relocated":task==InventoryTask::RestorePlants?"atlas-food-restored":"atlas-wildlife-adapted");
            inventoryFeedback=std::move(message);
        }else{
            *world=std::move(before);
            if(destination)*destination=std::move(*destinationBefore);
            inventoryFeedback=L"Изменение отменено. Не удалось сохранить Вселенную.";
        }
        inventoryPreview.reset();
    }
    fillPlanetInventory(record);
}

InventoryActions currentInventoryActions(const InventoryEntry& entry){
    const auto preview=inventoryPreview?std::optional{inventoryPreview->task}:std::nullopt;
    return inventoryActions(entry,inventoryTab,preview,saveBlocked);
}

static void executeInventoryAction(RowCommand command,const InventoryEntry& entry,cPlanetRecord& record){
    switch(command){
    case RowCommand::None:return;
    case RowCommand::ChooseSpecies:
        species=entry.seedChoice;
        traits=creatureTraits(species);
        closePlanetInventory();
        notice=L"Выбран «"+assetName(species)+L"». Нажми «Заселить», чтобы добавить вид.";
        trace("atlas-seed-species-chosen");
        return;
    case RowCommand::EditSeed:openEditor({},{},entry.seedChoice);return;
    case RowCommand::Observe:
        if(observeWildlifeSpecies(entry.wildlife))closePlanetInventory();
        else inventoryFeedback=notice;
        return;
    case RowCommand::ApplyTask:applyInventoryTask(record,*entry.task);return;
    case RowCommand::EditEntry:openEditor(entry.branch,{},entry.copySource,entry.floraSlot,entry.composition);return;
    }
}

void handleInventoryAction(UniverseAction action){
    constexpr auto pageSize=season_view::planetInventoryPageSize;
    auto* record=selectedRecord();
    if(action==UniverseAction::Toggle || !record || inventoryWorld!=record->mKey.internalValue){
        closePlanetInventory();
        return;
    }
    if(action==UniverseAction::InventoryCreateSpecies && inventoryTab==InventoryTab::Library &&
       view.enabled[size_t(action)]){
        openEditor();
        return;
    }
    if(action==UniverseAction::InventoryEcology || action==UniverseAction::InventorySpecies ||
       action==UniverseAction::InventoryJournal || action==UniverseAction::InventoryColonies || action==UniverseAction::InventoryIntroduce){
        if(inventoryTab==InventoryTab::Library ||
           (action==UniverseAction::InventoryIntroduce && !view.enabled[size_t(action)]))return;
        const auto tab=action==UniverseAction::InventoryEcology?InventoryTab::Ecology:
            action==UniverseAction::InventorySpecies?InventoryTab::Species:
            action==UniverseAction::InventoryColonies?InventoryTab::Colonies:
            action==UniverseAction::InventoryIntroduce?InventoryTab::Introduce:InventoryTab::Journal;
        if(tab==inventoryTab)return;
        inventoryTab=tab;
        inventoryPage=0;
        inventoryPreview.reset();
        inventoryFeedback.clear();
        fillPlanetInventory(*record);
    }else if(action==UniverseAction::InventoryCancelPreview){
        inventoryPreview.reset();
        inventoryFeedback.clear();
        fillPlanetInventory(*record);
        trace("atlas-ecology-preview-cancelled");
    }else if(action==UniverseAction::Next && (inventoryPage+1)*pageSize<planetInventory.size())++inventoryPage;
    else if(action==UniverseAction::Previous && inventoryPage)--inventoryPage;
    else if(!saveBlocked){
        const bool apply=action>=UniverseAction::InventoryRowFirst && action<=UniverseAction::InventoryRowLast;
        const bool find=action>=UniverseAction::InventoryFindFirst && action<=UniverseAction::InventoryFindLast;
        if(!apply && !find)return;
        const auto first=find?UniverseAction::InventoryFindFirst:UniverseAction::InventoryRowFirst;
        const auto index=inventoryPage*pageSize+size_t(action)-size_t(first);
        if(index>=planetInventory.size())return;
        const auto entry=planetInventory[index];
        const auto actions=currentInventoryActions(entry);
        executeInventoryAction(find?actions.secondary.command:actions.primary.command,entry,*record);
    }
}
}
