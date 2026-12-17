#pragma once
#include "state.h"

namespace native_galaxy::detail {
enum class RowCommand { None, ChooseSpecies, EditSeed, Observe, ApplyTask, EditEntry };
struct RowAction {
    RowCommand command=RowCommand::None;
    const wchar_t* label=nullptr;
};
struct InventoryActions { RowAction primary,secondary; };
std::optional<HerdTransfer> planHerdTransfer(const World& origin,const World& destination,unsigned count);
InventoryActions inventoryActions(const InventoryEntry& entry,InventoryTab tab,
                                  std::optional<InventoryTask> preview,bool blocked);
InventoryActions currentInventoryActions(const InventoryEntry& entry);
void handleInventoryAction(UniverseAction action);
void fillPlanetInventory(cPlanetRecord& record);
void openPlanetInventory(cPlanetRecord& record);
void closePlanetInventory();
void restoreInventory(const InventoryReturn& state,const std::wstring& feedback);
void applyInventoryTask(cPlanetRecord& record,InventoryTask task);
}
