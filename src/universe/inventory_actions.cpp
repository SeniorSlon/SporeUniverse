#include "inventory.h"

namespace native_galaxy::detail {
std::optional<HerdTransfer> planHerdTransfer(const World& origin,const World& destination,unsigned count){
    if(!origin.wildlifeHabitat || !destination.wildlifeHabitat ||
       origin.faunaRoster.size()>nativeSpeciesCapacity || destination.faunaRoster.size()>nativeSpeciesCapacity)return {};
    HerdTransfer move{origin.wildlifeHabitat->population,destination.wildlifeHabitat->population,
        destination.faunaRoster,destination.faunaProfiles};
    const auto speciesAtDestination=[&](unsigned index)->std::optional<unsigned>{
        if(index>=origin.faunaRoster.size() || !origin.faunaRoster[index].instanceID)return {};
        const auto& key=origin.faunaRoster[index];
        const auto profile=origin.faunaProfiles[index];
        unsigned vacant=unsigned(move.fauna.size());
        for(unsigned slot=0;slot<move.fauna.size();++slot){
            if(move.fauna[slot]==key && move.profiles[slot]==profile)return slot;
            if(vacant==move.fauna.size() && !move.fauna[slot].instanceID &&
               std::none_of(move.destination.animals.begin(),move.destination.animals.end(),
                   [slot](const auto& animal){return animal.species==slot;}))vacant=slot;
        }
        if(vacant>=nativeSpeciesCapacity)return {};
        if(vacant==move.fauna.size())move.fauna.push_back(key);
        else move.fauna[vacant]=key;
        move.profiles[vacant]=profile;
        return vacant;
    };
    if(!wildlife::transplantHerbivores(move.origin,move.destination,count,speciesAtDestination))return {};
    return move;
}

InventoryActions inventoryActions(const InventoryEntry& entry,InventoryTab tab,
                                  std::optional<InventoryTask> preview,bool blocked){
    InventoryActions actions;
    if(blocked)return actions;
    if(tab==InventoryTab::Library && entry.seedChoice.instanceID){
        actions.primary={RowCommand::ChooseSpecies,L"Выбрать"};
        actions.secondary={RowCommand::EditSeed,L"Изменить"};
        return actions;
    }
    if(entry.task){
        const bool confirming=preview==entry.task;
        actions.primary={RowCommand::ApplyTask,confirming?L"Применить":*entry.task==InventoryTask::RestorePlants?
            L"Пополнить":*entry.task==InventoryTask::Adapt?L"Адаптировать":L"Переселить"};
    }else if(entry.composition)actions.primary={RowCommand::EditEntry,entry.composition->replace?L"Изменить":L"Добавить"};
    else if(entry.floraSlot)actions.primary={RowCommand::EditEntry,L"Редактировать"};
    else if(entry.branch)actions.primary={RowCommand::EditEntry,L"Изменить"};
    else if(entry.copySource.instanceID)actions.primary={RowCommand::EditEntry,L"Создать копию"};
    if(entry.wildlife.instanceID)actions.secondary={RowCommand::Observe,
        entry.wildlife.typeID==TypeIDs::flr?L"Найти растение":L"Найти стадо"};
    return actions;
}

}
