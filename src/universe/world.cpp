#include "camera.h"
#include "world.h"
#include "persistence.h"
#include "campaign_format.h"

namespace native_galaxy::detail {
static std::optional<uint32_t> hiddenSettlementPlanet;
void addJournal(World& world,std::wstring entry){
    if(!world.journal.empty() && world.journal.back()==entry)return;
    if(world.journal.size()==journalCapacity)world.journal.pop_front();
    world.journal.push_back(std::move(entry));
}
void publishEvent(World& world,std::wstring entry){
    constexpr size_t eventCharacters=125;
    if(entry.size()>eventCharacters){
        entry.resize(eventCharacters-1);
        if(entry.back()>=0xd800 && entry.back()<=0xdbff)entry.pop_back();
        entry+=L"…";
    }
    world.sceneEvent=entry;
    addJournal(world,std::move(entry));
}
void publishDeath(World& world,std::wstring entry){
    publishEvent(world,std::move(entry));
    world.deathReport=world.sceneEvent;
}
food::Conditions foodConditions(const World& world){return {world.climate,world.water};}
unsigned availableFlora(const World& world){
    constexpr unsigned biomassPerSlot=18, ecosystemSlots=9;
    return world.foodWeb?std::min(ecosystemSlots,(world.foodWeb->plants+biomassPerSlot-1)/biomassPerSlot):world.plants;
}
std::vector<ResourceKey> livingFlora(const World& world){
    if(!world.plantStocks)return world.floraRoster;
    std::vector<ResourceKey> live;
    for(size_t slot=0;slot<world.floraRoster.size();++slot)
        if((*world.plantStocks)[slot].biomass)live.push_back(world.floraRoster[slot]);
    return live;
}
std::vector<ResourceKey> planetFlora(const cPlanetRecord& record,const World* world){
    if(world && !world->floraRoster.empty())return world->floraRoster;
    return {record.mPlantSpecies.begin(),record.mPlantSpecies.end()};
}
std::vector<ResourceKey> planetFauna(const cPlanetRecord& record,const World* world){
    if(world && !world->faunaRoster.empty())return world->faunaRoster;
    return {record.mAnimalSpecies.begin(),record.mAnimalSpecies.end()};
}
void applyLivingFlora(cPlanetRecord& record,const World& world){
    const auto plants=livingFlora(world);
    if(plants.empty())record.mPlantSpecies.clear();
    else record.mPlantSpecies.assign(plants.data(),plants.data()+plants.size());
}
void applyFaunaRoster(cPlanetRecord& record,const World& world){
    if(!world.faunaRoster.empty())record.mAnimalSpecies.assign(world.faunaRoster.data(),
        world.faunaRoster.data()+world.faunaRoster.size());
}
bool rocky(const cPlanetRecord& record){
    using Simulator::PlanetType;
    const auto world=worldsByPlanetId.find(record.mKey.internalValue);
    return record.mType>=PlanetType::T0 && record.mType<=PlanetType::T3 && !record.IsDestroyed() &&
        (world==worldsByPlanetId.end() || !world->second.destroyed);
}
void markNativeDestroyed(cPlanetRecord& record){
    // Spore still uses a home record to resume the native save behind this stage.
    if(record.mbHomeWorld)return;
    const auto* home=Simulator::GetPlayerHomePlanet();
    if(!home || record.mKey!=home->mKey)record.mFlags|=Simulator::kPlanetFlagIsDestroyed;
}
bool observedRocky(cPlanetRecord& record){
    const auto world=worldsByPlanetId.find(record.mKey.internalValue);
    if(world!=worldsByPlanetId.end() && world->second.destroyed)markNativeDestroyed(record);
    return rocky(record);
}
std::wstring worldName(const cPlanetRecord& record){
    return record.mName.empty()?L"Безымянный мир":wide(record.mName);
}
float nativeScore(float value){return ecology::normalized(value)?value:.5f;}
World snapshot(const cPlanetRecord& record){
    World world;
    world.name=worldName(record);
    world.climate={nativeScore(record.mTemperatureScore),nativeScore(record.mAtmosphereScore)};
    world.plants=unsigned(record.mPlantSpecies.size());
    world.water=nativeScore(record.mWaterScore);
    world.galaxy=activeGalaxy;
    return world;
}
void discardExtinctBranchSelection(uint32_t planet,const World& world){
    const auto alive=[&](unsigned index){return world.lineage.fromCell && selection::livingBranch(world.ecosystem,index);};
    if(observedPlanet==planet && observedBranch && !alive(*observedBranch)){
        observedBranch.reset();
        observedPlanet.reset();
        trace("atlas-observed-branch-lost");
    }
    if(selected!=planet)return;
    if(pickedSubject && !alive(pickedSubject->branch))pickedSubject.reset();
    if(clickedSubject && !alive(clickedSubject->branch))clickedSubject.reset();
}
void destroyOrbitalPlanet(uint32_t target){
    auto* star=Simulator::GetActiveStar();
    auto* system=Simulator::GetActiveStarRecord();
    if(saveBlocked || Simulator::GetCurrentContext()!=SpaceContext::SolarSystem ||
       !system || !star || !star->mpSolarSystem){
        notice=L"Уничтожение отменено. Откройте систему выбранной планеты.";
        return;
    }
    for(const auto& planet:star->mpSolarSystem->mPlanets){
        if(!planet || !planet->mpPlanetRecord || planet->mpPlanetRecord->mKey.internalValue!=target)continue;
        auto& record=*planet->mpPlanetRecord;
        if(!rocky(record))break;

        auto [entry,inserted]=worldsByPlanetId.try_emplace(target,snapshot(record));
        auto previous=entry->second;
        auto& world=entry->second;
        if(world.population.count || (world.foodWeb && (world.foodWeb->herbivores || world.foodWeb->predators)))
            publishDeath(world,L"Жизнь погибла при уничтожении планеты.");
        auto bookmark=planetDirectory.bookmarks.extract(target);
        world.destroyed=true;
        world.population={};
        world.playerHerd.reset();
        world.ecosystem={};
        world.society={};
        world.foodWeb.reset();
        world.wildlifeHabitat.reset();
        world.plantStocks.reset();
        world.provisionalWildlifeGround=false;
        world.staffOfLife=false;
        if(!save()){
            if(!bookmark.empty())planetDirectory.bookmarks.insert(std::move(bookmark));
            if(inserted)worldsByPlanetId.erase(entry);
            else world=std::move(previous);
            return;
        }

        discardExtinctBranchSelection(target,world);
        const auto position=planet->GetPosition();
        const float radius=planet->mpSolarHitSphere?planet->mpSolarHitSphere->mRadius:planet->mPlanetScale;
        orbitalBlast=OrbitalBlast{system->mKey.internalValue,{position.x,position.y,position.z},
            std::max(.05f,radius),GetTickCount64()};
        markNativeDestroyed(record);
        planet->SetRepresentationMode(Simulator::PlanetRepresentationMode::Nothing);
        terraforming=false;
        notice=L"Планета «"+world.name+L"» уничтожена.";
        trace("atlas-planet-destroyed");
        return;
    }
    notice=L"Уничтожение отменено. Выбранная планета недоступна.";
}
void findWorlds(SpaceContext context){
    worlds.clear();
    if(borrowedSurface && context==SpaceContext::Planet){
        if(auto* record=Simulator::GetActivePlanetRecord();record && observedRocky(*record))
            worlds.push_back({record->mKey.internalValue,record});
    }else if(context==SpaceContext::Galaxy){
        return;
    }else if(auto* star=Simulator::GetActiveStar();star && star->mpSolarSystem){
        for(const auto& planet:star->mpSolarSystem->mPlanets){
            if(!planet || !planet->mpPlanetRecord)continue;
            auto* record=planet->mpPlanetRecord.get();
            if(observedRocky(*record) || (record->mType==Simulator::PlanetType::GasGiant && !record->IsDestroyed()))
                worlds.push_back({record->mKey.internalValue,record});
            else if(const auto world=worldsByPlanetId.find(record->mKey.internalValue);
                world!=worldsByPlanetId.end() && world->second.destroyed &&
                planet->mGraphicRepresentationMode!=Simulator::PlanetRepresentationMode::Nothing)
                planet->SetRepresentationMode(Simulator::PlanetRepresentationMode::Nothing);
        }
    }

    if(!viewingColony && std::none_of(worlds.begin(),worlds.end(),[](const auto& choice){return selected==choice.id;}))
        selected=worlds.empty()?std::nullopt:std::optional<uint32_t>{worlds.front().id};
    previousContext=context;
}
cPlanetRecord* selectedRecord(){
    for(const auto& choice:worlds)if(selected==choice.id)return choice.record;
    return nullptr;
}
const World* selectedWorld(){
    if(!selected)return nullptr;
    const auto item=worldsByPlanetId.find(*selected);
    return item==worldsByPlanetId.end()?nullptr:&item->second;
}
World* editWorld(){
    if(!selected || saveBlocked)return nullptr;
    const auto item=worldsByPlanetId.find(*selected);
    if(item!=worldsByPlanetId.end())return &item->second;
    auto* record=selectedRecord();
    if(!record || !rocky(*record))return nullptr;
    return &worldsByPlanetId.emplace(*selected,snapshot(*record)).first->second;
}
std::wstring assetName(const ResourceKey& key,const wchar_t* unnamed){
    cAssetMetadataPtr metadata;
    if(Pollinator::GetMetadata(key.instanceID,key.groupID,metadata) && metadata && !metadata->mName.empty())
        return wide(metadata->mName);
    return unnamed;
}
ResourceKey creatureKey(ResourceKey key){
    if(!key.instanceID)return {};
    key.typeID=TypeIDs::crt;
    if(ResourceManager.GetResource(key))return key;
    const auto model=key.WithType(TypeIDs::bem);
    return key.groupID==GroupIDs::CreatureModels && ResourceManager.GetResource(model)?key:ResourceKey{};
}
const wchar_t* dietLabel(const ResourceKey& key){
    auto* species=Editors::cSpeciesManager::Get();
    const auto* profile=species?species->GetSpeciesProfile(key):nullptr;
    const auto role=galaxy_native_herds::diet(profile);
    if(!role)return L"Рацион неизвестен";
    if(profile->mMouthCarnivorous && profile->mMouthHerbivorous)return L"Всеядное";
    return *role==food::Animal::Herbivore?L"Травоядное":L"Хищник";
}
std::wstring recentWildlife(const World& world,ResourceKey key){
    key.typeID=TypeIDs::crt;

    const auto entry=world.wildlifeSightings.find(key);
    if(entry==world.wildlifeSightings.end())return {};
    switch(entry->second){
    case WildlifeActivity::Seen:return L"видели на поверхности";
    case WildlifeActivity::Moving:return L"видели в движении";
    case WildlifeActivity::Dead:return L"наблюдали гибель особи";
    }
    return {};
}
evolution::Stage nativeStage(const cPlanetRecord& record){
    using Simulator::TechLevel;
    if(record.mTechLevel==TechLevel::Empire)return evolution::Stage::Space;
    if(record.mTechLevel>=TechLevel::City)return evolution::Stage::Civilization;
    return record.mTechLevel==TechLevel::Tribe?evolution::Stage::Tribe:evolution::Stage::Creature;
}
ResourceKey nativeSpecies(cPlanetRecord& record){
    if(record.mTechLevel>=Simulator::TechLevel::Tribe)
        if(const auto resident=creatureKey(record.GetCitizenSpeciesKey());resident.instanceID)return resident;
    for(const auto& animal:record.mAnimalSpecies)
        if(const auto resident=creatureKey(animal);resident.instanceID)return resident;
    return {};
}
bool abandonedSettlement(const World& world,const cPlanetRecord& record){
    using evolution::Stage;
    if(record.mbHomeWorld)return false;
    const auto stage=nativeStage(record);
    const bool city=stage>=Stage::Civilization;
    const bool owned=city?(world.builtUniverseCity || world.builtUniverseTribe):stage==Stage::Tribe && world.builtUniverseTribe;
    return galaxy_stage::settlementAbandoned(owned,world.population.count,world.lineage.stage,
        city?Stage::Civilization:Stage::Tribe);
}
void updateSettlementVisibility(bool restore){
    const auto* record=Simulator::GetCurrentContext()==SpaceContext::Planet?Simulator::GetActivePlanetRecord():nullptr;
    const auto planet=record?std::optional<uint32_t>{record->mKey.internalValue}:std::nullopt;
    if(planet!=hiddenSettlementPlanet){
        hiddenSettlementModels.clear();
        hiddenSettlementPlanet=planet;
    }
    if(!record)return;
    const auto world=worldsByPlanetId.find(*planet);
    const bool hide=!restore && world!=worldsByPlanetId.end() && abandonedSettlement(world->second,*record);
    if(!hide && hiddenSettlementModels.empty())return;
    const bool city=nativeStage(*record)>=evolution::Stage::Civilization;
    std::set<Graphics::Model*> hiddenThisFrame;
    const auto updateModel=[&](auto& actor,bool resident){
        auto* model=actor.GetModel();
        auto* modelWorld=model?model->GetModelWorld():nullptr;
        if(!modelWorld)return;
        if(hide && resident){
            if(model->IsVisible() && modelWorld->SetInWorld(model,false))
                hiddenSettlementModels.try_emplace(model,model);
            if(hiddenSettlementModels.count(model))hiddenThisFrame.insert(model);
        }else if((!hide || !resident) && hiddenSettlementModels.erase(model)){
            modelWorld->SetInWorld(model,true);
        }
    };
    for(const auto& citizen:Simulator::GetData<Simulator::cCreatureCitizen>().data)
        if(citizen)updateModel(*citizen,city?bool(citizen->mpOwnerCity):bool(citizen->mpOwnerTribe));
    if(city || !hide)
        for(const auto& vehicle:Simulator::GetData<Simulator::cVehicle>().data)
            if(vehicle)updateModel(*vehicle,city && vehicle->mpNearestCity &&
                vehicle->GetGameDataOwner()==vehicle->mpNearestCity.get());
    for(auto it=hiddenSettlementModels.begin();it!=hiddenSettlementModels.end();){
        if(!hiddenThisFrame.count(it->first))it=hiddenSettlementModels.erase(it);
        else ++it;
    }
}
ResourceKey nativeLandResident(const World& world,cPlanetRecord& record){
    if(nativeStage(record)<evolution::Stage::Tribe || abandonedSettlement(world,record))return {};
    return nativeSpecies(record);
}
bool needsPopulationView(const World& world,cPlanetRecord& record){
    const auto stage=nativeStage(record);
    if(stage>=evolution::Stage::Tribe && world.lineage.fromCell){
        const auto exclusion=nativeLandResident(world,record);
        return std::any_of(world.ecosystem.branches.begin(),world.ecosystem.branches.end(),[&](const selection::Branch& branch){
            const auto model=galaxy_surface::landModel(branch);
            return branch.count && branch.stage!=evolution::Stage::Cell && model.instanceID && model!=exclusion;
        });
    }
    return galaxy_stage::needsPopulationView(world.lineage.stage,stage,world.population.count,world.species==nativeSpecies(record));
}
std::optional<unsigned> findLivingWildlifeSpecies(const World& world,const ResourceKey& key){
    for(unsigned i=0;i<world.faunaRoster.size();++i){
        const auto& candidate=world.faunaRoster[i];
        if(candidate.instanceID==key.instanceID && candidate.groupID==key.groupID &&
           livingWildlifeCount(world,i)>0)return i;
    }
    return {};
}
bool focusManagedWildlife(const World& world,std::optional<unsigned> slot){
    if(!world.wildlifeHabitat || world.wildlifeHabitat->population.animals.empty() ||
       (slot && !livingWildlifeCount(world,*slot)) || !galaxy_wildlife_view::canFocusAnimal(slot))return false;
    stopWildlife();
    stopPlanetOverview();
    stopSurfaceFlight();
    galaxy_surface::releaseCamera();
    return galaxy_wildlife_view::focus(slot);
}
bool catalogueWorld(cPlanetRecord& record,uint32_t galaxy){
    const auto key=record.mKey.internalValue;
    if(worldsByPlanetId.count(key))return false;
    const auto resident=nativeSpecies(record);
    auto world=snapshot(record);
    world.galaxy=galaxy;
    if(resident.instanceID){
        world.species=resident;
        world.lineage.founder=key;
        world.lineage.stage=nativeStage(record);
        ecology::found(world.population,{world.climate.temperature,2});
        world.population.count=unsigned(world.lineage.stage)*12u+24u;
        trace("atlas-native-residents-discovered");
    }
    worldsByPlanetId.emplace(key,std::move(world));
    return true;
}
static bool catalogueGasGiant(const cPlanetRecord& record,uint32_t galaxy){
    if(record.mType!=Simulator::PlanetType::GasGiant || record.IsDestroyed())return false;
    if(planetDirectory.gasGiants.count(record.mKey.internalValue))return false;
    auto name=worldName(record);
    const auto encodedName=utf8(name);
    if(encodedName.empty() || encodedName.size()>512)name=L"Газовый гигант";
    return planetDirectory.gasGiants.try_emplace(record.mKey.internalValue,GasGiant{std::move(name),galaxy}).second;
}
void discoverResidents(){
    const auto* star=Simulator::GetActiveStarRecord();
    if(saveBlocked || !star || worlds.empty() ||
       !surveyedSystems.emplace(star->mKey.internalValue).second)return;
    for(const auto& choice:worlds){
        if(rocky(*choice.record))catalogueWorld(*choice.record,activeGalaxy);
        else catalogueGasGiant(*choice.record,activeGalaxy);
    }
}
void queueRegionalSurvey(){
    if(saveBlocked)return;
    const auto count=std::min(nearbyStars.size(),size_t(regionalSurveySize));
    for(size_t i=0;i<count;++i){
        const auto& star=nearbyStars[i];
        const auto key=star->mKey.internalValue;
        if(!surveyedSystems.count(key) && queuedSystems.insert(key).second)
            surveys.push_back({star,activeGalaxy});
    }
}
bool surveyNextSystem(){
    if(surveys.empty() ||
       Simulator::GetCurrentContext()==SpaceContext::Planet)return false;
    auto* manager=Simulator::cStarManager::Get();
    if(!manager)return false;
    auto survey=std::move(surveys.front());
    surveys.pop_front();
    const auto key=survey.star->mKey.internalValue;
    if(surveyedSystems.count(key)){
        queuedSystems.erase(key);
        return false;
    }
    if(survey.star->GetPlanetRecords().empty())manager->RequirePlanetsForStar(survey.star.get());
    const auto& planets=survey.star->GetPlanetRecords();
    if(planets.empty() && --survey.attemptsLeft){
        surveys.push_back(std::move(survey));
        return false;
    }
    queuedSystems.erase(key);
    if(planets.empty()){
        trace("atlas-background-system-survey-exhausted");
        return false;
    }
    systemPositions.try_emplace(key,survey.star->mPosition);
    bool changed=false;
    for(const auto& record:planets){
        if(!record)continue;
        const bool added=rocky(*record)?catalogueWorld(*record,survey.galaxy):catalogueGasGiant(*record,survey.galaxy);
        changed=changed || added;
    }
    surveyedSystems.insert(key);
    if(changed)trace("atlas-background-system-surveyed");
    return changed;
}
}
