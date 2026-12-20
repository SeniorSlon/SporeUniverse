#include "../src/universe/planet_visit.h"
#include <cassert>
#include <vector>

namespace {
using namespace native_galaxy::detail;
struct World {
    bool staffOfLife=true,plantStocks=false,wildlifeHabitat=false;
    std::vector<int> floraRoster{7},faunaRoster{8};
};

void landing(){
    World world;
    int restores=0,releases=0,plants=1,animals=2;
    bool available=false;
    auto visit=[&]{
        return prepareLandingHabitat(world,[&]{++restores;return available;},
            [&]{++releases;},[&]{plants=world.floraRoster.front();},[&]{animals=world.faunaRoster.front();});
    };
    const bool refused=visit();
    assert(!refused && restores==1 && releases==1 && plants==1 && animals==2);
    available=true;
    const bool landed=visit();
    assert(landed && restores==2 && releases==1 && plants==7 && animals==8);
    world.staffOfLife=false;
    world.wildlifeHabitat=true;
    world.floraRoster.clear();
    plants=3;
    animals=4;
    const bool ordinary=visit();
    assert(ordinary && restores==2 && releases==1 && plants==3 && animals==4);
}

void inventory(bool success,bool missingFlora){
    World world;
    (missingFlora?world.floraRoster:world.faunaRoster).clear();
    const auto original=world;
    int nativeClimate=3,rollbacks=0,writes=0;
    const bool committed=saveStaffRosters(world,[&]{
        world.floraRoster={11};
        world.faunaRoster={12};
    },[&]{
        ++writes;
        assert(world.floraRoster==std::vector<int>{11} && world.faunaRoster==std::vector<int>{12});
        return success;
    },[&]{++rollbacks;nativeClimate=1;});
    assert(committed==success && writes==1);
    if(success){
        assert(!rollbacks && nativeClimate==3);
        assert(world.floraRoster==std::vector<int>{11} && world.faunaRoster==std::vector<int>{12});
    }else{
        assert(rollbacks==1 && nativeClimate==1);
        assert(world.floraRoster==original.floraRoster && world.faunaRoster==original.faunaRoster);
    }
}

void editor(){
    const std::wstring camera=L"Камера океана недоступна. Повторите вход с орбиты.";
    const std::wstring cancelled=L"Новый вид не выбран. Сохрани новую копию в редакторе.";
    const std::wstring storage=L"Не удалось сохранить Вселенную.";
    int attempts=0;
    auto fail=[&]{++attempts;return camera;};
    assert(editorReturnNotice(true,cancelled,fail,L"Вид не выбран.")==camera+L" Вид не выбран.");
    assert(editorReturnNotice(true,storage,fail,L"Сбой записи.")==camera+L" Сбой записи.");
    assert(editorReturnNotice(true,cancelled,fail)==camera);
    assert(editorReturnNotice(false,cancelled,fail)==cancelled && attempts==3);
    assert(editorReturnNotice(true,cancelled,[]{return std::wstring{};},L"Вид не выбран.")==cancelled);
}
}

int main(){
    landing();
    inventory(false,true);
    inventory(false,false);
    inventory(true,true);
    editor();
}
