#include "camera.h"

namespace native_galaxy::detail {
static float previousWildlifeNear=0.f;
static Math::Vector3 wildlifeFocus{};
static float wildlifeYaw=.7f,wildlifePitch=.64f,wildlifeDistance=26.f;
static uint32_t previousWildlifeCamera=0;
static std::optional<uint32_t> previousOrbitCamera;
static bool wasVisible=false;
static IModelWorldPtr shipModels;
static ModelPtr hiddenShip;
void restoreLandingSpecies(){
    if(upgradedTribePlanet){
        if(upgradedTribePlanet->mTribeData.empty())
            upgradedTribePlanet->mTribeData.swap(formerTribeSites);
        upgradedTribePlanet=nullptr;
        formerTribeSites.clear();
    }
    if(!landingSpecies)return;
    auto& lease=*landingSpecies;
    if(lease.star->mCitizenSpeciesKey==lease.temporaryKey && lease.star->mpSpeciesProfile==lease.temporaryProfile){
        lease.star->mCitizenSpeciesKey=lease.formerKey;
        lease.star->mpSpeciesProfile=lease.formerProfile;
    }
    landingSpecies.reset();
}
StarView starView;
static constexpr uint32_t chartCamera=id("Galaxy Star Observer");
static std::optional<uint32_t> previousChartCamera;
class ChartObserver final:public galaxy_camera::NativeCamera {
public:
    bool OnAttach(App::ICameraManager*) override{return true;}
    bool OnDeattach() override{return true;}
    void Update(int,App::cViewer* viewer) override{
        if(!viewer)return;
        const auto& v=starView;
        const Math::Vector3 axis{std::cos(v.yaw)*std::cos(v.pitch),
            std::sin(v.yaw)*std::cos(v.pitch),std::sin(v.pitch)};
        const auto eye=v.focus+axis*v.distance;
        viewer->SetCameraTransform(Transform().SetOffset(eye)
            .SetRotation(Math::Matrix3::LookAt(eye,v.focus,{0,0,1})));
    }
};
static bool startStarView(){
    auto* manager=GameModeManager.GetCameraManager();
    if(!manager){trace("atlas-chart-no-camera-manager");return false;}
    const auto current=manager->GetActiveCameraID();
    if(current!=chartCamera){
        if(!spore_sdk::activateObserver<ChartObserver>(manager,chartCamera,u"Galaxy Star Observer")){
            trace("atlas-chart-activation-failed");
            return false;
        }
        previousChartCamera=current;
    }
    // Recheck the marker even after a rejected camera restore.
    if(!galaxies.empty() && activeGalaxy!=galaxies.front().root)return hideChartGuides();
    restoreChartGuides();
    return true;
}
// A draw can follow navigation before the next update (including rejected entry).
bool ensureStarView(){
    if(startStarView())return true;
    stopStarView();
    notice=L"Не удалось открыть карту. Выберите галактику ещё раз.";
    trace("atlas-chart-unavailable");
    universeOpen=true;
    return false;
}
bool stopStarView(){
    restoreChartGuides();
    if(!previousChartCamera)return true;
    if(spore_sdk::restoreObserver(GameModeManager.GetCameraManager(),chartCamera,previousChartCamera))return true;
    trace("atlas-chart-restore-unavailable-retry-on-exit");
    return false;
}
// Project against the actual Spore frustum, including the current viewport aspect ratio.
void projectStars(App::cViewer* viewer,float w,float h,std::optional<uint32_t> home){
    const auto hide=[](){for(auto& star:starChart)star.resetProjection();};
    Math::Vector3 eye,forward,right,down,origin;
    if(!viewer || w<=2 || h<=2 || !viewer->GetCameraToPoint(w*.5f,h*.5f,eye,forward) ||
       !viewer->GetCameraToPoint(w-1,h*.5f,origin,right) ||
       !viewer->GetCameraToPoint(w*.5f,h-1,origin,down) ||
       right.Dot(forward)<=0.f || down.Dot(forward)<=0.f){hide();return;}
    right=right/right.Dot(forward)-forward;
    down=down/down.Dot(forward)-forward;
    if(!(right.Dot(right)>0.f && down.Dot(down)>0.f)){hide();return;}
    right=right*((w*.5f-1.f)/right.Dot(right));
    down=down*((h*.5f-1.f)/down.Dot(down));
    // At galaxy scale keep one representative per small screen cell. Never
    // let a culled star intercept a click or displace the current selection.
    const float tile=starView.distance>120.f?std::max(5.f,h/90.f):0.f;
    const size_t columns=tile?size_t(w/tile)+1:0;
    std::vector<size_t> cells(tile?columns*(size_t(h/tile)+1):0,starChart.size());
    for(size_t i=0;i<starChart.size();++i){
        auto& point=starChart[i];
        const auto delta=nearbyStars[i]->mPosition-eye;
        const float depth=delta.Dot(forward);
        point.resetProjection();
        if(!(depth>.01f && depth<starView.distance*2.f+2.f))continue;
        const float x=w*.5f+delta.Dot(right)/depth,y=h*.5f+delta.Dot(down)/depth;
        // D3D clips routes at the viewport edge. Only on-screen stars can be picked.
        if(point.project({x,y},w,h)){
            if(tile){
                auto& index=cells[size_t(y/tile)*columns+size_t(x/tile)];
                if(index<starChart.size()){
                    auto& other=starChart[index];
                    if(!galaxy_stage::preferChartStar(i==starIndex,index==starIndex,point.id,other.id,home))continue;
                    other.depth=0.f;
                }
                index=i;
            }
            point.depth=depth;
        }
    }
}
class OrbitObserver final:public galaxy_camera::NativeCamera {
public:
    bool OnAttach(App::ICameraManager*) override{return true;}
    bool OnDeattach() override{return true;}
    void Update(int,App::cViewer* viewer) override{
        const auto* star=Simulator::GetActiveStar();
        if(!viewer || !star || !star->mpSolarSystem)return;
        const auto& system=*star->mpSolarSystem;
        const auto forEachBody=[&](auto include){
            for(const auto& sun:{system.mpStar1,system.mpStar2})
                if(sun)include(sun->mPosition,sun->mfHitSphereSize);
            for(const auto& planet:system.mPlanets){
                if(!planet || !planet->mpPlanetRecord || planet->mpPlanetRecord->IsDestroyed() ||
                   planet->mpPlanetRecord->mType==Simulator::PlanetType::AsteroidBelt)continue;
                const auto* model=planet->mpVisiblePlanet?planet->mpVisiblePlanet->GetModel():nullptr;
                const float size=model?model->GetTransform().GetScale():planet->mPlanetScale;
                include(planet->GetPosition(),size);
            }
        };
        Math::Vector3 center{};
        unsigned count=0;
        forEachBody([&](const auto& position,float){
            if(std::isfinite(position.Dot(position))){center+=position;++count;}
        });
        if(!count)return;
        center=center/float(count);
        float extent=0.f;
        forEachBody([&](const auto& position,float size){
            const float span=(position-center).Length();
            if(std::isfinite(span))extent=std::max(extent,span+(std::isfinite(size)?std::max(0.f,size):0.f));
        });
        const Math::Vector3 direction{std::cos(orbitYaw)*std::cos(orbitPitch),
            std::sin(orbitYaw)*std::cos(orbitPitch),std::sin(orbitPitch)};
        const auto eye=center+direction*galaxy_stage::systemCameraDistance(extent,orbitZoom);
        viewer->SetCameraTransform(Transform().SetOffset(eye)
            .SetRotation(Math::Matrix3::LookAt(eye,center,{0,0,1})));
    }
};
class WildlifeObserver final:public galaxy_camera::NativeCamera {
public:
    bool OnAttach(App::ICameraManager*) override{return true;}
    bool OnDeattach() override{return true;}
    void Update(int,App::cViewer* viewer) override{
        if(!viewer || !wildlifeSubject)return;
        viewer->SetNearPlane(.25f);
        const auto up=wildlifeFocus.Normalized();
        const auto side=up.Cross(std::abs(up.z)>.85f?Math::Vector3{0,1,0}:Math::Vector3{0,0,1}).Normalized();
        const auto forward=up.Cross(side);
        const auto heading=side*std::cos(wildlifeYaw)+forward*std::sin(wildlifeYaw);
        const auto target=wildlifeFocus+up*1.3f;
        const auto eye=target+(heading*std::cos(wildlifePitch)+up*std::sin(wildlifePitch))*wildlifeDistance;
        viewer->SetCameraTransform(Transform().SetOffset(eye).SetRotation(Math::Matrix3::LookAt(eye,target,up)));
    }
};
class SurfaceObserver final:public galaxy_camera::NativeCamera {
public:
    bool OnAttach(App::ICameraManager*) override{return true;}
    bool OnDeattach() override{return true;}
    void Update(int,App::cViewer* viewer) override{
        if(!viewer || !surfaceFlight)return;
        const auto& flight=*surfaceFlight;
        const auto look=galaxy_camera::look(flight.forward,flight.up,flight.pitch);
        viewer->SetNearPlane(.35f);
        viewer->SetCameraTransform(Transform().SetOffset(flight.eye)
            .SetRotation(Math::Matrix3::LookAt(flight.eye,flight.eye+look,flight.up)));
    }
};
class PlanetObserver final:public galaxy_camera::NativeCamera {
public:
    bool OnAttach(App::ICameraManager*) override{return true;}
    bool OnDeattach() override{return true;}
    void Update(int,App::cViewer* viewer) override{apply(viewer);}
    static void apply(App::cViewer* viewer){
        if(!viewer || !planetOverview)return;
        const auto& overview=*planetOverview;
        const auto eye=overview.radial*overview.distance;
        viewer->SetNearPlane(.35f);
        viewer->SetCameraTransform(Transform().SetOffset(eye)
            .SetRotation(Math::Matrix3::LookAt(eye,{},overview.screenUp)));
    }
};
ModelPtr colonyOrbiter;
float orbiterRadius=0.f;
float orbitalPhase=0.f;
bool orbiterRequested=false;
void clearColonyOrbiter(){
    if(colonyOrbiter && colonyOrbiter->GetModelWorld())
        colonyOrbiter->GetModelWorld()->SetInWorld(colonyOrbiter.get(),false);
    colonyOrbiter=nullptr;
    orbiterRequested=false;
    orbiterRadius=0.f;
    orbitalPhase=0.f;
}
void stopPlanetOverview(){
    clearColonyOrbiter();
    if(!planetOverview)return;
    if(auto* manager=GameModeManager.GetCameraManager();manager && manager->GetActiveCameraID()==overviewCamera){
        if(auto* viewer=manager->GetViewer())viewer->SetNearPlane(planetOverview->nearPlane);
        manager->SetActiveCameraByID(planetOverview->previous);
    }
    planetOverview.reset();
}
void stopSurfaceFlight(){
    if(!surfaceFlight)return;
    if(auto* manager=GameModeManager.GetCameraManager();manager && manager->GetActiveCameraID()==freeCamera){
        if(auto* viewer=manager->GetViewer())viewer->SetNearPlane(surfaceFlight->nearPlane);
        manager->SetActiveCameraByID(surfaceFlight->previous);
    }
    surfaceFlight.reset();
}
void updateSurfaceFlight(const game_window::PointerInput& input,const bool* down,float dt){
    auto& camera=*surfaceFlight;
    if(input.deltaX || input.deltaY)galaxy_camera::aim(camera.forward,camera.up,camera.pitch,input.deltaX,input.deltaY);
    camera.speed=std::clamp(camera.speed*std::pow(1.22f,input.wheel),3.f,160.f);
    const auto right=camera.forward.Cross(camera.up).Normalized();
    const auto look=galaxy_camera::look(camera.forward,camera.up,camera.pitch);
    auto movement=look*float(int(down['W'])-int(down['S']))+right*float(int(down['D'])-int(down['A']))+
        camera.up*float(int(down['E'])-int(down['Q']));
    const float magnitude=movement.Length();
    if(magnitude>1.f)movement=movement/magnitude;
    const auto eye=camera.eye+movement*(camera.speed*dt*(down[VK_SHIFT]?3.f:1.f));
    const float radius=eye.Length();
    if(radius<=1.f)return;
    const auto up=eye/radius;
    camera.forward=galaxy_camera::transported(camera.forward,camera.up,up);
    camera.up=up;
    camera.eye=up*std::clamp(radius,camera.radius*1.003f,camera.radius*2.4f);
}
void stopWildlife(){
    galaxy_wildlife_view::releaseCamera();
    if(!wildlifeSubject)return;
    if(auto* manager=GameModeManager.GetCameraManager();manager && manager->GetActiveCameraID()==wildlifeCamera){
        if(auto* viewer=manager->GetViewer())viewer->SetNearPlane(previousWildlifeNear);
        manager->SetActiveCameraByID(previousWildlifeCamera);
    }
    wildlifeSubject.reset();
    previousWildlifeCamera=0;
}
template <class Subject>
Subject* findSubject(std::optional<uint32_t> wanted,const Math::Vector3& anchor,const ResourceKey& speciesKey={}){
    Subject* best=nullptr;
    float nearest=std::numeric_limits<float>::infinity();
    for(const auto& subject:Simulator::GetData<Subject>().data){
        if(!subject || (wanted && subject->mID!=*wanted))continue;
        if constexpr(std::is_same_v<Subject,Simulator::cCreatureAnimal> || std::is_same_v<Subject,Simulator::cCreatureCitizen>){
            if(subject->mbDead || (speciesKey.instanceID && subject->mSpeciesKey.WithType(TypeIDs::crt)!=speciesKey))continue;
            const auto* model=subject->GetModel();
            if(!model)continue;
            if constexpr(std::is_same_v<Subject,Simulator::cCreatureCitizen>)
                if(hiddenSettlementModels.count(subject->GetModel()))continue;
        }
        const auto point=subject->GetPosition();
        const float radius=point.Dot(point);
        if(!std::isfinite(radius) || radius<100.f)continue;
        const auto delta=point-anchor;
        const float distance=delta.Dot(delta);
        if(distance<nearest){nearest=distance;best=subject.get();}
    }
    return best;
}
Simulator::cCreatureAnimal* findNativeAnimal(uint32_t id){
    return findSubject<Simulator::cCreatureAnimal>(id,{});
}
template <class Subject>
bool focusSubject(Subject* subject,FocusKind kind,float distance){
    if(!subject)return false;
    wildlifeSubject=subject->mID;
    wildlifeFocus=subject->GetPosition();
    focusKind=kind;
    wildlifeDistance=distance;
    return true;
}
Simulator::cCreatureBase* nativeCreature(NativeSubject target){
    if(target.citizen)return findSubject<Simulator::cCreatureCitizen>(target.id,{});
    return findSubject<Simulator::cCreatureAnimal>(target.id,{});
}
std::optional<NativeSubject> pickNativeCreature(float x,float y){
    if(!borrowedSurface || liftDeadline || staffPlanet || Simulator::GetCurrentContext()!=SpaceContext::Planet)return {};
    const auto* hit=galaxy_surface::pickSurfaceModel(x,y);
    if(!hit)return {};
    const auto scan=[&](const auto& objects,bool citizen)->std::optional<NativeSubject>{
        for(const auto& candidate:objects){
            if(candidate && candidate->GetModel()==hit)return NativeSubject{candidate->mID,citizen};
        }
        return {};
    };
    if(const auto result=scan(Simulator::GetData<Simulator::cCreatureAnimal>().data,false))return result;
    return scan(Simulator::GetData<Simulator::cCreatureCitizen>().data,true);
}
bool startWildlife(bool settlement,const ResourceKey& speciesKey){
    auto* camera=GameModeManager.GetCameraManager();
    auto* nouns=Simulator::cGameNounManager::Get();
    auto* viewer=camera?camera->GetViewer():nullptr;
    if(!viewer || !nouns)return false;
    const auto dims=viewer->GetViewport();
    Math::Vector3 eye{},ray{};
    if(!viewer->GetCameraToPoint(float(dims.Width)*.5f,float(dims.Height)*.5f,eye,ray))return false;
    const bool hadSubject=wildlifeSubject.has_value();
    const auto* record=Simulator::GetActivePlanetRecord();
    const bool developed=record && record->mTechLevel>=Simulator::TechLevel::City;
    const auto citizen=[&]{return focusSubject(findSubject<Simulator::cCreatureCitizen>({},eye),FocusKind::Citizen,26.f);};
    const auto nest=[&]{
        for(const auto& herd:Simulator::GetData<Simulator::cHerd>().data){
            if(!herd || herd->mbExtinction || herd->mHerd.empty())continue;
            if(speciesKey.instanceID){
                if(!galaxy_native_herds::matches(*herd,speciesKey))continue;
                for(const auto& member:herd->mHerd)
                    if(member && focusSubject(findSubject<Simulator::cCreatureAnimal>(member->mID,eye),
                                                FocusKind::Animal,26.f))return true;
            }
            if(herd->mpNest && focusSubject(herd->mpNest.get(),FocusKind::Nest,32.f))return true;
        }
        return false;
    };
    const bool found=speciesKey.instanceID?
        (nest() || focusSubject(findSubject<Simulator::cCreatureAnimal>({},eye,speciesKey),FocusKind::Animal,26.f)):
        settlement?
        (developed && focusSubject(findSubject<Simulator::cCity>({},eye),FocusKind::City,68.f)) ||
        focusSubject(findSubject<Simulator::cTribe>({},eye),FocusKind::Tribe,48.f):
        focusSubject(findSubject<Simulator::cCreatureAnimal>({},eye),FocusKind::Animal,26.f) || nest() || citizen();
    if(!found)return false;
    galaxy_wildlife_view::releaseCamera();
    stopPlanetOverview();
    stopSurfaceFlight();
    galaxy_surface::releaseCamera();
    wildlifeYaw=.7f;wildlifePitch=settlement?.95f:.64f;
    if(!hadSubject){
        previousWildlifeCamera=camera->GetActiveCameraID();
        previousWildlifeNear=viewer->GetNearPlane();
    }
    if(spore_sdk::activateObserver<WildlifeObserver>(camera,wildlifeCamera,u"Galaxy Wildlife Observer"))return true;
    stopWildlife();
    return false;
}
void updateWildlife(const game_window::PointerInput& input,float dt){
    if(!wildlifeSubject)return;
    std::optional<Math::Vector3> target;
    const auto track=[&](auto* subject){
        if(subject)target=subject->GetPosition();
    };
    switch(focusKind){
    case FocusKind::Animal:track(findSubject<Simulator::cCreatureAnimal>(wildlifeSubject,wildlifeFocus));break;
    case FocusKind::Citizen:track(findSubject<Simulator::cCreatureCitizen>(wildlifeSubject,wildlifeFocus));break;
    case FocusKind::Tribe:track(findSubject<Simulator::cTribe>(wildlifeSubject,wildlifeFocus));break;
    case FocusKind::City:track(findSubject<Simulator::cCity>(wildlifeSubject,wildlifeFocus));break;
    case FocusKind::Nest:track(findSubject<Simulator::cNest>(wildlifeSubject,wildlifeFocus));break;
    }
    if(!target){stopWildlife();notice=L"Объект ушёл из поля зрения.";return;}
    wildlifeFocus+=(*target-wildlifeFocus)*std::min(1.f,dt*6.f);
    wildlifeYaw-=input.deltaX*.006f;
    wildlifePitch=std::clamp(wildlifePitch+input.deltaY*.005f,.33f,1.32f);
    wildlifeDistance=galaxy_stage::wildlifeZoom(wildlifeDistance,input.wheel);
}
void restoreOrbitCamera(){
    auto* manager=GameModeManager.GetCameraManager();
    if(previousOrbitCamera && manager && manager->GetActiveCameraID()==orbitCamera &&
       !spore_sdk::activateCamera(*manager,*previousOrbitCamera))trace("atlas-orbit-restore-unavailable");
    previousOrbitCamera.reset();
}
bool setOrbitCamera(){
    auto* manager=GameModeManager.GetCameraManager();
    if(!manager)return false;
    const auto current=manager->GetActiveCameraID();
    if(current==orbitCamera)return true;
    if(!spore_sdk::activateObserver<OrbitObserver>(manager,orbitCamera,u"Galaxy System Observer"))return false;
    previousOrbitCamera=current;
    return true;
}
void restoreUfo(){
    if(hiddenShip && shipModels && wasVisible){
        shipModels->SetInWorld(hiddenShip.get(),true);
        shipModels->SetEffectsRunning(hiddenShip.get(),true,true);
    }
    hiddenShip=nullptr;shipModels=nullptr;wasVisible=false;
}
std::optional<uint32_t> pickPlanet(float x,float y){
    if(viewingColony || Simulator::GetCurrentContext()!=SpaceContext::SolarSystem)return {};
    auto* manager=GameModeManager.GetCameraManager();
    auto* viewer=manager?manager->GetViewer():nullptr;
    auto* star=Simulator::GetActiveStar();
    Math::Vector3 eye,ray;
    if(!viewer || !star || !star->mpSolarSystem || !viewer->GetCameraToPoint(x,y,eye,ray))return {};
    std::optional<uint32_t> hit;
    float nearest=std::numeric_limits<float>::max();
    for(const auto& planet:star->mpSolarSystem->mPlanets){
        if(!planet || !planet->mpPlanetRecord || !planet->mpVisiblePlanet)continue;
        const auto id=planet->mpPlanetRecord->mKey.internalValue;
        const auto delta=planet->GetPosition()-eye;
        const auto* model=planet->mpVisiblePlanet->GetModel();
        const float radius=planet->mpSolarHitSphere?planet->mpSolarHitSphere->mRadius:
            model?model->GetTransform().GetScale():planet->mPlanetScale;
        const float length=delta.Dot(ray),size=radius*1.2f;
        const auto off=delta-ray*length;
        if(length>0.f && length<nearest && off.Dot(off)<=size*size &&
           std::any_of(worlds.begin(),worlds.end(),[id](const auto& world){return world.id==id;})){
            hit=id;nearest=length;
        }
    }
    return hit;
}
void trace(const char* event){
    if(folder.empty())return;
    std::ofstream out(folder/L"galaxy-atlas.tsv",std::ios::app);
    out<<GetTickCount64()<<'\t'<<event<<'\n';
}
void stopPopulationView(){
    galaxy_surface::exit();
    populationView=false;
    populationUnavailable.reset();
    observedSpecies={};
    reportedCreatureFrame=false;
}
Terrain::ITerrain* activeTerrain(){
    const auto* planet=Simulator::cPlanetModel::Get();
    if(!planet)return nullptr;
    return planet->mpTerrain?planet->mpTerrain.get():planet->mpSphere.get();
}
bool beginSurfaceFlight(){
    auto* manager=GameModeManager.GetCameraManager();
    auto* viewer=manager?manager->GetViewer():nullptr;
    auto* terrain=activeTerrain();
    const auto* map=terrain?terrain->GetTerrainMapSet():nullptr;
    if(!viewer || !map || map->mPlanetRadius<=1.f)return false;
    const auto viewport=viewer->GetViewport();
    Math::Vector3 eye,look;
    if(!viewer->GetCameraToPoint(float(viewport.Width)*.5f,float(viewport.Height)*.5f,eye,look) ||
       !std::isfinite(eye.Length()) || eye.Length()<=1.f)return false;
    const auto up=eye.Normalized();
    auto forward=look-up*look.Dot(up);
    if(forward.Dot(forward)<.001f)forward=up.Cross(std::abs(up.z)>.85f?Math::Vector3{0,1,0}:Math::Vector3{0,0,1});
    float pitch=std::asin(std::clamp(look.Dot(up),-.99f,.99f));
    if(planetOverview){
        forward=planetOverview->screenUp;
        eye=up*std::min(eye.Length(),map->mPlanetRadius*1.18f);
        pitch=-.24f;
    }
    stopPlanetOverview();
    stopWildlife();
    galaxy_surface::releaseCamera();
    surfaceFlight=SurfaceFlight{eye,up,forward.Normalized(),pitch,
        25.f,map->mPlanetRadius,viewer->GetNearPlane(),manager->GetActiveCameraID()};
    if(spore_sdk::activateObserver<SurfaceObserver>(manager,freeCamera,u"Galaxy Surface Free Camera"))return true;
    surfaceFlight.reset();
    return false;
}
bool updatePlanetOverview(const game_window::PointerInput& input,bool fromLanding){
    if(liftDeadline || (landingTarget && !fromLanding) || surfaceFlight || wildlifeSubject ||
       galaxy_surface::cameraActive() || galaxy_wildlife_view::cameraActive()){
        stopPlanetOverview();
        return false;
    }
    auto* manager=GameModeManager.GetCameraManager();
    auto* viewer=manager?manager->GetViewer():nullptr;
    if(!viewer)return false;
    const bool starting=!planetOverview || manager->GetActiveCameraID()!=overviewCamera;
    if(starting){
        auto* terrain=activeTerrain();
        const auto* map=terrain?terrain->GetTerrainMapSet():nullptr;
        if(!map || !std::isfinite(map->mPlanetRadius) || map->mPlanetRadius<=1.f)return false;
        const float radius=map->mPlanetRadius;
        Math::Vector3 eye=Math::Vector3{.82f,.47f,.33f}.Normalized()*(radius*2.15f);
        if(!fromLanding){
            const auto viewport=viewer->GetViewport();
            Math::Vector3 look;
            if(!viewer->GetCameraToPoint(float(viewport.Width)*.5f,float(viewport.Height)*.5f,eye,look) ||
               !std::isfinite(eye.Length()) || eye.Length()<=1.f)return false;
        }
        const auto radial=eye.Normalized();
        const Math::Vector3 pole=std::abs(radial.z)>.98f?Math::Vector3{0,1,0}:Math::Vector3{0,0,1};
        planetOverview=PlanetOverview{radial,(pole-radial*pole.Dot(radial)).Normalized(),radius,
            std::clamp(eye.Length(),radius*2.15f,radius*4.5f),viewer->GetNearPlane(),manager->GetActiveCameraID()};
        if(!spore_sdk::activateObserver<PlanetObserver>(manager,overviewCamera,u"Galaxy Planet Overview")){planetOverview.reset();return false;}
        trace("atlas-planet-overview-started");
    }
    auto& overview=*planetOverview;
    if(input.deltaX || input.deltaY)
        galaxy_camera::orbit(overview.radial,overview.screenUp,input.deltaX,input.deltaY);
    if(input.wheel)
        overview.distance=std::clamp(overview.distance*std::pow(.88f,input.wheel),
            overview.radius*1.16f,overview.radius*4.5f);
    if(starting)PlanetObserver::apply(viewer);
    return starting;
}
void updateColonyOrbiter(float dt){
    const auto entry=selected?worldsByPlanetId.find(*selected):worldsByPlanetId.end();
    if(!planetOverview || entry==worldsByPlanetId.end() || !entry->second.population.count ||
       entry->second.destroyed || entry->second.lineage.stage!=evolution::Stage::Space){
        if(orbiterRequested)clearColonyOrbiter();
        return;
    }
    if(!shipModels)return;
    if(!orbiterRequested){
        orbiterRequested=true;
        constexpr uint32_t longTail=0xbef6797b;
        colonyOrbiter=shipModels->CreateModel(longTail,GroupIDs::UfoModels);
        if(!colonyOrbiter)return;
        shipModels->StallUntilLoaded(colonyOrbiter.get());
        const auto& bounds=shipModels->GetBoundingBox(colonyOrbiter.get());
        orbiterRadius=(bounds.upper-bounds.GetCenter()).Length();
        if(!std::isfinite(orbiterRadius) || orbiterRadius<=.001f){clearColonyOrbiter();orbiterRequested=true;return;}
        trace("atlas-colony-orbiter-loaded");
    }
    if(!colonyOrbiter)return;
    if(playing && overlay==season_view::UniverseOverlay::None)orbitalPhase+=dt*.19f;
    const float radius=planetOverview->radius;
    const Math::Vector3 radial{std::cos(orbitalPhase),.8f*std::sin(orbitalPhase),.6f*std::sin(orbitalPhase)};
    const auto position=radial*(radius*1.25f);
    colonyOrbiter->SetTransform(Transform().SetOffset(position).SetScale(radius*.048f/orbiterRadius));
    shipModels->SetInWorld(colonyOrbiter.get(),true);
}
void releasePresentation(){
    if(hudLease){
        constexpr int layer=int(Graphics::LayerIndices::UI);
        if(!Renderer.Layer(layer))Renderer.RegisterLayer(hudLease.get(),layer,hudFlags);
        hudLease=nullptr;
    }
    restoreUfo();
}
void takePresentation(){
    constexpr int layer=int(Graphics::LayerIndices::UI);
    if(auto current=Renderer.Layer(layer)){
        hudLease=current;hudFlags=0;
        for(int i=0;i<Renderer.NumLayers();++i){
            const auto& slot=Renderer.LayerInfoAtIndex(i);
            if(slot.mIndex==layer){hudFlags=slot.mFlags;break;}
        }
        Renderer.UnregisterLayer(layer);
    }
    auto* ufo=Simulator::cSimulatorPlayerUFO::Get();
    auto* ship=ufo?ufo->GetUFO():nullptr;
    auto* model=ship?ship->GetModel():nullptr;
    if(model && model!=hiddenShip.get()){
        restoreUfo();
        hiddenShip=model;shipModels=ship->GetModelWorld();wasVisible=model->IsVisible();
        if(shipModels)shipModels->SetEffectsRunning(model,false,true);
    }
    if(hiddenShip && shipModels && hiddenShip->IsVisible()){
        shipModels->SetEffectsRunning(hiddenShip.get(),false,true);
        shipModels->SetInWorld(hiddenShip.get(),false);
    }
}
void closeHistory(){
    takePresentation();
    native_menu::closeHistory();
    historyReady=historyClosePressed=false;
    historyDeadline=0;
    overlay=season_view::UniverseOverlay::None;
    trace("atlas-native-history-closed");
}
bool focusingCreature(){return wildlifeSubject && (focusKind==FocusKind::Animal || focusKind==FocusKind::Citizen || focusKind==FocusKind::Nest); }

void registerCameras(){
    if(auto* manager=GameModeManager.GetCameraManager()){
        manager->PutCamera(orbitCamera,new OrbitObserver(),u"Galaxy System Observer");
        manager->PutCamera(wildlifeCamera,new WildlifeObserver(),u"Galaxy Wildlife Observer");
        manager->PutCamera(freeCamera,new SurfaceObserver(),u"Galaxy Surface Free Camera");
        manager->PutCamera(overviewCamera,new PlanetObserver(),u"Galaxy Planet Overview");
    }
}
}
