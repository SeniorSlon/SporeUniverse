#pragma once

#include "game_window.h"
#include "planet_flight.h"
#include "season_camera.h"
#include "season_view.h"
#include <filesystem>

class SeasonRuntime {
public:
    bool enter(const std::filesystem::path&);
    bool save(const std::filesystem::path&) const;
    bool restore(const std::filesystem::path&);
    bool step(const bool* held,const bool* pressed,const game_window::PointerInput&,float dt,float speed);
    bool drawTerrain(IDirect3DDevice9*);
    void drawHud(IDirect3DDevice9*);
    void exit();
    void trace(std::ostream&) const;
    season::View state() const { return game_.view(); }
    bool directFlight() const {return flight_.has_value();}
    bool captainRescued() const {return flight_ && flight_->phase()==planet_flight::Phase::Rescued;}
    void resize(float width,float height){orbit.width=width;orbit.height=height;camera_.frame(orbit);}
    Orbit orbit;
private:
    bool edit(const bool*,const game_window::PointerInput&,ScreenPoint click,ScreenPoint release,
              const SeasonCamera::SurfaceRadius&,float dt);
    bool act(season::Action);
    bool stepFlight(const bool* held,const bool* pressed,const game_window::PointerInput&,ScreenPoint click,ScreenPoint release,float dt);
    void refreshActors();
    void frameIntro();
    season::Game game_;
    std::optional<planet_flight::Flight> flight_;
    season_view::FlightControl flightPress_{};
    bool flightSaveFailed_=false;
    std::filesystem::path savePath_;
    season_view::CourseMap map_;
    float sceneTime_=0.f;
    float launchScene_=0.f;
    season::Appearance appearance_;
    living::World visual_;
    SeasonCamera camera_;
    season::Region selected_=season::Region::Delta;
    int intro_=0;
    bool editing_=false;
    struct EditSnapshot {season::Appearance body; int selected;};
    std::vector<EditSnapshot> undo_;
    int selectedPart_=-1;
    int tab_=0,handle_=0;
    ScreenPoint handleStart_{};
    season::FacePart handleOriginal_;
    ScreenPoint selectedMarker() const;
    std::optional<season::PartKind> adding_;
    bool dragging_=false;
    bool symmetry_=false,playing_=false;
    float poseTime_=0;
    bool hud_=true;
    float elapsed_=0;
    ScreenPoint pointer_{-1.f,-1.f};
    bool pointerDown_=false;
    season_view::Hit pressedHud_;
    season_view::EditorAction pressedEditor_=season_view::EditorAction::None;
    std::optional<SeasonCamera::Point> partPreview_;
};
