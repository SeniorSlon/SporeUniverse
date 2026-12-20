#pragma once
#include <string>
#include <utility>

namespace native_galaxy::detail {
template<class World,class Restore,class Release,class Flora,class Fauna>
bool prepareLandingHabitat(const World& world,Restore restore,Release release,Flora flora,Fauna fauna){
    if(world.staffOfLife && !restore()){
        release();
        return false;
    }
    if(!world.floraRoster.empty() || world.plantStocks)flora();
    if(!world.wildlifeHabitat)fauna();
    return true;
}

template<class World,class Remember,class Save,class Rollback>
bool saveStaffRosters(World& world,Remember remember,Save persist,Rollback rollback){
    // Only these two lists can change in rememberStaffSpecies.
    auto plants=world.floraRoster;
    auto animals=world.faunaRoster;
    remember();
    if(persist())return true;
    world.floraRoster=std::move(plants);
    world.faunaRoster=std::move(animals);
    rollback();
    return false;
}

template<class Resume>
std::wstring editorReturnNotice(bool ocean,std::wstring message,Resume resume,const wchar_t* brief=nullptr){
    if(ocean){
        auto failure=resume();
        if(!failure.empty())return brief?failure+L" "+brief:failure;
    }
    return message;
}
}
