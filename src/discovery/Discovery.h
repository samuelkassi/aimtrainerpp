#pragma once
#include "bakkesmod/plugin/bakkesmodplugin.h"
#include "bakkesmod/wrappers/includes.h"
#include "Motion.h"
#include <chrono>
#include <fstream>
#include <map>
#include <set>
#include <vector>

namespace aim
{
#define AIM_DISCOVERY_VERSION "0.0.2"
class Discovery
{
  public:
    Discovery(std::shared_ptr<GameWrapper> g, std::shared_ptr<CVarManagerWrapper> c) : game(g), console(c)
    {
    }
    void start();
    void stop();
    void mark(const std::string &note);
    void status();
    void placement(void *params);
    void frame();
    void tick(CarWrapper car);
    void event(const std::string &name, bool unload, bool touch);
    std::string clockText() const;

  private:
    struct Variable
    {
        uintptr_t address;
        std::string key, name, type, value;
    };
    struct Target
    {
        uintptr_t variable;
        std::string name, position;
    };
    std::shared_ptr<GameWrapper> game;
    std::shared_ptr<CVarManagerWrapper> console;
    std::ofstream events, ticks;
    std::chrono::steady_clock::time_point origin;
    double now = 0, nextFlush = 0, blockedUntil = 0;
    float world = 0, lastWorld = -1;
    double lastAdvance = 0;
    int paused = -1;
    bool frozen = false;
    bool loading = false, missing = false, ticked = false;
    double lastTick = -1;
    uintptr_t sequence = 0, blocked = 0, carId = 0, ballId = 0;
    std::vector<Variable> vars;
    std::vector<Target> targets;
    struct Placement
    {
        int trigger;
        uintptr_t vector;
    };
    std::map<uintptr_t, Placement> actions;
    std::map<std::string, std::string> active;
    std::string lastCandidate;
    std::string count;
    Point carPosition{};
    BallMotion motion;

    double seconds() const;
    bool attach();
    void detach();
    void collect(SequenceWrapper seq, std::string path, std::set<uintptr_t> &seen, int depth);
    void findTargets(SequenceWrapper seq);
    void bindPlacements(SequenceWrapper seq);
    void recordTarget(const std::string &name, Point location, const std::string &source);
    void pendingWalls(const BallMotion &before);
    void sampleTime();
    void poll(bool initial, bool mainOnly = false);
    void flush();
    void row(const std::string &kind, const std::string &name, const std::string &before = {},
             const std::string &after = {}, const std::string &detail = {});
};
} // namespace aim
