#include "../src/season.h"
#include "../src/season_course.h"

#include <cassert>
#include <cmath>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>

using namespace season;

namespace {

void press(Game& game, Action action) {
    assert(game.can(action));
    assert(game.act(action));
}

void finish(Game& game) {
    for (int t = 0; t < 180 && game.view().moving; ++t) game.update(1.f);
    assert(!game.view().moving);
}

void run(Game& game) {
    auto before = game.view();
    press(game, Action::Advance);
    assert(game.view().moving);
    finish(game);
    const auto after = game.view();
    const float spent = after.delta + after.terrace + after.basin + after.storage + after.sea;
    assert(std::abs(spent - (before.incoming + before.storage)) < .001f);
    assert(after.deltaResidents + after.terraceResidents + after.refugeResidents == 8);
}

std::string snapshot(const Game& game) {
    std::ostringstream output;
    assert(game.save(output));
    return output.str();
}

void checkOpening(Game& game) {
    assert(game.chapter() == Chapter::Landing);
    assert(!game.act(Action::Advance));
    game.update(60.f);
    assert(!game.view().moving);
    press(game, Action::Thaw);
    assert(!game.act(Action::Thaw));
    game.update(4.f);
    assert(game.view().melt > 0);
    auto initial = snapshot(game);
    std::istringstream saved(initial);
    Game resumed;
    assert(resumed.load(saved));
    assert(snapshot(resumed) == initial);
    for (int second = 0; second < 18; ++second) resumed.update(1.f);
    game.update(18.f);
    assert(snapshot(resumed) == snapshot(game));
    const auto coast = game.view();
    assert(coast.delta >= 2 && coast.delta <= 3);
    assert(coast.deltaResidents == 8 && coast.terraceResidents == 0);
    assert(game.chapter() == Chapter::Split);
    press(game, Action::SplitFlow);
    run(game);
    assert(game.chapter() == Chapter::Split);
    run(game);
    assert(game.chapter() == Chapter::Drought);
    assert(game.view().deltaResidents > 0 && game.view().terraceResidents > 0);
    assert(!game.act(Action::Advance));
}

void reachFlood(Game& game, Action organ) {
    checkOpening(game);
    press(game, organ);
    const Action dryRoutes[]{Action::DeltaPriority,Action::TerracePriority,Action::SplitFlow,Action::DeltaPriority};
    for (int i = 0; i < 4; ++i) {
        press(game,dryRoutes[i]);
        if (organ == Action::Membrane) {
            auto mode = i == 0 || i == 2 ? Action::Store : Action::Release;
            press(game, mode);
        }
        run(game);
    }
    assert(game.chapter() == Chapter::Preparation);
    const Action practiceRoutes[]{Action::SplitFlow,Action::DeltaPriority,Action::TerracePriority,Action::DeltaPriority,Action::SplitFlow,Action::DeltaPriority};
    for(auto route:practiceRoutes) {
        press(game,route);
        run(game);
    }
    assert(game.chapter() == Chapter::Flood);
}

void completeConvoy(Game& game,Action choose) {
    assert(game.chapter()==Chapter::Convoy);
    assert(!game.can(Action::Advance));
    press(game,choose);
    const Action ford[]{Action::TerracePriority,Action::DeltaPriority,Action::TerracePriority,Action::SplitFlow,Action::DeltaPriority};
    const Action ridge[]{Action::TerracePriority,Action::SplitFlow,Action::DeltaPriority,Action::TerracePriority,Action::SplitFlow};
    const auto* route=choose==Action::ChooseFord?ford:ridge;
    const int choice=choose==Action::ChooseFord?1:2;
    for(int leg=0;leg<5;++leg) {
        assert(game.view().convoyRoute==choice && game.view().convoyLeg==leg);
        if(leg>0)assert(!game.can(Action::ChooseFord) && !game.can(Action::ChooseRidge));
        press(game,route[leg]);
        assert(game.view().needMet);
        if(leg==0){
            const auto before=game.view();
            press(game,Action::Advance);
            game.update(12.f);
            assert(game.view().convoyProgress>0 && game.view().convoyProgress<1);
            const auto old=snapshot(game);
            std::istringstream file(old);
            Game resumed;
            assert(resumed.load(file) && snapshot(resumed)==old);
            assert(resumed.afterCurrent().convoyLeg==1);
            finish(resumed);
            finish(game);
            assert(snapshot(resumed)==snapshot(game));
            const auto after=game.view();
            const float accounted=after.delta+after.terrace+after.basin+after.storage+after.sea;
            assert(std::abs(accounted-before.incoming-before.storage)<.001f);
        }else{
            run(game);
        }
    }
    assert(game.chapter()==Chapter::Epilogue);
    assert(game.view().convoyLeg==5 && game.view().convoyProgress==1);
    assert(game.view().convoyRoute==choice);
}

void testRoots() {
    Game game;
    reachFlood(game, Action::RootsSpillway);
    press(game, Action::DeltaPriority);
    for (int i = 0; i < 3; ++i) {
        assert(!game.view().previewWet);
        run(game);
        assert(!game.view().flooded);
        assert(game.view().basin > 0 || game.view().sea > 0);
    }
    assert(game.chapter() == Chapter::Recovery);
    const float oldTrail=game.view().trail;
    run(game);
    assert(game.view().trail > oldTrail);
    run(game);
    completeConvoy(game,Action::ChooseFord);
    assert(game.view().trail >= 1.f);
    assert(!game.view().relocated);
    assert(game.view().deltaWorking && game.view().terraceWorking);
}

void testMembrane() {
    Game game;
    reachFlood(game, Action::Membrane);
    press(game, Action::DeltaPriority);
    for (int i = 0; i < 3; ++i) {
        press(game, Action::Store);
        assert(!game.view().previewWet);
        run(game);
        assert(!game.view().flooded);
        assert(game.view().storage <= 3.f);
    }
    assert(game.view().storage == 3.f);
    assert(game.chapter() == Chapter::Recovery);
    run(game);
    run(game);
    completeConvoy(game,Action::ChooseRidge);
}

void testRetreat(Action result) {
    Game game;
    reachFlood(game, Action::RootsTrail);
    press(game,Action::SplitFlow);
    assert(game.view().previewWet);
    for (int i = 0; i < 3; ++i) run(game);
    assert(game.chapter() == Chapter::Recovery);
    assert(game.view().refugeResidents > 0);
    assert(!game.can(Action::Advance));
    press(game, result);
    run(game);
    run(game);
    completeConvoy(game,result==Action::SettleRefuge?Action::ChooseRidge:Action::ChooseFord);
    assert(game.view().relocated == (result == Action::SettleRefuge));
    assert((game.view().deltaResidents > 0) == (result == Action::ReturnToDelta));
}

void rejectBadSave() {
    Game game;
    checkOpening(game);
    const auto saved = snapshot(game);
    for (const auto& broken : {std::string("nonsense"), saved.substr(0, 20), saved + "invalid"}) {
        std::istringstream input(broken);
        assert(!game.load(input));
        assert(snapshot(game) == saved);
    }
    game.update(std::numeric_limits<float>::quiet_NaN());
    assert(snapshot(game) == saved);
}

void restoreLegacySeason() {
    Game game;
    checkOpening(game);
    const auto current=snapshot(game);
    std::istringstream lines(current);
    std::string line,old="LivingFirstSeason 1\n";
    std::getline(lines,line);
    for(int j=0;std::getline(lines,line);++j) {
        if(j==2) {
            assert(line.size()>2 && line.substr(line.size()-2)==" 0");
            line.resize(line.size()-2);
        }
        old+=line+'\n';
    }
    std::istringstream legacy(old);
    Game migrated;
    assert(migrated.load(legacy));
    assert(snapshot(migrated)==current);
}

void testOrganRevision() {
    Game game;
    checkOpening(game);
    press(game,Action::Membrane);
    const Action drought[]{Action::DeltaPriority,Action::TerracePriority,Action::SplitFlow,Action::DeltaPriority};
    for(int i=0;i<4;++i) {
        press(game,drought[i]);
        if(i==0) press(game,Action::Store);
        run(game);
    }
    assert(game.chapter()==Chapter::Preparation);
    assert(game.view().storage>0);
    assert(!game.can(Action::RootsTrail));
    press(game,Action::Release);
    run(game);
    assert(game.view().storage==0);
    press(game,Action::RootsSpillway);
    assert(game.view().revised);
    assert(!game.can(Action::Membrane));
    assert(!game.can(Action::RootsTrail));
}

void testNeedAndVoluntaryShelter() {
    Game game;
    checkOpening(game);
    press(game,Action::RootsTrail);
    assert(game.view().need==Need::DeltaSupply && !game.view().needMet);
    assert(!game.act(Action::Advance));
    press(game,Action::DeltaPriority);
    run(game);
    assert(game.view().need==Need::TerraceSupply && game.view().needBank==Region::Terrace);
    assert(!game.act(Action::Advance));

    Game shelter;
    reachFlood(shelter,Action::RootsTrail);
    press(shelter,Action::SplitFlow);
    assert(shelter.view().need==Need::FirstRefuge && !shelter.view().needMet);
    press(shelter,Action::MoveToRefuge);
    assert(shelter.view().refugeResidents==4 && shelter.view().needMet);
    assert(!shelter.act(Action::MoveToRefuge));
    for(int i=0;i<3;++i)run(shelter);
    press(shelter,Action::ReturnToDelta);
    run(shelter);
    run(shelter);
    completeConvoy(shelter,Action::ChooseRidge);
    assert(shelter.view().deltaResidents==4);
}

void testWorkshopOrgans(){
    Appearance body;
    body.parts={{PartKind::Reservoir},{PartKind::BridgeRoot}};
    Game game;
    game.inheritParts(body);
    checkOpening(game);
    press(game,Action::MoveToRefuge);
    assert(game.view().refugeResidents==4);
    press(game,Action::RootsTrail);
    press(game,Action::Store);
    std::istringstream file(snapshot(game));
    Game restored;
    assert(restored.load(file) && restored.can(Action::Release));
    press(restored,Action::DeltaPriority);
    run(restored);
    assert(restored.view().storage==1 && restored.view().refugeResidents==4);
}

void testSettlement(){
    Game game;
    reachFlood(game,Action::Membrane);
    press(game,Action::DeltaPriority);
    for(int i=0;i<3;++i){press(game,Action::Store);run(game);}
    run(game);run(game);
    completeConvoy(game,Action::ChooseRidge);
    press(game,Action::FoundColony);
    press(game,Action::PlantOrchard);
    assert(!game.can(Action::BuildHome));
    for(int turn=0;turn<80 && game.view().colonists<12;turn++){
        press(game,Action::SplitFlow);
        if(game.can(Action::PlantOrchard) && game.view().orchards<4)press(game,Action::PlantOrchard);
        else if(game.can(Action::BuildHome))press(game,Action::BuildHome);
        press(game,Action::Advance);
        game.update(2);
        std::istringstream input(snapshot(game));
        Game restored;
        assert(restored.load(input) && snapshot(restored)==snapshot(game));
        game=restored;
        finish(game);
    }
    assert(game.view().colonists==12 && game.view().convoyRoute==2);
}

void testResolve() {
    Game watching;
    Game jumping;
    press(watching,Action::Thaw);
    press(jumping,Action::Thaw);
    assert(!jumping.can(Action::Resolve));
    jumping.update(7.9f);
    assert(!jumping.can(Action::Resolve));
    jumping.update(.11f);
    press(jumping,Action::Resolve);
    finish(watching);
    assert(snapshot(jumping)==snapshot(watching));
    
    press(watching,Action::SplitFlow);
    press(jumping,Action::SplitFlow);
    press(watching,Action::Advance);
    press(jumping,Action::Advance);
    jumping.update(8.f);
    press(jumping,Action::DeltaPriority);
    press(watching,Action::DeltaPriority);
    press(jumping,Action::Resolve);
    finish(watching);
    assert(snapshot(jumping)==snapshot(watching));
}

void testShortfallCanBeReplanned() {
    Game game;
    press(game,Action::Thaw);
    finish(game);
    run(game);
    const auto shortfall=game.view();
    assert(shortfall.incoming==3.f);
    assert(shortfall.previewDelta==3.f && shortfall.previewTerrace==0.f);
    press(game,Action::TerracePriority);
    assert(game.view().previewDelta==1.f && game.view().previewTerrace==2.f);
    run(game);
    assert(game.chapter()==Chapter::Split);
    press(game,Action::SplitFlow);
    run(game);
    assert(game.view().incoming==3.f);
    assert(game.view().previewDelta==2.f && game.view().previewTerrace==1.f);
    run(game);
    assert(game.chapter()==Chapter::Drought);
}

void testQueuedForecast() {
    Game game;
    press(game,Action::Thaw);
    finish(game);
    press(game,Action::SplitFlow);
    press(game,Action::Advance);
    game.update(8.f);
    press(game,Action::DeltaPriority);
    const auto current=game.view();
    const auto before=snapshot(game);
    const Game& observable=game;
    const auto queued=observable.afterCurrent();
    assert(snapshot(game)==before);
    assert(current.moving && current.previewDelta==2.f && current.previewTerrace==2.f);
    assert(!queued.moving && queued.incoming==3.f && queued.previewDelta==3.f && queued.previewTerrace==0.f);
    finish(game);
    assert(queued.previewDelta==game.view().previewDelta && queued.previewTerrace==game.view().previewTerrace);
}

void testPlanetVoyage(Action shape, Course course, bool prepare) {
    Game game = Game::newEvolution();
    assert(game.view().evolution && !game.launch(course));
    checkOpening(game);
    press(game, shape);
    const bool membrane = shape == Action::Membrane;
    for (int i = 0; i < 32 && game.chapter() != Chapter::Epilogue; ++i) {
        if (game.chapter() == Chapter::Convoy && !game.view().convoyRoute) {
            assert(!game.can(membrane ? Action::ChooseRidge : Action::ChooseFord));
            press(game, membrane ? Action::ChooseFord : Action::ChooseRidge);
        }
        if (game.chapter() == Chapter::Recovery && game.view().refugeResidents && !game.view().recoveryPlan)
            press(game, Action::ReturnToDelta);
        if (membrane && game.chapter() == Chapter::Drought && game.view().remaining == 2)
            press(game, Action::Store);
        for (auto flow : {Action::SplitFlow, Action::DeltaPriority, Action::TerracePriority}) {
            press(game, flow);
            if (game.can(Action::Advance)) break;
        }
        run(game);
    }
    assert(game.chapter() == Chapter::Epilogue && game.view().voyage == Voyage::Ready);
    assert(!game.act(Action::FoundColony) && !game.act(Action::RescueCaptain));
    if (prepare) press(game, Action::PrepareVoyage);
    const auto outlook = game.forecast(course);
    assert(outlook.safe == (prepare || course == Course::Sunlit));
    const auto before = game.view();
    assert(game.launch(course) && !game.launch(course));
    game.update(10.f);
    assert(game.view().voyage == Voyage::Flight);
    std::istringstream in(snapshot(game));
    Game resumed;
    assert(resumed.load(in));
    resumed.update(120.f);
    game.update(120.f);
    assert(snapshot(resumed) == snapshot(game));
    assert(game.view().voyage == (outlook.safe ? Voyage::Arrived : Voyage::Recovery));
    assert(std::abs(game.view().storage - (before.storage - outlook.reserveUsed)) < .001f);
    if (!outlook.safe) {
        assert(!game.act(Action::RescueCaptain));
        press(game, Action::PrepareVoyage);
        assert(game.view().moving && !game.act(Action::RescueCaptain) && !game.act(Action::PrepareVoyage));
        game.update(3.f);
        std::istringstream warming(snapshot(game));
        assert(resumed.load(warming) && resumed.view().moving);
        finish(game);
        finish(resumed);
        assert(snapshot(game)==snapshot(resumed) && game.view().delta>=2.f);
    }
    press(game, Action::RescueCaptain);
    assert(!game.act(Action::RescueCaptain));
    assert(game.view().voyage == Voyage::Rescued);
    press(game, Action::ContinuePlanet);
    assert(game.selectStar(Star::Cold));
    std::istringstream ended(snapshot(game));
    assert(resumed.load(ended) && resumed.view().star == Star::Cold);
    assert(resumed.view().organ == game.view().organ && resumed.view().voyage == Voyage::FreePlay);
    assert(resumed.selectStar(Star::Warm) && resumed.view().star == Star::Warm);
}

} // namespace

int main() {
    testRoots();
    testMembrane();
    testRetreat(Action::SettleRefuge);
    testRetreat(Action::ReturnToDelta);
    rejectBadSave();
    restoreLegacySeason();
    testOrganRevision();
    testNeedAndVoluntaryShelter();
    testWorkshopOrgans();
    testSettlement();
    testResolve();
    testShortfallCanBeReplanned();
    testQueuedForecast();
    testPlanetVoyage(Action::Membrane, Course::Shadow, true);
    testPlanetVoyage(Action::RootsTrail, Course::Shadow, true);
    testPlanetVoyage(Action::Membrane, Course::Shadow, false);
    testPlanetVoyage(Action::RootsTrail, Course::Sunlit, false);
    constexpr float pi=3.14159265f,stepAcrossWrap=.001f;
    for(const auto target:{Star::Cold,Star::Warm}){
        const auto before=season_course::star(target,pi-stepAcrossWrap);
        const auto after=season_course::star(target,-pi+stepAcrossWrap);
        assert(std::hypot(before.x-after.x,before.y-after.y)<1.f);
    }
    std::cout << "First season routes, water conservation and saves passed\n";
}
