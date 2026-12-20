#include "../src/universe/inventory.h"
#include <iostream>

using namespace native_galaxy::detail;

int main(){
    using A=season_view::UniverseAction;
    using Query=season_view::PointerQuery;
    season_view::UniverseView hud{};
    hud.enabled[size_t(A::Observe)]=true;
    hud.enabled[size_t(A::SowCell)]=true;
    if(hud.shows(A::Observe) || !hud.shows(A::SowCell) || hud.shows(A::NewGalaxy)){
        std::cerr<<"Empty navigation or a galaxy control occupied a planet socket\n";
        return 1;
    }
    hud.universe=true;
    if(hud.shows(A::SowCell) || !hud.shows(A::NewGalaxy) ||
       hud.resolve(A::NewGalaxy,Query::Hover)!=A::NewGalaxy ||
       hud.resolve(A::NewGalaxy,Query::Activate)!=A::Panel){
        std::cerr<<"A disabled galaxy control lost its hint or accepted a click\n";
        return 1;
    }
    hud.enabled[size_t(A::NewGalaxy)]=true;
    if(hud.resolve(A::NewGalaxy,Query::Activate)!=A::NewGalaxy)return 1;
    hud={};
    hud.microscope=true;
    hud.enabled[size_t(A::Observe)]=true;
    if(hud.shows(A::EditObserved) || !hud.shows(A::SaveCampaign) || !hud.shows(A::Observe))return 1;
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
