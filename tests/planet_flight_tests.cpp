#include "../src/planet_flight.h"

#include <cassert>
#include <cmath>
#include <sstream>
#include <string>

using planet_flight::Flight;
using planet_flight::Phase;
using planet_flight::Point;

constexpr float frame = 1.f / 60.f;

static float distance(Point a, Point b) {
    return std::hypot(a.x - b.x, a.y - b.y);
}

static void flyTowardTarget(Flight& flight, bool pulse) {
    const auto player = flight.position();
    const auto target = flight.target();
    const float range = distance(player, target);
    if (range < 25.f) {
        flight.step({0, 0, false, pulse}, frame);
        return;
    }
    flight.step({(target.x - player.x) / range, (target.y - player.y) / range, range > 170.f, pulse}, frame);
}

static void catchShip(Flight& flight) {
    assert(flight.phase() == Phase::CatchShip);
    assert(!flight.evolve(season::Organ::Roots));
    assert(!flight.rescue());
    assert(!flight.continuePlaying());
    assert(!flight.selectStar(season::Star::Cold));

    const auto startingPosition = flight.position();
    const auto startingTarget = flight.target();
    assert(!flight.step({0, 0, false, true}, frame));
    assert(flight.phase() == Phase::CatchShip);
    assert(flight.cooldown() == 0);
    assert(distance(flight.position(), startingPosition) == 0);
    assert(distance(flight.target(), startingTarget) > 0);
    assert(!flight.step({1, 0, false, false}, frame));
    assert(flight.position().x > startingPosition.x);

    for (int i = 0; i < 480 && distance(flight.position(), flight.target()) > 35.f; ++i) flyTowardTarget(flight, false);
    assert(flight.phase() == Phase::CatchShip);
    assert(distance(flight.position(), flight.target()) < 40.f);
    assert(flight.step({0, 0, false, true}, frame));
    assert(flight.phase() == Phase::Evolve);
    assert(!flight.evolve(season::Organ::None));
}

static void flyCampaign(season::Organ organ) {
    Flight flight;
    catchShip(flight);
    assert(flight.evolve(organ));
    assert(flight.organ() == organ);
    assert(flight.phase() == Phase::Trial);
    assert(!flight.evolve(organ));
    assert(!flight.rescue());

    for (int i = 0; i < 480 && distance(flight.position(), flight.target()) > 52.f; ++i) flyTowardTarget(flight, false);
    assert(distance(flight.position(), flight.target()) <= 52.f);
    if (organ == season::Organ::Roots) {
        assert(flight.step({0, 0, false, true}, frame));
        assert(flight.collected() == 1);
    } else {
        for (int i = 0; i < 10; ++i) flyTowardTarget(flight, true);
        assert(flight.collected() == 0);
        assert(flight.pulseHold() > 0.f);
        flyTowardTarget(flight, false);
        assert(flight.pulseHold() == 0.f);
    }

    for (int i = 0; i < 1800 && flight.phase() == Phase::Trial; ++i) flyTowardTarget(flight, true);
    assert(flight.collected() == Flight::trialTarget);
    assert(flight.phase() == Phase::Rendezvous);
    assert(!flight.canRescue());
    assert(!flight.rescue());

    for (int i = 0; i < 600 && !flight.canRescue(); ++i) flyTowardTarget(flight, true);
    assert(flight.canRescue());
    assert(flight.phase() == Phase::Rendezvous);
    assert(flight.rescue());
    assert(flight.transferProgress() == 0.f);
    assert(flight.pulseFlash() == 0.f);
    assert(!flight.step({}, frame));
    assert(flight.transferProgress() > 0.f && flight.transferProgress() < 1.f);
    std::stringstream rescueSave;
    assert(flight.save(rescueSave));
    Flight rescued;
    assert(rescued.load(rescueSave));
    assert(rescued.transferProgress() == flight.transferProgress());
    assert(!flight.rescue());
    assert(flight.continuePlaying());
    assert(!flight.continuePlaying());
    assert(flight.phase() == Phase::FreePlay);
    assert(flight.selectStar(season::Star::Cold));
    assert(!flight.selectStar(season::Star::Cold));
    assert(!flight.selectStar(season::Star::None));
    const auto coldTarget = flight.target();
    const auto coldDrift = flight.hazardVelocity();
    assert(flight.selectStar(season::Star::Warm));
    assert(distance(coldTarget, flight.target()) > 120.f);
    assert(distance(coldDrift, flight.hazardVelocity()) > 20.f);

    const int score = flight.score();
    for (int i = 0; i < 1800 && flight.score() < score + 4; ++i) flyTowardTarget(flight, true);
    assert(flight.score() >= score + 4);
    assert(flight.phase() == Phase::FreePlay);

    std::stringstream data;
    assert(flight.save(data));
    Flight restored;
    assert(restored.load(data));
    assert(restored.star() == season::Star::Warm);
    assert(restored.score() == flight.score());
    assert(restored.collected() == flight.collected());
    assert(distance(restored.target(), flight.target()) == 0);
}

static void hazardSlowsFlightAndCanBeLeftBehind() {
    Flight flight;
    const auto startingHazard = flight.hazard();
    const auto startingVelocity = flight.hazardVelocity();
    flight.step({}, frame);
    const auto expectedHazard = Point{startingHazard.x + startingVelocity.x * frame,
                                      startingHazard.y + startingVelocity.y * frame};
    assert(distance(flight.hazard(), expectedHazard) < .1f);
    for (int i = 0; i < 480 && !flight.slowed(); ++i) {
        const auto player = flight.position();
        const auto hazard = flight.hazard();
        const float range = distance(player, hazard);
        assert(range > 0.f);
        flight.step({(hazard.x - player.x) / range, (hazard.y - player.y) / range, true, false}, frame);
    }
    assert(flight.slowed());
    assert(flight.phase() == Phase::CatchShip);

    const auto player = flight.position();
    assert(!flight.step({}, 0.f));
    assert(distance(flight.position(), player) == 0);
    for (int i = 0; i < 240; ++i) assert(!flight.step({-1, 0, true, false}, frame));
    assert(flight.position().x < player.x - 100.f);
    assert(!flight.slowed());
    assert(flight.phase() == Phase::CatchShip);
}

static void saveRestoresFlightAndPreservesNextSection() {
    Flight flight;
    catchShip(flight);
    assert(flight.evolve(season::Organ::Membrane));
    for (int i = 0; i < 480 && distance(flight.position(), flight.target()) > 52.f; ++i) flyTowardTarget(flight, false);
    for (int i = 0; i < 12; ++i) flyTowardTarget(flight, true);
    assert(flight.pulseHold() > 0.f && flight.pulseHold() < 1.f);

    std::stringstream data;
    assert(flight.save(data));
    data << "UNRELATED_SECTION\n";
    Flight restored;
    assert(restored.load(data));
    assert(restored.phase() == flight.phase());
    assert(restored.organ() == flight.organ());
    assert(restored.pulseHold() == flight.pulseHold());
    assert(distance(restored.position(), flight.position()) == 0);
    assert(distance(restored.target(), flight.target()) == 0);
    flyTowardTarget(restored, true);
    flyTowardTarget(flight, true);
    assert(distance(restored.position(), flight.position()) == 0);
    assert(restored.pulseHold() == flight.pulseHold());
    std::string next;
    assert(data >> next && next == "UNRELATED_SECTION");

    std::stringstream damaged("PLANET_FLIGHT 1 99 0 0 0 0 310 365 0 0 0 0 0 0 0\n");
    const auto before = restored.position();
    assert(!restored.load(damaged));
    assert(restored.phase() == Phase::Trial);
    assert(distance(restored.position(), before) == 0);

    std::stringstream invalidCollection("PLANET_FLIGHT 1 2 1 0 3 3 310 365 0 0 0 0 0 0 0\n");
    assert(!restored.load(invalidCollection));
    std::stringstream invalidCoordinates("PLANET_FLIGHT 1 0 0 0 0 0 4000 365 0 0 0 0 0 0 0\n");
    assert(!restored.load(invalidCoordinates));
    std::stringstream trailingGarbage("PLANET_FLIGHT 1 0 0 0 0 0 310 365 0 0 0 0 0 0 0 garbage\n");
    assert(!restored.load(trailingGarbage));
    assert(restored.phase() == Phase::Trial);
    assert(distance(restored.position(), before) == 0);
}

int main() {
    flyCampaign(season::Organ::Roots);
    flyCampaign(season::Organ::Membrane);
    hazardSlowsFlightAndCanBeLeftBehind();
    saveRestoresFlightAndPreservesNextSection();
}
