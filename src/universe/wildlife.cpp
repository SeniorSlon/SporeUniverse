#include "campaign_format.h"
#include "camera.h"
#include "world.h"
#include "wildlife.h"
#include "editor.h"
#include "generation.h"
#include "persistence.h"

namespace native_galaxy::detail {
std::optional<Math::Vector3> wildlifeGround(const Terrain::cTerrainMapSet& map){
    const float water=map.GetWaterHeight();
    if(!std::isfinite(water) || !std::isfinite(map.mPlanetRadius) || map.mPlanetRadius<=1.f)return {};
    if(auto* ship=Simulator::GetPlayerUFO()){
        const auto position=ship->GetPosition();
        const auto radius=position.Length();
        if(std::isfinite(radius) && radius>1.f){
            const auto direction=position/radius;
            if(map.GetHeight(direction)>water+5.f)return direction;
        }
    }
    constexpr unsigned samples=72;
    for(unsigned i=0;i<samples;++i){
        const float z=1.f-(float(i)+.5f)*2.f/float(samples);
        const float ring=std::sqrt(1.f-z*z),angle=float(i)*2.3999632f;
        const Math::Vector3 direction{ring*std::cos(angle),ring*std::sin(angle),z};
        if(map.GetHeight(direction)>water+5.f)return direction;
    }
    return {};
}
bool assignHabitatSpecies(const World& world,wildlife::State& population){
    std::vector<unsigned> herbivores,predators,usable;
    auto* species=Editors::cSpeciesManager::Get();
    for(unsigned i=0;i<world.faunaRoster.size();++i){
        const auto key=creatureKey(world.faunaRoster[i]);
        if(!key.instanceID)continue;
        usable.push_back(i);
        if(const auto role=galaxy_native_herds::diet(species?species->GetSpeciesProfile(key):nullptr))
            (*role==food::Animal::Herbivore?herbivores:predators).push_back(i);
    }
    if(usable.empty())return false;
    std::array<unsigned,2> cursor{};
    for(auto& actor:population.animals){
        const auto& matching=actor.animal==food::Animal::Herbivore?herbivores:predators;
        const auto& slots=matching.empty()?usable:matching;
        actor.species=slots[cursor[unsigned(actor.animal)]++%slots.size()];
    }
    return true;
}
bool establishManagedWildlife(World& world,cPlanetRecord& record,const Math::Vector3& center){
    if(world.wildlifeHabitat || !world.foodWeb)return false;
    if(world.faunaRoster.empty())
        for(const auto& key:record.mAnimalSpecies)
            if(key.instanceID && world.faunaRoster.size()<nativeSpeciesCapacity)
                world.faunaRoster.push_back(key);
    if(world.faunaRoster.empty() && world.species.instanceID)world.faunaRoster.push_back(world.species);
    if(world.faunaRoster.empty())return false;
    if(world.floraRoster.empty())
        for(const auto& key:record.mPlantSpecies)
            if(key.instanceID && world.floraRoster.size()<nativeSpeciesCapacity)
                world.floraRoster.push_back(key);
    auto population=wildlife::initial(*world.foodWeb,record.mKey.internalValue);
    if(!assignHabitatSpecies(world,population))return false;
    world.wildlifeHabitat=WildlifeHabitat{center,std::move(population)};
    return true;
}
void syncManagedWildlife(World& world){
    if(!world.wildlifeHabitat || !world.foodWeb)return;
    auto& population=world.wildlifeHabitat->population;
    if(wildlife::matches(population,*world.foodWeb))return;
    std::array<std::optional<unsigned>,2> species;
    for(const auto& animal:population.animals)
        species[unsigned(animal.animal)]=animal.species;
    const auto first=std::find_if(world.faunaRoster.begin(),world.faunaRoster.end(),
        [](const auto& key){return key.instanceID!=0;});
    if(first==world.faunaRoster.end())return;
    const auto fallback=unsigned(first-world.faunaRoster.begin());
    auto* manager=Editors::cSpeciesManager::Get();
    for(unsigned i=0;manager && i<world.faunaRoster.size();++i)
        if(const auto role=galaxy_native_herds::diet(manager->GetSpeciesProfile(world.faunaRoster[i])))
            if(!species[unsigned(*role)])species[unsigned(*role)]=i;
    const auto firstNew=population.nextId;
    wildlife::reconcile(population,*world.foodWeb);
    for(auto& animal:population.animals)
        if(animal.id>=firstNew)animal.species=species[unsigned(animal.animal)].value_or(fallback);
}
void advanceManagedWildlife(World& world,float dt){
    auto& population=world.wildlifeHabitat->population;
    const auto before=*world.foodWeb;
    const auto result=wildlife::advance(population,*world.foodWeb,foodConditions(world),dt,
        world.faunaProfiles,!world.plantStocks);
    if(world.plantStocks)species_habitat::graze(*world.plantStocks,result.changes.grazed);
    auto& turn=world.wildlifeChanges;
    turn.grazed+=result.changes.grazed;
    turn.hunted+=result.changes.hunted;
    turn.herbivoreBirths+=result.changes.herbivoreBirths;
    turn.predatorBirths+=result.changes.predatorBirths;
    turn.herbivoreDeaths+=result.changes.herbivoreDeaths;
    turn.predatorDeaths+=result.changes.predatorDeaths;
    wildlifeDirty=true;
    for(const auto& event:result.events){
        auto& reported=world.wildlifeEventReported[unsigned(event.kind)];
        if(reported && event.kind!=wildlife::EventKind::Death)continue;
        reported=true;
        const std::wstring role=event.animal==food::Animal::Herbivore?L"травоядное":L"хищник";
        switch(event.kind){
        case wildlife::EventKind::Feed:
            publishEvent(world,L"Травоядное нашло корм.");
            trace("atlas-individual-fed");break;
        case wildlife::EventKind::Hunt:
            publishEvent(world,L"Хищник поймал травоядное.");
            trace("atlas-individual-hunt");break;
        case wildlife::EventKind::Death:{
            using wildlife::DeathCause;
            std::wstring cause;
            switch(event.cause){
            case DeathCause::Starvation:cause=L"голод";break;
            case DeathCause::Habitat:cause=L"непригодная среда";break;
            case DeathCause::StarvationAndHabitat:cause=L"голод и непригодная среда";break;
            case DeathCause::Predation:cause=L"нападение хищника";break;
            case DeathCause::Age:cause=L"старость";break;
            case DeathCause::None:cause=L"причина не определена";break;
            }
            publishDeath(world,L"На суше погибло животное ("+role+L"). Причина — "+cause+L".");
            trace("atlas-individual-death");break;
        }
        case wildlife::EventKind::Birth:
            publishEvent(world,L"На суше появился детёныш ("+role+L").");
            trace("atlas-individual-birth");break;
        }
    }
    const auto& after=*world.foodWeb;
    if(before.herbivores && !after.herbivores)addJournal(world,L"Травоядные исчезли из пищевой сети.");
    if(before.predators && !after.predators)addJournal(world,L"Хищники исчезли из пищевой сети.");
    if(before.plants && !after.plants)addJournal(world,L"Запас растительности исчерпан.");
}
food::Changes forecastWildlife(const World& world,food::State& forecast,const wildlife::State* planned,
                               const wildlife::HabitatProfiles* profiles,const species_habitat::PlantStocks* plants){
    food::Changes changes;
    if(world.wildlifeHabitat || planned){
        auto model=planned?*planned:world.wildlifeHabitat->population;
        wildlife::reconcile(model,forecast);
        changes=wildlife::advance(model,forecast,foodConditions(world),evolution::generationSeconds,
            profiles?*profiles:world.faunaProfiles,!world.plantStocks).changes;
    }else changes=food::advance(forecast,foodConditions(world),!world.plantStocks);
    if(world.plantStocks){
        auto stocks=plants?*plants:*world.plantStocks;
        species_habitat::graze(stocks,changes.grazed);
        const auto growth=species_habitat::advance(stocks,foodConditions(world));
        forecast.plants=species_habitat::biomass(stocks);
        changes.plantGrowth=growth.growth;
        changes.plantDeaths=growth.deaths;
    }
    return changes;
}
void prepareNativeHerds(const cPlanetRecord& record,const World* world,const Terrain::cTerrainMapSet& map){
    if(world && world->playerHerd && !galaxy_surface::climateAppliedTo(map))return;
    auto fauna=planetFauna(record,world);
    if(world && world->playerHerd){
        const auto& branch=world->ecosystem.branches[*world->playerHerd];
        if(branch.count && branch.stage==evolution::Stage::Creature)
            fauna.insert(fauna.begin(),galaxy_surface::landModel(branch));
    }
    galaxy_native_herds::place(record.mKey.internalValue,fauna,map,trace);
}
void presentManagedWildlife(cPlanetRecord& record,float dt){
    if(saveBlocked)return;
    const auto entry=worldsByPlanetId.find(record.mKey.internalValue);
    auto* terrain=activeTerrain();
    const auto* map=terrain?terrain->GetTerrainMapSet():nullptr;
    if(!map || !map->mMaps[size_t(Terrain::TerrainMapIndex::HeightMap)])return;
    const auto* current=entry==worldsByPlanetId.end()?nullptr:&entry->second;
    // A seeded herd must be placed against the same shoreline the player will see.
    if(current && current->playerHerd && !galaxy_surface::climateAppliedTo(*map))return;
    if(!current || !current->foodWeb){
        const auto flora=planetFlora(record,current);
        auto* ship=Simulator::GetPlayerUFO();
        galaxy_wildlife_view::update(terrain,ship?ship->GetPosition():Math::Vector3{0.f,0.f,1.f},
            {},{},flora,0.f,food::maximumPlants);
        if(pendingNativeAppearance && pendingNativeAppearance->planet==record.mKey.internalValue){
            const auto& edit=*pendingNativeAppearance;
            if(!refreshNativeWildSpecies(edit.original,edit.replacement) && GetTickCount64()<edit.deadline)return;
            pendingNativeAppearance.reset();
        }
        prepareNativeHerds(record,current,*map);
        return;
    }
    auto& world=entry->second;
    if(world.wildlifeHabitat || world.playerHerd){
        std::vector<ResourceKey> residents;
        for(const auto& branch:world.ecosystem.branches)
            if(branch.count && branch.stage==evolution::Stage::Creature)
                residents.push_back(galaxy_surface::landModel(branch));
        std::array<bool,nativeSpeciesCapacity> present{};
        if(world.wildlifeHabitat)
            for(const auto& animal:world.wildlifeHabitat->population.animals)present[animal.species]=true;
        for(size_t slot=0;slot<world.faunaRoster.size();++slot)
            if(present[slot])residents.push_back(world.faunaRoster[slot]);
        galaxy_native_herds::place(record.mKey.internalValue,residents,*map,trace);
    }
    if((!world.wildlifeHabitat || world.provisionalWildlifeGround) && GetTickCount64()>=nextWildlifeSetup){
        nextWildlifeSetup=GetTickCount64()+2000;
        if(const auto center=wildlifeGround(*map)){
            if(world.provisionalWildlifeGround){
                world.wildlifeHabitat->center=*center;
                world.provisionalWildlifeGround=false;
                wildlifeDirty=true;
            }else if(establishManagedWildlife(world,record,*center) && save())
                trace("atlas-individual-wildlife-established");
        }
    }
    if(!world.wildlifeHabitat || world.provisionalWildlifeGround){
        if(world.plantStocks){
            const wildlife::State noAnimals;
            galaxy_wildlife_view::update(terrain,{0.f,0.f,1.f},noAnimals,world.faunaRoster,livingFlora(world),
                0.f,world.foodWeb->plants);
        }
        return;
    }
    const bool running=playing && overlay==season_view::UniverseOverlay::None;
    if(running){
        advanceManagedWildlife(world,dt);
        world.wildlifeAdvanced+=dt;
    }
    const auto& habitat=*world.wildlifeHabitat;
    const auto custom=world.plantStocks?std::optional{livingFlora(world)}:std::nullopt;
    std::vector<Math::Vector3> nests(world.faunaRoster.size(),Math::Vector3{});
    for(size_t slot=0;slot<nests.size();++slot){
        if(const auto* site=galaxy_native_herds::find(creatureKey(world.faunaRoster[slot])))nests[slot]=site->point;
    }
    galaxy_wildlife_view::update(terrain,habitat.center,habitat.population,world.faunaRoster,custom?*custom:world.floraRoster,
        running?dt:0.f,world.foodWeb->plants,&nests);
}
void updatePopulationView(const game_window::PointerInput& input,float dt){
    auto* record=selectedRecord();
    const auto* world=selectedWorld();
    auto* planet=Simulator::cPlanetModel::Get();
    if(!record || !world || liftDeadline)return;
    const auto native=snapshot(*record);
    if(world->staffOfLife && world->water==0.f && native.water>0.f && !saveBlocked){
        // Older builds saved the initial water score while Genesis was still running.
        auto& stored=worldsByPlanetId.at(record->mKey.internalValue);
        stored.water=native.water;
        if(save())trace("atlas-staff-water-reconciled");
    }
    const bool needed=needsPopulationView(*world,*record);
    if(populationView && (!needed || (!world->lineage.fromCell && world->species!=observedSpecies)))stopPopulationView();
    auto* terrain=activeTerrain();
#ifdef SPORE_CORE_PLAYTEST
    // The replay driver unlinks each flag while Spore is polling it. If Windows
    // cannot report its state yet, retry next frame without advancing the test.
    std::error_code error;
    const bool holdTerrain=std::filesystem::exists(folder/"lineage-hold-terrain.flag",error);
    if(error){
        trace("atlas-retry-terrain-flag");
        return;
    }
    const bool flatHeights=std::filesystem::exists(folder/"lineage-flat-heights.flag",error);
    if(error){
        trace("atlas-retry-flat-heights-flag");
        return;
    }
    if(holdTerrain)terrain=nullptr;
    galaxy_surface::holdFlatHeightSamples(flatHeights);
#endif
    if(!galaxy_surface::prepareNative(terrain)){
        if(needed && !populationUnavailable && GetTickCount64()-surfaceReadySince>=11000){
            populationUnavailable=galaxy_surface::Entry::WaitingForTerrain;
            trace(!planet?"atlas-native-planet-missing":!terrain?"atlas-native-terrain-missing":"atlas-native-heightmap-unavailable");
        }
        return;
    }
    if(!galaxy_surface::applyClimate(world->climate,world->water)){
        if(needed && (!populationUnavailable || populationUnavailable==galaxy_surface::Entry::WaitingForTerrain)
            && GetTickCount64()-surfaceReadySince>=11000){
            populationUnavailable=galaxy_surface::Entry::WaitingForHeights;
            trace("atlas-native-height-samples-pending");
        }
        return;
    }
    if(!needed)return;
    if(populationUnavailable==galaxy_surface::Entry::WaitingForTerrain ||
       populationUnavailable==galaxy_surface::Entry::WaitingForHeights)populationUnavailable.reset();
    if(populationUnavailable)return;
    if(!populationView){
        if(surfaceFlight || wildlifeSubject)return;
        const bool focusOnEntry=resumedSurface && !planetOverview && nativeStage(*record)<evolution::Stage::Tribe;
        const auto entry=galaxy_surface::enter(world->species,world->population.count,world->lineage.stage,
            world->lineage.fromCell?&world->ecosystem:nullptr,focusOnEntry,nativeLandResident(*world,*record));
        if(entry!=galaxy_surface::Entry::Ready){
            populationUnavailable=entry;
            trace("atlas-population-view-unavailable");
            trace(utf8(populationFailure(entry)).c_str());
            galaxy_surface::exit();
            return;
        }
        observedSpecies=world->species;
        populationView=true;
        reportedCreatureFrame=false;
        trace("atlas-population-view-ready");
    }
    if(world->lineage.fromCell)galaxy_surface::setLandPopulation(world->ecosystem,nativeLandResident(*world,*record));
    galaxy_surface::setLandForaging(world->landFed);
    const bool running=playing && overlay==season_view::UniverseOverlay::None;
    galaxy_surface::update(running?dt:0.f,input.deltaX,input.deltaY,input.wheel,world->population.count);
}
}
