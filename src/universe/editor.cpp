#include "camera.h"
#include "world.h"
#include "wildlife.h"
#include "surface_tools.h"
#include "editor.h"
#include "generation.h"
#include "inventory.h"
#include "persistence.h"

namespace native_galaxy::detail {
namespace {
struct EmergenceEditors {
    uint32_t planet;
    selection::EmergedBranches branches;
};
std::optional<EmergenceEditors> pendingEmergence;
}
void clearEmergenceEditors(){pendingEmergence.reset();}
bool openNextEmergenceEditor(){
    if(editor || !pendingEmergence)return false;
    const auto* world=selectedWorld();
    if(selected!=pendingEmergence->planet || !world || world->destroyed || !world->lineage.fromCell || saveBlocked){
        clearEmergenceEditors();
        trace("atlas-emergence-editors-cancelled");
        return false;
    }
    const auto branch=selection::takeEmergenceEditorBranch(world->ecosystem,pendingEmergence->branches);
    if(pendingEmergence->branches.none())clearEmergenceEditors();
    if(!branch)return false;
    cancelPointer();
    openEditor(*branch);
    return true;
}
void queueEmergenceEditors(uint32_t planet,selection::EmergedBranches branches){
    pendingEmergence=EmergenceEditors{planet,branches};
    openNextEmergenceEditor();
}

bool editsPlant(const EditorVisit& visit){
    return visit.plant || (visit.composition && visit.composition->kind==CompositionEdit::Kind::Plant);
}
ResourceKey plantAsset(ResourceKey key){
    if(!key.instanceID)return {};
    key.typeID=TypeIDs::flr;
    const ResourceKey model{key.instanceID,TypeIDs::bem,key.groupID};
    return ResourceManager.FindRecord(key) || ResourceManager.FindRecord(model)?key:ResourceKey{};
}
bool samePlant(const ResourceKey& left,const ResourceKey& right){
    return left.instanceID==right.instanceID && left.groupID==right.groupID;
}
std::vector<ecology::Asset> creations(const EditorVisit& visit){
    // The catalogue exposes typed assets, while the editor writes their models as .bem records.
    const auto group=editsPlant(visit)?GroupIDs::FloraModels:visit.cell?GroupIDs::CellModels:GroupIDs::CreatureModels;
    const auto area=editsPlant(visit)?Resource::SaveAreaID::Plants:visit.cell?Resource::SaveAreaID::Cells:Resource::SaveAreaID::Creatures;
    Resource::StandardFileFilter filter(ResourceKey::kWildcardID,group,TypeIDs::bem);
    eastl::vector<ResourceKey> keys;
    if(auto* database=Resource::Paths::GetSaveArea(area))
        database->GetKeyList(keys,&filter);
    std::vector<ecology::Asset> values;
    values.reserve(keys.size());
    for(auto& key:keys)values.push_back({key.instanceID,key.typeID,key.groupID});
    return values;
}
ecology::Traits creatureTraits(ResourceKey key){
    ecology::Traits result;
    Editors::cCreatureDataResource* raw=nullptr;
    if(!Editors::cEditor::LoadCreatureData(&key,&raw) || !raw)return result;
    eastl::intrusive_ptr<Editors::cCreatureDataResource> data(raw,false);
    for(const auto& part:data->mRigblocks){
        if(part.mFlags & Editors::cCreatureDataResource::kFlagIsFoot)result.mobility=2;
    }
    for(const auto& flag:data->mCapabilityIDs)
        if(std::equal(flag.chars,flag.chars+4,"wing"))result.mobility=3;
    return result;
}
std::pair<unsigned,unsigned> individualTraits(ResourceKey key,bool cell,uint32_t* inheritedColor){
    Editors::cCreatureDataResource* raw=nullptr;
    if(!Editors::cEditor::LoadCreatureData(&key,&raw) || !raw)return {};
    eastl::intrusive_ptr<Editors::cCreatureDataResource> data(raw,false);
    unsigned speed=0,attack=0;
    if(cell){
        const auto& color=data->mProperties.mSkinColor1;
        if(inheritedColor && ecology::normalized(color.r) && ecology::normalized(color.g) && ecology::normalized(color.b)){
            const auto byte=[](float component){return uint32_t(std::lround(component*255.f));};
            *inheritedColor=0xff000000u|(byte(color.r)<<16)|(byte(color.g)<<8)|byte(color.b);
        }
        constexpr uint32_t flagella[]{id("cl_movement_flagella_01"),id("cl_movement_flagella_02"),
            id("cl_movement_flagella_03"),id("cl_movement_flagella_04"),
            id("ce_cell_movement_flagella_01"),id("ce_cell_movement_flagella_02"),
            id("ce_cell_movement_flagella_03"),id("ce_cell_movement_flagella_04")};
        for(const auto& part:data->mRigblocks){
            speed+=unsigned(std::find(std::begin(flagella),std::end(flagella),part.mInstanceID)!=std::end(flagella));
            attack+=unsigned((part.mFlags&Editors::cCreatureDataResource::kFlagIsWeapon)!=0);
        }
    }
    for(size_t i=0;i<data->mCapabilityIDs.size() && i<data->mCapabilityLevels.size();++i){
        const std::string_view name(data->mCapabilityIDs[i].chars,4);
        const unsigned level=unsigned(std::max(0,int(data->mCapabilityLevels[i])));
        if(name=="wing" || name=="glid" || name=="sprt" || name=="flge")speed=std::max(speed,level);
        if(name=="bite" || name=="strk" || name=="spit" || name=="chrg")attack=std::max(attack,level);
    }
    return {std::min(speed,selection::maximumTrait),std::min(attack,selection::maximumTrait)};
}
void syncLeader(World& world){
    if(world.playerHerd && !world.ecosystem.branches[*world.playerHerd].count)world.playerHerd.reset();
    const auto lead=world.playerHerd?world.playerHerd:selection::leader(world.ecosystem);
    if(!lead)return;
    const auto& branch=world.ecosystem.branches[*lead];
    world.cell=branch.seed;
    world.population.traits=selection::traits(branch);
    world.lineage.stage=branch.stage;
    world.lineage.progress=branch.progress;
    if(branch.stage!=evolution::Stage::Cell)world.species=galaxy_surface::landModel(branch);
}
void openOcean(const World& world);
void closePlanetInventory();
void restoreInventory(const InventoryReturn&,const std::wstring& feedback);
constexpr uint32_t plantEditorSetup=id("AtlasFloraEditor");
void resumeCellEditor(bool cell){
    if(!cell)return;
    if(const auto* world=selectedWorld())openOcean(*world);
}
bool canEditComposition(const CompositionEdit& edit){
    const auto context=Simulator::GetCurrentContext();
    return context==SpaceContext::SolarSystem || (context==SpaceContext::Planet && borrowedSurface && !liftDeadline &&
        edit.kind==CompositionEdit::Kind::Animal && edit.replace);
}
bool canEditPlant(const cPlanetRecord& record){
    const auto context=Simulator::GetCurrentContext();
    return !saveBlocked && rocky(record) && (context==SpaceContext::SolarSystem ||
        (context==SpaceContext::Planet && borrowedSurface && !liftDeadline && !surfaceToolPending() &&
         Simulator::GetActivePlanetRecord()==&record));
}
void restoreSurfaceEditorCamera(const EditorVisit& visit){
    const auto* record=Simulator::GetActivePlanetRecord();
    auto* camera=GameModeManager.GetCameraManager();
    if(visit.surfaceCamera && Simulator::GetCurrentContext()==SpaceContext::Planet &&
       record && visit.target==record->mKey.internalValue && camera &&
       camera->GetActiveCameraID()!=*visit.surfaceCamera)
        camera->SetActiveCameraByID(*visit.surfaceCamera);
}
bool waitingForNativeGameplay(){
    auto* time=Simulator::cGameTimeManager::Get();
    return native_menu::solarLoadingTitleVisible() ||
        (time && time->GetPauseCount(Simulator::TimeManagerPause::Gameplay)>0);
}
void editorNotOpened(const wchar_t* message,const char* event){
    const bool returnToOcean=editor->returnToOcean;
    const auto returnInventory=editor->inventory;
    playing=editor->wasPlaying;
    restoreSurfaceEditorCamera(*editor);
    editor.reset();
    game_window::setStageActive(true);
    if(returnToOcean && !viewingColony)resumeCellEditor(true);
    notice=message;
    if(returnInventory)restoreInventory(*returnInventory,notice);
    trace(event);
}
bool submitEditor(){
    auto& visit=*editor;
    visit.before=creations(visit);
    if(visit.returnToOcean || visit.emergence)
        viewingColony=false;
    if(visit.inventory)closePlanetInventory();
    visible=false;
    // The native editor may replace the scene. Drop Universe cameras and models first.
    stopSurfaceFlight();
    stopWildlife();
    stopPopulationView();
    stopPlanetOverview();
    releasePresentation();
    restoreOrbitCamera();
    const auto* surface=Simulator::GetCurrentContext()==SpaceContext::Planet?Simulator::GetActivePlanetRecord():nullptr;
    if(surface && visit.target==surface->mKey.internalValue)
        if(auto* camera=GameModeManager.GetCameraManager())visit.surfaceCamera=camera->GetActiveCameraID();
    game_window::setStageActive(false);
    visit.deadline=GetTickCount64()+6000;
    auto request=std::exchange(visit.pendingRequest,nullptr);
    if(Editors::EditorRequest::Submit(request.get())){
        trace(editsPlant(visit)?"atlas-flora-editor-requested":"atlas-editor-requested");
        return true;
    }
    editorNotOpened(L"Редактор не открылся. Попробуй ещё раз.","atlas-editor-rejected");
    return false;
}
void openEditor(std::optional<unsigned> branchIndex,std::optional<NativeSubject> native,ResourceKey copySource,
                std::optional<size_t> floraSlot,std::optional<CompositionEdit> composition){
    EditorVisit visit;
    visit.wasPlaying=playing;
    const auto* world=selectedWorld();
    ResourceKey source=copySource;
    bool convertEditedCell=false;
    if(overlay==season_view::UniverseOverlay::PlanetInventory && inventoryWorld)
        visit.inventory=InventoryReturn{*inventoryWorld,inventoryTab,inventoryPage};
    const auto reject=[&](const wchar_t* reason){
        notice=reason;
        if(visit.inventory)inventoryFeedback=notice;
    };
    if(!Resource::Paths::GetSaveArea(Resource::SaveAreaID::Pictures)){
        reject(L"Редактору недоступна папка снимков творений. Проверь путь к папке творений Spore.");
        trace("atlas-editor-pictures-unavailable");
        return;
    }
    if(composition){
        auto* record=selectedRecord();
        const bool plant=composition->kind==CompositionEdit::Kind::Plant;
        if(!record || !rocky(*record) || saveBlocked || !canEditComposition(*composition)){
            reject(L"Состав жизни можно менять с орбиты.");
            return;
        }
        if(plant && !ResourceManager.FindRecord({plantEditorSetup,TypeIDs::prop,GroupIDs::EditorSetup})){
            reject(L"Редактор растений недоступен в этой установке.");
            return;
        }
        visit.target=record->mKey.internalValue;
        visit.composition=composition;
        source=composition->replace?composition->original:ResourceKey{};
        if(plant && !source.instanceID){
            for(const auto& key:record->mPlantSpecies){
                source=plantAsset(key);
                if(source.instanceID)break;
            }
        }
        playing=false;
    }else if(floraSlot){
        const auto* record=selectedRecord();
        if(!record || !canEditPlant(*record)){
            reject(L"Редактирование растений доступно на поверхности этой планеты или на её орбите.");
            return;
        }
        const auto slot=*floraSlot;
        const ResourceKey* original=nullptr;
        if(world && !world->floraRoster.empty()){
            if(slot<world->floraRoster.size())original=&world->floraRoster[slot];
        }else if(slot<record->mPlantSpecies.size())original=&record->mPlantSpecies[slot];
        if(!original || !samePlant(*original,source) || !plantAsset(source).instanceID ||
           !ResourceManager.FindRecord({plantEditorSetup,TypeIDs::prop,GroupIDs::EditorSetup})){
            reject(L"Игра не нашла этот вид или штатный редактор растений.");
            return;
        }
        visit.plant=PlantEdit{slot,source};
        visit.target=record->mKey.internalValue;
        playing=false;
    }else if(native){
        const auto* planet=Simulator::GetActivePlanetRecord();
        auto* actor=nativeCreature(*native);
        if(!planet || !actor || saveBlocked)return;
        source=creatureKey(actor->GetModelKey());
        if(!source.instanceID)source=creatureKey(actor->mSpeciesKey);
        if(!source.instanceID){notice=L"Для этого жителя не найдена модель редактора.";return;}
        if(native->citizen)visit.native=native;
        else{
            auto* animal=findNativeAnimal(native->id);
            const auto fauna=planetFauna(*planet,world);
            const auto speciesKey=creatureKey(actor->mSpeciesKey);
            const auto slot=std::find_if(fauna.begin(),fauna.end(),[&](const auto& candidate){
                const auto key=creatureKey(candidate);
                if(!key.instanceID)return false;
                if(key==speciesKey)return true;
                const auto* site=galaxy_native_herds::find(key);
                return animal && animal->mHerd && site && site->id==animal->mHerd->mID;
            });
            if(slot==fauna.end() || size_t(slot-fauna.begin())>=nativeSpeciesCapacity){
                reject(L"Этот зверь не входит в состав планеты. Выбери вид во вкладке «Виды».");
                return;
            }
            const auto index=size_t(slot-fauna.begin());
            source=creatureKey(*slot);
            visit.composition=CompositionEdit{CompositionEdit::Kind::Animal,
                world?world->faunaProfiles[index]:species_habitat::Profile::Standard,index,source};
        }
        visit.target=planet->mKey.internalValue;
        playing=false;
    }else if(branchIndex){
        if(!world || !world->lineage.fromCell || saveBlocked)return;
        const auto* branch=selection::livingBranch(world->ecosystem,*branchIndex);
        if(!branch)return;
        visit.target=selected;
        visit.branch=branchIndex;
        visit.cell=branch->stage==evolution::Stage::Cell;
        visit.emergence=branch->stage==evolution::Stage::Creature && !branch->landModel.instance;
        visit.returnToOcean=visit.cell && viewingColony;
        // Built-in seeds have separate cell and land templates. Open the same land
        // model that the herd uses on cancel. Player-edited cells keep their own body.
        convertEditedCell=visit.emergence && branch->cellModel.instance!=0;
        source=visit.cell || convertEditedCell?galaxy_surface::cellModel(*branch):galaxy_surface::landModel(*branch);
        playing=false;
    }
    EditorRequestPtr request=new Editors::EditorRequest();
    const bool plant=editsPlant(visit);
    request->mEditorName=plant?plantEditorSetup:visit.cell?id("CellEditorLevel4"):id("CreatureEditorExtraLarge");
    if(convertEditedCell)request->mEditorName=id("CellToCreatureEditorInGame");
    request->mModelKey=source;
    request->mShowSaveButton=true;
    request->mShowExitButton=false;
    request->mbAllowSporepedia=true;
    request->mbIsFirstTimeInEditor=request->mModelKey.instanceID!=0;
    request->field_6C=request->mbIsFirstTimeInEditor;
    cAssetMetadataPtr metadata;
    if(source.instanceID && Pollinator::GetMetadata(source.instanceID,source.groupID,metadata) && metadata)
        visit.sourceName=metadata->mName;
    request->SetDefaultValidation();
    request->mCallingGameModeID=kGameSpace;
    visit.pendingRequest=std::move(request);
    editor=std::move(visit);
    if(!waitingForNativeGameplay())submitEditor();
    else{
        // Universe input can become available while the native loading screen still owns the frame.
        editor->deadline=GetTickCount64()+30000;
        visible=false;
        releasePresentation();
        trace("atlas-editor-waiting-for-space");
    }
}
void applyPlantEdit(const PlantEdit& plant,std::optional<uint32_t> target,const ResourceKey& key){
    const bool surface=Simulator::GetCurrentContext()==SpaceContext::Planet;
    auto* record=surface?Simulator::GetActivePlanetRecord():selectedRecord();
    if(!target || !record || record->mKey.internalValue!=*target || !canEditPlant(*record)){
        notice=L"Копия сохранена в Споропедии. Исходная планета недоступна.";
        trace("atlas-flora-edit-stale");
        return;
    }
    const auto previous=worldsByPlanetId.find(*target);
    auto plants=planetFlora(*record,previous==worldsByPlanetId.end()?nullptr:&previous->second);
    if(plant.slot>=plants.size() || plants.size()>nativeSpeciesCapacity || !samePlant(plant.source,plants[plant.slot])){
        notice=L"Копия сохранена в Споропедии. Состав растений изменился, пока редактор был открыт.";
        trace("atlas-flora-edit-stale");
        return;
    }
    World proposed=previous==worldsByPlanetId.end()?snapshot(*record):previous->second;
    plants[plant.slot]=key;
    proposed.floraRoster=std::move(plants);
    addJournal(proposed,L"Заменено растение «"+assetName(key,L"Без названия")+L"».");
    if(previous==worldsByPlanetId.end())worldsByPlanetId.emplace(*target,std::move(proposed));
    else std::swap(previous->second,proposed);
    if(!save()){
        if(previous==worldsByPlanetId.end())worldsByPlanetId.erase(*target);
        else std::swap(previous->second,proposed);
        notice=L"Копия сохранена в Споропедии. Не удалось сохранить Вселенную.";
        trace("atlas-flora-edit-save-rejected");
        return;
    }
    applyLivingFlora(*record,worldsByPlanetId.at(*target));
    if(surface)galaxy_wildlife_view::replacePlant(plant.source,key);
    notice=surface?L"Растение заменено. Модель обновится после загрузки.":
        L"Растение заменено. Модель появится при следующей посадке.";
    trace("atlas-flora-edited");
}
const wchar_t* profileName(species_habitat::Profile profile){
    switch(profile){
    case species_habitat::Profile::Standard:return L"обычный";
    case species_habitat::Profile::Hardy:return L"выносливый";
    case species_habitat::Profile::Synthetic:return L"минеральный · T0";
    }
    return L"обычный";
}
bool changeFlora(World& world,const cPlanetRecord& record,ResourceKey key,species_habitat::Profile profile){
    using namespace species_habitat;
    unsigned unassigned=0;
    if(!world.plantStocks){
        if(world.floraRoster.empty())
            world.floraRoster.assign(record.mPlantSpecies.begin(),record.mPlantSpecies.end());
        if(world.floraRoster.size()>maximumPlantSpecies)return false;
        auto& stocks=world.plantStocks.emplace();
        auto remaining=unsigned(std::count_if(world.floraRoster.begin(),world.floraRoster.end(),
            [](const auto& item){return item.instanceID!=0;}));
        auto available=world.foodWeb->plants;
        for(size_t slot=0;slot<world.floraRoster.size();++slot){
            if(!world.floraRoster[slot].instanceID)continue;
            const auto amount=(available+remaining-1)/remaining;
            stocks[slot].biomass=amount;
            available-=amount;
            --remaining;
        }
        unassigned=available;
    }
    const auto existing=std::find_if(world.floraRoster.begin(),world.floraRoster.end(),
        [&](const auto& other){return samePlant(key,other);});
    auto slot=size_t(existing-world.floraRoster.begin());
    if(existing==world.floraRoster.end()){
        for(size_t i=0;i<world.floraRoster.size();++i)
            if(!world.floraRoster[i].instanceID){slot=i;break;}
        if(slot==maximumPlantSpecies){
            for(size_t i=0;i<world.floraRoster.size();++i)
                if(!(*world.plantStocks)[i].biomass){slot=i;break;}
        }
        if(slot==maximumPlantSpecies)return false;
        if(slot==world.floraRoster.size())world.floraRoster.push_back(key);
        else world.floraRoster[slot]=key;
    }
    auto& stock=(*world.plantStocks)[slot];
    stock.biomass+=unassigned;
    const auto available=food::excess(food::maximumPlants,biomass(*world.plantStocks));
    const auto addition=std::min(available,food::excess(introducedPlantBiomass,stock.biomass));
    if(!addition && !stock.biomass)return false;
    stock.profile=profile;
    stock.biomass+=addition;
    world.foodWeb->plants=biomass(*world.plantStocks);
    return true;
}
bool changeFauna(World& world,cPlanetRecord& record,ResourceKey key,const CompositionEdit& edit,std::wstring& feedback){
    if(world.faunaRoster.empty()){
        if(record.mAnimalSpecies.size()>nativeSpeciesCapacity)return false;
        world.faunaRoster.assign(record.mAnimalSpecies.begin(),record.mAnimalSpecies.end());
    }
    auto* manager=Editors::cSpeciesManager::Get();
    const auto role=galaxy_native_herds::diet(manager?manager->GetSpeciesProfile(key):nullptr);
    if(edit.replace){
        const auto slot=*edit.replace;
        if(slot>=world.faunaRoster.size() || creatureKey(world.faunaRoster[slot])!=edit.original)return false;
        if(role && world.wildlifeHabitat){
            const auto& animals=world.wildlifeHabitat->population.animals;
            if(std::any_of(animals.begin(),animals.end(),[&](const auto& animal){
                return animal.species==slot && animal.animal!=*role;
            })){
                feedback=L"У сохранённой копии другой рацион. Добавь её отдельным видом.";
                return false;
            }
        }
        world.faunaRoster[slot]=key;
        return true;
    }
    std::optional<unsigned> existing;
    for(unsigned i=0;i<world.faunaRoster.size();++i)
        if(creatureKey(world.faunaRoster[i])==key && world.faunaProfiles[i]==edit.profile){existing=i;break;}
    auto slot=existing.value_or(unsigned(world.faunaRoster.size()));
    if(!existing){
        for(unsigned i=0;i<world.faunaRoster.size();++i)
            if(!world.faunaRoster[i].instanceID){slot=i;break;}
        if(slot>=nativeSpeciesCapacity)return false;
        if(slot==world.faunaRoster.size())world.faunaRoster.push_back(key);
        else world.faunaRoster[slot]=key;
    }
    if(!world.wildlifeHabitat){
        if(!establishManagedWildlife(world,record,{0.f,0.f,1.f}))return false;
        world.provisionalWildlifeGround=true;
    }
    world.faunaProfiles[slot]=edit.profile;
    if(!role)feedback=L"Рацион не определён. Группа добавлена как травоядная.";
    constexpr unsigned foundingGroup=4;
    return wildlife::introduce(world.wildlifeHabitat->population,*world.foodWeb,
        role.value_or(food::Animal::Herbivore),slot,foundingGroup);
}
bool replaceActorAppearance(Simulator::cCreatureBase& actor,const ResourceKey& key){
    auto* model=actor.GetModel();
    auto* world=actor.GetModelWorld();
    auto* animations=actor.mpAnimatedCreature?actor.mpAnimatedCreature->GetAnimWorld():nullptr;
    if(!model || !world || !animations)return false;
    AnimatedCreaturePtr replacement=animations->LoadCreature(key);
    auto* edited=replacement?replacement->GetModel():nullptr;
    if(!edited || edited==model)return edited!=nullptr;
    world->StallUntilLoaded(edited);
    const auto bounds=world->GetBoundingBox(edited);
    const auto size=bounds.upper-bounds.lower;
    if(!std::isfinite(size.Dot(size)) || size.Dot(size)<=.0001f)return false;
    edited->SetTransform(model->GetTransform());
    const bool shown=model->IsVisible();
    world->SetInWorld(model,false);
    actor.SetModelKey(key);
    actor.SetModel(edited,world);
    actor.mpAnimatedCreature=replacement;
    world->SetInWorld(edited,shown);
    return true;
}
bool refreshNativeWildSpecies(const ResourceKey& original,const ResourceKey& key){
    auto* manager=Editors::cSpeciesManager::Get();
    auto* profile=manager?manager->GetSpeciesProfile(key):nullptr;
    const auto* previous=galaxy_native_herds::find(original);
    bool complete=true;
    for(const auto& animal:Simulator::GetData<Simulator::cCreatureAnimal>().data){
        if(!animal || animal->mbDead || samePlant(animal->mSpeciesKey,key))continue;
        if(!samePlant(animal->mSpeciesKey,original) && (!previous || !animal->mHerd ||
            previous->id!=animal->mHerd->mID))continue;
        if(!replaceActorAppearance(*animal,key)){complete=false;continue;}
        animal->mSpeciesKey=key;
        if(profile)animal->mpSpeciesProfile=profile;
    }
    if(!complete)return false;
    for(const auto& herd:Simulator::GetData<Simulator::cHerd>().data){
        if(!herd || (!samePlant(herd->mOwnerSpeciesKey,original) &&
           (!previous || previous->id!=herd->mID)))continue;
        herd->mOwnerSpeciesKey=key;
        if(profile)herd->mpSpeciesProfile=profile;
    }
    galaxy_native_herds::replaceSpecies(original,key);
    return true;
}
bool applyCompositionEdit(const CompositionEdit& edit,std::optional<uint32_t> target,const ResourceKey& key){
    if(!target || !key.instanceID || saveBlocked || !canEditComposition(edit)){
        notice=L"Изменение состава не применено. Вернись на орбиту выбранной планеты.";
        return false;
    }
    auto* star=Simulator::GetActiveStar();
    if(!star || !star->mpSolarSystem){
        notice=L"Изменение состава отменено. Система недоступна.";
        return false;
    }
    for(const auto& planet:star->mpSolarSystem->mPlanets){
        auto* record=planet?planet->mpPlanetRecord.get():nullptr;
        if(!record || record->mKey.internalValue!=*target || !rocky(*record))continue;
        const auto previous=worldsByPlanetId.find(*target);
        World proposed=previous==worldsByPlanetId.end()?snapshot(*record):previous->second;
        if(proposed.destroyed)break;
        if(!proposed.foodWeb && !edit.replace)
            proposed.foodWeb=food::initial(occupiedSlots(record->mPlantSpecies),occupiedSlots(record->mAnimalSpecies));
        const bool plant=edit.kind==CompositionEdit::Kind::Plant;
        std::wstring feedback;
        const bool changed=plant?changeFlora(proposed,*record,key,edit.profile):changeFauna(proposed,*record,key,edit,feedback);
        if(!changed){
            notice=feedback.empty()?L"Вид не добавлен. Проверь свободные места или исходный вид планеты.":feedback;
            return false;
        }
        const auto description=(edit.replace?L"Заменён вид «":L"Добавлен вид «")+assetName(key)+L"» · "+
            profileName(edit.profile)+L".";
        publishEvent(proposed,description);
        if(previous==worldsByPlanetId.end())worldsByPlanetId.emplace(*target,std::move(proposed));
        else std::swap(previous->second,proposed);
        if(!save()){
            if(previous==worldsByPlanetId.end())worldsByPlanetId.erase(*target);
            else std::swap(previous->second,proposed);
            notice=L"Изменение состава отменено. Не удалось сохранить Вселенную.";
            return false;
        }
        const auto& world=worldsByPlanetId.at(*target);
        if(plant)applyLivingFlora(*record,world);
        else if(edit.replace){
            if(!world.wildlifeHabitat)applyFaunaRoster(*record,world);
            if(Simulator::GetCurrentContext()==SpaceContext::Planet && !world.wildlifeHabitat){
                constexpr ULONGLONG modelReloadMs=2500;
                pendingNativeAppearance=NativeAppearanceUpdate{*target,edit.original,key,GetTickCount64()+modelReloadMs};
            }
        }
        notice=feedback.empty()?description:std::move(feedback);
        trace(plant?"atlas-plant-introduced":edit.replace?"atlas-fauna-edited":"atlas-fauna-introduced");
        return true;
    }
    notice=L"Изменение состава отменено. Планета недоступна.";
    return false;
}
void applyEditorResult(const EditorVisit& visit,const ResourceKey& key){
    const auto target=visit.target;
    const auto branch=visit.branch;
    const auto native=visit.native;
    const auto plant=visit.plant;
    const bool cell=visit.cell,returnToOcean=visit.returnToOcean;
    if(plant){
        if(key.instanceID)applyPlantEdit(*plant,target,key);
        else{
            notice=L"Новая копия растения не сохранена.";
            trace("atlas-flora-editor-return-no-copy");
        }
        return;
    }
    if(!key.instanceID){
        resumeCellEditor(returnToOcean);
        notice=L"Новый вид не выбран. Сохрани новую копию в редакторе.";
        trace("atlas-editor-return-no-new-creature");
        return;
    }
    if(native){
        const auto* planet=Simulator::GetActivePlanetRecord();
        auto* actor=planet && target==planet->mKey.internalValue?nativeCreature(*native):nullptr;
        if(actor && replaceActorAppearance(*actor,key)){
            notice=L"Облик выбранного жителя изменён.";
            trace("atlas-native-resident-edited");
            return;
        }
        notice=L"Копия сохранена в Споропедии. Житель недоступен для замены облика.";
        return;
    }
    if(target && branch){
        if(const auto entry=worldsByPlanetId.find(*target);entry!=worldsByPlanetId.end()){
            auto& world=entry->second;
            const auto* living=selection::livingBranch(world.ecosystem,*branch);
            if(world.destroyed || !world.lineage.fromCell || !living ||
               cell!=(living->stage==evolution::Stage::Cell) ||
               (visit.emergence && living->stage!=evolution::Stage::Creature)){
                resumeCellEditor(returnToOcean);
                notice=L"Копия сохранена в Споропедии. Выбранная линия больше недоступна.";
                trace("atlas-editor-branch-unavailable");
                return;
            }
            auto previous=world;
            uint32_t color=0;
            const auto [speed,attack]=individualTraits(key,cell,&color);
            if((visit.emergence || world.playerHerd==branch) && key.typeID==TypeIDs::crt){
                auto& descendant=world.ecosystem.branches[*branch];
                descendant.landModel={key.instanceID,key.typeID,key.groupID};
                descendant.speed=speed;
                descendant.attack=attack;
                if(world.playerFounded && !world.playerHerd)world.playerHerd=branch;
                syncLeader(world);
                if(!save()){world=std::move(previous);return;}
                stopPopulationView();
                notice=L"Наземный облик сохранён для всей линии.";
                trace("atlas-emergence-appearance-saved");
                return;
            }
            if(selection::edit(world.ecosystem,*branch,{key.instanceID,key.typeID,key.groupID},speed,attack,color)){
                syncLeader(world);
                notice=L"Новая ветвь · Скорость "+std::to_wstring(speed)+L" · Атака "+std::to_wstring(attack);
                if(save()){
                    discardExtinctBranchSelection(*target,world);
                    if(!cell)stopPopulationView();
                    else{
                        auto confirmation=std::move(notice);
                        resumeCellEditor(returnToOcean);
                        if(viewingColony)notice=std::move(confirmation);
                    }
                    trace("atlas-individual-edited");
                }else{
                    world=std::move(previous);
                    auto failure=std::move(notice);
                    resumeCellEditor(returnToOcean);
                    notice=std::move(failure);
                }
                return;
            }
        }
        resumeCellEditor(returnToOcean);
        notice=L"Не удалось применить правку к особи.";
        return;
    }
    if(visit.inventory && visit.inventory->tab==InventoryTab::Species){
        notice=L"Копия сохранена в Споропедии. Состав планеты сохранён без изменений.";
        trace("atlas-species-copy-saved");
        return;
    }
    species=key;
    traits=creatureTraits(key);
    notice=L"Вид готов. Выбери мир и нажми «Заселить».";
    trace("atlas-editor-return-creature");
}
void finishEditor(){
    if(editor->surfaceCamera && !Simulator::GetActivePlanetRecord() && GetTickCount64()<editor->deadline)return;
    const auto saved=ecology::uniqueSavedAsset(editor->before,creations(*editor),editor->entered);
    const auto key=editsPlant(*editor)?plantAsset({saved.instance,saved.type,saved.group}):
        editor->cell?ResourceKey(saved.instance,TypeIDs::cll,saved.group):
        creatureKey({saved.instance,saved.type,saved.group});
    if(!key.instanceID && GetTickCount64()<editor->deadline)return;
    auto visit=std::move(*editor);
    editor.reset();
    restoreSurfaceEditorCamera(visit);
    if(editsPlant(visit) && key.instanceID && !visit.paint.pixels.empty())
        if(galaxy_wildlife_view::savePlantPaint(key,visit.paint))trace("atlas-flora-paint-captured");
    if(visit.composition){
        if(!key.instanceID)notice=L"Состав планеты сохранён без изменений. Чтобы добавить вид, сохрани его копию в редакторе.";
        else if(applyCompositionEdit(*visit.composition,visit.target,key) && visit.inventory &&
                visit.inventory->tab==InventoryTab::Introduce){
            visit.inventory->tab=InventoryTab::Species;
            visit.inventory->page=0;
        }
    }else applyEditorResult(visit,key);
    if(visit.inventory)restoreInventory(*visit.inventory,notice);
}
void captureFloraPaint(EditorVisit& visit,Editors::cEditor& active){
    auto* model=active.GetEditorModel();
    if(!model || model->mSkinNeedsUpdating || visit.paintHistoryIndex!=active.mEditHistoryIndex){
        visit.paint={};
        visit.paintReadySince=0;
        visit.paintHistoryIndex=active.mEditHistoryIndex;
    }
    auto* skin=active.GetSkin();
    if(!active.IsMode(Editors::Mode::PaintMode) || !skin || !model)return;
    if(skin->IsPainting()){
        visit.paint={};
        visit.paintReadySince=0;
        return;
    }
    auto* mesh=skin->mpMeshHQ;
    auto* raster=mesh && mesh->mDiffuseTexture?mesh->mDiffuseTexture->GetRaster():nullptr;
    if(!raster || raster->format!=D3DFMT_A8R8G8B8 || !raster->pTexture ||
       raster->width<128 || raster->height<128 || raster->width>2048 || raster->height>2048)return;
    const auto now=GetTickCount64();
    if(!visit.paintReadySince){visit.paintReadySince=now;return;}
    if(now-visit.paintReadySince<600 || !visit.paint.pixels.empty())return;
    D3DLOCKED_RECT bits{};
    if(FAILED(raster->pTexture->LockRect(0,&bits,nullptr,D3DLOCK_READONLY)))return;
    visit.paint.width=raster->width;
    visit.paint.height=raster->height;
    visit.paint.pixels.resize(size_t(raster->width)*raster->height);
    for(unsigned y=0;y<raster->height;++y)
        std::memcpy(visit.paint.pixels.data()+y*raster->width,
            static_cast<const char*>(bits.pBits)+y*bits.Pitch,raster->width*sizeof(uint32_t));
    raster->pTexture->UnlockRect(0);
}
void clearFloraBuildPreview(EditorVisit& visit){
    if(!visit.buildPreview)return;
    auto* preview=visit.buildPreview.get();
    if(auto* world=preview->GetModelWorld())world->SetInWorld(preview,false);
    if(visit.previewUsesColor)preview->mFlags|=Graphics::kModelFlagUseColor;
    for(const auto& part:visit.buildModels)
        if(auto* world=part->GetModelWorld())world->SetInWorld(part.get(),true);
    visit.buildPreview=nullptr;
    visit.buildModels.clear();
}
void previewFloraBuild(EditorVisit& visit,Editors::cEditor& active){
    auto* model=active.GetEditorModel();
    auto* skin=active.GetSkin();
    if(!active.IsMode(Editors::Mode::BuildMode) || !model || !skin || !model->mbAllBlocksLoaded){
        clearFloraBuildPreview(visit);
        return;
    }
    if((GetAsyncKeyState(VK_LBUTTON)&0x8000) || GetTickCount64()<visit.previewAfterInput ||
       model->mSkinNeedsUpdating || visit.previewHistoryIndex!=active.mEditHistoryIndex){
        clearFloraBuildPreview(visit);
        if((GetAsyncKeyState(VK_LBUTTON)&0x8000) || GetTickCount64()<visit.previewAfterInput)return;
        if(visit.previewHistoryIndex!=active.mEditHistoryIndex || !skin->mpMeshHQ){
            visit.previewHistoryIndex=active.mEditHistoryIndex;
            skin->PaintSkin(model);
            visit.previewAfterInput=GetTickCount64()+800;
            return;
        }
    }
    if(visit.buildPreview || skin->IsPainting())return;
    auto* mesh=skin->mpMeshHQ;
    auto* preview=mesh?mesh->mpModel.get():nullptr;
    auto* raster=mesh && mesh->mDiffuseTexture?mesh->mDiffuseTexture->GetRaster():nullptr;
    if(!preview || !raster || raster->width<128 || !preview->GetModelWorld())return;
    if(!galaxy_wildlife_view::applyPlantPaint(model->mKey,mesh->mDiffuseTexture.get()))return;
    for(const auto& block:model->mRigblocks){
        auto* part=block?block->mpModel.get():nullptr;
        if(!part || part==preview || !part->IsVisible())continue;
        if(auto* world=part->GetModelWorld()){
            visit.buildModels.emplace_back(part);
            world->SetInWorld(part,false);
        }
    }
    visit.buildPreview=preview;
    visit.previewUsesColor=(preview->mFlags&Graphics::kModelFlagUseColor)!=0;
    preview->mFlags&=~Graphics::kModelFlagUseColor;
    preview->GetModelWorld()->SetInWorld(preview,true);
    trace("atlas-flora-build-preview");
}

bool updateEditor(uint32_t mode,bool cancel){
    if(!editor)return false;
    visible=false;
    if(editor->pendingRequest){
        if(mode!=kGameSpace){exit();return true;}
        if(cancel){
            editorNotOpened(L"Открытие редактора отменено.","atlas-editor-space-cancelled");
            return true;
        }
        if(!waitingForNativeGameplay())return submitEditor();
        if(GetTickCount64()<editor->deadline)return true;
        editorNotOpened(L"Планета ещё загружается. Попробуй открыть редактор после загрузки.",
                        "atlas-editor-space-timeout");
        return false;
    }
    if(mode==kEditorMode){
        if(!editor->entered)trace(editsPlant(*editor)?"atlas-flora-editor-open":"atlas-editor-open");
        editor->entered=true;
        editor->deadline=0;
        if(editsPlant(*editor))if(auto* active=Editors::GetEditor();active && active->IsActive()){
            previewFloraBuild(*editor,*active);
            captureFloraPaint(*editor,*active);
        }
        if(!editor->sourceName.empty()){
            auto* active=Editors::GetEditor();
            auto* model=active && active->IsActive()?active->GetEditorModel():nullptr;
            if(model && model->mbAllBlocksLoaded){
                model->SetName(editor->sourceName.c_str());
                editor->sourceName.clear();
                trace("atlas-editor-original-name-restored");
            }
        }
        return true;
    }
    clearFloraBuildPreview(*editor);
    if(mode!=kGameSpace){
        if(!editor->deadline)editor->deadline=GetTickCount64()+8000;
        if(GetTickCount64()>=editor->deadline){trace("atlas-editor-left-campaign");exit();}
        return true;
    }
    if(editor->entered){
        if(!editor->deadline)editor->deadline=GetTickCount64()+1200;
        finishEditor();
        if(editor)return true;
    }
    else if(GetTickCount64()<editor->deadline)return true;
    else{
        editorNotOpened(L"Редактор не открылся. Попробуй ещё раз.","atlas-editor-timeout");
    }
    return false;
}
}
