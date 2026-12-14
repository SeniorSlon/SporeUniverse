#include "../src/native_solar_entry.h"
#include "../src/native_solar_mission.h"
#include "../src/living_stage.h"
#include "../src/living_campaign.h"
#include "../src/galaxy_stage.h"
#include <cassert>
#include <cmath>

using native_solar::Handoff;
using native_solar::LaunchAction;
using native_solar::LaunchView;

int main(){
    using native_solar::SteveAnswer;
    using native_solar::StevePage;
    auto conversation=StevePage::Arrival;
    assert(native_solar::answerSteve(conversation,true,false,false,false)==SteveAnswer::Stay);
    assert(conversation==StevePage::Offer);
    assert(native_solar::answerSteve(conversation,true,false,false,false)==SteveAnswer::Stay);
    assert(native_solar::answerSteve(conversation,false,true,false,false)==SteveAnswer::Stay);
    assert(conversation==StevePage::Worlds);
    assert(native_solar::answerSteve(conversation,true,false,false,false)==SteveAnswer::Stay);
    assert(native_solar::answerSteve(conversation,true,false,false,false)==SteveAnswer::Accept);
    assert(native_solar::answerSteve(conversation,false,false,false,true)==SteveAnswer::Refuse);
    conversation=StevePage::Choice;
    assert(native_solar::answerSteve(conversation,false,false,true,false)==SteveAnswer::Stay);
    assert(conversation==StevePage::Body);
    assert(native_solar::answerSteve(conversation,true,false,false,false)==SteveAnswer::Stay);
    assert(conversation==StevePage::Choice);
    for(auto page:{StevePage::Arrival,StevePage::Offer,StevePage::Choice,StevePage::Worlds,StevePage::Body}){
        auto current=page;
        assert(native_solar::answerSteve(current,false,false,false,false)==SteveAnswer::Stay);
        assert(current==page);
        assert(native_solar::answerSteve(current,true,false,false,true)==SteveAnswer::Refuse);
        assert(current==page);
    }
    using namespace galaxy_stage;
    assert(navigation(View::System,true,true,true)==Destination::Surface);
    assert(navigation(View::System,true,false,true)==Destination::None);
    assert(navigation(View::System,true,true,false)==Destination::None);
    assert(navigation(View::Surface,false,true,true)==Destination::System);
    assert(navigation(View::System,false,true,true)==Destination::Galaxy);
    assert(navigation(View::Galaxy,false,true,true)==Destination::System);
    assert(visibleAnimals(0)==0 && visibleAnimals(2)==2 && visibleAnimals(100)==5);
    for(bool eyes:{false,true}){
        using namespace living_campaign;
        Campaign campaign;
        assert(!campaign.act(Action::Organ,0,eyes));
        assert(campaign.start(eyes?1:0));
        assert(!campaign.act(Action::Organ,0,eyes));
        assert(campaign.tick(campaign.duration())==Result::Retry);
        assert(campaign.completed()==0);
        float active=0.f;
        unsigned actions=0;
        while(campaign.completed()<totalLegs){
            if(campaign.needsEvolution()){
                assert(!campaign.start(0));
                assert(campaign.evolve() && !campaign.evolve());
            }
            assert(campaign.start(campaign.safeLane(eyes)));
            assert(campaign.tick(campaign.duration()*.40f)==Result::Flying);
            const auto command=campaign.requiredAction(eyes);
            if(command==Action::Bank)
                assert(!campaign.act(command,1-campaign.safeLane(eyes),eyes));
            assert(campaign.act(command,campaign.safeLane(eyes),eyes));
            assert(!campaign.act(command,campaign.safeLane(eyes),eyes));
            ++actions;active+=campaign.duration();
            const auto result=campaign.tick(campaign.duration());
            assert(result==Result::Arrival || result==Result::Complete);
        }
        assert(actions==totalLegs && active>=720.f && active<=810.f);
        assert(!campaign.start(0) && !campaign.restore(totalLegs+1,false));
        assert(campaign.restore(evolutionAt,false) && campaign.needsEvolution());
        assert(!campaign.restore(evolutionAt+1,false));
    }
    for(auto organ:{living_stage::Organ::Eyes,living_stage::Organ::Membrane}){
        using namespace living_stage;
        Stage opening;
        assert(opening.beginEvolution() && opening.beat()==Beat::FirstOrgan);
        assert(!opening.arrivedAtBeacon() && !opening.reply() && !opening.finishRescue());
        assert(!opening.beginEvolution() && !opening.grow(Organ::None));
        assert(opening.grow(organ) && opening.beat()==Beat::Beacon && opening.organ()==organ);
        Stage continued;
        assert(!continued.resume(Beat::Beacon,organ,1,0));
        assert(continued.resume(Beat::Beacon,organ,0,0));
        assert(!continued.beginEvolution());
        assert(continued.arrivedAtBeacon() && continued.reply() && continued.beat()==Beat::Escort);
        assert(!continued.grow(Organ::Eyes));
    }
    for(auto organ:{living_stage::Organ::Eyes,living_stage::Organ::Membrane}){
        using namespace living_stage;
        Stage stage;
        assert(!stage.grow(organ) && !stage.reply());
        assert(stage.arrivedAtBeacon() && stage.reply() && stage.grow(organ));
        assert(!stage.grow(Organ::Eyes));
        assert(!stage.depart(0));
        for(unsigned pass=0;pass<2;++pass){
            assert(stage.passage()==Passage(pass));
            assert(!stage.complete(true));
            assert(!stage.start(Route::Shelter));
            assert(!stage.ability(false));
            assert(stage.ability(true));
            if(organ==Organ::Eyes){
                assert(stage.order(Route::Direct)==Order::WaitForOpening);
                stage.tick(encounters[pass].period*encounters[pass].openStart*.51f);
            }else{
                stage.tick(.83f);
                assert(stage.order(Route::Direct)==Order::ShieldTooShort);
            }
            const auto route=organ==Organ::Eyes?Route::Direct:Route::Shelter;
            assert(stage.start(route) && !stage.start(route));
            if(organ==Organ::Eyes)assert(stage.divert(Route::Shelter,stage.flightTime(Route::Shelter)));
            assert(!stage.complete(false));
            // The native camera has arrived while the independently accumulated countdown still has time.
            stage.tick(stage.flightTime(Route::Shelter)-.001f);
            assert(stage.complete(true));
        }
        assert(stage.beat()==Beat::Intercept && stage.workIndex()==0);
        assert(!stage.complete(true) && !stage.finishRescue());
        assert(stage.track(false,true,8.f)==Work::Waiting && stage.workProgress()==0.f);
        if(organ==Organ::Eyes){
            assert(stage.revealSignal() && stage.signalVisible());
        }else assert(!stage.revealSignal() && stage.signalVisible());
        assert(stage.track(true,true,1.f)==Work::Waiting);
        assert(stage.track(false,true,1.f)==Work::Waiting && stage.workProgress()==0.f);
        for(unsigned step=0;stage.beat()==Beat::Intercept;++step){
            assert(step<4 && stage.workIndex()==step);
            stage.revealSignal();
            assert(stage.track(true,true,stage.workTime())!=Work::Waiting);
        }
        assert(stage.beat()==Beat::Adapt && stage.upgrade() && !stage.upgrade());
        assert(stage.beat()==Beat::Transfer);
        for(unsigned step=0;stage.beat()==Beat::Transfer;++step){
            assert(step<4 && stage.workIndex()==step);
            stage.revealSignal();
            assert(stage.track(true,true,stage.workTime())!=Work::Waiting);
            if(stage.beat()==Beat::Transfer)assert(stage.signalVisible());
        }
        assert(stage.beat()==Beat::Independence && stage.finishRescue());
        assert(stage.beat()==Beat::Farewell);
        assert(!stage.complete(true));
        stage.openChart();
        assert(!stage.depart(2) && stage.depart(1));
        stage.transferFailed();
        assert(stage.beat()==Beat::Chart);
        stage.cancelChart();
        assert(stage.beat()==Beat::Farewell);
        stage.openChart();
        assert(stage.depart(0) && stage.transferArrived());
        assert(stage.targetStar()==0 && stage.organ()==organ);
        assert(stage.settle());
        assert(stage.resume(Beat::Escort,organ,2,0) && stage.beat()==Beat::Intercept);
        assert(stage.resume(Beat::Transfer,organ,2,0,2) && stage.workIndex()==2);
        assert(!stage.resume(Beat::Transfer,organ,2,0,99));
        assert(!stage.resume(Beat::Crossing,organ,2,0) && stage.beat()==Beat::Transfer);
        assert(!stage.resume(Beat::Escort,organ,99,0));
    }
    Handoff entry;
    assert(entry.step(0,LaunchView::System,false)==LaunchAction::None);
    entry.arm(100);
    assert(entry.step(120,LaunchView::Chooser,false)==LaunchAction::None);
    assert(entry.step(800,LaunchView::Gallery,false)==LaunchAction::None);
    assert(entry.step(1800,LaunchView::Loading,false)==LaunchAction::None);
    assert(entry.step(2400,LaunchView::Surface,false)==LaunchAction::None);
    assert(entry.step(3100,LaunchView::Surface,false)==LaunchAction::ZoomOut);
    assert(entry.step(3200,LaunchView::Surface,false)==LaunchAction::None);
    assert(entry.step(4100,LaunchView::System,false)==LaunchAction::Enter);
    assert(entry.step(4200,LaunchView::System,false)==LaunchAction::None);

    entry.arm(5000);
    assert(entry.step(5200,LaunchView::Chooser,true)==LaunchAction::Cancelled);
    assert(entry.step(7100,LaunchView::System,false)==LaunchAction::None);
    entry.arm(8000);
    assert(entry.step(11400,LaunchView::Gallery,false)==LaunchAction::Cancelled);
    assert(entry.step(12000,LaunchView::System,false)==LaunchAction::None);
    entry.arm(12100);
    assert(entry.step(12500,LaunchView::OtherStage,false)==LaunchAction::Cancelled);

    entry.arm(13000);
    assert(entry.step(14000,LaunchView::System,false)==LaunchAction::Enter);
    assert(entry.step(14100,LaunchView::System,false)==LaunchAction::None);
    assert(entry.step(14700,LaunchView::System,false)==LaunchAction::Enter);
    assert(entry.step(26000,LaunchView::System,false)==LaunchAction::Cancelled);

    entry.arm(27000);
    assert(entry.step(28100,LaunchView::Wheel,false)==LaunchAction::None);
    assert(entry.step(28200,LaunchView::Wheel,false)==LaunchAction::None);
    assert(entry.step(28600,LaunchView::Wheel,false)==LaunchAction::None);
    assert(entry.step(29100,LaunchView::Chooser,false)==LaunchAction::None);
    assert(entry.step(30000,LaunchView::System,false)==LaunchAction::Enter);
    entry.cancel();
    assert(entry.step(30800,LaunchView::System,false)==LaunchAction::None);

    entry.arm(31000);
    assert(entry.step(32300,LaunchView::Wheel,false)==LaunchAction::None);
    assert(entry.step(32400,LaunchView::Wheel,true)==LaunchAction::Cancelled);
    assert(entry.step(34800,LaunchView::System,false)==LaunchAction::None);

    entry.arm(35000);
    assert(entry.step(35100,LaunchView::Surface,false)==LaunchAction::None);
    for(const auto now:{36000,37100,38200,39300})
        assert(entry.step(now,LaunchView::Surface,false)==LaunchAction::ZoomOut);
    assert(entry.step(40200,LaunchView::System,false)==LaunchAction::Enter);
    entry.arm(50000);
    entry.waitForPlayer(70000);
    assert(entry.step(71000,LaunchView::Surface,false)==LaunchAction::None);
    entry.waitForPlayer(900000);
    entry.continueAfterPlayer(900100);
    assert(entry.step(900100,LaunchView::Surface,false)==LaunchAction::None);
    assert(entry.step(900900,LaunchView::Surface,false)==LaunchAction::ZoomOut);
    assert(entry.step(901500,LaunchView::System,false)==LaunchAction::Enter);

    using native_solar::Opening;
    using native_solar::OpeningBeat;
    using native_solar::Passage;
    using native_solar::SolarJourney;

    Opening opening;
    opening.advance();
    assert(opening.beat()==OpeningBeat::Idle);
    opening.begin();
    opening.advance();
    assert(opening.ready() && opening.beat()==OpeningBeat::Contact);
    assert(!opening.ready());
    opening.advance();
    assert(opening.beat()==OpeningBeat::Seed);
    opening.advance();
    assert(opening.beat()==OpeningBeat::Awakening);
    opening.advance();
    assert(opening.beat()==OpeningBeat::Idle);
    assert(!opening.ready());
    opening.begin();
    assert(opening.beat()==OpeningBeat::Core && !opening.ready());
    opening.advance();
    opening.fail();
    opening.advance();
    assert(opening.beat()==OpeningBeat::Failed);
    opening.clear();
    assert(opening.beat()==OpeningBeat::Idle);

    using native_solar::spaceLaunchView;
    assert(spaceLaunchView(LaunchView::System,true,false)==LaunchView::System);
    assert(spaceLaunchView(LaunchView::Surface,true,false)==LaunchView::Loading);
    assert(spaceLaunchView(LaunchView::Surface,true,true)==LaunchView::Surface);
    assert(spaceLaunchView(LaunchView::Surface,false,false)==LaunchView::Surface);
    assert(!native_solar::stalledGalaxyLoad(true,LaunchView::Loading,44999));
    assert(native_solar::stalledGalaxyLoad(true,LaunchView::Loading,45000));
    assert(!native_solar::stalledGalaxyLoad(false,LaunchView::Loading,45000));
    assert(!native_solar::stalledGalaxyLoad(true,LaunchView::Chooser,45000));

    SolarJourney journey;
    assert(journey.passage()==Passage::ApproachWind);
    journey.reach(false);
    assert(journey.passage()==Passage::ApproachWind);
    journey.reach(true);
    assert(journey.passage()==Passage::ThroughWind);
    journey.reach(true);
    assert(journey.passage()==Passage::ThroughWind);
    journey.reach(true,true);
    assert(journey.gate()==1);
    journey.reach(true,true);
    assert(journey.gate()==1);
    journey.reach(true,false);
    assert(journey.gate()==2);
    journey.reach(true,true);
    assert(journey.passage()==Passage::ApproachMoon);
    assert(!journey.captureOrbit(2.f,.1f));
    assert(!journey.captureOrbit(1.1f,1.f));
    assert(journey.captureOrbit(1.1f,.1f));
    assert(!journey.releaseOrbit(.5f));
    assert(journey.releaseOrbit(.95f));
    assert(journey.passage()==Passage::Debris);
    journey.reach(true);
    assert(journey.passage()==Passage::Debris);
    journey.reach(true,true);
    assert(journey.gate()==1);
    journey.reach(false,false);
    assert(journey.gate()==1);
    journey.reach(true,false);
    assert(journey.gate()==2);
    journey.reach(true,true);
    assert(journey.passage()==Passage::Intercept);

    SolarJourney wide;
    wide.reach(true);
    wide.reach(true,true);
    wide.reach(true,false);
    wide.reach(true,true);
    assert(wide.takeWideRoute());
    assert(!wide.takeWideRoute());
    wide.reach(true);
    assert(wide.passage()==Passage::WideExit);
    wide.reach(true);
    assert(wide.passage()==Passage::Debris);

    assert(SolarJourney::cruiseMultiplier(Passage::ApproachWind,.7f,false)==1.f);
    assert(SolarJourney::cruiseMultiplier(Passage::ThroughWind,.7f,true)==1.f);
    assert(SolarJourney::cruiseMultiplier(Passage::Orbit,.7f,true)==1.f);
    assert(SolarJourney::cruiseMultiplier(Passage::Debris,.19f,true)==1.f);
    assert(SolarJourney::cruiseMultiplier(Passage::Intercept,.38f,true)>1.f);
    assert(SolarJourney::cruiseMultiplier(Passage::Intercept,.7f,true)>=3.f);
    const auto forward=native_solar::cameraForward(0.f,0.f,.19f);
    const auto turned=native_solar::cameraForward(1.5707963f,0.f,.19f);
    assert(forward[0]>.99f && std::abs(forward[1])<.001f);
    assert(turned[1]>.99f && std::abs(turned[0])<.001f);
    assert(native_solar::cameraForward(0.f,.55f,.19f)[2]<-.4f);
    assert(native_solar::cameraForward(0.f,-.55f,.19f)[2]>.4f);
    assert(SolarJourney::flightMultiplier(Passage::Debris,.18f,true,false,false)>1.f);
    assert(SolarJourney::flightMultiplier(Passage::Debris,.18f,true,true,true)==1.f);
    assert(SolarJourney::flightMultiplier(Passage::ThroughWind,.7f,true,true,false)>1.f);
    assert(SolarJourney::flightMultiplier(Passage::Intercept,.7f,true,false,false)<2.f);
    assert(SolarJourney::flightMultiplier(Passage::Intercept,.7f,true,true,false)>=3.f);
    assert(SolarJourney::flightMultiplier(Passage::Orbit,.7f,true,true,false)==1.f);
    assert(native_solar::steeringBlend(.25f,true,true)>.95f);
    assert(native_solar::steeringBlend(.25f,false,true)<.4f);

    using native_solar::Echo;
    native_solar::DistressEcho echo;
    echo.update(Passage::Debris,.5f,.01f,true);
    assert(echo.state()==Echo::Dormant);
    echo.update(Passage::Intercept,.88f,.05f,true);
    assert(echo.state()==Echo::Dormant);
    echo.update(Passage::Intercept,.62f,.29f,false);
    assert(echo.state()==Echo::Offered);
    echo.update(Passage::Intercept,.57f,.29f,true);
    assert(echo.state()==Echo::Tracking);
    echo.update(Passage::Intercept,.30f,.28f,true);
    assert(echo.state()==Echo::Skipped);
    echo.update(Passage::Intercept,.55f,.01f,true);
    assert(echo.state()==Echo::Skipped);

    native_solar::DistressEcho recovered;
    recovered.update(Passage::Intercept,.60f,.27f,true);
    recovered.update(Passage::Intercept,.49f,.08f,false);
    assert(recovered.state()==Echo::Tracking);
    recovered.update(Passage::Intercept,.46f,.03f,false);
    assert(recovered.state()==Echo::Recovered);
    recovered.update(Passage::Intercept,.15f,.23f,true);
    assert(recovered.state()==Echo::Recovered);

    native_solar::Rendezvous aided,unaided;
    for(int i=0;i<31;++i){
        aided.update(.65f,0.f,true,.1f,true);
        unaided.update(.65f,0.f,true,.1f);
    }
    assert(aided.complete() && !unaided.complete());

    native_solar::Rendezvous rescue;
    rescue.update(1.2f,0.f,true,1.f);
    rescue.update(.65f,.8f,true,1.f);
    rescue.update(.15f,0.f,true,1.f);
    assert(rescue.progress()==0.f);
    rescue.update(.65f,0.f,true,.7f);
    assert(rescue.progress()>0.f && !rescue.complete());
    rescue.update(.65f,0.f,false,1.f);
    assert(rescue.progress()==0.f);
    for(int i=0;i<80 && !rescue.complete();++i)rescue.update(.65f,0.f,true,.1f);
    assert(rescue.complete());
    rescue.update(2.f,1.f,false,1.f);
    assert(rescue.complete());
}
