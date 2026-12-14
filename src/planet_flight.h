#pragma once

#include "season_course.h"

#include <algorithm>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <string>

namespace planet_flight {

using Point = season_course::Point;

enum class Phase { CatchShip, Evolve, Trial, Rendezvous, Rescued, FreePlay };

struct Input {
    float x = 0, y = 0;
    bool boost = false, pulse = false;
};

class Flight {
public:
    static constexpr int trialTarget = 3;
    static constexpr float shipPulseRange = 116.f, flashDuration = .28f;

    Phase phase() const { return phase_; }
    season::Organ organ() const { return organ_; }
    season::Star star() const { return star_; }
    Point position() const { return position_; }
    Point velocity() const { return velocity_; }
    float time() const { return time_; }
    float pulseFlash() const { return phase_ == Phase::Rescued ? 0.f : flash_; }
    float transferProgress() const { return phase_ == Phase::Rescued ? 1.f - flash_ / transferDuration : 0.f; }
    float cooldown() const { return cooldown_; }
    float pulseHold() const { return hold_ / membraneHold; }
    bool slowed() const { return slowdown_ > 0.f; }
    int collected() const { return collected_; }
    int score() const { return score_; }

    Point target() const {
        switch (phase_) {
        case Phase::CatchShip:
        case Phase::Evolve:
            return orbit({556.f, 350.f}, {105.f, 62.f}, .85f, .70f);
        case Phase::Rendezvous:
        case Phase::Rescued:
            return orbit({957.f, 212.f}, {68.f, 48.f}, .65f, .85f);
        case Phase::Trial:
        case Phase::FreePlay:
            break;
        }

        constexpr Point sites[trialTarget] = {{757.f, 235.f}, {862.f, 415.f}, {469.f, 360.f}};
        Point site = sites[collected_];
        if (star_ == season::Star::Cold) site = {season_course::width - site.x, site.y - 14.f};
        if (star_ == season::Star::Warm) site.y += 24.f;
        constexpr Point rootPaths[trialTarget] = {{69.f, 40.f}, {96.f, 62.f}, {108.f, 81.f}};
        constexpr Point dewPaths[trialTarget] = {{45.f, 34.f}, {60.f, 45.f}, {75.f, 66.f}};
        const bool roots = organ_ == season::Organ::Roots;
        const float speedup = .20f * collected_ + (star_ == season::Star::Warm ? .25f : 0.f);
        const float offset = 1.05f * collected_;
        return roots ? orbit(site, rootPaths[collected_], 1.30f + speedup, 1.10f + speedup, offset)
            : orbit(site, dewPaths[collected_], .65f + speedup, .80f + speedup, offset);
    }

    Point hazard() const {
        const auto rate = hazardRate();
        return orbit({602.f, 326.f}, hazardRadius, rate.x, rate.y, hazardOffset);
    }

    Point hazardVelocity() const {
        const auto rate = hazardRate();
        return {hazardRadius.x * rate.x * std::cos(time_ * rate.x + hazardOffset),
                hazardRadius.y * rate.y * std::cos(time_ * rate.y + hazardOffset)};
    }

    float pulseRange() const {
        switch (phase_) {
        case Phase::CatchShip: return shipPulseRange;
        case Phase::Trial:
        case Phase::FreePlay: return organ_ == season::Organ::Roots ? 92.f : 148.f;
        case Phase::Rendezvous: return rescueRange;
        case Phase::Evolve:
        case Phase::Rescued: return 0.f;
        }
        return 0.f;
    }

    bool canRescue() const { return phase_ == Phase::Rendezvous && distance(target(), position_) <= rescueRange; }

    bool step(Input input, float dt) {
        if (!std::isfinite(dt) || dt <= 0.f) return false;
        dt = std::min(dt, .1f);
        flash_ = std::max(0.f, flash_ - dt);
        cooldown_ = std::max(0.f, cooldown_ - dt);
        slowdown_ = std::max(0.f, slowdown_ - dt);
        if (phase_ == Phase::Evolve || phase_ == Phase::Rescued) return false;

        time_ = std::fmod(time_ + dt, clockPeriod);
        if (distance(hazard(), position_) <= 72.f) slowdown_ = hazardDuration;

        input.x = std::isfinite(input.x) ? std::clamp(input.x, -1.f, 1.f) : 0.f;
        input.y = std::isfinite(input.y) ? std::clamp(input.y, -1.f, 1.f) : 0.f;
        const float speed = (input.boost ? boostSpeed : 260.f) * (slowed() ? .58f : 1.f);
        const float scale = speed / std::max(1.f, std::hypot(input.x, input.y));
        const float steering = 1.f - std::exp(-9.f * dt);
        velocity_.x += (input.x * scale - velocity_.x) * steering;
        velocity_.y += (input.y * scale - velocity_.y) * steering;
        moveAxis(position_.x, velocity_.x, dt, minX, maxX);
        moveAxis(position_.y, velocity_.y, dt, minY, maxY);

        if (phase_ == Phase::Rendezvous) return false;
        if (!input.pulse || cooldown_ > 0.f || distance(target(), position_) > pulseRange()) {
            hold_ = 0.f;
            return false;
        }

        if (organ_ == season::Organ::Membrane) {
            hold_ += dt;
            if (hold_ < membraneHold) return false;
        }
        hold_ = 0.f;
        flash_ = flashDuration;
        cooldown_ = pulseCooldown;

        if (phase_ == Phase::CatchShip) {
            phase_ = Phase::Evolve;
            velocity_ = {};
            return true;
        }

        if (score_ < std::numeric_limits<int>::max()) ++score_;
        if (++collected_ == trialTarget) {
            if (phase_ == Phase::Trial) phase_ = Phase::Rendezvous;
            else collected_ = 0;
        }
        return true;
    }

    bool evolve(season::Organ choice) {
        if (phase_ != Phase::Evolve || (choice != season::Organ::Roots && choice != season::Organ::Membrane)) return false;
        organ_ = choice;
        phase_ = Phase::Trial;
        cooldown_ = 0.f;
        return true;
    }

    bool rescue() {
        if (!canRescue()) return false;
        phase_ = Phase::Rescued;
        velocity_ = {};
        flash_ = transferDuration;
        return true;
    }

    bool continuePlaying() {
        if (phase_ != Phase::Rescued) return false;
        phase_ = Phase::FreePlay;
        collected_ = 0;
        flash_ = 0.f;
        return true;
    }

    bool selectStar(season::Star destination) {
        if (phase_ != Phase::FreePlay || destination == star_
            || (destination != season::Star::Cold && destination != season::Star::Warm)) return false;
        star_ = destination;
        collected_ = 0;
        hold_ = 0.f;
        return true;
    }

    bool save(std::ostream& out) const {
        std::ostringstream section;
        section.imbue(std::locale::classic());
        section << std::setprecision(std::numeric_limits<float>::max_digits10)
            << "PLANET_FLIGHT 1 " << static_cast<int>(phase_) << ' ' << static_cast<int>(organ_) << ' '
            << static_cast<int>(star_) << ' ' << collected_ << ' ' << score_ << ' '
            << position_.x << ' ' << position_.y << ' ' << velocity_.x << ' ' << velocity_.y << ' '
            << time_ << ' ' << flash_ << ' ' << cooldown_ << ' ' << hold_ << ' ' << slowdown_ << '\n';
        return static_cast<bool>(out << section.str());
    }

    bool load(std::istream& in) {
        std::string line;
        if (!std::getline(in >> std::ws, line)) return false;
        std::istringstream section(line);
        section.imbue(std::locale::classic());
        std::string magic;
        int version = 0, phase = 0, organ = 0, star = 0;
        Flight candidate;
        if (!(section >> magic >> version >> phase >> organ >> star >> candidate.collected_ >> candidate.score_
            >> candidate.position_.x >> candidate.position_.y >> candidate.velocity_.x >> candidate.velocity_.y
            >> candidate.time_ >> candidate.flash_ >> candidate.cooldown_ >> candidate.hold_ >> candidate.slowdown_)
            || magic != "PLANET_FLIGHT" || version != 1 || !(section >> std::ws).eof()) return false;
        if (phase < 0 || phase > static_cast<int>(Phase::FreePlay)
            || organ < 0 || organ > static_cast<int>(season::Organ::Membrane)
            || star < 0 || star > static_cast<int>(season::Star::Warm)) return false;
        candidate.phase_ = static_cast<Phase>(phase);
        candidate.organ_ = static_cast<season::Organ>(organ);
        candidate.star_ = static_cast<season::Star>(star);
        if (!candidate.valid()) return false;
        *this = candidate;
        return true;
    }

private:
    static constexpr float rescueRange = 120.f, boostSpeed = 410.f;
    static constexpr float membraneHold = .40f, pulseCooldown = .48f, hazardDuration = .36f, transferDuration = 1.35f;
    static constexpr float minX = 105.f, maxX = 1095.f, minY = 120.f, maxY = 540.f;
    static constexpr float clockPeriod = 125.663706f; // All orbit frequencies are multiples of .05 radians/sec.
    static constexpr Point hazardRadius{255.f, 149.f};
    static constexpr float hazardOffset = 1.15f;

    Phase phase_ = Phase::CatchShip;
    season::Organ organ_ = season::Organ::None;
    season::Star star_ = season::Star::None;
    Point position_{310.f, 365.f}, velocity_{};
    float time_ = 0.f, flash_ = 0.f, cooldown_ = 0.f, hold_ = 0.f, slowdown_ = 0.f;
    int collected_ = 0, score_ = 0;

    Point hazardRate() const {
        if (star_ == season::Star::Warm) return {1.f, 1.20f};
        if (star_ == season::Star::Cold) return {.45f, .65f};
        return {.70f, .95f};
    }

    Point orbit(Point center, Point radius, float xRate, float yRate, float offset = 0.f) const {
        return {center.x + radius.x * std::sin(time_ * xRate + offset),
                center.y + radius.y * std::sin(time_ * yRate + offset)};
    }

    static float distance(Point one, Point two) { return std::hypot(one.x - two.x, one.y - two.y); }

    static void moveAxis(float& position, float& velocity, float dt, float low, float high) {
        const float next = position + velocity * dt;
        position = std::clamp(next, low, high);
        if (position != next) velocity = 0.f;
    }

    bool valid() const {
        const auto within = [](float value, float low, float high) { return value >= low && value <= high; };
        if (!within(position_.x, minX, maxX) || !within(position_.y, minY, maxY)
            || !within(std::hypot(velocity_.x, velocity_.y), 0.f, boostSpeed + .01f)
            || !within(time_, 0.f, clockPeriod) || !within(flash_, 0.f, phase_ == Phase::Rescued ? transferDuration : flashDuration)
            || !within(cooldown_, 0.f, pulseCooldown) || !within(hold_, 0.f, membraneHold)
            || !within(slowdown_, 0.f, hazardDuration)) return false;
        if (time_ == clockPeriod || hold_ == membraneHold) return false;

        const bool collecting = phase_ == Phase::Trial || phase_ == Phase::FreePlay;
        if (hold_ > 0.f && (!collecting || organ_ != season::Organ::Membrane || cooldown_ > 0.f)) return false;
        if (phase_ == Phase::FreePlay) return organ_ != season::Organ::None && score_ >= trialTarget
            && collected_ >= 0 && collected_ < trialTarget && score_ - trialTarget >= collected_;
        if (star_ != season::Star::None || score_ != collected_) return false;
        if (phase_ == Phase::CatchShip || phase_ == Phase::Evolve) return organ_ == season::Organ::None && collected_ == 0;
        if (organ_ == season::Organ::None) return false;
        if (phase_ == Phase::Trial) return collected_ >= 0 && collected_ < trialTarget;
        return collected_ == trialTarget;
    }
};

} // namespace planet_flight
