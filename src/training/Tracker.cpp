#include "Tracker.h"
#include <utility>

namespace aim::training
{
const char *label(Mode mode)
{
    switch (mode)
    {
    case Mode::Normal:
        return "Normal";
    case Mode::Easy:
        return "Easy";
    case Mode::Survival:
        return "Survival";
    default:
        return "Lobby";
    }
}

std::string Settings::text() const
{
    std::string s;
    auto add = [&](const char *name) {
        if (!s.empty())
            s += '+';
        s += name;
    };
    if (drops)
        add("drops");
    if (distance)
        add("distance");
    if (size)
        add("size");
    return s.empty() ? "none" : s;
}

void Stats::record(const Shot &shot)
{
    if (shot.result == "reset")
        return;
    last = shot.speed;
    if (shot.result == "made")
    {
        ++made;
        best = std::max(best, ++streak);
        if (last)
        {
            sum += *last;
            ++measuredMakes;
        }
    }
    else
    {
        ++missed;
        streak = 0;
    }
}

double Stats::accuracy() const
{
    return made + missed ? 100.0 * made / (made + missed) : 0;
}

void Tracker::launch(const Frame &f)
{
    if (!f.ball)
        return;
    const auto p = f.position, v = f.velocity;
    current.distance = p.y;
    if (p.x < -2400 && v.x > 700)
        current.drop = "left";
    else if (p.x > 2400 && v.x < -700)
        current.drop = "right";
    else if (v.y > 950 && v.z > 400)
        current.drop = "powershot";
    else if (current.mode == Mode::Easy)
    {
        current.drop = v.x < -10 ? "roll_left" : v.x > 10 ? "roll_right" : v.y > 200 ? "roll" : "static";
    }
    else if (p.z > 900 && std::abs(v.y) < 100)
    {
        current.drop = std::abs(p.x) > 0.5f ? "aerial" : "default";
    }
    else
        current.drop.clear();
}

void Tracker::begin(const Frame &f)
{
    current = {};
    current.mode = f.mode;
    current.drill = drill;
    current.settings = f.settings;
    initialCount = f.count;
    start = f.time;
    startWorld = f.world;
    lastTouch = -1;
    samples = 0;
    manualRequested = rose = missing = false;
    hadBall = f.ball != 0;
    launch(f);
}

void Tracker::touch(double time, float world)
{
    if (mode() == Mode::Lobby || (lastTouch >= 0 && time - lastTouch < .003))
        return;
    lastTouch = time;
    ++current.touches;
    current.speed.reset();
    samples = 0;
    current.timeToShot = std::max(0.f, world - startWorld);
}

void Tracker::manualReset(double time)
{
    if (mode() != Mode::Lobby)
    {
        manualRequested = true;
        resetAt = time;
    }
}

void Tracker::sampleFlight(const Frame &f)
{
    if (current.touches && f.time > lastTouch && samples < 3 && ++samples == 3)
        current.speed = f.velocity.length() * .036;
    // Keep an actual crossing separate from a near-wall sample.
    constexpr float wall = -3393;
    if (!current.wallSpeed && f.position.y <= -3300)
        current.wallSpeed = f.velocity.length() * .036;
    if (!current.x && previous.ball && previous.position.y > wall && f.position.y <= wall)
    {
        float fraction = (previous.position.y - wall) / (previous.position.y - f.position.y);
        current.x = std::lerp(previous.position.x, f.position.x, fraction);
        current.z = std::lerp(previous.position.z, f.position.z, fraction);
        current.wallSpeed = f.velocity.length() * .036;
    }
}

void Tracker::observeEnd(const Frame &f)
{
    if (!pending)
        return;
    pending->made |= f.count > pending->baseline;
    if (pending->shot.mode == Mode::Survival && !pending->manual && pending->shot.reason != "wall" &&
        (f.countdown == 0 || f.lives < previous.lives))
        pending->timeout = true;
}

std::optional<Shot> Tracker::finish()
{
    if (!pending)
        return {};
    auto p = std::move(*pending);
    pending.reset();
    p.shot.result = p.made ? "made" : p.manual && !p.countReset ? "reset" : "missed";
    p.shot.reason = p.made ? "target" : p.manual ? "reset" : p.timeout ? "timeout" : "wall";
    return std::move(p.shot);
}

std::optional<Shot> Tracker::settle(double time)
{
    if (pending && time - pending->shot.end >= .05)
        return finish();
    return {};
}

std::optional<Shot> Tracker::step(const Frame &f, bool countReset)
{
    std::optional<Shot> done;
    const bool playing = f.inField && !f.returned && f.mode != Mode::Lobby;
    const bool same = f.mode == mode();
    if (pending)
    {
        // Keep the original score baseline until the map has settled. A second
        // replacement belongs to the same reset, as does a double score rise.
        if (same)
            observeEnd(f);
        if (playing && same && f.time - pending->shot.end < .05 && !current.touches && !manualRequested)
        {
            // A teleport can retain the previous flight velocity for one tick.
            if (f.ball && (current.drop.empty() || !previous.ball || f.ball != previous.ball ||
                           f.position.distance(previous.position) > 45))
                launch(f);
            initialCount = f.count;
            previous = f;
            hadBall |= f.ball != 0;
            missing = !f.ball;
            return {};
        }
        done = finish();
        rose = false;
    }

    if (mode() == Mode::Lobby || !same)
    {
        if (playing)
        {
            ++drill;
            begin(f);
        }
        else
            current = {};
        previous = f;
        return done;
    }

    const bool reset = (manualRequested && f.time - resetAt <= .5) || (f.resetting && !previous.resetting);
    const bool survival = mode() == Mode::Survival;
    const bool lostLife = survival && previous.lives > f.lives;
    const bool expired = survival && (f.countdown == 0 || (previous.countdown == 1 && f.countdown > 1));
    rose |= f.count > initialCount;
    if (!f.ball)
    {
        missing = hadBall;
        if (!playing && !lostLife && !expired && !reset)
            current = {};
        return done;
    }
    const bool replaced = hadBall && (missing || f.ball != previous.ball);
    const float dt = std::clamp(f.world - previous.world, 1.f / 120, 0.05f);
    const float allowance = std::max(f.velocity.length(), previous.velocity.length()) * dt + 25;
    const float movement = previous.position.distance(f.position);
    const bool gap = f.world - previous.world > .05f;
    const bool jump = hadBall && movement > allowance &&
                      (!gap || previous.car.distance(f.car) > 250 || f.position.y - previous.position.y > 500 ||
                       rose || reset || lostLife);
    const bool wall = hadBall && previous.position.y < -3050;
    const bool lobbyCar = f.car.y > 8000 && previous.car.y < 8000;
    const bool manual = reset || (lobbyCar && playing && !lostLife && !expired && f.car.y > 9900);
    const bool timeout = survival && !manual && !wall && (expired || lostLife);
    const bool entering = f.time - start < .08 && !current.touches && !manual;
    const bool returned =
        replaced || (jump && (movement > 300 || wall || manual || rose || timeout)) || (manual && lobbyCar);
    // A final Survival timeout can return directly to the lobby.
    if (returned && !entering && (playing || timeout || (lostLife && wall)))
    {
        current.end = f.time;
        if (wall && !current.wallSpeed)
            current.wallSpeed = previous.velocity.length() * .036;
        if (wall)
            current.reason = "wall";
        pending = Pending{std::move(current), initialCount, rose, manual, timeout, countReset};
        begin(f);
        if (!playing)
            current = {};
    }
    else if (!playing)
        current = {};
    else if (!hadBall || (entering && (jump || replaced)))
    {
        launch(f);
        initialCount = f.count;
        rose = false;
    }
    else
        sampleFlight(f);
    previous = f;
    hadBall = true;
    missing = false;
    return done;
}
} // namespace aim::training
