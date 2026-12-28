#pragma once
#include "../Point.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <string>

namespace aim::training
{
enum class Mode
{
    Lobby,
    Normal,
    Easy,
    Survival
};
constexpr Mode activeMode(bool normal, bool easy, bool survival)
{
    return survival ? Mode::Survival : easy ? Mode::Easy : normal ? Mode::Normal : Mode::Lobby;
}
const char *label(Mode mode);
struct Settings
{
    bool drops{}, distance{}, size{};
    std::string text() const;
};
// Stable indices for saved records. The lobby shows the overall record.
constexpr int streakGroup(Mode mode, Settings settings)
{
    if (mode == Mode::Normal)
        return 3 + 4 * settings.drops + 2 * settings.distance + settings.size;
    return mode == Mode::Easy ? 1 : mode == Mode::Survival ? 2 : 0;
}
inline constexpr int streakGroupCount = streakGroup(Mode::Normal, {true, true, true}) + 1;
struct Frame
{
    double time{};
    float world{};
    Mode mode{};
    Settings settings{};
    int count{}, lives{}, countdown{};
    bool inField{}, resetting{}, returned{};
    uintptr_t ball{};
    Point position{}, velocity{}, car{};
};
struct Shot
{
    Mode mode{};
    Settings settings{};
    int drill{}, touches{};
    double end{};
    std::optional<double> speed, wallSpeed, timeToShot, x, z, distance;
    std::string drop, result, reason;
};
struct Stats
{
    int made{}, missed{}, streak{}, best{}, measuredMakes{};
    double sum{};
    std::optional<double> last;
    int group{};
    std::array<int, streakGroupCount> sessionBests{};
    int sessionBest(Mode mode, Settings settings) const
    {
        return sessionBests[streakGroup(mode, settings)];
    }
    void enter(Mode mode, Settings settings);
    void record(const Shot &shot);
    double accuracy() const;
};

// The same game observations feed this state machine live and in replay.
class Tracker
{
    struct Pending
    {
        Shot shot;
        int baseline;
        bool made, manual, timeout, countReset, wall;
        int observations{};
        bool ready(double time) const
        {
            return observations >= 2 && time - shot.end >= .08;
        }
    };
    std::optional<Pending> pending;
    Frame previous{};
    Shot current{};
    int drill{}, initialCount{}, samples{}, scoreTicks{};
    bool rose{}, hadBall{}, manualRequested{}, finalWall{}, finalTimeout{};
    double resetAt{}, lastTouch{-1}, start{};
    float startWorld{}, lastTouchWorld{};
    void begin(const Frame &f);
    void launch(const Frame &f, bool refine = false);
    void sampleFlight(const Frame &f);
    void observeEnd(const Frame &f);

  public:
    void touch(double time, float world);
    void manualReset(double time);
    std::optional<Shot> step(const Frame &f, bool countReset = true);
    std::optional<Shot> finish();
    std::optional<Shot> settle(double time);
    bool settling() const { return pending.has_value(); }
    int drillNumber() const
    {
        return drill;
    }
    Mode mode() const
    {
        return current.mode;
    }
    Settings settings() const
    {
        return current.settings;
    }
};
} // namespace aim::training
