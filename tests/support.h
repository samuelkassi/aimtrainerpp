// Shared by the Stage 1 and Stage 2 tests: checks, file helpers and a rig that runs the real plugin.
#pragma once
#include "bakkesmod/fake.h"
#include "training/History.h"
#include <chrono>
#include <fstream>
#include <iostream>
#include <set>
#include <sstream>
#include <thread>

namespace fs = std::filesystem;
using namespace aim::training;
std::shared_ptr<BakkesMod::Plugin::BakkesModPlugin> MakePlugin();

int checks = 0, failures = 0;
void check(bool ok, const std::string &name, const std::string &got = {})
{
    ++checks;
    if (ok)
        return;
    ++failures;
    std::cout << "FAIL " << name << (got.empty() ? "" : "  got: " + got) << '\n';
}
void expect(const std::string &got, const std::string &want, const std::string &name)
{
    check(got == want, name, got + "  wanted: " + want);
}
std::string ReadText(const fs::path &p)
{
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
void WriteText(const fs::path &p, const std::string &s)
{
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << s;
}
std::vector<std::vector<std::string>> Rows(const fs::path &p)
{
    std::vector<std::vector<std::string>> out;
    std::istringstream in(ReadText(p));
    for (std::string line; std::getline(in, line);)
    {
        if (line.ends_with('\r'))
            line.pop_back();
        std::vector<std::string> row(1);
        for (char c : line)
            if (c == ',')
                row.emplace_back();
            else
                row.back() += c;
        out.push_back(row);
    }
    return out;
}

const std::string kHeader =
    "shot_id,session_id,drill_id,date,time,mode,result,reason,touches,shot_speed_kmh,wall_speed_kmh,time_to_shot_s,"
    "streak_after,target_size,target_x,target_z,ball_x,ball_z,drop_type,spawn_distance,settings,random_drops,"
    "random_distances,random_targets";
std::string OldRow(int streak, const std::string &mode = "Normal")
{
    return std::format("a-1,a,a-1,2026-12-26,10:00:00,{},made,target,1,90.00,,1.000,{},,,,,,default,0.00,none,0,0,0\r\n", mode,
                       streak);
}
struct Rig
{
    static constexpr const char *ints[] = {"Count", "Streak", "Lives", "CountdownValue"};
    static constexpr const char *bools[] = {"ClassicMode",   "EasyMode",      "SurvivalMode",       "RandomDrops",    "RandomDistances",
                                            "RandomTargets", "ResetInField", "ResetButtonPressed", "ReturnedToSpawn"};
    std::map<std::string, uintptr_t> var;
    std::shared_ptr<BakkesMod::Plugin::BakkesModPlugin> plugin;
    static fake::World &w()
    {
        return fake::world();
    }
    Rig(const fs::path &data, std::map<std::string, std::string> saved = {})
    {
        w() = {};
        w().data = data;
        loadMap();
        load(saved);
    }
    void load(std::map<std::string, std::string> saved = {})
    {
        plugin = MakePlugin();
        plugin->gameWrapper = std::make_shared<GameWrapper>();
        plugin->cvarManager = std::make_shared<CVarManagerWrapper>();
        plugin->cvarManager->saved = saved;
        plugin->onLoad();
    }
    void loadMap(const std::string &omit = {})
    {
        auto &x = w();
        var.clear();
        x.server = x.add({"actor"});
        x.info = x.add({"actor"});
        x.car = x.add({"actor"});
        x.ball = x.add({"actor"});
        x.table[x.car].v = {0, 7440, 17};
        fake::Object main{"sequence"}, nested{"sequence"}, decoy{"int", "Count"};
        main.objects = {0, x.add({"op"})};
        for (auto n : ints)
            if (n != omit)
                main.objects.push_back(var[n] = x.add({"int", n}));
        for (auto n : bools)
            if (n != omit)
                main.objects.push_back(var[n] = x.add({"bool", n}));
        decoy.i = 50;
        nested.objects.push_back(x.add(decoy));
        main.nested.push_back(x.add(nested));
        x.main = x.add(main);
    }
    void unloadMap()
    {
        w().table.clear();
        w().server = w().main = w().car = w().ball = w().info = 0;
    }
    int &count()
    {
        return w().table.at(var.at("Count")).i;
    }
    bool &flag(const std::string &n)
    {
        return w().table.at(var.at(n)).b;
    }
    void hook(const std::string &name)
    {
        auto [a, b] = plugin->gameWrapper->hooks.equal_range(name);
        check(a != b, "plugin hooks " + name);
        for (; a != b; ++a)
            a->second(name);
    }
    void tick()
    {
        w().time += 1.f / 120;
        const std::string name = "Function TAGame.Car_TA.SetVehicleInput";
        auto [a, b] = plugin->gameWrapper->carHooks.equal_range(name);
        for (; a != b; ++a)
            a->second(CarWrapper(w().car), nullptr, name);
        hook("Function Engine.GameViewportClient.Tick");
    }
    // The plugin runs on the real clock: let its 50 ms grouping and 80 ms entry windows pass.
    void settle()
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(90));
        tick();
        tick();
    }
    void enter(const std::string &mode)
    {
        flag(mode) = flag("ResetInField") = true;
        spawn();
        tick();
        settle();
    }
    void leave(const std::string &mode)
    {
        flag(mode) = flag("ResetInField") = false;
        w().table[w().car].v = {0, 9000, 53};
        tick();
        settle();
    }
    void reload()
    {
        hook("Function TAGame.LoadingScreen_TA.HandlePreLoadMap");
        unloadMap();
        loadMap();
        hook("Function TAGame.LoadingScreen_TA.HandlePostLoadMap");
        tick();
    }
    void spawn()
    {
        w().table[w().ball].v = {0, 0, 1100};
        w().table[w().ball].velocity = {};
        w().table[w().car].v = {0, 2176, 53};
    }
    void shot(bool made)
    {
        hook("Function TAGame.Ball_TA.OnCarTouch");
        auto &b = w().table[w().ball];
        b.velocity = {0, -3000, 0};
        for (; b.v.Y > (made ? -3285 : -3625); b.v.Y -= 25)
            tick();
        count() = made ? count() + 1 : 0;
        spawn();
        tick();
        settle();
    }
    std::string panel()
    {
        std::vector<std::string> out;
        for (auto &d : plugin->gameWrapper->drawables)
            d(CanvasWrapper{&out});
        std::string s;
        for (auto &t : out)
            s += t + "|";
        return s;
    }
    void command(const std::string &name)
    {
        plugin->cvarManager->notifiers.at(name)({name});
    }
    std::string said()
    {
        auto &c = plugin->cvarManager->console;
        return c.empty() ? "" : c.back();
    }
};
bool Has(const std::string &text, const std::string &part)
{
    return text.find(part) != std::string::npos;
}

const std::string kBests = "Current streak|Session best|All-time best|";
