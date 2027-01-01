#include "camera.h"
#include "world.h"
#include "wildlife.h"
#include "surface_tools.h"
#include "planet_visit.h"
#include "../sdk/citizens.h"
#include "navigation.h"
#include "hud.h"
#include "persistence.h"

namespace native_galaxy::detail {
constexpr size_t staffFoodWebSlots=9;
size_t occupiedSlots(const eastl::vector<ResourceKey>& slots){
    return std::count_if(slots.begin(),slots.end(),[](const auto& key){return key.instanceID!=0;});
}
bool staffHabitatReady(const cPlanetRecord& record,Simulator::cTerraformingManager& terra){
    return terra.GetTScore(&record)>=staffTScore && occupiedSlots(record.mPlantSpecies)>=staffFoodWebSlots &&
        occupiedSlots(record.mAnimalSpecies)>=staffFoodWebSlots;
}
void rememberStaffSpecies(const cPlanetRecord& record,World& world){
    if(!world.plantStocks && record.mPlantSpecies.size()<=nativeSpeciesCapacity)
        world.floraRoster.assign(record.mPlantSpecies.begin(),record.mPlantSpecies.end());
    if(!world.wildlifeHabitat && record.mAnimalSpecies.size()<=nativeSpeciesCapacity)
        world.faunaRoster.assign(record.mAnimalSpecies.begin(),record.mAnimalSpecies.end());
}
struct StaffRecord {
    Simulator::PlanetType type;
    float temperature,atmosphere,water;
    eastl::vector<ResourceKey> plants,animals;
};
StaffRecord captureStaffRecord(const cPlanetRecord& record){
    return {record.mType,record.mTemperatureScore,record.mAtmosphereScore,record.mWaterScore,
        record.mPlantSpecies,record.mAnimalSpecies};
}
void applyStaffRecord(cPlanetRecord& record,StaffRecord state){
    record.mType=state.type;
    record.mTemperatureScore=state.temperature;
    record.mAtmosphereScore=state.atmosphere;
    record.mWaterScore=state.water;
    record.mPlantSpecies=std::move(state.plants);
    record.mAnimalSpecies=std::move(state.animals);
}
void updateStaffSurfaceMaterial(const cPlanetRecord& record,float previousWater){
    if(Simulator::GetCurrentContext()!=SpaceContext::Planet || Simulator::GetActivePlanetRecord()!=&record)return;
    if(auto* terrain=activeTerrain()){
        const auto waterDelta=(record.mWaterScore-nativeScore(previousWater))*.20f;
        if(auto* map=terrain->GetTerrainMapSet())
            map->mWaterLevel=std::clamp(map->mWaterLevel+waterDelta,-1.f,1.f);
        if(auto* state=terrain->GetTerrainStateManager()){
            state->mMaterial.mTemperatureScore=record.mTemperatureScore;
            state->mMaterial.mAtmosphereReciprocalScore=1.f-record.mAtmosphereScore;
            state->mWaterLevel=std::clamp(state->mWaterLevel+waterDelta,-1.f,1.f);
        }
    }
    if(auto* model=Simulator::cPlanetModel::Get();model && model->mpSphere)
        model->mpSphere->PrepareShaderData();
}
bool restoreStaffHabitat(cPlanetRecord& record,World& world,std::wstring* failure,StaffRestore mode){
    auto* terra=Simulator::cTerraformingManager::Get();
    if(!terra){
        if(failure)*failure=L"Посох Жизни недоступен. Повторите после загрузки планеты.";
        return false;
    }
    auto before=captureStaffRecord(record);
    auto prepared=before;
    constexpr float temperate=.5f;
    prepared.water=world.staffOfLife?world.water:std::max(temperate,nativeScore(record.mWaterScore));
    if(terra->GetTScore(&record)<staffTScore){
        const auto level=spore_sdk::tScore(temperate,temperate);
        if(!level){
            if(failure)*failure=L"Расчёт T-уровня недоступен. Проверьте версию Spore.";
            return false;
        }
        if(*level<staffTScore){
            if(failure)*failure=L"Климат не подходит для T3. Проверьте температуру и атмосферу.";
            return false;
        }
        prepared.temperature=prepared.atmosphere=temperate;
    }
    prepared.type=Simulator::PlanetType::T3;
    if(!world.floraRoster.empty()){
        prepared.plants.assign(world.floraRoster.data(),world.floraRoster.data()+world.floraRoster.size());
    }
    if(!world.faunaRoster.empty())
        prepared.animals.assign(world.faunaRoster.data(),world.faunaRoster.data()+world.faunaRoster.size());
    const bool needPlants=occupiedSlots(prepared.plants)<staffFoodWebSlots;
    const bool needAnimals=occupiedSlots(prepared.animals)<staffFoodWebSlots;
    if(needPlants || needAnimals){
        auto* stars=Simulator::cStarManager::Get();
        if(!stars){
            if(failure)*failure=L"Система недоступна. Повторите спуск с орбиты.";
            return false;
        }
        if(needPlants){
            eastl::vector<ResourceKey> available;
            stars->GetDefaultTerrainThemeFlora(record.GetTerrainScriptSource(),available);
            if(!spore_sdk::completeRoster(prepared.plants,available,staffFoodWebSlots)){
                if(failure)*failure=L"Не хватает растений для T3. Проверьте состав планеты.";
                return false;
            }
        }
        if(needAnimals){
            constexpr int fullRows=3;
            const eastl::vector<ResourceKey> source;
            eastl::vector<ResourceKey> available;
            stars->PickAnimalSpecies(source,staffTScore,fullRows,0,0,available);
            if(!spore_sdk::completeRoster(prepared.animals,available,staffFoodWebSlots)){
                if(failure)*failure=L"Не хватает животных для T3. Проверьте состав планеты.";
                return false;
            }
        }
    }
    applyStaffRecord(record,std::move(prepared));
    if(!staffHabitatReady(record,*terra)){
        applyStaffRecord(record,std::move(before));
        if(failure)*failure=L"Spore не подтвердила условия T3. Проверьте климат и состав планеты.";
        return false;
    }
    if(mode==StaffRestore::SaveInventory){
        if(!saveStaffRosters(world,[&]{rememberStaffSpecies(record,world);},save,
                            [&]{applyStaffRecord(record,std::move(before));})){
            if(failure)*failure=L"Не удалось сохранить состав. Изменения отменены. Проверьте доступ к сохранениям.";
            trace("atlas-inventory-staff-save-rolled-back");
            return false;
        }
    }else if(world.floraRoster.empty() || world.faunaRoster.empty())rememberStaffSpecies(record,world);
    return true;
}
void mergeStaffRoster(std::vector<ResourceKey>& roster,const eastl::vector<ResourceKey>& generated,size_t limit){
    for(const auto& key:generated){
        if(!key.instanceID || std::find(roster.begin(),roster.end(),key)!=roster.end())continue;
        const auto vacancy=std::find_if(roster.begin(),roster.end(),[](const auto& entry){return !entry.instanceID;});
        if(vacancy!=roster.end())*vacancy=key;
        else if(roster.size()<limit)roster.push_back(key);
    }
}
void registerStaffHabitat(cPlanetRecord& record,World& world){
    const auto actual=snapshot(record);
    world.staffOfLife=true;
    world.climate=actual.climate;
    world.water=actual.water;
    world.plants=actual.plants;
    world.foodWeb=food::initial(occupiedSlots(record.mPlantSpecies),occupiedSlots(record.mAnimalSpecies));
    if(world.plantStocks){
        mergeStaffRoster(world.floraRoster,record.mPlantSpecies,species_habitat::maximumPlantSpecies);
        std::array<bool,species_habitat::maximumPlantSpecies> present{};
        for(size_t slot=0;slot<world.floraRoster.size();++slot){
            present[slot]=world.floraRoster[slot].instanceID!=0;
        }
        species_habitat::restoreStaffPlants(*world.plantStocks,present);
        world.foodWeb->plants=species_habitat::biomass(*world.plantStocks);
        applyLivingFlora(record,world);
    }
    if(!world.wildlifeHabitat)rememberStaffSpecies(record,world);
    else mergeStaffRoster(world.faunaRoster,record.mAnimalSpecies,nativeSpeciesCapacity);
    syncManagedWildlife(world);
    if(world.wildlifeHabitat)assignHabitatSpecies(world,world.wildlifeHabitat->population);
    world.foodReport.clear();
    publishEvent(world,L"Посох Жизни восстановил пищевую сеть. Планета достигла T3.");
    if(world.population.count || nativeStage(record)>=evolution::Stage::Tribe)return;
    const auto species=nativeSpecies(record);
    if(!species.instanceID)return;
    world.species=species;
    world.lineage={evolution::Stage::Creature,0,0,false,record.mKey.internalValue,0,0};
    world.playerHerd.reset();
    world.ecosystem={};
    world.playerColony=false;
    world.playerFounded=false;
    world.generation=0;
    ecology::found(world.population,{world.climate.temperature,2});
}
bool surfaceToolPending(){return staffPlanet.has_value();}
void openOcean(const World& world){
    if(!selection::leader(world.ecosystem,true))return;
    const auto result=galaxy_surface::enterCells(world.climate.temperature,world.water,world.ecosystem,world.oceanFood);
    if(result==galaxy_surface::Entry::Ready){
        viewingColony=true;
        reportedCreatureFrame=false;
        notice.clear();
        trace("atlas-cells-open");
    }else{
        galaxy_surface::exit();
        notice=result==galaxy_surface::Entry::NoHabitat?
            L"Для наблюдения за клетками нужно больше воды.":
            result==galaxy_surface::Entry::CameraUnavailable?L"Камера океана недоступна. Повторите вход с орбиты.":
            L"Не удалось загрузить модели клеток.";
        trace(result==galaxy_surface::Entry::NoHabitat?"atlas-cell-no-habitat":
              result==galaxy_surface::Entry::CameraUnavailable?"atlas-cell-camera-unavailable":"atlas-cell-unavailable");
    }
}
Simulator::TechLevel settlementTarget(cPlanetRecord& record,const World& world){
    using Simulator::TechLevel;
    using evolution::Stage;
    if(record.mbHomeWorld || !world.population.count || world.lineage.stage<Stage::Tribe ||
       record.mTechLevel==TechLevel::Empire ||
       (world.lineage.stage!=Stage::Space && (!record.mCivData.empty() || record.mTechLevel>=TechLevel::City)))return TechLevel::None;
    const bool existingTribe=!record.mTribeData.empty() || record.mTechLevel>=TechLevel::Tribe;
    if(existingTribe && !world.builtUniverseTribe){
        if(world.lineage.stage<Stage::Civilization || !world.species.instanceID ||
           world.lineage.founder!=record.mKey.internalValue)return TechLevel::None;
        // A catalogued native population is anchored to this planet. Spore may choose
        // a different citizen model when reconstructing its tribe on a later visit.
        if((world.playerFounded || world.lineage.fromCell) && world.species!=nativeSpecies(record))
            return TechLevel::None;
    }
    const auto desired=world.lineage.stage==Stage::Space?TechLevel::Empire:
        world.lineage.stage==Stage::Tribe?TechLevel::Tribe:TechLevel::Civilization;
    return record.mTechLevel<desired?desired:TechLevel::None;
}
bool prepareLandingSpecies(cStarRecord& star,const World* world,bool universeCity){
    auto* manager=Editors::cSpeciesManager::Get();
    if(!manager)return false;
    if(!universeCity && spore_sdk::prepareNativeCitizens(star,*manager,Simulator::TechLevel::Tribe,
                                                         spore_sdk::resolveCitizenProfile))return true;
    if(!world || !world->species.instanceID)return false;
    auto* profile=manager->GetSpeciesProfile(world->species);
    if(!profile || !profile->mCreatureKey.instanceID)return false;
    if(star.mCitizenSpeciesKey==profile->mCreatureKey && star.mpSpeciesProfile==profile)return true;
    landingSpecies.emplace(LandingSpecies{cStarRecordPtr(&star),star.mCitizenSpeciesKey,
        profile->mCreatureKey,star.mpSpeciesProfile,profile});
    star.mCitizenSpeciesKey=landingSpecies->temporaryKey;
    star.mpSpeciesProfile=profile;
    return true;
}
bool hasUsableCity(const cPlanetRecord& record){
    return !record.mCivData.empty() && std::all_of(record.mCivData.begin(),record.mCivData.end(),
        [](const auto* civ){return civ && !civ->mCities.empty() && civ->mCities.front();});
}
bool hasUsableTribe(const cPlanetRecord& record){
    return !record.mTribeData.empty() &&
        std::all_of(record.mTribeData.begin(),record.mTribeData.end(),[](const auto* tribe){return tribe!=nullptr;});
}
void prepareColonySites(cPlanetRecord& record){
    unsigned index=0;
    size_t total=0;
    for(const auto* civ:record.mCivData)if(civ)total+=civ->mCities.size();
    for(auto* civ:record.mCivData){
        if(!civ)continue;
        for(auto* city:civ->mCities){
            if(!city)continue;
            const float length=city->mPosition.Length();
            if(!std::isfinite(length) || length<.001f){
                Math::Vector3 site{};
                if(index<record.mTribeData.size() && record.mTribeData[index])
                    site=record.mTribeData[index]->mPosition;
                const float priorLength=site.Length();
                if(!std::isfinite(priorLength) || priorLength<.001f){
                    constexpr float planetRadius=500.f;
                    const float angle=2.f*3.14159265f*index/float(total);
                    site=Math::Vector3{.8f*std::cos(angle),std::sin(angle),.6f*std::cos(angle)}*planetRadius;
                }
                city->mPosition=site;
            }
            ++index;
        }
    }
    if(!record.mTribeData.empty() && !upgradedTribePlanet){
        upgradedTribePlanet=&record;
        formerTribeSites.swap(record.mTribeData);
    }
}
bool realizeSettlement(cPlanetRecord& record,World& world,Simulator::TechLevel desired){
    using Simulator::TechLevel;
    using galaxy_stage::SettlementBuild;
    const bool tribe=desired==TechLevel::Tribe;
    if(desired==TechLevel::Empire){
        auto* star=Simulator::GetActiveStarRecord();
        auto* stars=Simulator::cStarManager::Get();
        if(!star || !stars){
            notice=L"Система недоступна. Вернитесь на орбиту и повторите спуск.";
            return false;
        }
        if(!stars->GetEmpireForStar(star)){
            notice=L"У звезды пока нет космического правительства.";
            return false;
        }
    }
    // Commit attribution before handing the record to the native generator.
    const auto result=galaxy_stage::buildUniverseSettlement(tribe?world.builtUniverseTribe:world.builtUniverseCity,save,[&]{
        const auto previous=record.mTechLevel;
        cPlanetRecord::FillPlanetDataForTechLevel(&record,desired);
        const bool built=tribe?hasUsableTribe(record):hasUsableCity(record);
        if(!built){
            if(record.mTribeData.empty() && record.mCivData.empty())record.mTechLevel=previous;
            return false;
        }
        record.mTechLevel=desired;
        return true;
    });
    if(result==SettlementBuild::SaveRejected){
        notice=L"Поселение не создано. Не удалось сохранить Вселенную.";
        trace("atlas-native-settlement-save-rejected");
        return false;
    }
    if(result==SettlementBuild::Unavailable){
        notice=L"Spore не подготовила данные поселения. Спуск остановлен.";
        trace("atlas-native-settlement-unavailable");
        return false;
    }
    if(!tribe){
        const auto former=record.GetCitizenSpeciesKey();
        if(former.instanceID && world.species.instanceID)
            for(auto* civ:record.mCivData)
                if(civ)for(auto& asset:civ->mModelKeys)
                    if(asset==former)asset=world.species;
    }
    trace(desired==TechLevel::Empire?"atlas-native-space-colony-created":tribe?"atlas-native-tribe-created":"atlas-native-city-created");
    return true;
}
bool focusRenderedPlant(const ResourceKey& key){
    if(!galaxy_wildlife_view::canFocus(key))return false;
    stopWildlife();
    stopPlanetOverview();
    stopSurfaceFlight();
    galaxy_surface::releaseCamera();
    return galaxy_wildlife_view::focusPlant(key);
}
void navigate(bool approach,bool toolsLanding){
    if(surfaceToolPending())return;
    const auto context=viewingColony?SpaceContext::Planet:Simulator::GetCurrentContext();
    if(!borrowedSurface && context==SpaceContext::Planet && !landingTarget && !viewingColony &&
       Simulator::GetActivePlanetRecord()){
        borrowedSurface=true;
        surfaceReadySince=GetTickCount64();
    }
    if(borrowedSurface){
        if(approach && context==SpaceContext::Planet && !liftDeadline){
            notice.clear();
            if(galaxy_wildlife_view::cameraActive()){
                galaxy_wildlife_view::releaseCamera();
            }else if(focusingCreature()){
                stopWildlife();
                trace("atlas-wildlife-overview");
            }else if(populationView && galaxy_surface::cameraActive()){
                galaxy_surface::releaseCamera();
                trace("atlas-population-overview");
            }else if(const auto* world=selectedWorld();world && world->lineage.fromCell &&
                     world->lineage.stage==evolution::Stage::Creature){
                const auto model=world->playerHerd?galaxy_surface::landModel(world->ecosystem.branches[*world->playerHerd]):creatureKey(world->species);
                if(model.instanceID && startWildlife(false,model)){
                    trace("atlas-lineage-herd-focused");
                }else if(populationView && galaxy_surface::shownStage()){
                    stopSurfaceFlight();
                    stopPlanetOverview();
                    if(galaxy_surface::focus())trace("atlas-population-camera-focused");
                    else notice=L"Камера существ пока недоступна.";
                }else if(populationUnavailable)notice=populationFailure(*populationUnavailable);
                else notice=L"Потомков выбранной линии пока не видно.";
            }else if(const auto* world=selectedWorld();world && world->wildlifeHabitat &&
                     (!populationView || !world->wildlifeHabitat->population.animals.empty())){
                if(focusManagedWildlife(*world))trace("atlas-individual-wildlife-focused");
                else notice=world->wildlifeHabitat->population.animals.empty()?
                    L"Животных нет. Открой «Терраформирование» → «Посох Жизни».":
                    L"Животных пока не видно в этой области.";
            }else if(const auto* world=selectedWorld();world && world->staffOfLife && startWildlife()){
                trace(focusKind==FocusKind::Citizen?"atlas-citizen-focused":"atlas-wildlife-focused");
            }else if(populationView){
                stopSurfaceFlight();
                stopPlanetOverview();
                if(!galaxy_surface::focus())notice=L"Камера существ пока недоступна.";
                else if(galaxy_surface::shownStage())trace("atlas-population-camera-focused");
            }else if(startWildlife())trace(focusKind==FocusKind::Citizen?"atlas-citizen-focused":"atlas-wildlife-focused");
            else{
                notice=populationUnavailable?populationFailure(*populationUnavailable):L"Поблизости пока нет существ, которых можно рассмотреть.";
                trace("atlas-wildlife-unavailable");
            }
            return;
        }
        if(!approach && context==SpaceContext::Planet && !liftDeadline){
            if(wildlifeDirty)save();
            galaxy_wildlife_view::clear();
            stopSurfaceFlight();
            stopPlanetOverview();
            stopWildlife();
            stopPopulationView();
            terraforming=false;
            const auto now=GetTickCount64();
            liftDeadline=now+surfaceLiftTimeoutMs;
            nextLift=resumedSurface?now:std::max(now,surfaceReadySince+surfaceSettleMs);
            orbitSince=0;
            trace("atlas-stock-surface-zoom-out");
        }
        return;
    }
    if(universeOpen){
        if(approach){
            if(nearbyStars.empty() && !collectStars()){
                notice=L"Список звёзд недоступен. Выберите галактику ещё раз.";
                return;
            }
            if(ensureStarView()){universeOpen=false;notice.clear();}
            return;
        }
        if(universeSelection<galaxies.size()){
            const auto root=galaxies[universeSelection].root;
            if(auto* star=starById(root)){
                const auto previousGalaxy=activeGalaxy;
                activeGalaxy=root;
                if(!ensureStarView()){activeGalaxy=previousGalaxy;return;}
                if(!collectStars(star)){
                    stopStarView();
                    activeGalaxy=previousGalaxy;
                    notice=L"Нет доступных звёзд. Выберите другую галактику.";
                    return;
                }
                regionalNotice.clear();
                queueRegionalSurvey();
                selected.reset();
                universeOpen=false;
                notice.clear();
                trace("atlas-galaxy-entered");
            }else notice=L"Не удалось открыть эту галактику.";
        }
        return;
    }
    if(context==SpaceContext::Galaxy && approach){
        universeOpen=true;
        universeSelection=0;
        for(size_t i=0;i<galaxies.size();++i)if(galaxies[i].root==activeGalaxy)universeSelection=i;
        notice.clear();
        trace("atlas-universe-open");
        return;
    }
    using galaxy_stage::View;
    using galaxy_stage::Destination;
    const auto from=context==SpaceContext::Planet?View::Surface:
        context==SpaceContext::Galaxy?View::Galaxy:View::System;
    const auto* world=selectedWorld();
    const auto destination=galaxy_stage::navigation(from,approach,selected.has_value(),true);
    notice.clear();
    if(destination==Destination::Surface){
        if(!toolsLanding && world && world->population.count && world->lineage.stage==evolution::Stage::Cell){
            openOcean(*world);
            return;
        }
        if(auto* record=selectedRecord();!record || !rocky(*record))return;
        auto* star=Simulator::GetActiveStar();
        if(star && star->mpSolarSystem){
            for(const auto& planet:star->mpSolarSystem->mPlanets){
                if(!planet || !planet->mpPlanetRecord || selected!=planet->mpPlanetRecord->mKey.internalValue)continue;
                if(toolsLanding || !world || world->lineage.stage!=evolution::Stage::Cell || !world->population.count){
                    using Simulator::TechLevel;
                    using galaxy_stage::CityLanding;
                    auto& record=*planet->mpPlanetRecord;
                    auto* system=Simulator::GetActiveStarRecord();
                    const auto entry=worldsByPlanetId.find(*selected);
                    auto* stored=entry!=worldsByPlanetId.end()?&entry->second:nullptr;
                    const auto desired=stored && !saveBlocked?settlementTarget(record,*stored):TechLevel::None;
                    const bool hasCity=!record.mCivData.empty();
                    if(stored && stored->builtUniverseTribe && record.mTechLevel<TechLevel::City &&
                       !record.mTribeData.empty() && !hasUsableTribe(record)){
                        notice=L"Данные племени неполные. Спуск остановлен.";
                        trace("atlas-tribe-data-unavailable");
                        return;
                    }
                    if(stored && stored->builtUniverseCity && hasCity && !hasUsableCity(record)){
                        notice=L"Данные города неполные. Спуск остановлен.";
                        trace("atlas-city-data-unavailable");
                        return;
                    }
                    const bool wantsCity=desired>=TechLevel::City;
                    const bool universeCity=wantsCity || (stored && stored->builtUniverseCity);
                    const bool profileReady=(hasCity || wantsCity) && system &&
                        prepareLandingSpecies(*system,stored,universeCity);
                    const auto landing=galaxy_stage::cityLanding(hasCity,wantsCity,profileReady);
                    if(landing==CityLanding::Unavailable){
                        notice=L"Spore не смогла загрузить профиль жителей этого города.";
                        trace("atlas-city-profile-unavailable");
                        return;
                    }
                    if(stored && !saveBlocked){
                        if(!prepareLandingHabitat(*stored,
                            [&]{return restoreStaffHabitat(record,*stored,&notice);},restoreLandingSpecies,
                            [&]{applyLivingFlora(record,*stored);},[&]{applyFaunaRoster(record,*stored);})){
                            trace("atlas-landing-staff-restore-failed");
                            return;
                        }
                        if(desired==TechLevel::Tribe || (wantsCity && landing==CityLanding::City)){
                            if(!realizeSettlement(record,*stored,desired)){
                                restoreLandingSpecies();
                                return;
                            }
                        }else if(wantsCity)trace("atlas-city-deferred-no-profile");
                        if(stored->builtUniverseCity && record.mTechLevel>=TechLevel::City && hasUsableCity(record))
                            prepareColonySites(record);
                    }
                    restoreOrbitCamera();
                    if(native_solar::universeLand(planet.get())){
                        takePresentation();
                        cancelPointer();
                        landingTarget=selected;
                        landingDeadline=GetTickCount64()+landingTimeoutMs;
                        trace("atlas-stock-landing-requested");
                    }else{
                        restoreLandingSpecies();
                        notice=L"Не удалось начать спуск на эту планету.";
                        trace("atlas-stock-landing-rejected");
                    }
                    return;
                }
                openOcean(*world);
                return;
            }
        }
    }else if(destination==Destination::Galaxy){
        if(!collectStars()){
            notice=L"Список звёзд недоступен. Попробуйте вернуться к звёздам ещё раз.";
            return;
        }
        queueRegionalSurvey();
        restoreOrbitCamera();
        if(native_solar::universeMap()){
            if(ensureStarView())trace("atlas-map-entered");
        }
        else notice=L"Не удалось открыть обзор звёзд.";
    }else if(destination==Destination::System && from==View::Surface){
        galaxy_surface::exit();
        viewingColony=false;
        trace("atlas-orbit-restored");
    }else if(destination==Destination::System && starIndex<nearbyStars.size() && starIndex<starChart.size()){
        if(!stopStarView()){
            if(ensureStarView())notice=L"Не удалось переключить камеру. Попробуйте открыть систему ещё раз.";
            return;
        }
        auto* target=starById(starChart[starIndex].id);
        if(target && target==nearbyStars[starIndex].get() && native_solar::universeSystem(target)){
            selected.reset();
            orbitYaw=.85f;
            orbitPitch=.39f;
            orbitZoom=1.f;
            if(!setOrbitCamera()){
                notice=L"Система открыта. Камера обзора недоступна, оставлена текущая камера.";
                trace("atlas-orbit-camera-unavailable");
            }
            trace("atlas-system-entered");
        }else{
            notice=target?L"Не удалось открыть систему. Выберите другую звезду.":
                L"Звезда недоступна. Выберите другую систему.";
            trace("atlas-system-rejected");
            ensureStarView();
        }
    }
}
bool focusSurfaceSpecies(const ResourceKey& key){
    const auto* world=selectedWorld();
    if(key.typeID!=TypeIDs::flr){
        if(world && world->wildlifeHabitat)return focusManagedWildlife(*world,key);
        return startWildlife(false,{key.instanceID,TypeIDs::crt,key.groupID});
    }
    return focusRenderedPlant(key);
}
bool observeWildlifeSpecies(const ResourceKey& key){
    const auto context=Simulator::GetCurrentContext();
    if(context==SpaceContext::Planet && borrowedSurface && !liftDeadline){
        if(focusSurfaceSpecies(key))return true;
        notice=L"Модель этого вида пока недоступна на поверхности.";
        return false;
    }
    if(context!=SpaceContext::SolarSystem || !selected || surfaceToolPending()){
        notice=L"Поиск вида доступен с орбиты или на поверхности.";
        return false;
    }
    const auto planet=*selected;
    requestedWildlife=key;
    navigate(true,true);
    if(landingTarget==planet)return true;
    requestedWildlife.reset();
    if(notice.empty())notice=L"Посадка для поиска вида недоступна.";
    return false;
}
bool refreshNativeSettlement(){
    if(saveBlocked || !borrowedSurface || viewingColony || landingTarget || liftDeadline || surfaceToolPending() ||
       staffAfterLanding || requestedWildlife || surfaceFlight || wildlifeSubject || galaxy_wildlife_view::cameraActive() ||
       galaxy_surface::cameraActive() || terraforming || openingUniverse || overlay!=season_view::UniverseOverlay::None ||
       GetTickCount64()-surfaceReadySince<surfaceSettleMs || Simulator::GetCurrentContext()!=SpaceContext::Planet)return false;
    auto* record=Simulator::GetActivePlanetRecord();
    const auto* world=selectedWorld();
    if(!record || !world || selected!=record->mKey.internalValue)return false;
    const auto desired=settlementTarget(*record,*world);
    if(desired==Simulator::TechLevel::None)return false;
    const galaxy_stage::SettlementRefresh request{*selected,
        desired==Simulator::TechLevel::Empire?evolution::Stage::Space:
        desired==Simulator::TechLevel::Tribe?evolution::Stage::Tribe:evolution::Stage::Civilization};
    if(!galaxy_stage::needsSettlementRefresh(request,record->mKey.internalValue,attemptedSettlementRefresh))return false;
    if(desired>=Simulator::TechLevel::City){
        const auto now=GetTickCount64();
        const bool alreadyReported=cityProfileRetry &&
            !galaxy_stage::needsSettlementRefresh(request,record->mKey.internalValue,cityProfileRetry->target);
        if(alreadyReported && now<cityProfileRetry->nextCheck)return false;
        auto* manager=Editors::cSpeciesManager::Get();
        const auto* profile=manager && world->species.instanceID?manager->GetSpeciesProfile(world->species):nullptr;
        if(!profile || !profile->mCreatureKey.instanceID){
            constexpr ULONGLONG cityProfileRetryMs=2000;
            cityProfileRetry=CityProfileRetry{request,now+cityProfileRetryMs};
            if(alreadyReported)return false;
            notice=L"Город появится, когда Spore сможет загрузить профиль жителей.";
            trace("atlas-settlement-refresh-no-profile");
            return true;
        }
    }
    cityProfileRetry.reset();
    navigate(false);
    if(!liftDeadline)return false;
    attemptedSettlementRefresh=request;
    settlementAfterLift=request;
    trace("atlas-settlement-refresh-requested");
    return true;
}
void updateSurfaceTools(SpaceContext context){
    if(!staffPlanet)return;
    using galaxy_stage::StaffPhase;
    auto* record=context==SpaceContext::Planet?Simulator::GetActivePlanetRecord():nullptr;
    const auto planet=*staffPlanet;
    const auto phase=galaxy_stage::staffPhase(planet,record?record->mKey.internalValue:0,
        GetTickCount64(),staffStarted+staffPresentationMs);
    if(phase==StaffPhase::Preparing)return;
    staffPlanet.reset();
    if(phase==StaffPhase::Interrupted){
        notice=L"Посох Жизни прерван: поверхность выбранной планеты закрылась.";
        trace("atlas-staff-interrupted");
        return;
    }
    const auto entry=worldsByPlanetId.find(planet);
    auto world=entry==worldsByPlanetId.end()?snapshot(*record):entry->second;
    auto previousRecord=captureStaffRecord(*record);
    world.staffOfLife=false;
    std::wstring failure;
    if(!restoreStaffHabitat(*record,world,&failure)){
        notice=failure.empty()?L"Посох Жизни не применён: не удалось подготовить климат и полный набор видов T3.":std::move(failure);
        trace("atlas-staff-preparation-failed");
        return;
    }
    registerStaffHabitat(*record,world);
    auto* terra=Simulator::cTerraformingManager::Get();
    if(!terra || !staffHabitatReady(*record,*terra)){
        applyStaffRecord(*record,std::move(previousRecord));
        notice=L"Посох Жизни не применён: итоговая экосистема не подтвердила T3.";
        trace("atlas-staff-final-check-failed");
        return;
    }
    if(entry==worldsByPlanetId.end())worldsByPlanetId.emplace(planet,std::move(world));
    else std::swap(entry->second,world);
    if(!save()){
        if(entry==worldsByPlanetId.end())worldsByPlanetId.erase(planet);
        else std::swap(entry->second,world);
        applyStaffRecord(*record,std::move(previousRecord));
        notice=L"Посох Жизни отменён. Не удалось сохранить Вселенную.";
        trace("atlas-staff-save-rolled-back");
        return;
    }
    updateStaffSurfaceMaterial(*record,previousRecord.water);
    populationUnavailable.reset();
    notice=L"Посох Жизни применён · T3. Пищевая сеть восстановлена.";
    trace("atlas-staff-of-life-t3");
}

void updateLanding(SpaceContext context){
    if(!landingTarget)return;
    const auto* arrived=context==SpaceContext::Planet?Simulator::GetActivePlanetRecord():nullptr;
    const auto surface=arrived?arrived->mKey.internalValue:0;
    using galaxy_stage::LandingOverview;
    using galaxy_stage::LandingResult;
    const auto now=GetTickCount64();
    auto overview=LandingOverview::Pending;
    if(surface==*landingTarget && arrived){
        if(!landingSurfaceSince){
            landingSurfaceSince=now;
            landingDeadline=now+surfaceSettleMs+landingOverviewRetryMs;
            trace("atlas-stock-landing-arrived");
        }
        if(!saveBlocked && now-landingSurfaceSince>=1200){
            const auto stored=worldsByPlanetId.find(surface);
            const auto* world=stored==worldsByPlanetId.end()?nullptr:&stored->second;
            auto* terrain=activeTerrain();
            const auto* map=terrain?terrain->GetTerrainMapSet():nullptr;
            if((!world || !world->foodWeb) && map && map->mMaps[size_t(Terrain::TerrainMapIndex::HeightMap)])
                prepareNativeHerds(*arrived,world,*map);
        }
        if(now-landingSurfaceSince>=surfaceSettleMs && updatePlanetOverview({},true))
            overview=LandingOverview::Ready;
    }
    const auto state=galaxy_stage::landingResult(*landingTarget,surface,now>=landingDeadline,overview);
    if(state!=LandingResult::Waiting && state!=LandingResult::Preparing){
        const auto requested=*landingTarget;
        const auto surfaceSince=landingSurfaceSince?landingSurfaceSince:now;
        landingTarget.reset();
        landingDeadline=landingSurfaceSince=0;
        const bool reachedTarget=state==LandingResult::Arrived || state==LandingResult::OverviewUnavailable;
        if(!reachedTarget){
            requestedWildlife.reset();
            staffAfterLanding.reset();
        }
        if(reachedTarget || state==LandingResult::WrongWorld){
            borrowedSurface=true;
            surfaceReadySince=state==LandingResult::WrongWorld?now:surfaceSince;
            if(reachedTarget){
                selected=requested;
                if(staffAfterLanding!=requested)notice.clear();
                if(state==LandingResult::OverviewUnavailable){
                    notice=L"Планета открыта. Камера общего обзора ещё недоступна.";
                    trace("atlas-planet-overview-timeout");
                }
            }else{
                liftDeadline=GetTickCount64()+surfaceLiftTimeoutMs;
                nextLift=surfaceReadySince+surfaceSettleMs;
                orbitSince=0;
                notice=L"Spore открыла другую планету. Возвращаемся на орбиту.";
                trace("atlas-stock-landing-wrong-world");
            }
        }else{
            restoreLandingSpecies();
            notice=L"Спуск не завершился. Можно выбрать другую планету.";
            trace("atlas-stock-landing-timeout");
        }
    }
}

bool updateLift(SpaceContext context){
    if(!borrowedSurface)return false;
    const auto now=GetTickCount64();
    if(context==SpaceContext::SolarSystem){
        stopSurfaceFlight();
        stopPlanetOverview();
        if(liftDeadline && now<liftDeadline){
            if(!orbitSince)orbitSince=now;
            if(now-orbitSince<orbitSettleMs)return true;
        }
        stopWildlife();
        stopPopulationView();
        borrowedSurface=resumedSurface=false;
        galaxy_wildlife_view::clear();
        requestedWildlife.reset();
        staffAfterLanding.reset();
        nextWildlifeSetup=0;
        galaxy_native_herds::reset();
        pendingNativeAppearance.reset();
        restoreLandingSpecies();
        liftDeadline=nextLift=orbitSince=0;
        orbitZoom=1.f;
        surveyedSystems.clear();
        trace("atlas-stock-surface-orbit-restored");
        const auto target=busterAfterLift;
        busterAfterLift.reset();
        const auto settlement=std::exchange(settlementAfterLift,std::nullopt);
        if(leaveAfterLift){startStageExit();return true;}
        if(target)destroyOrbitalPlanet(*target);
        else if(settlement){
            findWorlds(context);
            const auto choice=std::find_if(worlds.begin(),worlds.end(),
                [&](const auto& world){return world.id==settlement->planet;});
            const auto entry=worldsByPlanetId.find(settlement->planet);
            const auto desired=choice!=worlds.end() && choice->record && entry!=worldsByPlanetId.end() && !saveBlocked?
                settlementTarget(*choice->record,entry->second):Simulator::TechLevel::None;
            const auto stage=desired==Simulator::TechLevel::Empire?evolution::Stage::Space:
                desired==Simulator::TechLevel::Civilization?evolution::Stage::Civilization:
                desired==Simulator::TechLevel::Tribe?evolution::Stage::Tribe:evolution::Stage::Creature;
            if(galaxy_stage::canResumeSettlementRefresh(*settlement,{settlement->planet,stage})){
                selected=settlement->planet;
                navigate(true);
                if(landingTarget)return true;
            }else{
                notice=L"Повторный спуск отменён: мир больше не готов к этому переходу.";
                trace("atlas-settlement-refresh-stale");
            }
        }
    }else if(liftDeadline){
        orbitSince=0;
        if(now>=liftDeadline){
            liftDeadline=nextLift=0;
            notice=busterAfterLift?L"Уничтожение отменено. Выход на орбиту не завершился.":
                L"Выход на орбиту не завершился.";
            busterAfterLift.reset();
            settlementAfterLift.reset();
            trace("atlas-stock-surface-zoom-timeout");
            if(leaveAfterLift){startStageExit();return true;}
        }else if(context==SpaceContext::Planet && now>=nextLift){
            nextLift=now+native_solar::surfaceZoomIntervalMs;
            if(native_solar::universeLift(openingUniverse || resumedSurface)){
                nextLift=now+nativeLiftRetryMs;
                trace("atlas-native-lift-dispatched");
                return true;
            }
        }
    }
    return false;
}
}
