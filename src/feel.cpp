#include "feel.h"

#include <cmath>

#include "car_model.h"
#include "game.h"
#include "maths.h"

constexpr int GEARS = 6;
constexpr double GEAR_TOPS[GEARS] = {0.21, 0.37, 0.54, 0.71, 0.87, 9};  // share of top speed

double shareOfTopSpeed() { return clamp(speedOf(game.run.car) / game.tuning.topSpeed, 0, 1); }

void Feel::reset() {
    const double now = clock;
    *this = {};
    clock = now;
}

double Feel::revs() const {
    const double top = gear == GEARS ? 1 : GEAR_TOPS[gear - 1];
    const double low = gear == 1 ? 0 : GEAR_TOPS[gear - 2] * 0.6;
    return clamp((shareOfTopSpeed() - low) / (top - low), 0, 1);
}

void Feel::update(double seconds) {
    const double speed = speedOf(game.run.car), share = shareOfTopSpeed();
    clock += seconds;

    int now = gear;
    while (now < GEARS && share > GEAR_TOPS[now - 1]) now++;
    while (now > 1 && share < GEAR_TOPS[now - 2] * 0.85) now--;
    if (now > gear && (game.input & THROTTLE)) kick = 1;
    gear = now;
    kick *= std::exp(-8 * seconds);

    // The push eases off a little at each gear change. It lets go slowly, so lifting
    // or braking never jolts the view.
    const double gained = (speed - speedOf(game.run.prev)) / DT, want = clamp(gained / 20, -1, 1) * (1 - 0.15 * kick);
    push += (want - push) * (1 - std::exp((want > push ? -5 : -2.5) * seconds));

    const bool boosting = game.run.car.boosting;
    if (boosting && boost < 0.2) jolt = 1;
    boost += (boosting - boost) * (1 - std::exp((boosting ? -12 : -3.5) * seconds));
    jolt *= std::exp(-4 * seconds);
    turbo += (game.run.car.turbo - turbo) * (1 - std::exp(-20 * seconds));
    if (game.run.car.turbo > lastTurbo) fired = game.run.car.turbo;
    lastTurbo = game.run.car.turbo;

    // Nitrous shakes the picture, hardest as it lights. Beside the road there is a
    // faint rumble, never more than a row. Nothing else shakes it.
    shakeClock += seconds;
    if (shakeClock > 0.033) {
        shakeClock = 0;
        const auto shaken = [](double size) { return game.calm ? 0 : (int)std::lround((chance() * 2 - 1) * size); };
        const double nitrous = 1.3 * boost + 1.5 * jolt, rumble = game.car.offRoad > 0.15 && speed > 6 ? 0.6 : 0;
        shakeX = shaken(nitrous), shakeY = shaken(std::fmax(nitrous, rumble));
    }
    makePuffs(seconds);
    moveCamera(seconds);
}

// Tyre smoke when launching, drifting or leaving the road.
void Feel::makePuffs(double seconds) {
    const Car& car = game.car;
    const double speed = speedOf(game.run.car), sideways = car.vel.z * std::cos(car.heading) - car.vel.x * std::sin(car.heading);
    const bool launching = (game.input & THROTTLE) && !game.run.finished && speed > 0.8 && speed < 11;
    const bool trail = car.side || (car.offRoad > 0.15 && speed > 5);
    // Cornering with grip stays under 2 m/s sideways and a drift reaches about 7.
    skid = clamp((std::fabs(sideways) - 2.5) / 4.5, launching ? 0.35 : 0, 1) * (1 - car.offRoad);
    smokeClock += seconds;
    if (smokeClock > 0.045) {
        smokeClock = 0;
        if (launching || trail)
            for (const double side : {-WHEEL_SIDE, WHEEL_SIDE}) {
                // At speed a puff is left behind in a moment, so in a trail it starts out grown.
                const double life = 0.3 + chance() * 0.25, size = 0.4 + chance() * 0.3;
                puffs.push_back({offset(car.pos, car.heading, AXLE_REAR - 0.35, side * (1 + chance() * 0.3)),
                                 {car.vel.x * 0.35 + (chance() - 0.5) * 2, car.vel.z * 0.35 + (chance() - 0.5) * 2},
                                 trail ? life * 0.3 : 0, life, size, car.turboSaved(game.tuning)});
            }
    }
    for (Puff& puff : puffs) {
        puff.age += seconds;
        puff.pos = {puff.pos.x + puff.vel.x * seconds, puff.pos.z + puff.vel.z * seconds};
    }
    std::erase_if(puffs, [](const Puff& puff) { return puff.age >= puff.life; });
}

// Follows behind, swinging round a moment after the car does so that turning is
// easy to see. Under power it falls back and the view widens, a little for the
// engine, more for a mini turbo and much more for nitrous. The road must stay easy to read all the time.
void Feel::moveCamera(double seconds) {
    const Car& car = game.car;
    View& view = game.view;
    const double speed = speedOf(car), fast = shareOfTopSpeed(), amount = game.calm ? 0.3 : 1;
    double want = car.heading;
    if (speed > 5 && std::cos(car.heading) * car.vel.x + std::sin(car.heading) * car.vel.z > 0) {
        const double slip = std::atan2(car.vel.z, car.vel.x) - car.heading;
        want += std::atan2(std::sin(slip), std::cos(slip)) * 0.5;
    }
    heading = snap ? want : want + (heading - want) * std::exp(-9 * seconds);
    snap = false;

    const double width = 60 + amount * (15 * fast * fast + 3 * std::fmax(push, 0) + 4 * turbo + boost * (6 + 5 * jolt));
    const double back = CAMERA_BACK + amount * ((push > 0 ? 1.0 : 0.3) * push - 0.6 * fast + 0.5 * turbo + boost);
    view.focal = view.height / 2.0 / std::tan(width * DEG2RAD / 2);
    view.horizon = (int)std::lround(view.height * (0.32 + amount * 0.006 * push));
    view.dir = {std::cos(heading), std::sin(heading)};
    view.eye = offset(car.pos, heading, -back, 0);
    view.eyeHeight = CAMERA_HEIGHT;     // high enough to see the road bend a long way off
}
