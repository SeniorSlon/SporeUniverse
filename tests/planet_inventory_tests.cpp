#include "../src/universe/inventory.h"
#include <iostream>

using namespace native_galaxy::detail;

int main(){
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
