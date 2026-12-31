#include "feel.h"

#include <cmath>

#include "car_model.h"
#include "game.h"
#include "maths.h"
#include "rock.h"
#include "scene.h"

constexpr int GEARS = 6;
constexpr double GEAR_TOPS[GEARS] = {0.21, 0.37, 0.54, 0.71, 0.87, 9};  // share of top speed

double shareOfTopSpeed() { return clamp(speedOf(game.run.car) / game.tuning.topSpeed, 0, 1); }

void Glide::follow(double goal, double haste, double seconds) {
    const double away = at - goal, pull = speed + haste * away, left = std::exp(-haste * seconds);
    at = goal + (away + pull * seconds) * left;
    speed = (speed - haste * pull * seconds) * left;
}

void Feel::reset() {
    const double now = clock;
    *this = {};
    clock = now;
}

double Feel::revs() const {
    if (!game.run.started) return idle;
    const double top = gear == GEARS ? 1 : GEAR_TOPS[gear - 1];
    const double low = gear == 1 ? 0 : GEAR_TOPS[gear - 2] * 0.6;
    return clamp((shareOfTopSpeed() - low) / (top - low), 0, 1);
}

void Feel::update(double seconds) {
    const double speed = speedOf(game.run.car), share = shareOfTopSpeed();
    clock += seconds;
    slowing = (game.input & BRAKE) || (speed > 1 && !(game.input & THROTTLE) && !game.run.car.boosting);
    poseCar(seconds);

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
    const double pushing = boostOf(game.run.car, game.tuning);
    turbo += (pushing - turbo) * (1 - std::exp(-20 * seconds));
    if (pushing > lastTurbo) fired = std::fmax(game.run.car.turbo, game.run.car.launch);
    lastTurbo = pushing;
    const bool revving = !game.run.started && (game.input & THROTTLE);
    idle += ((revving ? 0.8 + 0.08 * chance() : 0) - idle) * (1 - std::exp((revving ? -7 : -4) * seconds));

    // Nitrous shakes the picture, hardest as it lights. Beside the road there is a
    // faint rumble, never more than a row. Nothing else shakes it.
    shakeClock += seconds;
    if (shakeClock > 0.033) {
        shakeClock = 0;
        const auto shaken = [](double size) { return game.calm ? 0 : (int)std::lround((chance() * 2 - 1) * size); };
        const double loose = game.track.wayOf(game.run.nearest).dirt ? 0.35 : 0.15;     // none on a dirt road itself
        const double nitrous = 1.3 * boost + 1.5 * jolt, rumble = game.car.offRoad > loose && speed > 6 ? 0.6 : 0;
        shakeX = shaken(nitrous), shakeY = shaken(std::fmax(nitrous, rumble));
    }
    makePuffs(seconds);
    lookAround(seconds);
    moveCamera(seconds);
}

// The air is clear up in the mountains and above a valley, and thick in the deep woods. It
// changes slowly from one to the other, and the light of a tunnel quickly.
void Feel::lookAround(double seconds) {
    const int here = game.run.nearest;
    const Scenery around = game.track.scenery[here];
    const bool deep = around == Scenery::WOODS && !game.track.bridge[here];
    const double far = deep ? 210 : around == Scenery::MOUNTAIN || around == Scenery::WOODS ? 420 : 260;
    clear = snap ? far : far + (clear - far) * std::exp(-0.7 * seconds);
    woods = snap ? deep : woods + (deep - woods) * (1 - std::exp(-1.1 * seconds));
    under += (game.track.tunnel[here] - under) * (1 - std::exp(-9 * seconds));
}

// A drift looks wilder than it drives: the car is drawn further round than it is, and
// more so in a harder turn, but still a little when it is steered against. The physics
// know nothing of this.
void Feel::poseCar(double seconds) {
    const Car& car = game.run.car;
    const int way = car.side ? car.side : car.slideFor;
    hang.follow(way * HANG_OUT * (0.4 + 0.6 * std::fmax(car.turning * way, 0)), 11, seconds);
    game.frame = frameOf(placeOnGround(game.car.pos, game.run.nearest), game.car.heading + hang.at);
    // Any faster, and the spokes would seem to turn backwards.
    roll = std::fmod(roll + std::fmin(speedOf(game.car) / WHEEL_RADIUS, 20) * seconds, 2 * PI);
}

// Tyre smoke when launching, drifting or leaving the road.
void Feel::makePuffs(double seconds) {
    const Car& car = game.car;
    const double speed = speedOf(game.run.car), sideways = car.vel.z * std::cos(car.heading) - car.vel.x * std::sin(car.heading);
    const Vector3 vel = {(float)car.vel.x, 0, (float)car.vel.z};
    const double along = Vector3DotProduct(vel, game.frame.forward), aside = Vector3DotProduct(vel, game.frame.right);    // as it is drawn
    const bool launching = (game.input & THROTTLE) && !game.run.finished && speed < 11;
    const bool sliding = car.slideFor && car.slide < 1, trail = car.side || sliding || (car.offRoad > 0.15 && speed > 5);
    // Cornering with grip stays under 2 m/s sideways and a drift reaches about 7.
    skid = clamp((std::fabs(sideways) - 2.5) / 4.5, sliding ? 0.6 : launching ? 0.35 : 0, 1) * (1 - car.offRoad);
    smokeClock += seconds;
    if (smokeClock > 0.045) {
        smokeClock = 0;
        if (launching || trail)
            for (const double side : {-WHEEL_SIDE, WHEEL_SIDE}) {
                // At speed a puff is left behind in a moment, so in a trail it starts out grown.
                const double life = 0.3 + chance() * 0.25, size = 0.4 + chance() * 0.3;
                const Vector3 pos = game.frame.at(AXLE_REAR - 0.35, side * (1 + chance() * 0.3), 0);
                const Vector3 later = game.frame.at(AXLE_REAR - 0.35 + along * 0.35 + (chance() - 0.5) * 2, side + aside * 0.35 + (chance() - 0.5) * 2, 0.7);
                puffs.push_back({pos, Vector3Subtract(later, pos),
                                 trail ? life * 0.3 : 0, life, size, std::fmax(car.turboSaved(game.tuning), game.run.started ? 0 : game.run.startBoost())});
            }
    }
    for (Puff& puff : puffs) {
        puff.age += seconds;
        puff.pos = Vector3Add(puff.pos, Vector3Scale(puff.vel, (float)seconds));
    }
    std::erase_if(puffs, [](const Puff& puff) { return puff.age >= puff.life; });
}

// Follows behind, swinging round a moment after the car does so that turning is
// easy to see. Under power it falls back and the view widens, a little for the
// engine and a lot for a boost, but it always glides there. When the car slides over
// before a drift it stays where it is for a moment, which shows the slide. The road must
// stay easy to read all the time, so on a hill it already tilts with the road some way
// ahead.
void Feel::moveCamera(double seconds) {
    const Car& car = game.car;
    View& view = game.view;
    const double speed = speedOf(car), fast = shareOfTopSpeed(), amount = game.calm ? 0.3 : 1;
    double want = car.heading;
    if (speed > 5 && std::cos(car.heading) * car.vel.x + std::sin(car.heading) * car.vel.z > 0) {
        const double slip = std::atan2(car.vel.z, car.vel.x) - car.heading;
        want += wrapAngle(slip) * 0.5;
    }
    // Halfway between the slope here and the one from here to a little further on.
    Place place = placeOnGround(car.pos, game.run.nearest);
    const Track& track = game.track;
    const auto step = [&](int from, int to) { return std::hypot(track.line[to].x - track.line[from].x, track.line[to].z - track.line[from].z); };
    double along = 0;
    int ahead = track.next(game.run.nearest);
    const double height = track.height[ahead];
    while ((track.wayOf(ahead).first || ahead + 1 < track.ways[0].last) && along < 26) along += step(ahead, track.next(ahead)), ahead = track.next(ahead);
    const double further = along > 0 ? std::atan((track.height[ahead] - height) / along) : 0;
    const double tilt = 0.4 * place.pitch + 0.6 * further;
    heading = snap ? want : want + (heading - want) * std::exp(-9 * seconds);
    pitch = snap ? tilt : tilt + (pitch - tilt) * std::exp(-8 * seconds);
    const double wide = 60 + amount * (15 * fast * fast + 3 * std::fmax(push, 0) + 14 * turbo + boost * (6 + 8 * jolt));
    const double far = CAMERA_BACK + amount * ((push > 0 ? 1.0 : 0.3) * push - 0.6 * fast + 2.2 * turbo + 1.4 * boost);
    if (snap) width.at = wide, back.at = far;
    width.follow(wide, 10, seconds);
    back.follow(far, 10, seconds);
    snap = false;
    view.focal = view.height / 2.0 / std::tan(width.at * DEG2RAD / 2);
    view.horizon = (int)std::lround(view.height * (0.32 + amount * 0.006 * push));
    view.pitch = place.pitch = pitch;
    view.eye = frameOf(place, heading);
    view.eye.pos = view.eye.at(-back.at, 0, CAMERA_HEIGHT);    // high enough to see the road bend a long way off
    late = {late.x + car.slid.x - seen.x, late.z + car.slid.z - seen.z};
    late = {late.x * std::exp(-5 * seconds), late.z * std::exp(-5 * seconds)};
    seen = car.slid;
    view.eye.pos.x -= (float)late.x, view.eye.pos.z -= (float)late.z;

    // In a tunnel it stays between the walls, and elsewhere above the ground.
    const Way& way = track.wayOf(game.run.nearest);
    int behind = game.run.nearest;
    for (double metres = 0; behind > way.first && metres < back.at; behind--) metres += step(behind - 1, behind);
    bool inside = false;
    for (int i = behind; i > way.first && step(i, behind) < 14; i--) inside |= track.tunnel[i];
    for (int i = behind; i < way.last && step(behind, i) < 14; i++) inside |= track.tunnel[i];
    if (!inside) {
        view.eye.pos.y = std::fmax(view.eye.pos.y, (float)landUnder(view.eye.pos) + 2);
    } else if (track.tunnel[behind]) {
        const double room = track.halfWidth - way.narrower + KERB_WIDTH + TUNNEL_VERGE - 0.9, aside = track.beside({view.eye.pos.x, view.eye.pos.z}, behind);
        const double over = (aside - clamp(aside, -room, room)) / step(behind, behind + 1);
        const Vec2 a = track.line[behind], b = track.line[behind + 1];
        view.eye.pos.x += (float)((b.z - a.z) * over), view.eye.pos.z -= (float)((b.x - a.x) * over);
    }
}
