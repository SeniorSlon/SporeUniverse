#pragma once

#include "sdk/camera.h"
#include <Spore/App/ICamera.h>
#include <Spore/App/IMessageListener.h>

namespace galaxy_camera {
// The native camera manager dispatches app messages to the listener directly after ICamera.
// Universe handles its own input, so these cameras decline app messages.
class NativeCamera : public App::ICamera, public App::IUnmanagedMessageListener {
public:
    int AddRef() override{return ++references;}
    int Release() override{
        const int remaining=--references;
        if(!remaining)delete this;
        return remaining;
    }
    void* Cast(uint32_t type) const override{
        return type==App::ICamera::TYPE || type==Object::TYPE?const_cast<NativeCamera*>(this):nullptr;
    }
    bool HandleMessage(uint32_t,void*) override{return false;}

    void OnEnter() override{}
    void OnExit() override{}
    void func24h(bool) override{}
    bool OnKeyDown(int,KeyModifiers) override{return false;}
    bool OnKeyUp(int,KeyModifiers) override{return false;}
    bool OnMouseDown(MouseButton,float,float,MouseState) override{return false;}
    bool OnMouseUp(MouseButton,float,float,MouseState) override{return false;}
    bool OnMouseMove(float,float,MouseState) override{return false;}
    bool OnMouseWheel(int,float,float,MouseState) override{return false;}
    bool func40h(int) override{return false;}
    bool func44h(int) override{return false;}
    bool func48h(int) override{return false;}
    App::PropertyList* GetPropertyList() override{return nullptr;}
    void Initialize() override{}
    void func54h(Math::Vector3& position) override{position={};}

private:
    int references=0;
};
static_assert(sizeof(App::ICamera)==sizeof(void*));
}
