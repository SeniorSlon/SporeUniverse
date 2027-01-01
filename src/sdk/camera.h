#pragma once
#include <cstdint>
#include <optional>

namespace spore_sdk {
// SetActiveCameraByID reports a change, not whether this camera is already active.
template<class Manager>
bool activateCamera(Manager& manager,uint32_t id){
    if(manager.GetActiveCameraID()==id)return true;
    return manager.SetActiveCameraByID(id) && manager.GetActiveCameraID()==id;
}

template<class Manager>
bool restoreObserver(Manager* manager,uint32_t observer,std::optional<uint32_t>& previous){
    if(!previous)return true;
    if(!manager)return false;
    if(manager->GetActiveCameraID()==observer && !activateCamera(*manager,*previous))return false;
    previous.reset();
    return true;
}

template<class Camera,class Manager>
bool activateObserver(Manager* manager,uint32_t id,const char16_t* name){
    if(!manager)return false;
    // The manager may have been unavailable during stage initialization.
    if(!manager->GetCamera(id))manager->PutCamera(id,new Camera(),name);
    return activateCamera(*manager,id);
}
}
