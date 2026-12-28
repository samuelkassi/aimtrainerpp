// Stage 0 independent tests for discovery logging, event order and map lifetime.
// Runs the real src/DiscoveryPlugin.cpp and src/discovery/*.cpp against tests/fakesdk.
// Everything is driven the way the game does it: console commands, hooks and drawing.
// Synthetic data only. usage: stage0.exe <empty sandbox folder>
#include "discovery/Motion.h"
#include "bakkesmod/fake.h"
#include <chrono>
#include <fstream>
#include <iostream>
#include <set>
#include <thread>

namespace fs = std::filesystem;
std::shared_ptr<BakkesMod::Plugin::BakkesModPlugin> MakePlugin();
using Row = std::vector<std::string>;

int checks = 0, failures = 0;
void check(bool ok, const std::string &name, const std::string &got = {})
{
    ++checks;
    if (ok)
        return;
    ++failures;
    std::cout << "FAIL " << name << (got.empty() ? "" : "  got: " + got) << '\n';
}

// Strict enough to notice a broken quote or a row with the wrong column count.
std::vector<Row> ReadCsv(const fs::path &path)
{
    std::ifstream in(path);
    std::vector<Row> rows;
    Row row;
    std::string field;
    bool quoted = false;
    for (char c; in.get(c);)
    {
        if (quoted)
        {
            if (c == '"' && in.peek() == '"')
                field += static_cast<char>(in.get());
            else if (c == '"')
                quoted = false;
            else
                field += c;
        }
        else if (c == '"')
            quoted = true;
        else if (c == ',' || c == '\n')
        {
            row.push_back(std::move(field));
            field.clear();
            if (c == '\n')
            {
                rows.push_back(std::move(row));
                row.clear();
            }
        }
        else
            field += c;
    }
    return rows;
}
bool Near(const std::string &text, double value)
{
    return !text.empty() && std::abs(std::stod(text) - value) < 0.01;
}

const std::string kTick = "Function TAGame.Car_TA.SetVehicleInput";
const std::string kFrame = "Function Engine.GameViewportClient.Tick";
const std::string kReset = "Function TAGame.PlayerController_TA.PlayerResetTraining";
const std::string kPreLoad = "Function TAGame.LoadingScreen_TA.HandlePreLoadMap";
const std::string kPostLoad = "Function TAGame.LoadingScreen_TA.HandlePostLoadMap";
const std::string kDestroyed = "Function TAGame.GameEvent_Soccar_TA.Destroyed";
enum Col { T, World, Kind, Name, Old, New, Detail };

struct Rig
{
    std::map<std::string, uintptr_t> var;     // by VarName
    std::map<int, uintptr_t> trigger;         // DynamicTriggerVolume number to actor
    std::shared_ptr<BakkesMod::Plugin::BakkesModPlugin> plugin;
    fs::path root;

    static fake::World &w()
    {
        return fake::world();
    }
    explicit Rig(const fs::path &sandbox, const std::string &name)
    {
        w() = {};
        w().data = sandbox / name;
        root = w().data / "aimtrainerpp" / "discovery";
        loadMap(0);
        plugin = MakePlugin();
        plugin->gameWrapper = std::make_shared<GameWrapper>();
        plugin->cvarManager = std::make_shared<CVarManagerWrapper>();
        plugin->onLoad();
    }
    // Slot numbers read from the UPK by this session, not copied from the plugin.
    void loadMap(int layout, const std::string &omit = {}, const std::string &wrongType = {})
    {
        auto &world = w();
        var.clear();
        trigger.clear();
        world.server = world.add({"actor"});
        world.info = world.add({"actor"});
        world.car = world.add({"actor"});
        world.ball = world.add({"actor"});
        car({0, 2176, 53});
        ball({0, 0, 1100});
        fake::Object main{"sequence"};
        main.objects.push_back(0);                     // a null slot
        main.objects.push_back(world.add({"op"}));     // not a variable
        auto variable = [&](const std::string &kind, const std::string &name) {
            if (name != omit)
                main.objects.push_back(var[name] = world.add({name == wrongType ? "string" : kind, name}));
        };
        for (auto n : {"Count", "Streak", "Lives", "CountdownValue", "CarSpawnCount"})
            variable("int", n);
        for (auto n : {"ClassicMode", "EasyMode", "SurvivalMode", "RandomDrops", "RandomDistances", "RandomTargets",
                       "ResetButtonPressed", "ResetInField", "ReturnedToSpawn"})
            variable("bool", n);
        for (auto n : {"VelocityX", "VelocityY", "VelocityZ"})
            variable("float", n);
        for (auto n : {"BallSpawn", "CarSpawn"})
            variable("object", n);

        for (int n : {0, 1, 2, 7})
            trigger[n] = world.add({"actor"});
        for (auto &[n, a] : trigger)
            world.table[a].v = {0, -3392, -1500};
        world.table[trigger[1]].v = {0, -3392, 600};
        const std::map<int, std::vector<int>> slots[] = {
            {{2, {2}}, {0, {45, 55, 57}}, {1, {49, 52, 59}}, {7, {42, 43, 48}}},
            {{2, {66}}, {0, {11, 13, 23}}, {1, {9, 16, 19}}, {7, {20, 25, 26}}}};
        fake::Object child{"sequence"};
        for (int i = 0; i < 69; ++i)
            child.objects.push_back(world.add({"op"}));
        for (auto &[n, list] : slots[layout])
            for (int s : list)
            {
                fake::Object o{"object"};
                o.target = trigger[n];
                child.objects[s] = world.add(o);
            }
        // A nested int with the same name must never be taken for the score.
        fake::Object decoy{"sequence"};
        fake::Object other{"int", "Count"};
        other.i = 77;
        decoy.objects.push_back(world.add(other));
        main.nested = {0, world.add(decoy), world.add(child)};
        world.main = world.add(main);
    }
    void unloadMap()
    {
        w().table.clear();
        w().server = w().main = w().car = w().ball = w().info = 0;
    }
    void command(const std::string &name, std::vector<std::string> args)
    {
        args.insert(args.begin(), name);
        plugin->cvarManager->notifiers.at(name)(args);
    }
    void hook(const std::string &name)
    {
        auto [a, b] = plugin->gameWrapper->hooks.equal_range(name);
        check(a != b, "plugin hooks " + name);
        for (; a != b; ++a)
            a->second(name);
    }
    void tick(uintptr_t car = 0)
    {
        w().time += 1.f / 120;
        auto [a, b] = plugin->gameWrapper->carHooks.equal_range(kTick);
        check(a != b, "plugin hooks " + kTick);
        for (; a != b; ++a)
            a->second(CarWrapper(car ? car : w().car), nullptr, kTick);
    }
    void frame()
    {
        hook(kFrame);
    }
    std::vector<std::string> draw()
    {
        std::vector<std::string> out;
        for (auto &d : plugin->gameWrapper->drawables)
            d(CanvasWrapper{&out});
        return out;
    }
    void ball(Vector p, Vector v = {})
    {
        w().table[w().ball].v = p;
        w().table[w().ball].velocity = v;
    }
    void car(Vector p)
    {
        w().table[w().car].v = p;
    }
    fake::Object &variable(const std::string &name)
    {
        return w().table.at(var.at(name));
    }
    std::string lastLog()
    {
        auto &c = plugin->cvarManager->console;
        return c.empty() ? "" : c.back();
    }
    std::vector<fs::path> sessions()
    {
        std::vector<fs::path> out;
        if (fs::exists(root))
            for (auto &e : fs::directory_iterator(root))
                out.push_back(e.path());
        return out;
    }
    std::vector<Row> events()
    {
        auto s = sessions();
        return s.empty() ? std::vector<Row>{} : ReadCsv(s[0] / "events.csv");
    }
    std::vector<Row> ticks()
    {
        auto s = sessions();
        return s.empty() ? std::vector<Row>{} : ReadCsv(s[0] / "ticks.csv");
    }
    std::vector<Row> stopAndFind(const std::string &kind, const std::string &name = {})
    {
        command("aim_log", {"0"});
        return find(kind, name);
    }
    std::vector<Row> find(const std::string &kind, const std::string &name = {})
    {
        std::vector<Row> out;
        for (auto &r : events())
            if (r.size() == 7 && r[Kind] == kind && (name.empty() || r[Name] == name))
                out.push_back(r);
        return out;
    }
    // Fly the ball at the wall, then do what the map does at the end of a shot.
    void shoot(float speed, float endY)
    {
        float y = 0;
        while (y > endY)
        {
            y -= speed / 120;
            ball({0, y, 1100}, {0, -speed, 0}); // straight from the spawn, so only the put-back is a jump
            tick();
        }
        ball({0, 0, 1100});
    }
};

void Commands(const fs::path &sandbox)
{
    {
        Rig r(sandbox, "commands");
        check(r.draw().empty(), "nothing is drawn before logging");
        r.command("aim_mark", {"early"});
        check(r.sessions().empty(), "aim_mark before aim_log creates no files");
        r.command("aim_log", {});
        r.command("aim_log", {"2"});
        r.tick();
        r.frame();
        check(r.sessions().empty(), "only aim_log 1 starts logging");
        r.command("aim_log", {"1"});
        check(r.sessions().size() == 1, "aim_log 1 creates one session folder");
        auto drawn = r.draw();
        check(drawn.size() == 1, "the clock is the only text drawn", std::to_string(drawn.size()));
        const std::string clock = drawn.empty() ? "" : drawn[0];
        check(clock.size() == 12 && clock.starts_with("LOG ") && clock[8] == '.', "clock looks like LOG 0123.456", clock);
        r.command("aim_log", {"1"});
        check(r.sessions().size() == 1, "aim_log 1 twice keeps the same session");
        r.command("aim_mark", {"hello,", "a", "\"quoted\"", "note"});
        std::this_thread::sleep_for(std::chrono::milliseconds(120));
        r.tick();
        const double shown = std::stod(r.draw().at(0).substr(4));
        r.command("aim_log", {"0"});
        check(r.draw().empty(), "clock goes away after aim_log 0");
        auto t = r.ticks();
        check(t.size() == 2 && std::abs(std::stod(t[1][0]) - shown) < 0.02, "clock and the log's t agree within a frame");
        auto marks = r.find("mark");
        check(marks.size() == 1 && marks[0][Detail] == "hello, a \"quoted\" note", "aim_mark text survives commas and quotes");
        const auto size = fs::file_size(r.sessions()[0] / "events.csv");
        r.tick();
        r.frame();
        r.hook(kReset);
        r.command("aim_mark", {"late"});
        r.command("aim_log", {"0"});
        check(fs::file_size(r.sessions()[0] / "events.csv") == size, "nothing is written after aim_log 0");
        r.command("aim_log", {"1"});
        r.command("aim_log", {"0"});
        r.command("aim_log", {"1"});
        r.command("aim_log", {"0"});
        check(r.sessions().size() == 3, "each start gets its own folder, even within one second");
        std::uintmax_t largest = 0;
        for (auto &s : r.sessions())
            largest = std::max(largest, fs::file_size(s / "events.csv"));
        check(largest == size, "the first recording is untouched by later ones");
    }
    {
        Rig r(sandbox, "unload");
        r.command("aim_log", {"1"});
        r.tick();
        r.plugin->onUnload();
        check(r.find("event", "stop").size() == 1, "plugin unload closes the log properly");
        r.tick();
        r.frame();
        r.hook(kReset);
        check(r.find("event", "stop").size() == 1, "hooks do nothing after plugin unload");
    }
}

void MapDetection(const fs::path &sandbox)
{
    for (std::string name : {"Count", "Streak", "Lives", "ClassicMode", "RandomTargets"})
    {
        Rig r(sandbox, "no_" + name);
        r.loadMap(0, name);
        r.command("aim_log", {"1"});
        check(r.sessions().empty(), "other map refused: no main " + name);
        r.loadMap(0, {}, name);
        r.command("aim_log", {"1"});
        check(r.sessions().empty(), "other map refused: wrong type for " + name);
        r.loadMap(0);
        r.command("aim_log", {"1"});
        check(r.sessions().size() == 1, "right map accepted straight after a refused one");
    }
    Rig r(sandbox, "not_freeplay");
    fake::world().freeplay = false;
    r.command("aim_log", {"1"});
    check(r.sessions().empty(), "refused outside freeplay");
    r.unloadMap();
    r.command("aim_log", {"1"});
    check(r.sessions().empty() && fake::world().badReads == 0, "refused in the main menu without touching anything");
}

void Snapshot(const fs::path &sandbox)
{
    for (int layout : {0, 1})
    {
        Rig r(sandbox, "snapshot" + std::to_string(layout));
        r.loadMap(layout);
        r.variable("RandomDrops").b = true;
        r.variable("Count").i = 4;
        r.command("aim_log", {"1"});
        r.tick();
        r.command("aim_log", {"0"});
        auto e = r.events();
        check(!e.empty() && e[0] == Row{"t", "world_time", "kind", "name", "old", "new", "detail"}, "events.csv header");
        for (std::string n : {"RandomDrops", "RandomDistances", "RandomTargets", "Count", "Lives", "SurvivalMode"})
        {
            auto rows = r.find("snapshot", n);
            const size_t expected = n == "Count" ? 2 : 1; // the decoy is listed too
            check(rows.size() == expected, "starting value logged for " + n);
        }
        check(r.find("snapshot", "RandomDrops").at(0)[New] == "1", "snapshot has the real setting");
        auto t = r.ticks();
        check(!t.empty() && t[0] == Row{"t", "world_time", "ball_x", "ball_y", "ball_z", "ball_vx", "ball_vy", "ball_vz", "car_x",
                                        "car_y", "car_z", "car_vx", "car_vy", "car_vz", "count"},
              "ticks.csv header");
        check(t.size() == 2 && t[1].size() == 15 && t[1][14] == "4", "count column is the main score, not the nested one");
        std::set<std::string> active, all;
        for (auto &row : r.find("target"))
        {
            all.insert(row[Name]);
            if (row[Detail] == "active")
                active.insert(row[Name]);
        }
        check(all.size() == 4, "all four targets found, layout " + std::to_string(layout), std::to_string(all.size()));
        check(active == std::set<std::string>{"DynamicTriggerVolume_1"}, "medium is the active target");
    }
}

void Shots(const fs::path &sandbox)
{
    {
        Rig r(sandbox, "miss_at_zero");
        r.command("aim_log", {"1"});
        r.tick();
        for (int i = 0; i < 3; ++i)
        {
            r.shoot(2400, -3650);
            r.tick();
            r.tick();
        }
        auto jumps = r.stopAndFind("jump", "ball_position");
        check(jumps.size() == 3, "three misses at score 0 give three put-back rows", std::to_string(jumps.size()));
        check(r.find("var", "Count").empty(), "Count is silent on a miss at 0");
        check(r.find("wall", "y=-3300").size() == 3, "y -3300 once per shot");
        check(r.find("wall", "y=-3600").size() == 3, "y -3600 once per shot");
    }
    {
        Rig r(sandbox, "make");
        r.command("aim_log", {"1"});
        r.tick();
        r.shoot(3000, -3290);
        fake::world().table[r.trigger[1]].v = {1200, -3392, 300};
        r.tick();
        r.tick();
        r.variable("Count").i = 1;
        r.tick();
        r.command("aim_log", {"0"});
        auto jump = r.find("jump", "ball_position"), count = r.find("var", "Count"), target = r.find("target");
        check(jump.size() == 1 && count.size() == 1, "a make gives one put-back and one Count row");
        if (jump.size() == 1 && count.size() == 1)
        {
            check(count[0][Old] == "0" && count[0][New] == "1", "Count row has old and new");
            check(Near(count[0][World], std::stod(jump[0][World]) + 2.0 / 120), "Count delay is measurable to the tick");
        }
        check(target.size() == 5 && target.back()[New] == "1200,-3392,300", "the target move is logged with its position");
        check(r.ticks().back()[14] == "1", "ticks.csv count follows in the same tick");
    }
    {
        Rig r(sandbox, "short_changes");
        r.command("aim_log", {"1"});
        for (int i = 1; i <= 40; ++i)
        {
            r.variable("Count").i = i;
            r.variable("ResetButtonPressed").b = i % 2;
            r.variable("CountdownValue").i = 60 - i;
            r.tick();
        }
        r.command("aim_log", {"0"});
        for (std::string n : {"Count", "ResetButtonPressed", "CountdownValue"})
            check(r.find("var", n).size() == 40, "no flood control on " + n, std::to_string(r.find("var", n).size()));
    }
    {
        Rig r(sandbox, "touches");
        r.command("aim_log", {"1"});
        r.tick();
        r.hook("Function TAGame.Car_TA.OnHitBall");
        r.hook("Function TAGame.Ball_TA.OnCarTouch");
        r.hook(kReset);
        r.command("aim_log", {"0"});
        check(r.find("touch", "Function TAGame.Car_TA.OnHitBall").size() == 1, "OnHitBall logged");
        check(r.find("touch", "Function TAGame.Ball_TA.OnCarTouch").size() == 1, "OnCarTouch logged separately");
        check(r.find("event", kReset).size() == 1, "manual reset logged");
    }
    {
        Rig r(sandbox, "ball_object");
        r.command("aim_log", {"1"});
        r.tick();
        const auto old = fake::world().ball;
        fake::world().ball = fake::world().add({"actor"});
        fake::world().table.erase(old);
        r.ball({0, 0, 1100});
        r.tick();
        fake::world().ball = 0;
        r.tick();
        r.tick();
        r.command("aim_log", {"0"});
        check(r.find("ball", "replaced").size() == 1, "ball replacement logged");
        check(r.find("ball", "missing").size() == 1, "missing ball logged once");
        for (auto &row : r.ticks())
            check(row.size() == 15, "tick rows keep 15 columns without a ball", std::to_string(row.size()));
    }
    {
        Rig r(sandbox, "other_car");
        r.command("aim_log", {"1"});
        r.tick(fake::world().add({"actor"}));
        r.tick();
        r.command("aim_log", {"0"});
        check(r.ticks().size() == 2, "only the local car writes ticks");
    }
    {
        Rig r(sandbox, "columns");
        r.command("aim_log", {"1"});
        r.shoot(3000, -3650);
        r.tick();
        r.frame();
        r.command("aim_log", {"0"});
        for (auto &row : r.events())
            check(row.size() == 7, "every events row has 7 columns", std::to_string(row.size()));
        check(fake::world().badReads == 0, "normal play reads nothing dead");
    }
}

void Lifetime(const fs::path &sandbox)
{
    {
        Rig r(sandbox, "late_destroy");
        r.command("aim_log", {"1"});
        r.tick();
        r.hook(kPreLoad);
        r.unloadMap();
        r.loadMap(1);
        r.hook(kPostLoad);
        r.hook(kDestroyed);
        r.variable("Count").i = 11;
        r.tick();
        r.tick();
        r.command("aim_log", {"0"});
        auto rows = r.ticks();
        check(!rows.empty() && rows.back()[14] == "11", "a late Destroyed event cannot silence the new map");
        check(fake::world().badReads == 0, "late Destroyed never reads dead objects", fake::world().firstBadRead);
    }
    for (auto unload : {kPreLoad, kDestroyed})
    {
        Rig r(sandbox, unload == kPreLoad ? "reload_pre" : "reload_destroyed");
        r.command("aim_log", {"1"});
        r.tick();
        r.hook(unload);
        r.unloadMap();
        for (int i = 0; i < 5; ++i)
            r.frame();
        r.hook("Function TAGame.Ball_TA.OnCarTouch");
        check(fake::world().badReads == 0, "nothing dead is read after " + unload, fake::world().firstBadRead);
        r.loadMap(1);
        r.hook(kPostLoad);
        r.variable("Count").i = 3;
        r.tick();
        check(r.draw().size() == 1, "clock comes back after a map reload");
        r.command("aim_log", {"0"});
        check(r.sessions().size() == 1, "a map reload stays in the same session");
        check(r.find("event", "map_load").size() == 2, "both map loads logged");
        check(r.ticks().back()[14] == "3", "logging carries on after the reload");
        check(fake::world().badReads == 0, "the reload reads nothing dead", fake::world().firstBadRead);
    }
    {
        // The world vanishes with no unload event at all.
        Rig r(sandbox, "vanish");
        r.command("aim_log", {"1"});
        r.tick();
        r.unloadMap();
        r.frame();
        r.hook("Function TAGame.Ball_TA.OnCarTouch");
        r.command("aim_log", {"0"});
        check(fake::world().badReads == 0, "nothing dead is read if the map vanishes", fake::world().firstBadRead);
    }
    {
        Rig r(sandbox, "flush");
        r.command("aim_log", {"1"});
        r.variable("Count").i = 1;
        r.tick();
        const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(1000);
        while (std::chrono::steady_clock::now() < end)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(8));
            r.tick();
            r.frame();
        }
        check(r.find("var", "Count").size() == 1, "events reach the disk within a second");
        check(r.ticks().size() > 20, "ticks reach the disk within a second");
        fake::world().paused = true;
        r.frame();
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        r.frame();
        fake::world().paused = false;
        fake::world().time += 0.01f;
        r.frame();
        r.command("aim_log", {"0"});
        check(r.find("pause", "game_paused").size() == 3, "pause on and off logged");
        check(r.find("pause", "world_time").size() == 2, "frozen world time logged");
    }
}

// The ball put-back rule on its own, over the full range of speeds.
void Motion()
{
    const float step = 1.f / 120;
    for (float speed = 0; speed <= 6000; speed += 50)
    {
        aim::BallMotion m;
        bool jumped = false;
        float world = 100;
        for (float y = 0; y > -3200; y -= std::max(speed * step, 20.f), world += step)
            jumped |= m.observe({{0, y, 600}, {0, -speed, 0}, world}).jump;
        check(!jumped, "free flight is not a put-back at " + std::to_string(speed));
        check(m.observe({{0, 0, 1100}, {}, world}).jump, "put-back seen at " + std::to_string(speed));
    }
    aim::BallMotion m;
    m.observe({{0, 0, 100}, {}, 1});
    check(!m.observe({{0, -48, 100}, {0, -5800, 0}, 1 + step}).jump, "a hard hit on a still ball is not a put-back");
    check(!m.observe({{0, -2, 100}, {0, 5500, 0}, 1 + 2 * step}).jump, "a bounce is not a put-back");
    // Several physics steps can share one world time.
    aim::BallMotion s;
    s.observe({{0, 0, 100}, {0, -6000, 0}, 1});
    check(!s.observe({{0, -50, 100}, {0, -6000, 0}, 1}).jump, "a repeated world time is not a put-back");
}

// Not pass or fail: how the fixed y lines behave if the map puts the ball back on
// the same tick it touches a trigger. Trigger faces are from the UPK: -3374 for the
// targets, -3710 for the back wall. Ball radius is about 92.
void Measure()
{
    for (auto [label, line, touch] : {std::tuple{"miss, y=-3600", -3600.f, -3710.f + 92}, std::tuple{"make, y=-3300", -3300.f, -3374.f + 92}})
        for (float speed : {1000.f, 2000.f, 3000.f, 4000.f, 5000.f})
        {
            int seen = 0;
            for (int i = 0; i < 1000; ++i)
            {
                float y = -3000 - i / 1000.f * speed / 120;
                bool hit = false;
                for (; y > touch; y -= speed / 120)
                    hit |= y <= line;
                seen += hit;
            }
            std::cout << "NOTE " << label << " row at " << speed * 0.036f << " km/h: " << seen / 10.f << "% of shots\n";
        }
    aim::BallMotion m;
    m.observe({{0, 0, 1100}, {}, 1});
    std::cout << "NOTE reset with the ball still on its spawn gives a put-back row: "
              << (m.observe({{0, 0, 1100}, {}, 1.01f}).jump ? "yes" : "no") << '\n';
}

int main(int argc, char **argv)
{
    if (argc != 2)
        return 2;
    const fs::path sandbox = argv[1];
    Commands(sandbox);
    MapDetection(sandbox);
    Snapshot(sandbox);
    Shots(sandbox);
    Lifetime(sandbox);
    Motion();
    Measure();
    std::cout << checks << " checks, " << failures << " failures\n";
    return failures ? 1 : 0;
}
