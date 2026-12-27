// Read a discovery session through the production detector, without BakkesMod.
#include "training/History.h"
#include <fstream>
#include <iostream>
#include <sstream>
#include <vector>
namespace fs = std::filesystem;
using namespace aim::training;

std::vector<std::string> split(const std::string &line)
{
    std::vector<std::string> f(1);
    bool quoted = false;
    for (char c : line)
    {
        if (c == '"')
            quoted = !quoted;
        else if (c == ',' && !quoted)
            f.emplace_back();
        else
            f.back() += c;
    }
    return f;
}
int wmain(int argc, wchar_t **argv)
try
{
    const bool exclude = argc == 4 && std::wstring_view(argv[3]) == L"--exclude-resets";
    if (argc != 3 && !exclude)
        throw std::runtime_error("Usage: replay <discovery folder> <new export folder> [--exclude-resets]");
    fs::path source = argv[1], output = argv[2];
    std::ifstream events(source / "events.csv"), ticks(source / "ticks.csv");
    if (!events || !ticks || !fs::create_directory(output))
        throw std::runtime_error("Need both discovery files and an unused output directory.");
    History history(output, [](auto message) { std::cerr << message << '\n'; });
    Stats stats;
    Tracker tracker;
    Frame f;
    std::string id, line, event;
    int index = 0;
    bool failed = false;
    auto emit = [&](std::optional<Shot> shot) {
        if (!shot)
            return;
        stats.record(*shot);
        if (!history.append(*shot, id, ++index, stats))
            failed = true;
        std::cout << shot->end << '\t' << label(shot->mode) << '\t' << shot->result << '\t' << shot->reason << '\t'
                  << shot->touches << '\n';
    };
    std::getline(events, event);
    std::getline(events, event);
    std::getline(ticks, line);
    while (std::getline(ticks, line))
    {
        auto r = split(line);
        if (r.size() != 15)
            continue;
        const double now = std::stod(r[0]);
        while (!event.empty() && std::stod(event) <= now)
        {
            auto e = split(event);
            std::getline(events, event);
            if (e.size() != 7)
                continue;
            const auto &name = e[3];
            if (e[2] == "event" && (name == "map_load" || name == "map_unload"))
            {
                emit(tracker.finish());
                tracker = {};
                f = {};
                stats = {};
                index = 0;
                if (name == "map_load")
                {
                    history = History(output, [](auto message) { std::cerr << message << '\n'; });
                    stats.best = history.select(output);
                    std::cout << "Map at " << e[0] << "s, previous best " << stats.best << '\n';
                }
                id = sessionId();
            }
            else if (e[2] == "touch" && name.ends_with("OnCarTouch"))
                tracker.touch(std::stod(e[0]), std::stof(e[1]));
            else if (e[2] == "event" && name.ends_with("PlayerResetTraining"))
                tracker.manualReset(std::stod(e[0]));
            else if (e[2] == "ball" && (name == "first" || name == "replaced" || name == "returned"))
                ++f.ball;
            else if ((e[2] == "snapshot" || e[2] == "var") && e[6].starts_with("Main#"))
            {
                bool on = e[5] == "1";
                if (name == "ClassicMode" && on)
                    f.mode = Mode::Normal;
                if (name == "EasyMode" && on)
                    f.mode = Mode::Easy;
                if (name == "SurvivalMode" && on)
                    f.mode = Mode::Survival;
                if (name == "Lives")
                    f.lives = std::stoi(e[5]);
                if (name == "CountdownValue")
                    f.countdown = std::stoi(e[5]);
                if (name == "ResetInField")
                    f.inField = on;
                if (name == "ResetButtonPressed")
                    f.resetting = on;
                if (name == "ReturnedToSpawn")
                    f.returned = on;
                if (name == "RandomTargets")
                    f.settings.size = on;
                if (name == "RandomDrops")
                    f.settings.drops = on;
                if (name == "RandomDistances")
                    f.settings.distance = on;
            }
        }
        f.time = now;
        f.world = std::stof(r[1]);
        f.count = std::stoi(r[14]);
        auto vec = [&](int i) { return aim::Point{std::stof(r[i]), std::stof(r[i + 1]), std::stof(r[i + 2])}; };
        f.car = vec(8);
        Frame sample = f;
        if (r[2].empty())
            sample.ball = 0;
        else
        {
            sample.position = vec(2);
            sample.velocity = vec(5);
        }
        const int previousDrill = tracker.drillNumber();
        emit(tracker.step(sample, !exclude));
        if (tracker.drillNumber() != previousDrill)
        {
            id = sessionId();
            index = 0;
            stats = {};
            stats.best = history.bestFor(tracker.mode(), tracker.settings());
        }
    }
    emit(tracker.finish());
    return failed ? 1 : 0;
}
catch (const std::exception &ex)
{
    std::cerr << ex.what() << '\n';
    return 1;
}
