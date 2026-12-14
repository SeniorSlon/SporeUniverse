#include "season_runtime.h"
#include "season_course.h"
#include "fauna.h"
#include "terrain3d.h"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <limits>
#include <string>
using season::Action;
using season::Chapter;
using season::Course;
using season::Region;
using season::Star;
using season::Voyage;
using season_view::Kind;
using season_view::EditorAction;
using season_view::FlightControl;
using planet_flight::Phase;

namespace {
constexpr int actionCount=19;
constexpr int bindings[actionCount]={'E','D','B','T','K','O','M','S','W',VK_RETURN,'V','U','F','J','G','Y','N','P','L'};
void positionPart(season::FacePart& part,const SeasonCamera::Point& point){
    part.lon=std::atan2(point[1],point[0]);
    part.lat=std::atan2(point[2],std::hypot(point[0],point[1]));
}
bool validPart(const season::FacePart& part){
    return int(part.kind)>=0 && int(part.kind)<=int(season::PartKind::Count)-1 && part.dye>=-1 && part.dye<5 && std::abs(part.lon)<=3.142f &&
           std::abs(part.lat)<=1.571f && part.scale>=.4f && part.scale<=2.5f && std::abs(part.angle)<=3.142f && part.width>=.4f && part.width<=2.5f;
}
}

bool SeasonRuntime::enter(const std::filesystem::path& path){
    *this=SeasonRuntime{};
    savePath_=path;
    std::error_code error;
    const bool existing=std::filesystem::exists(path,error);
    if(error)return false;
    if(existing){
        if(!restore(path))return false;
    }else{
        game_=season::Game::newEvolution();
        flight_.emplace();
        appearance_.parts={{season::PartKind::Eye,-.26f,.12f,.92f},
                           {season::PartKind::Eye,.17f,.12f,.92f},
                           {season::PartKind::Mouth,-.045f,-.13f,.87f}};
        frameIntro();
    }
    camera_.frame(orbit);
    if(!fauna::enter(true))return false;
    fauna::showSeasonActors(!editing_ && intro_<0 && !flight_);
    refreshActors();
    return true;
}

bool SeasonRuntime::save(const std::filesystem::path& path)const{
    auto temp=path;temp+=L".tmp";
    std::ofstream out(temp,std::ios::trunc);
    out<<std::setprecision(std::numeric_limits<float>::max_digits10)
       <<"LIVING_PLANET_SEASON "<<(flight_?6:5)<<'\n'<<intro_<<' '<<static_cast<int>(selected_)<<' '<<elapsed_<<'\n'
       <<editing_<<' '<<appearance_.palette<<' '<<appearance_.face<<' '<<appearance_.legacyFace<<' '<<appearance_.parts.size()<<'\n';
    for(const auto& part:appearance_.parts)
        out<<int(part.kind)<<' '<<part.lon<<' '<<part.lat<<' '<<part.scale<<' '<<part.angle<<' '<<part.width<<' '<<part.dye<<'\n';
    camera_.save(out);
    if(flight_ && !flight_->save(out))return false;
    if(!game_.save(out))return false;
    out.close();
    return out && MoveFileExW(temp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH);
}

bool SeasonRuntime::restore(const std::filesystem::path& path){
    std::ifstream in(path);
    std::string signature;int version,intro,selected;float time;
    SeasonCamera camera;season::Game game;
    std::optional<planet_flight::Flight> flight;
    bool editing=false;
    season::Appearance appearance;
    if(!(in>>signature>>version>>intro>>selected>>time) || signature!="LIVING_PLANET_SEASON" ||
       (version<1 || version>6) || intro<-1 || intro>2 || selected<0 || selected>3 ||
       !std::isfinite(time) || time<0)return false;
    if(version>=2 && (!(in>>editing>>appearance.palette>>appearance.face) || appearance.palette<0 ||
        appearance.palette>2 || appearance.face<0 || appearance.face>2))return false;
    appearance.legacyFace=version<3;
    if(version==2){
        bool crest;
        season::FacePart part{season::PartKind::Crest};
        if(!(in>>crest>>part.lon>>part.lat) || !validPart(part) || (editing && intro!=0))return false;
        if(crest)appearance.parts.push_back(part);
        if(editing)intro=-1;
    }
    if(version>=3){
        int count;
        if(!(in>>appearance.legacyFace>>count) || count<0 || count>season::maxFaceParts || (editing && intro!=-1))return false;
        for(int i=0;i<count;++i){
            int kind;
            season::FacePart part;
            if(!(in>>kind>>part.lon>>part.lat>>part.scale))return false;
            if(version>=4 && !(in>>part.angle>>part.width))return false;
            if(version>=5 && !(in>>part.dye))return false;
            part.kind=static_cast<season::PartKind>(kind);
            if(!validPart(part))return false;
            appearance.parts.push_back(part);
        }
    }
    if(!camera.load(in))return false;
    if(version==6){
        flight.emplace();
        if(!flight->load(in) || (intro>=0 && flight->phase()!=Phase::CatchShip) ||
           (editing && flight->phase()!=Phase::Evolve && flight->phase()!=Phase::FreePlay))return false;
    }
    if(!game.load(in))return false;
    if(!flight && editing && (game.view().evolution?(game.chapter()==Chapter::Landing || game.chapter()==Chapter::Epilogue):game.chapter()!=Chapter::Landing))return false;
    intro_=intro;selected_=static_cast<Region>(selected);elapsed_=time;camera_=camera;game_=game;
    flight_=flight;
    flightPress_=FlightControl::None;flightSaveFailed_=false;
    handle_=0;tab_=0;playing_=false;undo_.clear();appearance_=appearance;editing_=editing;adding_.reset();dragging_=false;selectedPart_=-1;partPreview_.reset();
    sceneTime_=0.f;launchScene_=game_.view().voyage>=Voyage::Rescued?4.f:0.f;
    map_={};
    map_.star=game_.view().star;
    pressedHud_={};
    fauna::showSeasonActors(!editing_ && intro_<0 && !flight_);
    camera_.frame(orbit);
    return true;
}

bool SeasonRuntime::act(Action action){
    if(action!=Action::RescueCaptain)return game_.act(action);
    const auto previous=game_;
    if(!game_.act(action))return false;
    if(!save(savePath_)){
        game_=previous;
        map_.saveFailed=true;
        return false;
    }
    map_.saveFailed=false;
    launchScene_=0.f;
    camera_.aimAt(season_view::regionPoint(visual_,Region::Delta));
    return true;
}

void SeasonRuntime::refreshActors(){
    if(intro_>=0)fauna::introShip(visual_,intro_,sceneTime_,game_.view().evolution);
    else if(!flight_)fauna::updateSeason(visual_,game_.view(),elapsed_,launchScene_);
}

void SeasonRuntime::frameIntro(){
    if(intro_==1 && game_.view().evolution)
        camera_.aimAt(terrain3d::seasonPoint(visual_,Region::Delta,-.095f,.082f,.12f),true);
    else camera_.introShot(intro_,true);
}

bool SeasonRuntime::edit(const bool* pressed,const game_window::PointerInput& input,ScreenPoint click,ScreenPoint release,
                         const SeasonCamera::SurfaceRadius& surface,float dt){
    std::optional<EditSnapshot> before;
    if(input.released || input.wheel || pressed[VK_DELETE])before=EditSnapshot{appearance_,selectedPart_};
    if(input.clicked){
        pressedEditor_=season_view::editorHit(orbit,click,tab_);
        handle_=tab_!=3 && pressedEditor_==EditorAction::None?season_view::handleHit(orbit,selectedMarker(),click):0;
        if(handle_){handleStart_=click;handleOriginal_=appearance_.parts[selectedPart_];}
        else if(pressedEditor_>=EditorAction::SlitEye && pressedEditor_<=EditorAction::Fangs){
            adding_.reset();
            if(appearance_.parts.size()+(symmetry_?2:1)<=season::maxFaceParts)
                adding_=static_cast<season::PartKind>(int(season::PartKind::SlitEye)+int(pressedEditor_)-int(EditorAction::SlitEye));
            selectedPart_=-1;
        }else if(pressedEditor_>=EditorAction::Eye && pressedEditor_<=EditorAction::BridgeRoot || pressedEditor_==EditorAction::Horn || pressedEditor_==EditorAction::Feeler){
            adding_.reset();
            if(appearance_.parts.size()+(symmetry_?2:1)<=season::maxFaceParts)
                adding_=pressedEditor_==EditorAction::Horn?season::PartKind::Horn:pressedEditor_==EditorAction::Feeler?season::PartKind::Feeler:static_cast<season::PartKind>(int(pressedEditor_)-int(EditorAction::Eye));
            selectedPart_=-1;
        }else if(pressedEditor_==EditorAction::None && !adding_){
            selectedPart_=-1;
            float best=1.f;
            for(int i=0;i<int(appearance_.parts.size());++i){
                const auto& part=appearance_.parts[i];
                const auto pos=season_view::surfacePoint(visual_,part.lon,part.lat,.045f*part.scale);
                float facing=0;
                for(int k=0;k<3;++k)facing+=(orbit.eye[k]-pos[k])*pos[k];
                if(facing<=0)continue;
                const auto mark=camera_.project(orbit,pos);
                const float distance=std::hypot(mark.x-click.x,mark.y-click.y)/(orbit.height*.05f*part.scale);
                if(distance<=best){best=distance;selectedPart_=i;}
            }
            handleStart_=click;
            dragging_=selectedPart_>=0 && tab_!=3;
        }
    }
    bool changed=false;
    if(handle_ && selectedPart_>=0){
        const auto point=input.released?release:pointer_;
        const float unit=std::max(1.f,std::min(orbit.width/1200.f,orbit.height/680.f));
        const float dx=(point.x-handleStart_.x)/unit,dy=(point.y-handleStart_.y)/unit;
        auto& part=appearance_.parts[selectedPart_];
        if(handle_==1)part.width=std::clamp(handleOriginal_.width*std::exp(dx/95.f),.4f,2.5f);
        if(handle_==2)part.scale=std::clamp(handleOriginal_.scale*std::exp(-dy/95.f),.4f,2.5f);
        if(handle_==3)part.angle=std::remainder(handleOriginal_.angle+(dx+dy)*.018f,6.2831853f);
        if(input.released){
            before->body.parts[selectedPart_]=handleOriginal_;changed=true;handle_=0;
        }
    }else if(input.released){
        const auto hit=season_view::editorHit(orbit,release,tab_);
        if((adding_ || (dragging_ && std::hypot(release.x-handleStart_.x,release.y-handleStart_.y)>3)) && hit==EditorAction::None){
            if(auto point=camera_.pick(orbit,release,surface)){
                if(adding_){
                    selectedPart_=int(appearance_.parts.size());
                    appearance_.parts.push_back({*adding_});
                }
                positionPart(appearance_.parts[selectedPart_],*point);
                if(adding_ && symmetry_){
                    auto twin=appearance_.parts.back();
                    twin.lon=std::remainder(2*std::atan2(orbit.eye[1],orbit.eye[0])-twin.lon,6.2831853f);
                    if(std::abs(std::remainder(twin.lon-appearance_.parts.back().lon,6.2831853f))>.025f)
                        appearance_.parts.push_back(twin);
                }
                changed=true;
            }
            adding_.reset();
        }
        dragging_=false;
        if(hit==pressedEditor_){
            if(hit>=EditorAction::EyesTab && hit<=EditorAction::PaintTab){
                tab_=int(hit)-int(EditorAction::EyesTab);adding_.reset();
            }else if(hit>=EditorAction::Dye0 && hit<=EditorAction::AutoDye && selectedPart_>=0){
                appearance_.parts[selectedPart_].dye=hit==EditorAction::AutoDye?-1:int(hit)-int(EditorAction::Dye0);changed=true;
            }else if(hit>=EditorAction::Palette0 && hit<=EditorAction::Palette2){
                appearance_.palette=int(hit)-int(EditorAction::Palette0);changed=true;
            }else if(hit==EditorAction::Undo && !undo_.empty()){
                before.reset();
                appearance_=std::move(undo_.back().body);selectedPart_=undo_.back().selected;undo_.pop_back();
                adding_.reset();changed=true;
            }else if(selectedPart_>=0 && hit>=EditorAction::Left && hit<=EditorAction::Mirror){
                auto& part=appearance_.parts[selectedPart_];
                if(hit==EditorAction::Mirror && appearance_.parts.size()<season::maxFaceParts){
                    auto twin=part;
                    const float front=std::atan2(orbit.eye[1],orbit.eye[0]);
                    twin.lon=std::remainder(2*front-part.lon,6.2831853f);
                    twin.angle=-part.angle;
                    appearance_.parts.push_back(twin);
                    selectedPart_=int(appearance_.parts.size())-1;
                }else if(hit==EditorAction::Narrow || hit==EditorAction::Wide){
                    part.width=std::clamp(part.width*(hit==EditorAction::Wide?1.2f:1/1.2f),.4f,2.5f);
                }else if(hit==EditorAction::Left || hit==EditorAction::Right){
                    part.angle=std::remainder(part.angle+(hit==EditorAction::Left?.2617994f:-.2617994f),6.2831853f);
                }
                changed=true;
            }else if(hit==EditorAction::Symmetry){symmetry_=!symmetry_;adding_.reset();}
            else if(hit==EditorAction::Play){playing_=!playing_;poseTime_=0;adding_.reset();}
            else if(hit==EditorAction::Begin)editing_=false;
        }
    }
    if(pressed[VK_DELETE] || (input.released && pressedEditor_==EditorAction::Remove &&
                             season_view::editorHit(orbit,release,tab_)==EditorAction::Remove)){
        if(selectedPart_>=0){
            appearance_.parts.erase(appearance_.parts.begin()+selectedPart_);
            selectedPart_=-1;changed=true;
        }
        adding_.reset();dragging_=false;
    }
    if(!input.leftDown)pressedEditor_=EditorAction::None;
    if(input.wheel){
        if(selectedPart_>=0){
            auto& scale=appearance_.parts[selectedPart_].scale;
            scale=std::clamp(scale*std::pow(1.15f,input.wheel),.4f,2.5f);
            changed=true;
        }else camera_.zoomAt(orbit,pointer_,input.wheel,surface);
    }
    if(changed && before && (before->body.parts!=appearance_.parts || before->body.palette!=appearance_.palette)){
        if(undo_.size()==32)undo_.erase(undo_.begin());
        undo_.push_back(std::move(*before));
    }
    if(pressed[VK_RETURN])editing_=false;
    if(!editing_){
        game_.inheritParts(appearance_);undo_.clear();
        adding_.reset();dragging_=false;selectedPart_=-1;partPreview_.reset();
        fauna::showSeasonActors(!flight_);
        if(game_.view().evolution)camera_.aimAt(season_view::regionPoint(visual_,selected_));
        else camera_.introShot(-1);
        return true;
    }
    if(pressed['R'])camera_.editorView(game_.view().evolution);
    camera_.update(dt);
    camera_.frame(orbit);
    partPreview_=(adding_ || dragging_) && input.inside && season_view::editorHit(orbit,pointer_,tab_)==EditorAction::None?
        camera_.pick(orbit,pointer_,surface):std::nullopt;
    if(playing_)poseTime_+=dt;
    visual_.clock+=dt;
    return changed;
}

bool SeasonRuntime::stepFlight(const bool* held,const bool* pressed,const game_window::PointerInput& input,
                              ScreenPoint click,ScreenPoint release,float dt){
    auto& flight=*flight_;
    const auto phase=flight.phase();
    FlightControl action=FlightControl::None;
    if(input.clicked)flightPress_=season_view::flightHit(orbit,flight,click);
    if(input.released && flightPress_==season_view::flightHit(orbit,flight,release))action=flightPress_;
    const bool mousePulse=input.leftDown && input.inside &&
        (flightPress_==FlightControl::None || flightPress_==FlightControl::Pulse);
    if(!input.leftDown)flightPress_=FlightControl::None;
    const bool editorAvailable=phase==Phase::Evolve || phase==Phase::FreePlay;
    if(editorAvailable && (action==FlightControl::Edit || pressed['I'])){
        editing_=true;
        camera_.editorView(true);
        camera_.frame(orbit);
        return true;
    }
    if(action==FlightControl::Rescue || (pressed['E'] && flight.canRescue())){
        const auto before=flight;
        if(!flight.rescue())return false;
        if(!save(savePath_)){
            flight=before;
            flightSaveFailed_=true;
            return false;
        }
        flightSaveFailed_=false;
        return true;
    }
    if(phase==Phase::Rescued && (action==FlightControl::Continue || pressed[VK_RETURN]))return flight.continuePlaying();
    if(phase==Phase::Evolve){
        if(action==FlightControl::Roots || pressed['1'])return flight.evolve(season::Organ::Roots);
        if(action==FlightControl::Membrane || pressed['2'])return flight.evolve(season::Organ::Membrane);
    }
    bool changed=false;
    if(phase==Phase::FreePlay){
        if(action==FlightControl::Cold || pressed['1'])changed=flight.selectStar(Star::Cold);
        else if(action==FlightControl::Warm || pressed['2'])changed=flight.selectStar(Star::Warm);
    }
    const float x=float(held['D']||held[VK_RIGHT])-float(held['A']||held[VK_LEFT]);
    const float y=float(held['S']||held[VK_DOWN])-float(held['W']||held[VK_UP]);
    const bool pulse=held['E'] || pressed['E'] || mousePulse || action==FlightControl::Pulse;
    elapsed_+=dt;
    return flight.step({x,y,held[VK_SPACE],pulse},dt) || changed;
}

bool SeasonRuntime::step(const bool* held,const bool* pressed,const game_window::PointerInput& input,float dt,float speed){
    auto toScreen=[&](game_window::Position p){
        return ScreenPoint{p.x*orbit.width/std::max(1,input.clientWidth),p.y*orbit.height/std::max(1,input.clientHeight)};
    };
    const ScreenPoint click=toScreen(input.click);
    const ScreenPoint release=toScreen(input.release);
    pointer_=input.inside?toScreen(input.position):ScreenPoint{-1,-1};
    pointerDown_=input.leftDown;
    auto surface=[&](float lon,float lat){
        const auto p=season_view::surfacePoint(visual_,lon,lat);return std::hypot(p[0],p[1],p[2]);
    };
    if(editing_){
        if(input.deltaX||input.deltaY)camera_.drag(input.deltaX,input.deltaY,float(input.clientHeight));
        return edit(pressed,input,click,release,surface,dt);
    }
    if(flight_ && intro_<0)return stepFlight(held,pressed,input,click,release,dt);
    season_view::Hit hit;
    if(hud_ || intro_>=0){
        if(input.clicked)pressedHud_=season_view::hitHud(game_,orbit,selected_,intro_,click,map_);
        if(input.released){
            const auto candidate=season_view::hitHud(game_,orbit,selected_,intro_,release,map_);
            if(candidate.kind==pressedHud_.kind && candidate.action==pressedHud_.action && candidate.region==pressedHud_.region)
                hit=candidate;
            else hit.kind=Kind::Blocked;
        }
    }
    if(!input.leftDown)pressedHud_={};
    if(intro_>=0){
        const int previousPage=intro_;
        if(hit.kind==Kind::IntroSkip || pressed['S'])intro_=-1;
        else if(hit.kind==Kind::IntroNext || pressed[VK_RETURN] || pressed[VK_SPACE]){
            if(++intro_==3)intro_=-1;
        }
        if(intro_<0){
            if(game_.view().evolution){
                selected_=Region::Ridge;
                camera_.introShot(2,true);
                fauna::showSeasonActors(!flight_);
            }else{
                editing_=true;camera_.editorView();fauna::showSeasonActors(false);
            }
        }else if(intro_!=previousPage){sceneTime_=0.f;frameIntro();}
        sceneTime_+=dt;
        visual_.clock=sceneTime_;
        if(!editing_ && (input.deltaX||input.deltaY))camera_.drag(input.deltaX,input.deltaY,float(input.clientHeight));
        camera_.update(dt);
        camera_.frame(orbit);
        if(!editing_)refreshActors();
        return intro_!=previousPage;
    }
    const auto current=game_.view();
    if(pressed['H'] && !map_.open)hud_=!hud_;
    ScreenPoint control;
    const auto available=[&](Kind kind){return season_view::voyageBounds(game_,orbit,intro_,map_,{kind},control);};
    if(hit.kind==Kind::EditFace || (pressed['I'] && available(Kind::EditFace))){
        editing_=true;
        camera_.editorView(current.evolution);
        camera_.frame(orbit);
        fauna::showSeasonActors(false);
        return true;
    }
    if(hit.kind==Kind::CourseMap || hit.kind==Kind::Surface || (pressed[VK_TAB] && available(map_.open?Kind::Surface:Kind::CourseMap))){
        map_.open=!map_.open;
        hud_=true;
        if(map_.open)map_.star=current.star;
        fauna::showSeasonActors(!map_.open);
        pressedHud_={};
        return false;
    }
    if(map_.open){
        if(hit.kind==Kind::Shadow || hit.kind==Kind::Sunlit)map_.course=hit.kind==Kind::Shadow?Course::Shadow:Course::Sunlit;
        if(hit.kind==Kind::Cold || hit.kind==Kind::Warm)map_.star=hit.kind==Kind::Cold?Star::Cold:Star::Warm;
        if(input.deltaX){
            constexpr float systemDrag=.006f,galaxyDrag=.002f;
            const auto anglePerPixel=current.voyage==Voyage::FreePlay?galaxyDrag:systemDrag;
            map_.rotation=std::remainder(map_.rotation-input.deltaX*anglePerPixel,6.2831853f);
        }
        bool changed=false;
        if(hit.kind==Kind::Impulse || (pressed[VK_RETURN] && available(Kind::Impulse)))changed=game_.launch(map_.course);
        if(hit.kind==Kind::SelectStar || (pressed[VK_RETURN] && available(Kind::SelectStar)))changed=game_.selectStar(map_.star);
        game_.update(dt*speed);
        elapsed_+=dt*speed;
        visual_.clock=elapsed_;
        if(current.voyage>=Voyage::Rescued)launchScene_=std::min(4.f,launchScene_+dt);
        if(current.voyage==Voyage::Flight && game_.view().voyage!=Voyage::Flight){
            map_.open=false;
            fauna::showSeasonActors(true);
            refreshActors();
        }
        return changed || current.voyage!=game_.view().voyage;
    }
    if(pressed['R'] || hit.kind==Kind::ResetView)camera_.reset();
    if(pressed['C'] || hit.kind==Kind::FollowResident){
        if(camera_.following())camera_.stopFollowing();else camera_.follow(season_view::runnerPoint(visual_));
    }
    if(input.wheel)camera_.zoomAt(orbit,toScreen(input.wheelPosition),input.wheel,surface);
    if(input.deltaX||input.deltaY)camera_.drag(input.deltaX,input.deltaY,float(input.clientHeight));
    if(pressed[VK_LEFT])camera_.drag(-24,0,orbit.height);
    if(pressed[VK_RIGHT])camera_.drag(24,0,orbit.height);

    bool changed=false;
    const auto select=[&](Region region){
        selected_=region;
        if(current.evolution)camera_.aimAt(season_view::regionPoint(visual_,region));
        changed=true;
    };
    if(hit.kind==Kind::Region)select(hit.region);
    if(hit.kind==Kind::None && input.released && hud_ && (current.evolution || game_.chapter()!=Chapter::Epilogue)){
        Region region;
        if(season_view::hitRegion(visual_,orbit,release,current.voyage,region))select(region);
    }
    for(int i=0;i<4;++i)if(pressed['1'+i])select(static_cast<Region>(i));
    if(hit.kind==Kind::Action)changed=act(hit.action)||changed;
    if(pressed[VK_RETURN] && current.evolution && current.chapter==Chapter::Epilogue){
        for(const auto action:{Action::RescueCaptain,Action::ContinuePlanet,Action::PrepareVoyage})
            if(game_.can(action)){if(hit.kind!=Kind::Action)changed=act(action)||changed;break;}
    }
    if(pressed[VK_RETURN] && game_.can(Action::Resolve))changed=game_.act(Action::Resolve)||changed;
    else for(int i=0;i<actionCount;++i){
        const auto action=static_cast<Action>(i);
        if(pressed[bindings[i]] && (action!=Action::Thaw || selected_==Region::Ridge))
            changed=game_.act(action)||changed;
    }
    if(pressed[VK_RETURN] && game_.can(Action::Thaw)){
        if(selected_==Region::Ridge)changed=game_.act(Action::Thaw)||changed;
        else select(Region::Ridge);
    }
    const auto before=game_.view();
    game_.update(dt*speed);
    const auto after=game_.view();
    elapsed_+=dt*speed;
    visual_.clock=elapsed_;
    if(after.voyage>=Voyage::Rescued)launchScene_=std::min(4.f,launchScene_+dt);
    refreshActors();
    if(camera_.following())camera_.follow(season_view::runnerPoint(visual_));
    camera_.update(dt);
    camera_.frame(orbit);
    return changed || before.chapter!=after.chapter || before.moving!=after.moving || before.voyage!=after.voyage;
}

bool SeasonRuntime::drawTerrain(IDirect3DDevice9* device){
    if(flight_ && intro_<0 && !editing_)
        return terrain3d::drawFlight(device,visual_,appearance_,*flight_,orbit.width,orbit.height);
    if(map_.open){
        const auto v=game_.view();
        const season_course::Scene scene{v.voyage==Voyage::FreePlay,
            v.voyage==Voyage::Ready?map_.course:v.course,map_.star,v.voyageProgress,map_.rotation,visual_.clock};
        return terrain3d::drawCourse(device,visual_,v,appearance_,scene,orbit.width,orbit.height);
    }
    auto preview=appearance_;
    if(editing_ && partPreview_){
        if(adding_)preview.parts.push_back({*adding_});
        auto& part=adding_?preview.parts.back():preview.parts[selectedPart_];
        positionPart(part,*partPreview_);
        if(adding_ && symmetry_){
            auto twin=part;
            twin.lon=std::remainder(2*std::atan2(orbit.eye[1],orbit.eye[0])-part.lon,6.2831853f);
            if(std::abs(std::remainder(twin.lon-part.lon,6.2831853f))>.025f)preview.parts.push_back(twin);
        }
    }
    if(editing_ && playing_){
        const float phase=std::floor(poseTime_*15)/15.f;
        const float pulse=.5f+.5f*std::sin(phase*4);
        for(auto& p:preview.parts){
            if(p.kind==season::PartKind::Eye || p.kind==season::PartKind::SlitEye || p.kind==season::PartKind::ClusterEye){
                const float blink=1.f-.78f*std::pow(pulse,10.f);
                p.scale*=blink;p.width/=blink;
            }else if(p.kind==season::PartKind::Mouth || p.kind==season::PartKind::Beak || p.kind==season::PartKind::Fangs){p.width*=.7f+.55f*pulse;}
            else if(p.kind==season::PartKind::Reservoir){p.scale*=.88f+.28f*pulse;}
            else{p.angle+=.18f*std::sin(phase*4+p.lon);}
        }
    }
    return terrain3d::drawSeason(device,visual_,game_.view(),selected_,orbit.view,orbit.projection,
                                 hud_ && !editing_ && intro_<0,&preview,editing_,intro_,launchScene_);
}
ScreenPoint SeasonRuntime::selectedMarker()const{
    if(selectedPart_>=0 && !dragging_){
        const auto& part=appearance_.parts[selectedPart_];
        const auto pos=season_view::surfacePoint(visual_,part.lon,part.lat,.075f*part.scale);
        float facing=0;
        for(int i=0;i<3;++i)facing+=(orbit.eye[i]-pos[i])*pos[i];
        if(facing>0)return camera_.project(orbit,pos);
    }
    return {-1,-1};
}
void SeasonRuntime::drawHud(IDirect3DDevice9* device){
    if(editing_){
        season_view::drawEditorHud(device,orbit,appearance_,adding_?int(*adding_):-1,selectedPart_,!undo_.empty(),symmetry_,playing_,tab_,selectedMarker(),pointer_,pointerDown_,game_.view().evolution);
    }
    else if(flight_ && intro_<0)season_view::drawFlightHud(device,orbit,*flight_,pointer_,pointerDown_,flightSaveFailed_);
    else season_view::drawHud(device,visual_,game_,orbit,selected_,intro_,hud_,pointer_,pointerDown_,map_,directFlight());
}
void SeasonRuntime::exit(){
    fauna::leave();
    season_view::release();
    terrain3d::release();
}

void SeasonRuntime::trace(std::ostream& out)const{
    const auto v=game_.view();
    out<<'\t'<<static_cast<int>(v.chapter)<<'\t'<<intro_<<'\t'<<v.moving<<'\t'<<v.remaining
       <<'\t'<<static_cast<int>(v.organ)<<'\t'<<v.relocated<<'\t'<<v.deltaResidents
       <<'\t'<<v.terraceResidents<<'\t'<<v.refugeResidents<<'\t'<<v.flooded
       <<'\t'<<elapsed_<<'\t'<<static_cast<int>(selected_)<<'\t'<<fauna::strayCount()
       <<'\t'<<orbit.width<<'\t'<<orbit.height<<'\t'<<static_cast<int>(v.need)<<'\t'<<v.needMet
       <<'\t'<<v.convoyRoute<<'\t'<<v.convoyLeg<<'\t'<<v.convoyProgress<<'\t'<<season_view::hasNativeSkin()
       <<'\t'<<editing_<<'\t'<<appearance_.palette<<'\t'<<appearance_.parts.size()<<'\t'<<selectedPart_
       <<'\t'<<(selectedPart_>=0?appearance_.parts[selectedPart_].scale:0)
       <<'\t'<<(appearance_.parts.empty()?0:appearance_.parts.front().scale);
    auto xyz=[&](const auto& point){out<<'\t'<<point[0]<<'\t'<<point[1]<<'\t'<<point[2];};
    xyz(camera_.focus());xyz(orbit.eye);xyz(orbit.target);
    for(bool skip:{false,true}){
        ScreenPoint p{};
        if(!editing_ && season_view::introBounds(orbit,intro_,skip,p))out<<'\t'<<p.x<<','<<p.y;
        else out<<"\t-";
    }
    ScreenPoint ridge{};
    if(intro_<0 && season_view::regionBounds(orbit,Region::Ridge,ridge))out<<'\t'<<ridge.x<<','<<ridge.y;
    else out<<"\t-";
    for(int i=0;i<actionCount;++i){
        ScreenPoint p{};
        if(season_view::actionBounds(game_,orbit,selected_,intro_,static_cast<Action>(i),p))
            out<<'\t'<<p.x<<','<<p.y;
        else out<<"\t-";
    }
    for(int i=int(EditorAction::Palette0);i<=int(EditorAction::Begin);++i){
        ScreenPoint p{};
        if(editing_ && season_view::editorBounds(orbit,static_cast<EditorAction>(i),p,tab_))out<<'\t'<<p.x<<','<<p.y;
        else out<<"\t-";
    }
    out<<'\t'<<v.evolution<<'\t'<<int(v.voyage)<<'\t'<<int(v.course)<<'\t'<<int(v.star)
       <<'\t'<<v.voyageProgress<<'\t'<<v.storage<<'\t'<<v.crewSheltered<<'\t'<<map_.open<<'\t'<<map_.rotation<<'\t'<<map_.saveFailed;
    constexpr Kind controls[]={Kind::EditFace,Kind::CourseMap,Kind::Surface,Kind::Shadow,Kind::Sunlit,Kind::Impulse,Kind::Cold,Kind::Warm,Kind::SelectStar};
    const auto writeControl=[&](season_view::Hit hit){
        ScreenPoint p{};
        if(!editing_ && season_view::voyageBounds(game_,orbit,intro_,map_,hit,p))out<<'\t'<<p.x<<','<<p.y;
        else out<<"\t-";
    };
    for(const auto kind:controls)writeControl({kind});
    for(const auto action:{Action::PrepareVoyage,Action::RescueCaptain,Action::ContinuePlanet})writeControl({Kind::Action,action});
    if(flight_){
        const auto& flight=*flight_;
        const auto position=flight.position(), target=flight.target();
        out<<'\t'<<int(flight.phase())<<'\t'<<int(flight.organ())<<'\t'<<int(flight.star())
           <<'\t'<<position.x<<'\t'<<position.y<<'\t'<<target.x<<'\t'<<target.y<<'\t'<<flight.pulseRange()
           <<'\t'<<flight.pulseHold()<<'\t'<<flight.collected()<<'\t'<<flight.score()<<'\t'<<flight.canRescue()
           <<'\t'<<flightSaveFailed_;
        constexpr FlightControl flightControls[]={FlightControl::Pulse,FlightControl::Roots,FlightControl::Membrane,
            FlightControl::Rescue,FlightControl::Continue,FlightControl::Edit,FlightControl::Cold,FlightControl::Warm};
        for(const auto control:flightControls){
            ScreenPoint point{};
            if(!editing_ && intro_<0 && season_view::flightBounds(orbit,flight,control,point))out<<'\t'<<point.x<<','<<point.y;
            else out<<"\t-";
        }
    }
}
