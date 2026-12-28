#include "Discovery.h"
#include "bakkesmod/wrappers/Engine/WorldInfoWrapper.h"
#include "bakkesmod/wrappers/kismet/SequenceVariableWrapper.h"
#include "bakkesmod/wrappers/kismet/SequenceWrapper.h"
#include <format>
#include <filesystem>
#include <ctime>
#include <cstring>

namespace aim
{
namespace fs = std::filesystem;
namespace
{
// CSV escaping and Kismet type checks from Rings ++ discovery.
std::string CsvField(const std::string &text)
{
    if (text.find_first_of(",\"\r\n") == std::string::npos)
        return text;
    std::string out = "\"";
    for (const char c : text)
    {
        if (c == '"')
            out += '"';
        out += c;
    }
    out += '"';
    return out;
}

std::string Hex(std::uintptr_t address)
{
    return address == 0 ? std::string("none") : std::format("0x{:X}", address);
}

// Empty for objects that are not variables. ObjectList is checked
// before Actor because an object list is also an object variable.
std::string TypeName(SequenceVariableWrapper &var)
{
    if (var.IsInt())
        return "int";
    if (var.IsFloat())
        return "float";
    if (var.IsBool())
        return "bool";
    if (var.IsString())
        return "string";
    if (var.IsVector())
        return "vector";
    if (var.IsObjectList())
        return "object_list";
    if (var.IsActor())
        return "object";
    return {};
}

Point point(Vector v)
{
    return {v.X, v.Y, v.Z};
}

// Some SDK builds do not classify SeqVar_Object as IsActor. Check the
// editor object label only for the map's known, repeated trigger slots.
template <class T> bool objectVariable(T &v)
{
    if (v.IsObjectList())
        return false;
    if (v.IsActor())
        return true;
    if constexpr (requires { v.GetObjName(); })
    {
        auto label = v.GetObjName();
        return !label.IsNull() && label.ToString() == "Object";
    }
    return false;
}
std::string xyz(Point p)
{
    return std::format("{},{},{}", p.x, p.y, p.z);
}
Sample sample(ActorWrapper actor, float world)
{
    return {point(actor.GetLocation()), point(actor.GetVelocity()), world};
}
std::string valueOf(SequenceVariableWrapper v, const std::string &type)
{
    if (type == "int")
        return std::to_string(v.GetInt());
    if (type == "float")
        return std::format("{}", v.GetFloat());
    if (type == "bool")
        return v.GetBool() ? "1" : "0";
    if (type == "string")
        return v.GetString();
    if (type == "vector")
        return xyz(point(v.GetVector()));
    if (type == "object_list")
        return std::format("count={}", v.GetObjectList().Count());
    return Hex(v.GetActor().memory_address);
}
} // namespace

double Discovery::seconds() const
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now() - origin).count();
}

std::string Discovery::clockText() const
{
    if (!events.is_open() || !sequence)
        return {};
    return std::format("LOG {:08.3f}", seconds());
}

void Discovery::sampleTime()
{
    now = seconds();
    auto server = game->GetCurrentGameState();
    if (!server)
        return;
    auto info = server.GetWorldInfo();
    if (info)
        world = info.GetTimeSeconds();
}

void Discovery::row(const std::string &kind, const std::string &name, const std::string &before,
                    const std::string &after, const std::string &detail)
{
    events << std::format("{:.3f},{:.6f},", now, world) << kind << ',' << CsvField(name) << ',' << CsvField(before)
           << ',' << CsvField(after) << ',' << CsvField(detail) << '\n';
}

void Discovery::start()
{
    if (events.is_open())
        return console->log("Aim Trainer ++ is already logging.");
    origin = std::chrono::steady_clock::now();
    blocked = 0;
    if (!attach())
        return console->log("Load Coco's Aim Training in Free Play before aim_log 1.");

    auto root = game->GetDataFolder() / "aimtrainerpp" / "discovery";
    std::error_code error;
    fs::create_directories(root, error);
    std::time_t stamp = std::time(nullptr);
    std::tm local{};
    localtime_s(&local, &stamp);
    char date[32]{};
    std::strftime(date, sizeof(date), "%Y%m%d_%H%M%S", &local);
    fs::path dir;
    // Reserve a new directory even if two sessions start in the same second.
    for (unsigned i = 0; !error; ++i)
    {
        dir = root / (i ? std::format("{}_{}", date, i) : std::string(date));
        if (fs::create_directory(dir, error))
            break;
    }
    if (!error)
    {
        events.open(dir / "events.csv");
        ticks.open(dir / "ticks.csv");
    }
    if (!events.is_open() || !ticks.is_open())
    {
        if (events.is_open())
            events.close();
        if (ticks.is_open())
            ticks.close();
        detach();
        return console->log("Aim Trainer ++ could not create the discovery CSV files.");
    }
    events << "t,world_time,kind,name,old,new,detail\n";
    ticks << "t,world_time,ball_x,ball_y,ball_z,ball_vx,ball_vy,ball_vz,car_x,car_y,car_z,car_vx,car_vy,car_vz,"
             "count\n";
    origin = std::chrono::steady_clock::now();
    console->log(L"Aim Trainer ++ " AIM_DISCOVERY_VERSION L" recording in " + dir.wstring());
    sampleTime();
    poll(true);
    flush();
}

void Discovery::stop()
{
    if (!events.is_open())
        return;
    now = seconds();
    row("event", "stop");
    events.close();
    ticks.close();
    detach();
    console->log(events && ticks ? "Aim Trainer ++ logging stopped."
                                 : "Aim Trainer ++ write failed. Check disk space.");
}

void Discovery::flush()
{
    events.flush();
    ticks.flush();
    nextFlush = now + 0.5;
    if (!events || !ticks)
        stop();
}

void Discovery::mark(const std::string &note)
{
    if (!events.is_open() || !sequence || note.empty())
        return console->log("Use aim_mark <text> while logging on the map.");
    sampleTime();
    row("mark", "note", "", "", note);
    flush();
}

void Discovery::detach()
{
    sequence = carId = ballId = 0;
    vars.clear();
    targets.clear();
    actions.clear();
    active.clear();
    lastCandidate.clear();
    missing = ticked = false;
    lastTick = -1;
    count.clear();
    motion = {};
    paused = -1;
    lastWorld = -1;
    frozen = false;
}

bool Discovery::attach()
{
    if (loading)
        return false;
    auto server = game->GetCurrentGameState();
    auto main = server && game->IsInFreeplay() ? game->GetMainSequence() : SequenceWrapper(0);
    if (sequence && main.memory_address == sequence)
        return true;
    if (sequence)
    {
        now = seconds();
        row("event", "map_unload");
        detach();
    }
    if (!main || (main.memory_address == blocked && seconds() < blockedUntil))
        return false;
    std::set<std::string> ints{"Count", "Streak", "Lives"};
    std::set<std::string> bools{"ClassicMode", "RandomTargets"};
    auto objects = main.GetSequenceObjects();
    for (int i = 0; i < objects.Count(); ++i)
    {
        auto obj = objects.Get(i);
        if (!obj)
            continue;
        SequenceVariableWrapper v(obj.memory_address);
        if (v.IsInt())
            ints.erase(v.GetVarName());
        if (v.IsBool())
            bools.erase(v.GetVarName());
    }
    if (!ints.empty() || !bools.empty())
    {
        blocked = main.memory_address;
        blockedUntil = seconds() + 1;
        return false;
    }
    sequence = main.memory_address;
    blocked = 0;
    std::set<uintptr_t> seen;
    collect(main, "Main", seen, 0);
    if (events.is_open())
    {
        sampleTime();
        poll(true);
    }
    return true;
}

void Discovery::collect(SequenceWrapper seq, std::string path, std::set<uintptr_t> &seen, int depth)
{
    if (!seq || depth > 32 || !seen.insert(seq.memory_address).second)
        return;
    auto objects = seq.GetSequenceObjects();
    for (int i = 0; i < objects.Count(); ++i)
    {
        auto object = objects.Get(i);
        if (!object)
            continue;
        SequenceVariableWrapper v(object.memory_address);
        auto type = TypeName(v);
        if (!type.empty())
            vars.push_back({object.memory_address, std::format("{}#{}", path, i), v.GetVarName(), type, {}});
    }
    bindPlacements(seq);
    if (targets.empty() && objects.Count() == 69)
        findTargets(seq);
    auto children = seq.GetNestedSequences();
    for (int i = 0; i < children.Count(); ++i)
        collect(children.Get(i), std::format("{}/{}", path, i), seen, depth + 1);
}

// UPK exports 756..760. Each triple is the SetLocation operation, the
// DynamicTriggerVolume suffix and the Location input in SequenceObjects.
// Check the vector layout before binding either order of the same sequence.
void Discovery::bindPlacements(SequenceWrapper seq)
{
    auto objects = seq.GetSequenceObjects();
    const int size = objects.Count();
    if (size != 69 && size != 65 && size != 27)
        return;
    auto vectorAt = [&](int slot) -> uintptr_t {
        auto obj = objects.Get(slot);
        if (!obj || !SequenceVariableWrapper(obj.memory_address).IsVector())
            return 0;
        return obj.memory_address;
    };
    struct Link
    {
        int action, trigger, input;
    };
    auto bind = [&](std::initializer_list<Link> links) {
        for (auto [op, trigger, input] : links)
        {
            auto node = objects.Get(op);
            if (auto vector = vectorAt(input); node && vector)
                actions.emplace(node.memory_address, Placement{trigger, vector});
        }
    };
    if (size == 69 && vectorAt(68) && vectorAt(65) && vectorAt(3))
        bind({{4, 2, 3},
              {6, 7, 67},
              {7, 0, 66},
              {10, 0, 65},
              {11, 7, 68},
              {12, 1, 67},
              {13, 1, 66},
              {14, 0, 68},
              {15, 7, 65},
              {17, 1, 65}});
    else if (size == 69 && vectorAt(0) && vectorAt(3) && vectorAt(65))
        bind({{51, 1, 3},
              {53, 7, 3},
              {54, 0, 0},
              {55, 1, 2},
              {56, 1, 1},
              {57, 7, 0},
              {58, 0, 3},
              {61, 0, 2},
              {62, 7, 1},
              {64, 2, 65}});
    else if (size == 65 && vectorAt(0) && vectorAt(3))
        bind({{43, 1, 3},
              {45, 7, 3},
              {46, 0, 0},
              {47, 1, 1},
              {48, 1, 2},
              {49, 7, 0},
              {50, 0, 3},
              {53, 0, 1},
              {54, 7, 2}});
    else if (size == 27 && vectorAt(0) && vectorAt(1))
        bind({{22, 2, 1}, {23, 0, 0}, {24, 7, 0}, {25, 1, 0}});
    else if (size == 27 && vectorAt(0) && vectorAt(19))
        bind({{15, 1, 19}, {16, 7, 19}, {21, 0, 19}, {22, 2, 0}});
}

void Discovery::placement(void *params)
{
    if (!params || !sequence || loading || !events.is_open() || actions.empty())
        return;
    // The event's first argument is the Kismet action. Only use its identity
    // to look up a previously checked vector. Never dereference the parameter.
    uintptr_t op{};
    std::memcpy(&op, params, sizeof(op));
    if (!actions.contains(op) || !attach())
        return;
    auto it = actions.find(op);
    if (it == actions.end())
        return;
    auto [id, vector] = it->second;
    sampleTime();
    recordTarget(std::format("DynamicTriggerVolume_{}", id), point(SequenceVariableWrapper(vector).GetVector()),
                 "placement");
}

void Discovery::recordTarget(const std::string &name, Point location, const std::string &source)
{
    const auto pos = xyz(location);
    auto previous = active.find(name);
    std::string old = previous == active.end() ? "" : previous->second;
    if (location.z >= 0)
        active[name] = pos;
    else
        active.erase(name);
    row("target", name, old, pos, location.z >= 0 ? "active" : "parked");
    row("target_source", name, "", source);
}

void Discovery::status()
{
    if (!sequence || !events.is_open())
        return console->log("Aim Trainer ++ " AIM_DISCOVERY_VERSION ": no active recording.");
    if (active.size() == 1)
    {
        auto &[name, pos] = *active.begin();
        const char *size = name.ends_with("_0")   ? "big"
                           : name.ends_with("_1") ? "medium"
                           : name.ends_with("_7") ? "small"
                                                  : "easy";
        console->log(std::format("Aim Trainer ++ " AIM_DISCOVERY_VERSION ": {} {} at {}", size, name, pos));
        row("status", name, "", pos, size);
    }
    else
        console->log(std::format("Aim Trainer ++ " AIM_DISCOVERY_VERSION ": {} active triggers, {} action bindings, last candidate {}",
                                 active.size(), actions.size(), lastCandidate.empty() ? "none" : lastCandidate));
    flush();
}

void Discovery::findTargets(SequenceWrapper seq)
{
    // SequenceObjects indices from the UPK, zero based. The two copies of
    // SetRandomTargetLocation have different orders. Require the repeated
    // references to each trigger to agree before reading any actor position.
    struct Layout
    {
        int easy, big[3], medium[3], small[3];
    };
    constexpr Layout layouts[] = {{2, {45, 55, 57}, {49, 52, 59}, {42, 43, 48}},
                                  {66, {11, 13, 23}, {9, 16, 19}, {20, 25, 26}}};
    auto objects = seq.GetSequenceObjects();
    auto actorId = [&](int slot) -> uintptr_t {
        auto obj = objects.Get(slot);
        if (!obj)
            return 0;
        SequenceVariableWrapper v(obj.memory_address);
        if (!objectVariable(v))
            return 0;
        return v.GetActor().memory_address;
    };
    for (auto &layout : layouts)
    {
        std::set<uintptr_t> ids{actorId(layout.easy)};
        for (auto slots : {layout.big, layout.medium, layout.small})
        {
            auto id = actorId(slots[0]);
            if (id == actorId(slots[1]) && id == actorId(slots[2]))
                ids.insert(id);
        }
        if (ids.size() != 4 || ids.contains(0))
            continue;
        auto add = [&](int slot, int number) {
            targets.push_back(
                {objects.Get(slot).memory_address, std::format("DynamicTriggerVolume_{}", number), {}});
        };
        add(layout.big[0], 0);
        add(layout.medium[0], 1);
        add(layout.easy, 2);
        add(layout.small[0], 7);
        return;
    }
}

void Discovery::poll(bool initial, bool mainOnly)
{
    if (initial)
    {
        row("event", "map_load", "", game->GetCurrentMap(),
            std::format("{} variables, {} triggers", vars.size(), targets.size()));
        row("event", "target_bindings", "", std::to_string(actions.size()), AIM_DISCOVERY_VERSION);
        if (targets.empty() && actions.empty())
            console->log("Aim Trainer ++ found no target bindings. Use aim_status after entering a drill.");
    }
    for (auto &v : vars)
    {
        // collect visits the main sequence before its children.
        if (mainOnly && !v.key.starts_with("Main#"))
            break;
        auto value = valueOf(SequenceVariableWrapper(v.address), v.type);
        if (!initial && value == v.value)
            continue;
        if (v.name == "Count" && v.key.starts_with("Main#"))
            count = value;
        if (v.type == "vector" && value.find(",-3393,") != std::string::npos)
        {
            lastCandidate = value;
            row("target_candidate", v.key, v.value, value, "wall vector, size unverified");
        }
        row(initial ? "snapshot" : "var", v.name.empty() ? v.key : v.name, v.value, value, v.key + " " + v.type);
        v.value = std::move(value);
    }
    if (mainOnly)
        return;
    for (auto &t : targets)
    {
        auto actor = SequenceVariableWrapper(t.variable).GetActor();
        if (!actor)
            continue;
        auto p = point(actor.GetLocation());
        auto pos = xyz(p);
        if (pos != t.position)
        {
            recordTarget(t.name, p, "actor");
            t.position = std::move(pos);
        }
    }
}

void Discovery::frame()
{
    if (!events.is_open())
        return;
    if (!attach())
    {
        now = seconds();
        if (now >= nextFlush)
            flush();
        return;
    }
    sampleTime();
    // Keep polling during respawns and input gaps. The tick hook remains
    // authoritative when it is running. No synthetic tick rows are added.
    poll(false, ticked && game->GetLocalCar());
    ticked = false;
    int state = game->IsPaused() ? 1 : 0;
    if (state != paused)
    {
        row("pause", "game_paused", paused < 0 ? "" : std::to_string(paused), std::to_string(state));
        paused = state;
    }
    if (world != lastWorld)
    {
        if (frozen)
            row("pause", "world_time", "frozen", "running");
        frozen = false;
        lastAdvance = now;
        lastWorld = world;
    }
    else if (!frozen && now - lastAdvance > 0.25)
    {
        row("pause", "world_time", "running", "frozen");
        frozen = true;
    }
    if (now >= nextFlush)
        flush();
}

void Discovery::pendingWalls(const BallMotion &before)
{
    for (int plane : {-3300, -3600})
    {
        if (before.possibleContact(static_cast<float>(plane), world))
            row("wall_estimate", std::format("y={}", plane), xyz(before.last.position), "",
                std::format("possible trigger contact, no sampled crossing, velocity={}",
                            xyz(before.last.velocity)));
    }
}

void Discovery::tick(CarWrapper car)
{
    if (!events.is_open() || !car || !attach())
        return;
    auto local = game->GetLocalCar();
    if (!local || local.memory_address != car.memory_address)
        return;
    sampleTime();
    ticked = true;
    if (lastTick >= 0 && now - lastTick > .05)
        row("gap", "local_ticks", "", std::format("{:.3f}", now - lastTick), "seconds");
    lastTick = now;
    poll(false);
    auto c = sample(car, world);
    if (carId != car.memory_address)
        row("car", "local_car", Hex(carId), Hex(car.memory_address));
    if (carId && carPosition.distance(c.position) > 250.f)
        row("jump", "car_position", xyz(carPosition), xyz(c.position));
    carId = car.memory_address;
    carPosition = c.position;

    auto server = game->GetCurrentGameState();
    auto ball = server ? server.GetBall() : BallWrapper(0);
    std::string fields = ",,,,,";
    if (ball)
    {
        auto b = sample(ball, world);
        if (ball.memory_address != ballId || missing)
        {
            const bool same = ball.memory_address == ballId;
            if (motion.valid && !missing)
                pendingWalls(motion);
            row("ball",
                !ballId ? "first"
                : same  ? "returned"
                        : "replaced",
                Hex(ballId), Hex(ball.memory_address),
                std::format("from={} to={} velocity={}", motion.valid ? xyz(motion.last.position) : "unknown",
                            xyz(b.position), xyz(b.velocity)));
            if (motion.valid)
                row("jump", "ball_position", xyz(motion.last.position), xyz(b.position),
                    same ? "returned after missing" : "object replaced");
            ballId = ball.memory_address;
            motion = {};
            missing = false;
        }
        fields = xyz(b.position) + "," + xyz(b.velocity);
        auto before = motion;
        auto previous = before.last;
        auto changes = motion.observe(b);
        if (changes.jump)
        {
            pendingWalls(before);
            row("jump", "ball_position", xyz(previous.position), xyz(b.position),
                std::format("{}world_dt={} speed_before={} speed_after={}",
                            changes.gap ? "uncertain after gap, " : "", world - previous.world,
                            previous.velocity.length(), b.velocity.length()));
        }
        if (changes.reached3300)
            row("wall", "y=-3300", "", xyz(b.position), xyz(b.velocity));
        if (changes.reached3600)
            row("wall", "y=-3600", "", xyz(b.position), xyz(b.velocity));
    }
    else if (motion.valid && !missing)
    {
        pendingWalls(motion);
        row("ball", "missing", Hex(ballId), "", xyz(motion.last.position));
        missing = true;
    }
    ticks << std::format("{:.3f},{:.6f},{},{},{},{}\n", now, world, fields, xyz(c.position), xyz(c.velocity),
                         count);
    if (now >= nextFlush)
        flush();
}

void Discovery::event(const std::string &name, bool unload, bool touch)
{
    if (name.ends_with("HandlePostLoadMap"))
    {
        loading = false;
        blocked = 0;
        if (!events.is_open() || !attach())
            return;
    }
    // Destroyed may arrive after the new world has loaded. Detach old
    // wrappers below, but only PreLoad requires a matching PostLoad.
    if (unload && name.ends_with("HandlePreLoadMap"))
        loading = true;
    if (!events.is_open() || !sequence)
        return;
    if (unload)
    {
        // Do not query the outgoing world during teardown.
        now = seconds();
        row("event", "map_unload", "", "", name);
        detach();
        flush();
    }
    else
    {
        sampleTime();
        row(touch ? "touch" : "event", name);
    }
}
} // namespace aim
