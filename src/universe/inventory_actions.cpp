#include "inventory.h"

namespace native_galaxy::detail {
const wchar_t* emptyPlantHint(SpaceContext context,bool blocked,bool rockyPlanet){
    if(blocked)return L"Запись отключена. Проверь сохранение.";
    if(!rockyPlanet)return L"Выбери каменистую планету.";
    if(context==SpaceContext::Planet)return L"Поднимись на орбиту. «Добавить» → «Добавить растение».";
    if(context==SpaceContext::SolarSystem)return L"«Добавить» → «Добавить растение».";
    return L"Открой состав планеты на орбите.";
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
