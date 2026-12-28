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

void Stats::enter(Mode mode, Settings settings)
{
    const int next = streakGroup(mode, settings);
    if (next && next != group)
    {
        group = next;
        streak = 0;
    }
}

void Stats::record(const Shot &shot)
{
    enter(shot.mode, shot.settings);
    if (shot.result == "reset")
        return;
    last = shot.speed;
    if (shot.result == "made")
    {
        ++made;
        best = std::max(best, ++streak);
        sessionBests[group] = std::max(sessionBests[group], streak);
        sessionBests[0] = std::max(sessionBests[0], streak);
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

void Tracker::launch(const Frame &f, bool refine)
{
    if (!f.ball)
        return;
    const auto p = f.position, v = f.velocity;
    if (!refine)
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
    else if (refine)
        return;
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
    samples = scoreTicks = 0;
    manualRequested = rose = finalWall = finalTimeout = false;
    hadBall = f.ball != 0;
    launch(f);
}

void Tracker::touch(double time, float world)
{
    if (mode() == Mode::Lobby || (lastTouch >= 0 && world == lastTouchWorld && samples == 0))
        return;
    lastTouch = time;
    lastTouchWorld = world;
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
    if (pending->shot.mode == Mode::Survival && !pending->manual && !pending->wall &&
        (f.countdown == 0 || (previous.countdown == 1 && f.countdown > 1)))
        pending->timeout = true;
}

std::optional<Shot> Tracker::finish()
{
    if (!pending)
        return {};
    auto p = std::move(*pending);
    pending.reset();
    if (!p.made)
        scoreTicks = 0;
    p.shot.result = p.made ? "made" : p.manual && !p.countReset ? "reset" : "missed";
    p.shot.reason = p.made ? "target" : p.manual ? "reset" : p.timeout ? "timeout" : "wall";
    return std::move(p.shot);
}

std::optional<Shot> Tracker::settle(double time)
{
    // A viewport hitch alone cannot settle a shot. Observe two subsequent
    // physics samples and allow a delayed first Count rise before committing.
    if (pending && pending->ready(time))
        return finish();
    return {};
}

std::optional<Shot> Tracker::step(const Frame &f, bool countReset)
{
    std::optional<Shot> done;
    // ReturnedToSpawn stays set until the next Survival entry.
    const bool playing = f.inField && f.mode != Mode::Lobby && (f.mode != Mode::Survival || !f.returned);
    const bool same = f.mode == mode();
    if (pending)
    {
        // Keep the original score baseline until the map has settled. A second
        // replacement belongs to the same reset, as does a double score rise.
        if (same)
            observeEnd(f);
        if (playing && same && !current.touches && !manualRequested && !pending->ready(f.time))
        {
            if (f.ball)
                ++pending->observations;
            // A teleport can retain the previous flight velocity for one tick.
            if (f.ball && (!previous.ball || f.ball != previous.ball ||
                           f.position.distance(previous.position) > 45))
                launch(f);
            else if (f.ball && (pending->observations <= 3 || current.drop.empty()))
                launch(f, true);
            initialCount = f.count;
            if (scoreTicks)
                --scoreTicks;
            if (f.ball)
            {
                previous = f;
                hadBall = true;
            }
            return {};
        }
        done = finish();
        // A first rise on the boundary was consumed by observeEnd above.
        if (same)
            initialCount = f.count;
        rose = false;
    }

    // Game over can clear the field flag several ticks before the last put-back.
    if (!done && mode() == Mode::Survival && previous.lives > 0 && f.lives == 0 && !f.returned)
    {
        finalWall = hadBall && (previous.position.y < -3050 || (f.ball && f.position.y < -3050));
        finalTimeout = !finalWall && (f.countdown == 0 || previous.countdown == 1);
        // A freeze can hide the wall when the last life ends with time left.
        if (!finalTimeout && previous.countdown > 1 && current.touches)
            finalWall = true;
    }
    const bool finalReturn = finalWall || finalTimeout;
    if (mode() == Mode::Lobby || (!same && !(finalReturn && f.mode == Mode::Lobby)))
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
    // A second Count increment can arrive after the CSV flush during a hitch.
    // Bound the guard in physics samples so a missing touch cannot hide a later make.
    if (current.touches || reset)
        scoreTicks = 0;
    if (scoreTicks)
    {
        initialCount = f.count;
        --scoreTicks;
    }
    rose |= f.count > initialCount;
    if (!f.ball)
    {
        // Preserve the last valid sample across a temporary observation gap.
        if (!playing && !lostLife && !expired && !reset && !finalReturn)
            current = {};
        return done;
    }
    const bool replaced = hadBall && f.ball != previous.ball;
    const float dt = std::max(f.world - previous.world, 1.f / 120);
    const float allowance = std::max(f.velocity.length(), previous.velocity.length()) * dt + 25;
    const float movement = previous.position.distance(f.position);
    const bool gap = f.world - previous.world > .05f;
    // After a freeze the ball could have flown anywhere within the allowance. The map ending the
    // shot, or the ball going back further than either velocity explains, still means a put-back.
    const float retreat = f.position.y - previous.position.y;
    const bool ended = rose || f.count < previous.count || reset || lostLife || finalReturn;
    const bool putBack = ended || retreat > std::max({0.f, previous.velocity.y, f.velocity.y}) * dt + 300;
    const bool beyond = movement > allowance;
    const bool jump = hadBall && (gap ? putBack || (beyond && (previous.car.distance(f.car) > 2300 * dt + 25 || retreat > 500))
                                      : beyond);
    const bool nearWall = hadBall && previous.position.y < -3050;
    const bool wall = finalWall || nearWall;
    const bool lobbyCar = f.car.y > 8000 && previous.car.y < 8000;
    const bool manual = reset || (lobbyCar && playing && !lostLife && !expired && f.car.y > 9900);
    const bool timeout = survival && !manual && !wall && (expired || finalTimeout);
    const bool entering = f.time - start < .08 && !current.touches && !manual;
    // A lateral correction mid-flight is not a return to a launch position.
    const bool sideLaunch = std::abs(f.position.x) > 2400 && f.position.z > 900;
    const bool carMoved = previous.car.distance(f.car) > 2300 * dt + 25;
    const bool launchArea = (f.position.y >= -100 || sideLaunch) && (retreat > 300 || carMoved);
    const bool returned = replaced || (manual && lobbyCar) ||
        (jump && (wall || manual || rose || timeout || (movement > 300 && (ended || launchArea))));
    // A final Survival timeout can return directly to the lobby.
    if (returned && !entering && (playing || timeout || finalWall || (lostLife && wall)))
    {
        current.end = f.time;
        if (nearWall && !current.wallSpeed)
            current.wallSpeed = previous.velocity.length() * .036;
        pending = Pending{std::move(current), initialCount, rose, manual, timeout, countReset, wall};
        begin(f);
        scoreTicks = 6; // 50 ms at 120 Hz, independent of render stalls.
        if (!playing)
            current = {};
    }
    else if (!playing && !finalReturn)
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
    return done;
}
} // namespace aim::training
