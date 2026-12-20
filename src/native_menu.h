#pragma once
#include <cstdint>
#include <iosfwd>

namespace native_menu {
enum class Entry {None, SolarStage};
void update(bool show);
void remove();
bool available();
bool ready();
Entry takeEntry();
bool takeStart();
#ifdef SPORE_CORE_PLAYTEST
void writeWheelState(std::ostream& out);
#endif
bool stageWheelOpen();
enum class SetupAction { None, Defaults, Name, Next };
bool solarSetupVisible();
void writeSolarSetup(std::ostream& out);
SetupAction advanceSolarSetup(uint32_t& randomizedPage);
bool closeSolarSetup();
bool solarLoadingTitleVisible();
bool brandSolarLoadingTitle();
void updateSavedLoadingTitle(bool inGallery,bool openingUniverse);
bool solarOpeningCinematic();
bool finishSolarOpeningCinematic();
bool openHistory();
bool decorateHistory();
void closeHistory();
bool historyCloseHit(float x,float y);
bool stockDialogOpen();
bool acknowledgeStockSave();
enum class SolarReturnStep { None, OpeningMenu, Menu, SavePrompt, DiscardPrompt, SavedCampaign, SaveAcknowledged };
SolarReturnStep advanceSolarReturn(SolarReturnStep previous,bool saveCampaign);
bool dismissSolarTutorial(bool offeredOptOut);
enum class WheelStatus { Ready, Starting, Locked, Unavailable };
constexpr WheelStatus launchStatus(bool available,bool enabled){
    return !available?WheelStatus::Unavailable:enabled?WheelStatus::Starting:WheelStatus::Locked;
}
WheelStatus launchSpaceOnSelectedStar();
void setWheelStatus(WheelStatus);
bool pointerDown(float x,float y,int clientWidth,int clientHeight);
bool pointerUp(float x,float y,int clientWidth,int clientHeight);
void cancelPointer();
}
