#include "../src/universe/inventory.h"
#include "../src/universe/world.h"
#include <iostream>

using namespace native_galaxy::detail;

static bool herdTransferUsesUnoccupiedRosterSlot(){
    World origin,destination;
    origin.wildlifeHabitat.emplace();
    destination.wildlifeHabitat.emplace();
    auto& departing=origin.wildlifeHabitat->population;
    auto& resident=destination.wildlifeHabitat->population;
    const ResourceKey key{77,TypeIDs::crt,9};
    origin.faunaRoster={key,{88,TypeIDs::crt,9}};
    origin.faunaProfiles[0]=species_habitat::Profile::Synthetic;
    departing.animals={{1,food::Animal::Herbivore,1},{2,food::Animal::Herbivore,0}};
    departing.nextId=3;
    destination.faunaRoster.assign(nativeSpeciesCapacity,ResourceKey{100,TypeIDs::crt,9});
    destination.faunaRoster[0]=key; // The model already exists under another profile.
    const unsigned openSlot=8;
    destination.faunaRoster[openSlot]={};
    resident.animals={{1,food::Animal::Herbivore,0}};
    resident.nextId=2;

    const auto moved=planHerdTransfer(origin,destination,1);
    if(!moved || moved->fauna.size()!=nativeSpeciesCapacity || moved->fauna[openSlot]!=key ||
       moved->profiles[openSlot]!=origin.faunaProfiles[0] ||
       moved->profiles[0]!=species_habitat::Profile::Standard || moved->destination.animals.size()!=2 ||
       moved->destination.animals.back().species!=openSlot || moved->origin.animals.size()!=1 ||
       moved->origin.animals.front().species!=1)return false;

    if(planHerdTransfer(origin,destination,2) || departing.animals.size()!=2 ||
       resident.animals.size()!=1 || destination.faunaRoster[openSlot].instanceID)return false;
    destination.faunaRoster[openSlot]={100,TypeIDs::crt,9};
    if(planHerdTransfer(origin,destination,1))return false;
    destination.faunaRoster[openSlot]={};
    resident.animals.front().species=openSlot;
    if(planHerdTransfer(origin,destination,1))return false;
    resident.animals.front().species=0;
    destination.faunaRoster[openSlot]=key;
    destination.faunaProfiles[openSlot]=species_habitat::Profile::Synthetic;
    const auto existing=planHerdTransfer(origin,destination,1);
    return existing && existing->destination.animals.back().species==openSlot;
}

static bool observationUsesExactLivingGroup(){
    World world;
    world.wildlifeHabitat.emplace();
    const ResourceKey key{42,TypeIDs::crt,9};
    world.faunaRoster={key,key};
    world.faunaProfiles[1]=species_habitat::Profile::Synthetic;
    auto& actors=world.wildlifeHabitat->population.animals;
    actors={{1,food::Animal::Herbivore,0},{2,food::Animal::Herbivore,0},
            {3,food::Animal::Herbivore,0},{4,food::Animal::Herbivore,1}};
    const WildlifeGroup standard{0,species_habitat::Profile::Standard};
    const WildlifeGroup mineral{1,species_habitat::Profile::Synthetic};
    if(livingWildlifeCount(world,0)!=3 || livingWildlifeCount(world,1)!=1 ||
       !livingWildlifeGroup(world,key,standard) || !livingWildlifeGroup(world,key,mineral))return false;
    world.faunaProfiles[1]=species_habitat::Profile::Standard;
    if(livingWildlifeGroup(world,key,mineral))return false;
    world.faunaProfiles[1]=species_habitat::Profile::Synthetic;
    world.faunaRoster[1]={43,TypeIDs::crt,9};
    if(livingWildlifeGroup(world,key,mineral))return false;
    world.faunaRoster[1]=key;
    actors.pop_back();
    if(livingWildlifeCount(world,0)!=3 || livingWildlifeCount(world,1)!=0 ||
       !livingWildlifeGroup(world,key,standard) || livingWildlifeGroup(world,key,mineral))return false;
    world.wildlifeHabitat.reset();
    return !livingWildlifeGroup(world,key,standard);
}

int main(){
    if(!herdTransferUsesUnoccupiedRosterSlot()){
        std::cerr<<"Herd transfer must preserve profiles and reuse an unoccupied slot atomically\n";
        return 1;
    }
    if(!observationUsesExactLivingGroup()){
        std::cerr<<"Wildlife census and targets must use the exact living group\n";
        return 1;
    }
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
