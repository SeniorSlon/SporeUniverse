#pragma once
#include <cstdint>
#include <iosfwd>

namespace native_menu {
enum class Entry {None, NewGame, Continue, Legacy, SolarStage};
void update(bool show, bool hasSave, bool hasLegacy=false);
void remove();
bool available();
bool ready();
bool selectorOpen();
bool shortcut(Entry);
Entry takeEntry();
bool takeStart();
bool stageWheelOpen();
bool launchSpaceOnSelectedStar();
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
void setWheelStatus(WheelStatus);
bool bounds(float& x, float& y, float& width, float& height);
bool bounds(Entry, float& x, float& y, float& width, float& height);
bool pointerDown(float x,float y,int clientWidth,int clientHeight);
bool pointerUp(float x,float y,int clientWidth,int clientHeight);
void cancelPointer();
}
