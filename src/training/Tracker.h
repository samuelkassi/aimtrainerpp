#pragma once
#include "discovery/Motion.h"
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
const char *label(Mode mode);
struct Settings
{
    bool drops{}, distance{}, size{};
    std::string text() const;
};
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
        bool made, manual, timeout, countReset;
    };
    std::optional<Pending> pending;
    Frame previous{};
    Shot current{};
    int drill{}, initialCount{}, samples{};
    bool rose{}, missing{}, hadBall{}, manualRequested{};
    double resetAt{}, lastTouch{-1}, start{};
    float startWorld{};
    void begin(const Frame &f);
    void launch(const Frame &f);
    void sampleFlight(const Frame &f);
    void observeEnd(const Frame &f);

  public:
    void touch(double time, float world);
    void manualReset(double time);
    std::optional<Shot> step(const Frame &f, bool countReset = true);
    std::optional<Shot> finish();
    std::optional<Shot> settle(double time);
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
