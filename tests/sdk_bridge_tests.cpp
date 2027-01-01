#include "../src/sdk/camera.h"
#include "../src/sdk/citizens.h"
#include "../src/sdk/star_grid.h"
#include <cassert>
#include <memory>
#include <set>
#include "../src/sdk/plants.h"
#include <vector>

namespace {
struct CameraManager {
    uint32_t active=0;
    unsigned changes=0;
    bool accepted=true;
    bool switched=true;
    uint32_t GetActiveCameraID() const{return active;}
    bool SetActiveCameraByID(uint32_t id){
        ++changes;
        if(accepted && switched)active=id;
        return accepted;
    }
};

struct Observer {};
struct LateManager : CameraManager {
    unsigned registrations=0;
    std::unique_ptr<Observer> registered;
    Observer* GetCamera(uint32_t) const{return registered.get();}
    void PutCamera(uint32_t,Observer* value,const char16_t*){
        ++registrations;
        registered.reset(value);
    }
    bool SetActiveCameraByID(uint32_t id){
        return registered && CameraManager::SetActiveCameraByID(id);
    }
};

enum class Tech { Creature, Tribe, City };
struct SpeciesKey { unsigned instanceID; };
struct Profile {};
struct Star {
    SpeciesKey mCitizenSpeciesKey;
    Tech mTechLevel;
    Profile* mpSpeciesProfile;
};
struct SpeciesManager {
    Profile* result=nullptr;
    unsigned lookups=0;
    Profile* GetSpeciesProfile(SpeciesKey key){
        assert(key.instanceID==42);
        ++lookups;
        return result;
    }
};

void testCitizenProfiles(){
    Profile original,native;
    Star star{{0},Tech::Creature,&original};
    SpeciesManager manager;
    unsigned attempts=0;
    const auto prepare=[&](bool available){
        return spore_sdk::prepareNativeCitizens(star,manager,Tech::Tribe,[&](Star& target){
            ++attempts;
            if(available)target.mpSpeciesProfile=&native;
            return available;
        });
    };
    assert(!prepare(true));
    assert(!manager.lookups && !attempts && star.mpSpeciesProfile==&original);
    star.mTechLevel=Tech::Tribe;
    assert(!prepare(false));
    assert(!manager.lookups && attempts==1 && star.mpSpeciesProfile==&original);
    star.mCitizenSpeciesKey={42};
    star.mTechLevel=Tech::City;
    assert(prepare(true));
    assert(manager.lookups==1 && attempts==2 && star.mpSpeciesProfile==&native);
    manager.result=&original;
    assert(prepare(false));
    assert(manager.lookups==2 && attempts==2 && star.mpSpeciesProfile==&original);
}

struct Baker {
    bool pending=false,accept=false;
    unsigned attempts=0;
    bool IsBakingOrBaked(int) const{return pending;}
    bool BakeModel(int,int){++attempts;return accept;}
};

struct Key {
    uint32_t internalValue;
    unsigned sector,index;
    unsigned GetSectorIndex() const{return sector;}
    unsigned GetStarIndex() const{return index;}
};
struct Record {Key mKey;};
}

int main(){
    testCitizenProfiles();
    std::set<int> requests;
    Baker baker;
    const auto request=[&]{spore_sdk::requestPlantBake(requests,42,baker,0);};
    baker.pending=true;
    request();
    assert(!baker.attempts && requests.empty());
    baker.pending=false;
    request();
    assert(baker.attempts==1 && requests.empty());
    baker.accept=true;
    request();
    request();
    assert(baker.attempts==2 && requests.count(42));

    CameraManager camera;
    constexpr uint32_t orbit=12;
    LateManager late;
    const auto enter=[&](LateManager* manager){
        return spore_sdk::activateObserver<Observer>(manager,orbit,u"Orbit");
    };
    assert(!enter(nullptr));
    assert(enter(&late) && late.active==orbit && late.registrations==1);
    late.active=0;
    assert(enter(&late) && late.registrations==1 && late.changes==2);
    late.active=0;
    late.accepted=false;
    assert(!enter(&late) && late.registrations==1 && late.active==0);
    assert(spore_sdk::activateCamera(camera,orbit) && camera.changes==1);
    assert(spore_sdk::activateCamera(camera,orbit) && camera.changes==1);
    camera.accepted=false;
    assert(!spore_sdk::activateCamera(camera,0) && camera.active==orbit);
    camera.accepted=true;
    camera.switched=false;
    assert(!spore_sdk::activateCamera(camera,0) && camera.active==orbit);
    camera.switched=true;
    assert(spore_sdk::activateCamera(camera,0) && camera.active==0);

    std::optional<uint32_t> previous=0;
    camera.active=orbit;
    camera.accepted=false;
    assert(!spore_sdk::restoreObserver<CameraManager>(nullptr,orbit,previous) && previous);
    assert(!spore_sdk::restoreObserver(&camera,orbit,previous) && previous);
    camera.accepted=true;
    assert(spore_sdk::restoreObserver(&camera,orbit,previous) && !previous && !camera.active);
    previous=orbit;
    assert(spore_sdk::restoreObserver(&camera,orbit,previous) && !previous && !camera.active);

    using spore_sdk::campaignStar;
    using Sector=std::vector<std::unique_ptr<Record>>;
    std::vector<Sector> grid(2);
    const Key target{42,1,0};
    assert(!campaignStar(grid,target));
    grid[1].push_back(nullptr);
    assert(!campaignStar(grid,target));
    grid[1][0]=std::make_unique<Record>(Record{target});
    auto* expected=grid[1][0].get();
    assert(campaignStar(grid,target)==expected);
    grid[0].push_back(std::move(grid[1][0]));
    grid[1][0]=std::make_unique<Record>(Record{{17,1,0}});
    assert(campaignStar(grid,target)==expected);
    assert(!campaignStar(grid,Key{18,1,0}));
    assert(!campaignStar(grid,Key{0,0,0}));
    assert(!campaignStar(grid,Key{0xffffffffu,4096,4095}));
    assert(!campaignStar(grid,Key{19,1,4095}));

    static_assert(spore_sdk::planetIndex(0x00abcdefu)==0);
    static_assert(spore_sdk::planetIndex(0x07abcdefu)==7);
    static_assert(spore_sdk::planetIndex(0xff000001u)==255);
}
