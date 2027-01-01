#include "../src/stage_render.h"
#include "../src/native_menu.h"
#include "../src/native_solar_entry.h"
#include "../src/steve_dialogue.h"
#include "../src/native_solar_mission.h"
#include "../src/living_stage.h"
#include "../src/living_campaign.h"
#include "../src/galaxy_stage.h"
#include <cassert>
#include <cmath>

static void testCoreComposition(){
    for(float width:{720.f,960.f,1280.f}){
        constexpr float height=540.f;
        const auto frame=native_solar::coreComposition(width,height);
        assert(frame.shipRadius>height*.116f);
        assert(frame.shipX>frame.shipRadius);
        assert(frame.shipX+frame.shipRadius<frame.steveX-frame.steveRadius);
        assert(frame.steveX+frame.steveRadius<width);
        // Long Tail's nose lies on local -Y, so +Y must project left.
        assert(frame.shipAxisX<0.f);
    }
}

using native_solar::Handoff;
using native_solar::LaunchAction;
using native_solar::LaunchView;

static void testSteveDialogue(){
    using namespace native_solar;
    SteveDialogue d;
    for(int i=0;i<3;++i)
        assert(d.input(-1,true,false,false,false)==SteveAnswer::Stay && d.page==StevePage::Arrival);
    d.visible=true;
    assert(d.input(-1,true,false,false,false)==SteveAnswer::Stay && d.page==StevePage::Offer);
    assert(!d.visible);
    assert(d.input(-1,true,false,false,false)==SteveAnswer::Stay && d.page==StevePage::Offer);
    d={};
    auto click=[&](int index){
        d.visible=true;
        const auto r=steveRect(d.view.choice,index);
        const int target=steveHit(d.view.choice,r.x+r.w/2.f,r.y+r.h/2.f);
        assert(target==index);
        d.pointer(target,true,true,false);
        assert(d.view.pressed==index);
        return d.input(d.pointer(target,false,false,true),false,false,false,false);
    };
    const auto first=steveRect(true,0);
    assert(steveHit(false,0,0)==-1 && steveHit(true,600,float(first.y+first.h))==-1);
    // A double click on Continue must never select an answer on the next page.
    const auto next=steveRect(false,0);
    assert(steveRect(true,3).y+steveRect(true,3).h<=next.y);
    assert(click(0)==SteveAnswer::Stay && d.page==StevePage::Offer);
    assert(click(0)==SteveAnswer::Stay && d.view.choice);
    for(int i=0;i<4;++i){
        auto r=steveRect(true,i);
        assert(r.x>=0 && r.x+r.w<=1200 && r.y+r.h<=680);
        assert(steveHit(true,float(r.x+r.w),float(r.y))==-1);
    }
    d.pointer(2,true,true,false);
    assert(d.pointer(3,false,false,true)==-1);
    assert(d.pointer(2,false,false,true)==-1);
    assert(click(0)==SteveAnswer::Stay && d.page==StevePage::Worlds);
    assert(d.view.worldsAsked && !d.view.bodyAsked && !d.view.choice);
    assert(click(0)==SteveAnswer::Stay && d.view.choice);
    assert(click(0)==SteveAnswer::Stay && d.page==StevePage::Worlds);
    d.visible=true;
    d.input(-1,true,false,false,false);
    d.visible=true;
    d.pointer(2,true,true,false);
    d.input(-1,false,false,true,false);
    assert(d.page==StevePage::Body && d.view.bodyAsked);
    assert(d.pointer(0,false,false,true)==-1);
    assert(click(0)==SteveAnswer::Stay && d.view.choice);
    assert(click(2)==SteveAnswer::Accept);
    assert(click(3)==SteveAnswer::Refuse);
    d=SteveDialogue{};
    assert(!d.view.worldsAsked && !d.view.bodyAsked && d.page==StevePage::Arrival);
}

#include "../src/transition_policy.h"
static void testTransition(){
 using namespace transition_frame;
 assert(!canLaunch(false,499) && canLaunch(false,500) && canLaunch(true,0));
 ApproachClock clock;
 assert(clock.sample(100)==0);
 assert(clock.sample(133)==33);
 assert(clock.sample(5133)==83);
 assert(clock.sample(5133)==83);
 assert(clock.sample(5149)==99);
 clock={};
 assert(clock.sample(9000)==0);
 for(auto w:{800,1176,1920,3440}){
    const int h=w==800?600:1080;
    const auto a=loadingDot(w,h,0,0),b=loadingDot(w,h,300,0);
    assert(a.x!=b.x && a.y!=b.y);
    assert(loadingDot(w,h,1200,0).x==a.x);
    for(int i=0;i<12;++i){
        auto dot=loadingDot(w,h,122,i);
        assert(dot.y-dot.r>h/2+210*dot.scale && dot.y+dot.r<h/2+271*dot.scale);
        assert(dot.x>dot.r && dot.x+dot.r<w);
    }
 }
 FramePolicy meeting;
 meeting.beginPage();
 assert(meeting.hasPage() && !meeting.pageShown());
 meeting.capture(10,true);
 meeting.presented(true);
 assert(meeting.show(1250) && meeting.pageShown() && !meeting.approachReady());
 meeting.beginPage();
 meeting.capture(1260,false);
 assert(!meeting.show(1260) && !meeting.pageShown());
 meeting.presented(false);
 assert(!meeting.pageShown());
 meeting.presented(true);
 assert(meeting.pageShown());
 meeting.resetDevice();
 assert(!meeting.pageShown());
 meeting.beginPage();
 meeting.capture(1270,true);
 meeting.presented(true);
 meeting.beginApproach();
 assert(meeting.show(1280) && !meeting.hasPage());
 assert(!meeting.approachReady());
 meeting.presented(true);
 assert(!meeting.approachReady());
 meeting.capture(1300,true);
 assert(!meeting.approachReady());
 assert(meeting.hasApproachFrame());
 meeting.presented(false);
 assert(!meeting.approachReady() && !canLaunch(meeting.approachReady(),499));
 meeting.presented(true);
 assert(meeting.approachReady());
 meeting.resetDevice();
 assert(!meeting.approachReady() && !meeting.show(1320));
 meeting.capture(1330,true);meeting.presented(true);assert(meeting.approachReady());
 meeting.clear();
 assert(!meeting.approachReady() && !meeting.show(1320));
 FramePolicy f;
 assert(!f.show(0));
 f.capture(1,true);assert(f.show(1));assert(f.show(1000));
 f.capture(2,false);assert(f.show(2));
 assert(!f.show(5100));f.capture(5200,true);assert(f.show(5201));
 f.clear();assert(!f.show(5202));
}

static void testStageLayerRegistration(){
    using namespace stage_render;
    static_assert(galaxy_stage::selectedContact(4,4,9));
    static_assert(galaxy_stage::selectedContact(9,4,9));
    static_assert(!galaxy_stage::selectedContact(1,4,9));
    using galaxy_stage::preferChartStar;
    static_assert(preferChartStar(false,false,81,12,81));
    static_assert(!preferChartStar(false,false,81,12,std::nullopt));
    static_assert(!preferChartStar(false,true,81,12,81));
    static_assert(preferChartStar(true,false,81,12,12));
    static_assert(chartGuide(true,false,false,false,false));
    static_assert(chartGuide(false,false,true,false,false));
    static_assert(chartGuide(false,false,false,false,true));
    static_assert(!chartGuide(false,false,true,true,false)); // stellar glow
    static_assert(!chartGuide(false,true,true,false,false)); // solid geometry
    static_assert(!chartGuide(false,false,false,false,false));
    // Resolve a crowded cell as the view changes, then check its contact and render passes.
    const std::optional<uint32_t> home=81;
    uint32_t visible=12;
    if(preferChartStar(false,false,*home,visible,home))visible=*home;
    assert(visible==81 && galaxy_stage::selectedContact(visible,12,81));
    if(preferChartStar(true,false,42,visible,home))visible=42;
    assert(!preferChartStar(false,true,12,visible,home));
    assert(visible==42 && !galaxy_stage::selectedContact(visible,12,81));
    assert(preferChartStar(false,false,12,visible,std::nullopt));
    for(bool overlay:{false,true}){
        assert(chartGuide(overlay,false,false,false,false)==overlay);
        assert(chartGuide(false,false,overlay,false,false)==overlay);
        assert(chartGuide(false,false,false,false,overlay)==overlay);
        assert(!chartGuide(overlay,false,true,true,false));
        assert(!chartGuide(overlay,true,true,false,false));
    }
    struct FakeRenderer {
        int* layers[39]{};
        int rejectedSlot=noLayer;
        int attempts=0;
        int* Layer(int slot){return layers[slot];}
        void RegisterLayer(int* layer,int slot){
            assert(!layers[slot]);
            ++attempts;
            if(slot!=rejectedSlot)layers[slot]=layer;
        }
    } renderer;
    int overlay=0, movie=0;
    int slot=registerFirstFree(renderer,&overlay,overlaySlots);
    assert(slot==38 && renderer.attempts==1);
    renderer.layers[slot]=&movie;
    renderer.rejectedSlot=37;
    slot=registerFirstFree(renderer,&overlay,overlaySlots);
    assert(slot==36 && renderer.layers[38]==&movie);
    renderer.layers[36]=renderer.layers[35]=&movie;
    assert(registerFirstFree(renderer,&overlay,overlaySlots)==34);
    assert(registerFirstFree(renderer,&overlay,overlaySlots)==noLayer);
    assert(!renderer.layers[33]);
}

int main(){
    testStageLayerRegistration();
    testTransition();
    testCoreComposition();
    {
        using namespace stage_render;
        struct ViewportCase {unsigned w,h,x,y,vw,vh; Pass expected;};
        const ViewportCase cases[]={
            {512,512,0,0,512,512,Pass::Skip},
            {1165,512,0,0,1165,512,Pass::Skip},
            {1165,1055,0,0,512,512,Pass::Expand},
            {1165,1055,0,0,1165,1055,Pass::Keep},
            {1165,1055,10,0,1155,1055,Pass::Expand},
            {1165,1055,0,10,1165,1045,Pass::Expand},
            {1165,1055,0,0,1165,1045,Pass::Expand},
            {0,0,0,0,0,0,Pass::Skip}
        };
        for(const auto& c:cases)
            assert(pass(1165,1055,c.w,c.h,c.x,c.y,c.vw,c.vh)==c.expected);
        unsigned empty=0;
        assert(pass(empty,empty,empty,empty,0,0,0,0)==Pass::Skip);
    }
    {
        using namespace native_solar;
        StarPick pick;
        assert(!pick.result());
        pick.add(42,-1.f,0.f);
        pick.add(43,1.f,1.f);
        assert(!pick.result());
        pick.add(0,10.f,.001f);
        assert(pick.result() && *pick.result()==0);
        pick.add(5,20.f,.004f);
        assert(!pick.result());
        pick.add(19,10.f,0.f);
        assert(pick.result()==19u);
        assert(removedStarter({1,2,3},{3,1})==2u);
        assert(!removedStarter({1,2},{2,1}));
        assert(!removedStarter({1,2,3},{1}));
        assert(!removedStarter({1,2},{3}));
        assert(!removedStarter({1,2,3},{1,1}));
        DirectEntryProbe probe;
        assert(probe.compare(12)==StarMatch::Missing);
        probe.observe(12,true,false);
        assert(probe.compare(12)==StarMatch::Same);
        assert(probe.compare(13)==StarMatch::Different);
        probe.observe(12,true,true);
        assert(probe.compare(12)==StarMatch::Saved);
        probe.observe(12,false,false);
        assert(probe.compare(12)==StarMatch::NotStarter);
        probe.observe(0,true,false);
        assert(probe.compare(0)==StarMatch::Same);
        probe={};
        assert(probe.compare(0)==StarMatch::Missing);
    }
    for(auto elapsed:{0u,44999u,45000u,45001u})
        assert(native_solar::wheelReturnDelayed(elapsed)==(elapsed>=45000u));
    using native_solar::WheelExit;
    using native_menu::WheelStatus;
    assert(native_menu::launchStatus(false,false)==WheelStatus::Unavailable);
    assert(native_menu::launchStatus(true,false)==WheelStatus::Locked);
    assert(native_menu::launchStatus(true,true)==WheelStatus::Starting);
    assert(native_solar::wheelExit(LaunchView::Chooser,false,44999)==WheelExit::CloseSetup);
    assert(native_solar::wheelExit(LaunchView::Chooser,false,45000)==WheelExit::Complete);
    assert(native_solar::wheelExit(LaunchView::Loading,false,45000)==WheelExit::Wait);
    // Cancelling during a film with no Continue button must have a way out
    // even if the renderer never provides another launch view.
    for(auto elapsed:{44999u,45000u,179999u,180000u}){
        assert(native_solar::releaseWheelControl(elapsed,true)==(elapsed>=45000u));
        assert(native_solar::releaseWheelControl(elapsed,false)==(elapsed>=180000u));
    }
    assert(native_solar::wheelExit(LaunchView::Surface,true,44000)==WheelExit::Menu);
    struct CancelCase {LaunchView view; bool ready; WheelExit expected;};
    const CancelCase cancelCases[]={
        {LaunchView::Loading,false,WheelExit::Wait},
        {LaunchView::Surface,false,WheelExit::Wait},
        {LaunchView::Surface,true,WheelExit::Menu},
        {LaunchView::System,false,WheelExit::Menu},
        {LaunchView::OtherStage,false,WheelExit::Menu},
        {LaunchView::Chooser,false,WheelExit::CloseSetup},
        {LaunchView::Gallery,false,WheelExit::Complete},
        {LaunchView::Wheel,false,WheelExit::Complete}
    };
    for(const auto& c:cancelCases)
        assert(native_solar::wheelExit(c.view,c.ready)==c.expected);
    using native_solar::SteveAnswer;
    testSteveDialogue();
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
    entry.cancel();
    using native_solar::SteveAnswer;
    native_solar::Opening invitation;
    invitation.begin();
    assert(!entry.acceptWheel(invitation,SteveAnswer::Stay,50000));
    assert(!entry.pending() && invitation.beat()==native_solar::OpeningBeat::Core);
    assert(!entry.acceptWheel(invitation,SteveAnswer::Refuse,70000));
    assert(!entry.pending());
    assert(entry.acceptWheel(invitation,SteveAnswer::Accept,900100));
    assert(invitation.beat()==native_solar::OpeningBeat::Loading && entry.pending());
    assert(!entry.acceptWheel(invitation,SteveAnswer::Accept,900101));
    assert(entry.step(900100,LaunchView::Surface,false)==LaunchAction::None);
    assert(entry.step(900900,LaunchView::Surface,false)==LaunchAction::ZoomOut);
    assert(entry.step(901500,LaunchView::System,false)==LaunchAction::Enter);

    using native_solar::Opening;
    using native_solar::OpeningBeat;
    {
        native_solar::Opening wheel;
        assert(!wheel.coversStockUI(true));
        wheel.begin();
        assert(wheel.coversStockUI(true) && !wheel.coversStockUI(false));
        wheel.advance();
        assert(wheel.coversStockUI(true) && !wheel.coversStockUI(false));
        wheel.fail();
        assert(wheel.coversStockUI(true));
        wheel.clear();
        assert(!wheel.coversStockUI(true));
        wheel.begin();
        wheel.advance();
        assert(wheel.ready() && !wheel.coversStockUI(true));
    }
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
    using native_solar::GalleryTimeout;
    for(bool cancelled:{false,true}){
        assert(native_solar::galleryTimeout(true,LaunchView::Loading,44999,cancelled)==GalleryTimeout::None);
        assert(native_solar::galleryTimeout(true,LaunchView::Loading,45000,cancelled)==
            (cancelled?GalleryTimeout::RestoreControls:GalleryTimeout::ShowError));
        assert(native_solar::galleryTimeout(false,LaunchView::Loading,45000,cancelled)==GalleryTimeout::None);
        assert(native_solar::galleryTimeout(true,LaunchView::Chooser,45000,cancelled)==GalleryTimeout::None);
    }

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
