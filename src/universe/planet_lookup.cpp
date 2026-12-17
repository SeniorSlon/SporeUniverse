#include "camera.h"
#include "navigation.h"
#include "persistence.h"
#include "planet_lookup.h"
#include "planet_search.h"
#include "world.h"

namespace native_galaxy::detail {
namespace {
using season_view::UniverseOverlay;
using season_view::planetLookupPageSize;

struct ListedPlanet {
    uint32_t id,galaxy;
    std::wstring name,foldedName,system;
};
struct PlanetTravel {
    uint32_t id,galaxy;
    cStarRecordPtr star;
    ULONGLONG deadline,nextAttempt=0;
    bool mapPrepared=false;
};
struct PlanetLookup {
    std::vector<ListedPlanet> planets;
    std::vector<size_t> matches;
    std::wstring query,feedback;
    size_t page=0;
    bool bookmarks=false,queryChanged=false;
    std::optional<PlanetTravel> traveling;
};
PlanetLookup lookup;

bool canPinSelected(SpaceContext context){
    if(saveBlocked || context!=SpaceContext::SolarSystem || !selectedRecord())return false;
    const auto* world=selectedWorld();
    return world?!world->destroyed:planetDirectory.gasGiants.count(*selected)!=0;
}

void filterPlanets(){
    const auto start=lookup.query.find_first_not_of(L' ');
    const auto end=lookup.query.find_last_not_of(L' ');
    const auto query=start==std::wstring::npos?L"":foldPlanetName(lookup.query.substr(start,end-start+1));
    lookup.matches.clear();
    for(size_t i=0;i<lookup.planets.size();++i){
        const auto& planet=lookup.planets[i];
        const bool match=lookup.bookmarks?planetDirectory.bookmarks.count(planet.id)!=0:
            !query.empty() && planet.foldedName.find(query)!=std::wstring::npos;
        if(match)lookup.matches.push_back(i);
    }
    if(lookup.matches.empty())lookup.page=0;
    else lookup.page=std::min(lookup.page,(lookup.matches.size()-1)/planetLookupPageSize);
}

const ListedPlanet* rowPlanet(size_t row){
    const auto index=lookup.page*planetLookupPageSize+row;
    return index<lookup.matches.size()?&lookup.planets[lookup.matches[index]]:nullptr;
}

void toggleBookmark(uint32_t id){
    auto previous=planetDirectory.bookmarks.extract(id);
    if(previous.empty())planetDirectory.bookmarks.insert(id);
    if(!save()){
        if(previous.empty())planetDirectory.bookmarks.erase(id);
        else planetDirectory.bookmarks.insert(std::move(previous));
        lookup.feedback=L"Не удалось сохранить изменения. Попробуйте ещё раз.";
        return;
    }
    lookup.feedback=previous.empty()?L"Планета закреплена.":L"Отметка снята.";
    filterPlanets();
}

bool reconcileArrival(SpaceContext context,cStarRecord* current,const PlanetTravel& target){
    if(context!=SpaceContext::SolarSystem || !current ||
       current->mKey.internalValue!=target.star->mKey.internalValue)return false;
    if(target.mapPrepared)terraforming=false;
    if(universeOpen || activeGalaxy!=target.galaxy){
        universeOpen=false;
        activeGalaxy=target.galaxy;
        regionalNotice.clear();
        collectStars(current);
        queueRegionalSurvey();
    }
    return true;
}

void requestPlanet(const ListedPlanet& planet){
    auto* star=starById(expedition::systemID(planet.id));
    if(!star){
        lookup.feedback=L"Система недоступна. Попробуйте открыть её с карты звёзд.";
        return;
    }
    lookup.feedback.clear();
    constexpr ULONGLONG travelTimeout=8000;
    lookup.traveling=PlanetTravel{planet.id,planet.galaxy,cStarRecordPtr(star),GetTickCount64()+travelTimeout};
}
}

void resetPlanetLookup(){lookup={};}

void openPlanetLookup(){
    resetPlanetLookup();
    std::map<uint32_t,std::wstring> systems;
    const auto append=[&](uint32_t id,uint32_t galaxy,const std::wstring& name){
        systems.try_emplace(expedition::systemID(id));
        lookup.planets.push_back({id,galaxy,name,foldPlanetName(name),{}});
    };
    for(const auto& [id,world]:worldsByPlanetId)
        if(!world.destroyed)append(id,world.galaxy,world.name);
    for(const auto& [id,planet]:planetDirectory.gasGiants)
        append(id,planet.galaxy,planet.name);

    if(auto* manager=Simulator::cStarManager::Get();manager && !systems.empty()){
        for(const auto& sector:manager->mStarRecordGrid){
            for(const auto& star:sector){
                if(!star)continue;
                const auto system=systems.find(star->mKey.internalValue);
                if(system!=systems.end())system->second=wide(star->mName);
            }
        }
    }
    for(auto& planet:lookup.planets){
        const auto system=expedition::systemID(planet.id);
        const auto& name=systems.at(system);
        planet.system=name.empty()?L"Система "+std::to_wstring(system):name;
    }
    std::sort(lookup.planets.begin(),lookup.planets.end(),[](const auto& a,const auto& b){
        return std::tie(a.foldedName,a.system,a.id)<std::tie(b.foldedName,b.system,b.id);
    });
    overlay=UniverseOverlay::PlanetLookup;
}

void typePlanetLookup(wchar_t character){
    if(lookup.bookmarks || lookup.traveling)return;
    if(character==L'\b'){
        if(lookup.query.empty())return;
        lookup.query.pop_back();
    }else if(character>=L' ' && character!=127 && (character<0xd800 || character>0xdfff) && lookup.query.size()<36){
        lookup.query.push_back(character);
    }else return;
    lookup.queryChanged=true;
}

void handlePlanetLookupAction(UniverseAction action){
    if(action==UniverseAction::Toggle){
        // The native scene may have changed since the last lookup update.
        if(lookup.traveling)reconcileArrival(Simulator::GetCurrentContext(),Simulator::GetActiveStarRecord(),*lookup.traveling);
        overlay=UniverseOverlay::None;
        resetPlanetLookup();
        return;
    }
    if(lookup.queryChanged || lookup.traveling || !view.enabled[size_t(action)])return;
    if(action==UniverseAction::PlanetLookupSearch || action==UniverseAction::PlanetLookupBookmarks){
        lookup.bookmarks=action==UniverseAction::PlanetLookupBookmarks;
        lookup.page=0;
        lookup.feedback.clear();
        filterPlanets();
    }else if(action==UniverseAction::Previous || action==UniverseAction::Next){
        if(action==UniverseAction::Previous)--lookup.page;
        else ++lookup.page;
    }else if(action==UniverseAction::PlanetLookupPin && canPinSelected(Simulator::GetCurrentContext())){
        toggleBookmark(*selected);
    }else if(action>=UniverseAction::PlanetLookupOpenFirst && action<=UniverseAction::PlanetLookupOpenLast){
        if(const auto* planet=rowPlanet(size_t(action)-size_t(UniverseAction::PlanetLookupOpenFirst)))requestPlanet(*planet);
    }else if(action>=UniverseAction::PlanetLookupUnpinFirst && action<=UniverseAction::PlanetLookupUnpinLast){
        const auto* planet=rowPlanet(size_t(action)-size_t(UniverseAction::PlanetLookupUnpinFirst));
        if(!saveBlocked && planet && planetDirectory.bookmarks.count(planet->id))toggleBookmark(planet->id);
    }
}

void updatePlanetLookup(SpaceContext context){
    if(lookup.queryChanged){
        // Discard clicks on the old rows before publishing the new search results.
        pointerHeld=pointerAction=UniverseAction::None;
        lookup.queryChanged=false;
        lookup.page=0;
        lookup.feedback.clear();
        filterPlanets();
    }
    if(!lookup.traveling)return;
    auto& target=*lookup.traveling;
    const auto now=GetTickCount64();
    auto* current=Simulator::GetActiveStarRecord();
    const bool reachedSystem=reconcileArrival(context,current,target);
    if(reachedSystem && std::any_of(worlds.begin(),worlds.end(),[&](const auto& choice){return choice.id==target.id;})){
        selected=target.id;
        terraforming=false;
        orbitYaw=.85f;
        orbitPitch=.39f;
        orbitZoom=1.f;
        setOrbitCamera();
        overlay=UniverseOverlay::None;
        notice.clear();
        resetPlanetLookup();
        trace("atlas-found-planet-opened");
        return;
    }
    if(now>=target.deadline){
        lookup.traveling.reset();
        lookup.feedback=reachedSystem?L"Планета недоступна в этой системе. Проверьте её орбиты.":
            L"Не удалось открыть систему. Попробуйте открыть её с карты звёзд.";
        return;
    }
    if(now<target.nextAttempt)return;
    target.nextAttempt=now+350;
    if(context==SpaceContext::Galaxy)native_solar::universeSystem(target.star.get());
    else if(context==SpaceContext::SolarSystem && current && current->mKey.internalValue!=target.star->mKey.internalValue){
        if(!target.mapPrepared){
            collectStars(current);
            queueRegionalSurvey();
            restoreOrbitCamera();
            target.mapPrepared=true;
        }
        native_solar::universeMap();
    }
}

void showPlanetLookup(SpaceContext context){
    view.enabled.fill(false);
    const auto allow=[](UniverseAction action,bool allowed){view.enabled[size_t(action)]=allowed;};
    allow(UniverseAction::Toggle,true);
    view.planetLookupTravel=lookup.traveling.has_value();
    view.planetLookupBookmarks=lookup.bookmarks;
    view.planetQuery=lookup.query;
    if(lookup.traveling){
        view.planetLookupStatus=L"Открываем систему…";
        return;
    }
    allow(UniverseAction::PlanetLookupSearch,true);
    allow(UniverseAction::PlanetLookupBookmarks,true);
    const bool canPin=canPinSelected(context);
    allow(UniverseAction::PlanetLookupPin,canPin);
    if(canPin)view.planetLookupTarget=selectedWorld()?selectedWorld()->name:worldName(*selectedRecord());
    view.selectedPlanetBookmarked=selected && planetDirectory.bookmarks.count(*selected);
    if(!lookup.feedback.empty())view.planetLookupStatus=lookup.feedback;
    else if(lookup.matches.empty())view.planetLookupStatus=lookup.bookmarks?L"Закреплённых планет нет.":
        lookup.query.find_first_not_of(L' ')==std::wstring::npos?L"Введите часть названия.":L"Планеты не найдены.";
    const auto pageCount=(lookup.matches.size()+planetLookupPageSize-1)/planetLookupPageSize;
    if(pageCount>1)view.planetLookupPage=std::to_wstring(lookup.page+1)+L" / "+std::to_wstring(pageCount);
    allow(UniverseAction::Previous,lookup.page>0);
    allow(UniverseAction::Next,lookup.page+1<pageCount);
    for(size_t i=0;i<planetLookupPageSize;++i){
        const auto* planet=rowPlanet(i);
        if(!planet)break;
        const bool bookmarked=planetDirectory.bookmarks.count(planet->id)!=0;
        view.planetLookupRows[i]={planet->name,planet->system,bookmarked};
        allow(UniverseAction(size_t(UniverseAction::PlanetLookupOpenFirst)+i),true);
        allow(UniverseAction(size_t(UniverseAction::PlanetLookupUnpinFirst)+i),lookup.bookmarks && bookmarked && !saveBlocked);
    }
}
}
