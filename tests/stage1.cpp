// Stage 1 independent tests for detection, storage and the training plugin.
// Runs the real TrainingPlugin.cpp and src/training against tests/fakesdk. Synthetic data only.
// Sim mirrors the two Stage 0 recordings. ReturnEvidence also injects artificial gaps.
// usage: stage1.exe <empty sandbox folder>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "bakkesmod/fake.h"
#include "support.h"
#include "training/HistoryWorker.h"
#include <atomic>
#include <map>

// The map, as recorded: 6.1 ms ticks, and the same order of changes for each outcome.
struct Sim
{
    static constexpr float dt = 0.0061f;
    Tracker tracker;
    Frame f;
    std::vector<Shot> shots;
    bool countReset = true;

    Sim()
    {
        f.time = 100;
        f.world = 40;
        f.ball = 0x100;
        f.position = {0, 0, 93};
        f.car = {0, 7440, 17};
    }
    void tick(float step = dt)
    {
        f.time += step;
        f.world += step;
        if (auto s = tracker.step(f, countReset))
            shots.push_back(*s);
        if (auto s = tracker.settle(f.time))
            shots.push_back(*s);
    }
    void wait(float seconds)
    {
        for (float t = 0; t < seconds; t += dt)
            tick();
    }
    void place()
    {
        f.position = {0, 0, 1100};
        f.velocity = {};
        f.car = {0, 2176, 53};
    }
    void enter(Mode mode)
    {
        f.mode = mode;
        f.inField = true;
        if (mode == Mode::Survival)
            f.lives = 3, f.countdown = 6;
        ++f.ball;
        f.position = {0, 0, 1100};
        f.velocity = {};
        tick();
        tick();
        f.car = {0, 2176, 53};
        wait(.4f);
    }
    void fly(float speed, float endY, float seconds = 10)
    {
        f.velocity = {0, -speed, 0};
        for (; f.position.y > endY && seconds > 0; seconds -= dt)
        {
            f.position.y -= speed * dt;
            f.car.y = std::max(-2500.f, f.car.y - 1400 * dt);
            tick();
        }
    }
    void hit(float speed, float endY, float seconds = 10)
    {
        tracker.touch(f.time + .001, f.world);
        tracker.touch(f.time + .0015, f.world); // recorded: two callbacks for one contact
        fly(speed, endY, seconds);
    }
    void make(int rises = 1)
    {
        hit(2400, -3290);
        ++f.count;
        place();
        tick();
        tick();
        for (int i = 1; i < rises; ++i)
        {
            ++f.count;
            tick();
        }
        wait(.4f);
    }
    void miss()
    {
        hit(2400, -3625);
        if (f.mode == Mode::Survival)
        {
            --f.lives;
            f.countdown = 6;
        }
        else
            f.count = 0;
        tick();
        tick();
        place();
        tick();
        wait(.4f);
    }
    void reset()
    {
        tracker.manualReset(f.time + .001);
        ++f.ball;
        f.position = {0, 0, 99.5f};
        f.velocity = {};
        f.car = {0, 10233, 83};
        tick();
        f.resetting = true;
        f.count = 0;
        tick();
        f.resetting = false;
        ++f.ball;
        f.position = {0, 0, 1100};
        tick();
        tick();
        tick();
        f.car = {0, 2176, 53};
        wait(.4f);
    }
    void timeout()
    {
        f.countdown = 1;
        tick();
        f.countdown = 0;
        ++f.ball;
        f.position = {0, 0, 1100};
        tick();
        if (--f.lives == 0)
        {
            f.count = 0;
            f.inField = false;
            tick();
            tick();
            f.car = {0, 8702, 53};
        }
        else
            f.countdown = 6;
        tick();
        wait(.4f);
    }
    std::string log() const
    {
        std::string s;
        for (auto &x : shots)
            s += (s.empty() ? "" : " ") + x.result + "/" + x.reason;
        return s;
    }
};

void ReturnEvidence()
{
    for (bool countReset : {false, true})
    {
        Sim s;
        s.countReset = countReset;
        s.enter(Mode::Normal);
        s.hit(2400, -300);
        s.tracker.manualReset(s.f.time);
        ++s.f.ball;
        s.f.position = {0, 0, 99.5f};
        s.f.velocity = {};
        s.f.car = {0, 10233, 83};
        s.tick();
        s.f.resetting = true;
        s.f.time += .1; // real time advanced, only one physics sample elapsed
        s.tick();
        s.f.resetting = false;
        ++s.f.ball;
        s.place();
        s.wait(.4f);
        expect(s.log(), countReset ? "missed/reset" : "reset/reset", "one manual command across a stalled frame");
    }
    {
        Sim s;
        s.enter(Mode::Normal);
        s.hit(2400, -116);
        const auto ball = s.f.ball;
        s.f.ball = 0;
        s.tick();
        s.f.ball = ball;
        s.f.position.y -= 2400 * Sim::dt * 2;
        s.tick();
        s.wait(.2f);
        s.reset();
        expect(s.log(), "missed/reset", "missing observation in uninterrupted flight is not a return");
        check(s.shots.size() == 1 && s.shots.back().touches == 1, "the reset keeps the touch before the missing sample");
    }
    {
        Sim s;
        s.enter(Mode::Normal);
        s.hit(2400, -3290);
        s.place();
        s.tick();
        s.f.time += .07;
        s.tick();
        ++s.f.count;
        s.wait(.4f);
        s.reset();
        expect(s.log(), "made/target missed/reset", "first score rise two ticks after a stalled put-back belongs to the old ball");
    }
    {
        Sim s;
        s.enter(Mode::Survival);
        s.miss();
        s.miss();
        s.f.countdown = 1;
        s.tick();
        s.f.countdown = s.f.lives = 0;
        s.f.inField = false;
        s.tick();
        ++s.f.ball;
        s.place();
        s.wait(.4f);
        expect(s.log(), "missed/wall missed/wall missed/timeout", "last timeout when field closes a tick before replacement");
    }
    {
        Sim s;
        s.enter(Mode::Survival);
        s.f.countdown = 4;
        s.hit(3000, -2900);
        --s.f.lives;
        s.place();
        s.tick(.4f);
        s.wait(.4f);
        expect(s.log(), "missed/wall", "a hidden wall hit with four seconds left costs a life, no timeout");
    }
    {
        Sim s;
        s.enter(Mode::Normal);
        s.hit(2400, -900);
        s.f.position.x += 600; // lateral correction, away from both spawn and wall
        s.tick();
        s.wait(.2f);
        s.reset();
        expect(s.log(), "missed/reset", "external lateral teleport is not a put-back");
    }
    for (bool side : {false, true})
    {
        Sim s;
        s.f.settings.drops = true;
        s.enter(Mode::Normal);
        s.hit(2400, -3625);
        s.place();
        if (side)
            s.f.position.x = -3000;
        s.tick();
        s.f.velocity.y = side ? 1500.f : 1100.f;
        s.f.velocity.x = side ? 1000.f : 0.f;
        s.f.velocity.z = side ? 0.f : 600.f;
        s.f.position.y += s.f.velocity.y * Sim::dt;
        s.wait(.4f);
        s.reset();
        check(s.shots.size() == 2 && s.shots.back().drop == (side ? "left" : "powershot"),
              "a launch velocity arriving one tick after placement determines the drop", s.log());
        check(s.shots.size() == 2 && s.shots.back().distance == 0, "updating a drop preserves the spawn distance");
    }
}

void Outcomes()
{
    {
        Sim s;
        s.wait(1);
        s.enter(Mode::Normal);
        expect(s.log(), "", "waiting in the lobby and entering a drill are not shots");
        for (int i = 0; i < 3; ++i)
            s.miss();
        expect(s.log(), "missed/wall missed/wall missed/wall", "three misses at score 0");
        check(s.shots.at(0).touches == 1, "two callbacks for one contact count once", std::to_string(s.shots[0].touches));
    }
    {
        Sim s;
        s.enter(Mode::Normal);
        s.make();
        s.make(2);
        s.miss();
        s.make(3);
        s.reset();
        s.make();
        expect(s.log(), "made/target made/target missed/wall made/target missed/reset made/target",
               "a double Count rise is one make and never leaks into the next shot");
    }
    {
        Sim s;
        s.enter(Mode::Normal);
        s.hit(2400, -3270);
        ++s.f.count;
        s.tick(); // recorded: Count can rise a tick before the ball returns
        s.place();
        s.tick();
        s.wait(.4f);
        s.miss();
        expect(s.log(), "made/target missed/wall", "Count rising just before the return is one make");
    }
    for (float later : {.03f, .3f, 2.f})
    {
        Sim s;
        s.enter(Mode::Normal);
        s.make();
        s.wait(later);
        s.reset();
        s.reset();
        s.miss();
        expect(s.log(), "made/target missed/reset missed/reset missed/wall", "resets with an untouched ball");
    }
    for (float y : {500.f, -2000.f, -3200.f, -3500.f})
    {
        Sim s;
        s.enter(Mode::Normal);
        s.hit(2400, y);
        s.reset();
        s.miss();
        expect(s.log(), "missed/reset missed/wall", "one reset, two ball replacements, from y " + std::to_string(y));
    }
    {
        Sim s;
        s.countReset = false;
        s.enter(Mode::Normal);
        s.make();
        s.reset();
        s.make();
        expect(s.log(), "made/target reset/reset made/target", "excluded reset has its own result");
        Stats stats;
        for (auto &x : s.shots)
            stats.record(x);
        check(stats.streak == 2 && stats.made == 2 && stats.missed == 0, "an excluded reset leaves totals and streak alone");
    }
    {
        Sim s;
        s.enter(Mode::Easy);
        for (int i = 0; i < 3; ++i)
        {
            s.hit(2400, -3290);
            ++s.f.count;
            s.f.position = {0, 0, 19};
            s.f.velocity = {};
            s.f.car = {0, 2176, 53};
            s.tick();
            s.tick();
            s.f.position.z = 74; // recorded: a small vertical correction 12 ms after the return
            s.wait(.4f);
        }
        expect(s.log(), "made/target made/target made/target", "Easy placement corrections are not shots");
    }
    {
        Sim s;
        s.enter(Mode::Normal);
        s.hit(2400, -3625);
        s.f.ball = 0; // destroyed, then back at the same address
        s.wait(.02f);
        s.f.ball = 0x101;
        s.place();
        s.wait(.4f);
        expect(s.log(), "missed/wall", "a ball that returns at its old address still ends the shot");
    }
}

void SurvivalMode()
{
    {
        Sim s;
        s.enter(Mode::Survival);
        s.make();
        s.make();
        s.miss();
        s.make();
        s.timeout();
        expect(s.log(), "made/target made/target missed/wall made/target missed/timeout", "Survival keeps Count on a miss");
    }
    {
        Sim s;
        s.enter(Mode::Survival);
        s.miss();
        s.timeout();
        s.timeout();
        s.wait(1);
        expect(s.log(), "missed/wall missed/timeout missed/timeout", "a final timeout counts once");
        s.enter(Mode::Survival);
        s.make();
        check(s.shots.back().drill == s.shots.front().drill + 1, "a new game is a new drill");
    }
    {
        // From the map: TriggerVolume_0, Lives - 1, Lives == 0, SurvivalGameOver, and only
        // then the ball. The drill has ended before the ball is put back.
        Sim s;
        s.enter(Mode::Survival);
        s.make();
        s.miss();
        s.miss();
        s.hit(2400, -3625);
        s.f.lives = 0;
        s.f.count = 0;
        s.f.countdown = 6;
        s.f.inField = false;
        s.tick();
        s.tick();
        s.f.position = {0, 0, 1100};
        s.f.velocity = {};
        s.f.car = {0, 8702, 53};
        s.tick();
        s.wait(1);
        expect(s.log(), "made/target missed/wall missed/wall missed/wall", "last life lost to a wall miss is recorded");
    }
    {
        Sim s;
        s.enter(Mode::Survival);
        s.f.countdown = 1;
        s.hit(2400, -3290);
        s.f.countdown = 6;
        ++s.f.count;
        s.place();
        s.wait(.4f);
        expect(s.log(), "made/target", "a make on the last second is a make");
    }
    {
        Sim s;
        s.enter(Mode::Survival);
        s.reset();
        s.miss();
        expect(s.log(), "missed/reset missed/wall", "reset in Survival");
    }
    for (Mode next : {Mode::Normal, Mode::Easy, Mode::Survival})
    {
        // From the map: Trigger_3 clears ResetInField and, in Survival, sets ReturnedToSpawn.
        // Only entering Survival clears ReturnedToSpawn again.
        Sim s;
        s.enter(Mode::Survival);
        s.make();
        s.f.inField = false;
        s.f.returned = true;
        s.f.car = {0, 9000, 53};
        s.wait(1);
        if (next == Mode::Survival)
            s.f.returned = false;
        s.enter(next);
        s.make();
        s.miss();
        expect(s.log(), "made/target made/target missed/wall",
               std::string("Survival, back to the lobby, then ") + label(next));
    }
}

void Hitches()
{
    // The game skips no physics on most stutters, but the recordings do have gaps up to
    // 58 ms in play. A ball that simply kept flying has not been put back.
    for (float gap : {.03f, .06f, .1f, .15f, .25f})
        for (float speed : {1000.f, 2500.f, 4500.f})
        {
            Sim s;
            s.enter(Mode::Normal);
            s.hit(speed, -300);
            s.f.position.y -= speed * gap;
            s.f.car.y -= 2200 * gap;
            s.tick(gap);
            s.fly(speed, -3625);
            s.f.count = 0;
            s.place();
            s.wait(.4f);
            expect(s.log(), "missed/wall",
                  std::format("{} stutter of {:.0f} ms in flight at {:.0f} km/h", gap > .1f ? "long" : "short", gap * 1000,
                              speed * .036));
        }
    for (float gap : {.03f, .06f, .15f})
    {
        Sim s;
        s.enter(Mode::Normal);
        s.hit(2400, -3280);
        ++s.f.count;
        s.place();
        s.tick(gap);
        s.wait(.4f);
        s.miss();
        expect(s.log(), "made/target missed/wall", "a stutter across a make");
    }
    {
        Sim s;
        s.enter(Mode::Normal);
        s.hit(2400, -3290);
        ++s.f.count;
        s.place();
        s.tick();
        s.tick();
        ++s.f.count; // the second half of a double rise, after a 60 ms stutter
        s.tick(.06f);
        s.wait(.4f);
        s.miss();
        expect(s.log(), "made/target missed/wall", "a stutter inside a double rise does not turn the next miss into a make");
    }
}

void Details()
{
    {
        Sim s;
        s.f.settings = {true, false, true};
        s.enter(Mode::Normal);
        s.make();
        s.make();
        for (auto &x : s.shots)
            check(x.settings.drops && !x.settings.distance && x.settings.size, "switches saved on every shot, first included");
        expect(s.shots[0].settings.text(), "drops+size", "settings label");
        expect(Settings{true, true, true}.text(), "drops+distance+size", "label with all three");
        expect(Settings{}.text(), "none", "label with none");
        check(s.shots[0].drill == 1 && s.shots[1].drill == 1, "shots in one drill share an id");
        s.f.inField = false;
        s.f.mode = Mode::Lobby;
        s.f.car = {0, 9000, 53};
        s.wait(1);
        s.f.settings = {};
        s.enter(Mode::Normal);
        s.miss();
        check(s.shots.size() == 3, "going back to the lobby is not a shot", s.log());
        check(s.shots.back().drill == 2 && !s.shots.back().settings.drops, "a new drill gets a new id and fresh switches");
    }
    {
        // Speed: third sample strictly after the last touch, 1 uu/s = 0.036 km/h.
        Sim s;
        s.enter(Mode::Normal);
        s.hit(500, -200);
        s.tracker.touch(s.f.time + .001, s.f.world);
        for (float v : {1000.f, 2000.f, 3000.f, 2500.f})
        {
            s.f.velocity = {0, -v, 0};
            s.f.position.y -= v * Sim::dt;
            s.tick();
        }
        s.fly(2500, -3625);
        s.f.position.x = 0;
        s.place();
        s.wait(.4f);
        auto &x = s.shots.at(0);
        check(x.touches == 2, "two real touches", std::to_string(x.touches));
        check(x.speed && std::abs(*x.speed - 108) < .01, "speed is the third sample after the last touch",
              x.speed ? std::to_string(*x.speed) : "blank");
        check(x.wallSpeed && std::abs(*x.wallSpeed - 90) < .01, "wall speed");
        check(x.x && std::abs(*x.x) < .01 && x.z && std::abs(*x.z - 1100) < .01, "wall crossing point");
        check(x.distance && *x.distance == 0, "spawn distance is the launch y");
        check(x.timeToShot && *x.timeToShot > .4, "time to shot runs to the last touch");
    }
    {
        Sim s;
        s.enter(Mode::Normal);
        s.reset();
        auto &x = s.shots.at(0);
        check(x.touches == 0 && !x.speed && !x.wallSpeed && !x.x && !x.timeToShot, "unknown measurements stay blank");
    }
    {
        // At 60 fps two physics ticks run in one frame: 8 ms apart in the game, under 1 ms on the clock.
        Sim s;
        s.enter(Mode::Normal);
        s.tracker.touch(s.f.time + .001, s.f.world);
        s.f.world += .0083f;
        s.tracker.touch(s.f.time + .0015, s.f.world);
        s.fly(2400, -3625);
        s.place();
        s.wait(.4f);
        check(s.shots.at(0).touches == 2, "contacts on two physics ticks of one frame are two touches",
              std::to_string(s.shots[0].touches));
    }
    // No speed, bounce or carry may look like a put-back.
    for (float speed = 200; speed <= 6000; speed += 200)
    {
        Sim s;
        s.enter(Mode::Normal);
        s.hit(speed, -3000);
        s.tracker.touch(s.f.time + .001, s.f.world);
        s.f.velocity = {0, speed, 0};
        for (int i = 0; i < 30; ++i)
        {
            s.f.position.y += speed * Sim::dt;
            s.tick();
        }
        check(s.shots.empty(), "flight and bounce at " + std::to_string(speed));
    }
}

Shot Example(Mode mode = Mode::Normal)
{
    Shot s;
    s.mode = mode;
    s.settings = {true, false, true};
    s.drill = 2;
    s.touches = 1;
    s.speed = 90.127;
    s.result = "made";
    s.reason = "target";
    s.drop = "default";
    return s;
}

// Exercise the asynchronous path directly with disposable local folders. A foreign
// file makes fallback deterministic without requiring a network share or a timer.
void QueuedStorage(const fs::path &box)
{
    const auto local = box / "local", first = box / "first", second = box / "second", blocked = box / "blocked";
    const std::string foreign = "unrelated,data\r\n1,2\r\n";
    WriteText(blocked / "shots.csv", foreign);
    WriteText(first / "shots.csv", kHeader + "\r\n" + OldRow(7, "Easy"));
    const auto caller = std::this_thread::get_id();
    std::atomic<bool> offThread{}, reported{};
    HistoryWorker worker(local, [&](std::string) {
        if (std::this_thread::get_id() != caller)
            offThread = true;
        reported = true;
    });
    worker.select(first);
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (worker.bestFor(Mode::Easy, {}) != 7 && std::chrono::steady_clock::now() < until)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        worker.poll();
    }
    check(worker.bestFor(Mode::Easy, {}) == 7 && !worker.warning(), "poll publishes the selected folder's records");
    // Give the worker a backlog before submitting the folder changes.
    std::string history = kHeader + "\r\n";
    const auto historicalRow = OldRow(8, "Easy");
    for (int i = 0; i < 20000; ++i)
        history += historicalRow;
    WriteText(box / "large" / "shots.csv", history);
    worker.select(box / "large");
    Stats stats;
    int index = 0;
    std::map<fs::path, std::vector<int>> expected;
    for (int cycle = 0; cycle < 4; ++cycle)
        for (auto dir : {first, blocked, second})
        {
            worker.select(dir);
            for (int n = 0; n < 8; ++n)
            {
                stats.best = stats.streak = ++index;
                worker.append(Example(), "batch", index, stats);
                expected[dir == blocked ? local / "recovery" : dir].push_back(index);
            }
        }
    worker.close(); // unload without waiting for each individual result
    check(worker.bestFor(Mode::Easy, {}) == 8, "the large folder's records survive later folder switches");
    check(reported && !offThread, "close drains queued warnings on the caller thread");
    expect(ReadText(blocked / "shots.csv"), foreign, "queued fallback never changes a foreign file");
    for (const auto &[dir, ids] : expected)
    {
        const auto rows = Rows(dir / "shots.csv");
        const size_t start = dir == first ? 2 : 1;
        check(rows.size() == start + ids.size(), "close drains exactly the queued rows for " + pathText(dir));
        for (size_t i = 0; i < ids.size() && start + i < rows.size(); ++i)
        {
            const auto &row = rows[start + i];
            check(row.size() == 24 && row[0] == "batch-" + std::to_string(ids[i]) && row[12] == std::to_string(ids[i]),
                  "FIFO delivery and streak snapshot for shot " + std::to_string(ids[i]));
        }
    }
}

void Storage(const fs::path &box)
{
    std::vector<std::string> log;
    auto open = [&](const fs::path &p) { return History(p, [&](std::string s) { log.push_back(s); }); };
    Stats three;
    three.streak = 3;
    three.best = 3;
    {
        auto h = open(box / "new");
        check(h.select({}) == 0, "no history means best 0");
        h.append(Example(), "S", 1, three);
        h.append(Example(Mode::Easy), "S", 2, three);
        h.append(Example(Mode::Survival), "S", 3, three);
        auto r = Rows(box / "new" / "shots.csv");
        check(r.size() == 4, "header and one row per shot, written at once");
        check(ReadText(box / "new" / "shots.csv").starts_with(kHeader + "\r\n"), "column order matches the brief");
        for (auto &row : r)
            check(row.size() == 24, "24 columns", std::to_string(row.size()));
        expect(r[1][0] + " " + r[1][1] + " " + r[1][2], "S-1 S S-2", "ids");
        expect(r[1][5] + " " + r[1][6] + " " + r[1][7] + " " + r[1][8] + " " + r[1][9], "Normal made target 1 90.13", "shot fields");
        expect(r[1][12] + "|" + r[1][13] + "|" + r[1][18] + "|" + r[1][20] + "|" + r[1][21] + r[1][22] + r[1][23],
              "3||default|drops+size|101", "streak, empty target size, settings");
        for (int i : {2, 3})
            expect(r[i][20] + r[i][21] + r[i][22] + r[i][23], "", "settings are blank in " + r[i][5]);
        check(!h.warning() && log.empty(), "no warnings in normal use");
    }
    {
        // The highest streak counts, whatever the mode, file or order.
        const auto dir = box / "best";
        WriteText(dir / "shots.csv", kHeader + "\r\n" + OldRow(4) + OldRow(12, "Survival") + OldRow(2));
        auto h = open(dir);
        check(h.select({}) == 12, "best read from every mode");
        three.best = 12;
        h.append(Example(), "S", 1, three);
        check(open(dir).select({}) == 12, "a lower streak never lowers the best");
        three.best = three.streak = 13;
        h.append(Example(), "S", 2, three);
        fs::remove(dir / "shots.csv");
        check(open(dir).select({}) == 13, "best survives losing the CSV");
        WriteText(dir / "best-streak.txt", "garbage\r\n-5\r\n99999999999999\r\n");
        WriteText(dir / "shots.csv", kHeader + "\r\n" + OldRow(13));
        check(open(dir).select({}) == 13, "best rebuilt when its own file is damaged");
        const fs::path folder(std::u8string(u8"other \u00e9"));
        WriteText(box / folder / "shots.csv", kHeader + "\r\n" + OldRow(20));
        auto moved = open(dir);
        moved.select({});
        check(moved.select(box / folder) == 20, "a new folder's history counts, accents and spaces included");
        check(moved.select({}) == 20, "and is kept after switching back");
        check(open(dir).select({}) == 20, "and after a restart");
    }
    {
        // Damage from a crash mid-write.
        const auto dir = box / "torn";
        const std::string before = kHeader + "\r\n" + OldRow(5) + "b-2,b,b-1,2026-12-26,10:00:01,Normal,made,target,1,90.00,,1.000,99";
        WriteText(dir / "shots.csv", before);
        auto h = open(dir);
        check(h.select({}) == 5, "a torn row is skipped");
        three.best = three.streak = 6;
        h.append(Example(), "S", 1, three);
        check(ReadText(dir / "shots.csv").starts_with(before + "\r\nS-1,"), "old bytes untouched, new row on its own line");
        check(open(dir).select({}) == 6, "the row after a torn one is readable");
    }
    {
        const auto dir = box / "foreign";
        const std::string text = "name,score\r\nsomething,1\r\n";
        WriteText(dir / "away" / "shots.csv", text);
        auto h = open(dir);
        h.select(dir / "away");
        three.best = three.streak = 7;
        check(h.append(Example(), "S", 1, three), "a shot is saved even if the file is not ours");
        expect(ReadText(dir / "away" / "shots.csv"), text, "someone else's shots.csv is left alone");
        check(Rows(dir / "recovery" / "shots.csv").size() == 2 && h.warning(), "the shot goes to recovery, with a warning");
        check(open(dir).select({}) == 7, "recovery rows count towards the best");
    }
    {
        // Excel holds the file open.
        const auto dir = box / "locked";
        WriteText(dir / "shots.csv", kHeader + "\r\n" + OldRow(8));
        open(dir).select({});
        HANDLE lock = CreateFileW((dir / "shots.csv").c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
        log.clear();
        auto h = open(dir);
        check(h.select({}) == 8 && h.warning(), "a locked CSV keeps the known best and warns");
        three.best = three.streak = 9;
        check(h.append(Example(), "S", 1, three), "a shot during a lock is saved to recovery");
        CloseHandle(lock);
        check(Rows(dir / "shots.csv").size() == 2, "the locked file is intact");
        h.append(Example(), "S", 2, three);
        check(Rows(dir / "shots.csv").size() == 3, "logging returns to the main file afterwards");
        check(open(dir).select({}) == 9, "best after the lock");
    }
    {
        auto h = open(box / "gone");
        WriteText(box / "unavailable", "file");
        h.select(box / "unavailable" / "aim");
        three.best = three.streak = 2;
        check(h.append(Example(), "S", 1, three) && h.warning(), "an unreachable path falls back to local recovery");
    }
}

#include "stage1_records.h"

void EndToEnd(const fs::path &box)
{
    {
        // Reset between the put-back and its first Count increase.
        const auto data = box / "pending_reset";
        Rig r(data);
        r.enter("ClassicMode");
        r.shot(true);
        r.hook("Function TAGame.Ball_TA.OnCarTouch");
        auto &ball = r.w().table[r.w().ball];
        ball.velocity = {0, -3000, 0};
        for (; ball.v.Y > -3285; ball.v.Y -= 25)
            r.tick();
        r.spawn();
        r.tick();
        r.command("aim_session_reset");
        r.tick();
        ++r.count();
        r.settle();
        check(Has(r.panel(), "|0 made|0 missed|") && Has(r.panel(), kBests + "0|0|2|"),
              "a pending return finishes before the session clears and retains the new record", r.panel());
        r.shot(false);
        const auto rows = Rows(data / "aimtrainerpp" / "shots.csv");
        check(rows.size() == 4 && rows[2][1] == rows[1][1] && rows[2][6] == "made" && rows[2][12] == "2",
              "a late first rise stays in the original CSV session");
        check(rows.size() == 4 && rows[3][1] != rows[2][1] && rows[3][6] == "missed" && rows[3][12] == "0",
              "the next session starts with its own miss");
    }
    {
        const auto data = box / "e2e", local = data / "aimtrainerpp";
        WriteText(local / "shots.csv", kHeader + "\r\n" + OldRow(3));
        Rig r(data);
        r.tick();
        check(Has(r.panel(), "Choose a drill"), "panel says to choose a drill in the lobby", r.panel());
        r.flag("RandomTargets") = true;
        r.enter("ClassicMode");
        r.shot(true);
        r.shot(true);
        auto p = r.panel();
        check(Has(p, "2 made") && Has(p, "0 missed") && Has(p, "100.0%"), "panel totals", p);
        check(Has(p, kBests + "2|2|2|"), "a record made with Size off is not borrowed with Size on", p);
        check(Has(p, "108.0 km/h|108.0 km/h"), "last and average speed", p);
        check(Has(p, "Normal") && Has(p, "Drops off") && Has(p, "Size on"), "mode and switches", p);
        r.shot(true);
        r.shot(true);
        check(Has(r.panel(), kBests + "4|4|4|"), "a new record shows at once", r.panel());
        auto rows = Rows(local / "shots.csv");
        check(rows.size() == 6 && rows.back()[12] == "4" && rows.back()[23] == "1", "rows are on disk as shots end");
        r.command("aim_session_reset");
        p = r.panel();
        check(Has(p, "0 made") && Has(p, kBests + "0|0|4|"), "session reset clears the session and keeps the best", p);
        r.settle();
        r.shot(false);
        rows = Rows(local / "shots.csv");
        check(rows.size() == 7 && rows.back()[1] != rows[5][1], "a session reset starts a new session id");
        check(rows.back()[6] == "missed" && rows.back()[7] == "wall", "miss logged after the session reset");

        r.plugin->cvarManager->cvars["aimtrainerpp_overlay"].setValue("0");
        check(r.panel().empty(), "overlay can be hidden");
        r.shot(true);
        check(Rows(local / "shots.csv").size() == 8, "logging carries on with the overlay hidden");
        r.plugin->cvarManager->cvars["aimtrainerpp_overlay"].setValue("1");

        auto manual = [&] {
            r.hook("Function TAGame.PlayerController_TA.PlayerResetTraining");
            r.w().ball = r.w().add({"actor"});
            r.spawn();
            r.w().table[r.w().car].v = {0, 10233, 83};
            r.count() = 0;
            r.tick();
            r.spawn();
            r.settle();
        };
        r.plugin->cvarManager->cvars["aimtrainerpp_reset_is_miss"].setValue("0");
        manual();
        rows = Rows(local / "shots.csv");
        check(rows.back()[6] == "reset" && rows.back()[12] == "1", "excluded reset logged, streak unchanged", rows.back()[6]);
        r.plugin->cvarManager->cvars["aimtrainerpp_reset_is_miss"].setValue("1");
        manual();
        rows = Rows(local / "shots.csv");
        check(rows.back()[6] == "missed" && rows.back()[7] == "reset" && rows.back()[12] == "0", "resets count as misses by default");
        check(rows[rows.size() - 2][6] == "reset", "changing the setting leaves old rows alone");

        // Session reset with a ball in the air: the shot is kept whole or left out, never half recorded.
        r.hook("Function TAGame.Ball_TA.OnCarTouch");
        {
            auto &b = r.w().table[r.w().ball];
            b.velocity = {0, -3000, 0};
            for (; b.v.Y > -3625; b.v.Y -= 25)
            {
                if (b.v.Y == -1000)
                {
                    r.command("aim_session_reset");
                    r.tick();
                    r.settle();
                }
                r.tick();
            }
            r.spawn();
            r.tick();
            r.settle();
        }
        const auto before = rows.size();
        rows = Rows(local / "shots.csv");
        check(rows.size() == before || (rows.back()[8] == "1" && rows.back()[9] == "108.00" && rows.back()[19] == "0.00"),
              "a session reset in mid-shot does not log a half-empty row",
              rows.back()[8] + " touches, speed '" + rows.back()[9] + "', launch y " + rows.back()[19]);

        // Map reload.
        const auto size = rows.size();
        r.hook("Function TAGame.LoadingScreen_TA.HandlePreLoadMap");
        r.unloadMap();
        for (int i = 0; i < 3; ++i)
            r.hook("Function Engine.GameViewportClient.Tick");
        r.hook("Function TAGame.GameEvent_Soccar_TA.Destroyed");
        r.hook("Function TAGame.Ball_TA.OnCarTouch");
        check(r.panel().empty(), "no panel while loading");
        r.loadMap();
        r.hook("Function TAGame.LoadingScreen_TA.HandlePostLoadMap");
        r.enter("ClassicMode");
        check(Has(r.panel(), "0 made") && Has(r.panel(), kBests + "0|0|3|"), "a reload turns the switches off and shows that setup", r.panel());
        check(Rows(local / "shots.csv").size() == size, "a reload is not a shot");
        check(r.w().badReads == 0, "nothing dead is read across a reload", r.w().firstBadRead);

        // Unload with a shot still inside its grouping window.
        r.hook("Function TAGame.Ball_TA.OnCarTouch");
        auto &b = r.w().table[r.w().ball];
        b.velocity = {0, -3000, 0};
        for (; b.v.Y > -3625; b.v.Y -= 25)
            r.tick();
        r.spawn();
        r.tick();
        auto game = r.plugin->gameWrapper;
        r.plugin->onUnload();
        check(Rows(local / "shots.csv").size() == size + 1, "a shot finishing as the plugin unloads is kept");
        r.tick();
        check(game->drawables.empty(), "panel removed on unload");
        r.load();
        r.tick();
        check(Has(r.panel(), kBests + "0|0|3|"), "best survives a plugin restart", r.panel());
        r.leave("ClassicMode");
        check(Has(r.panel(), kBests + "0|0|4|"), "the lobby shows the overall best after a restart", r.panel());
        r.flag("RandomTargets") = true;
        r.enter("ClassicMode");
        check(Has(r.panel(), kBests + "0|0|4|"), "and the other setup kept its own", r.panel());
    }
    {
        const auto data = box / "folders", away = box / "my drive" / "aim";
        WriteText(away / "shots.csv", kHeader + "\r\n" + OldRow(15));
        Rig r(data, {{"aimtrainerpp_csv_folder", pathText(away)}});
        r.tick();
        check(Has(r.panel(), kBests + "0|0|15|"), "the saved folder is used at startup", r.panel());
        r.enter("EasyMode");
        r.shot(true);
        check(Rows(away / "shots.csv").size() == 3 && !fs::exists(data / "aimtrainerpp" / "shots.csv"), "shots go to the chosen folder");
        auto &folder = r.plugin->cvarManager->cvars["aimtrainerpp_csv_folder"];
        folder.setValue("relative\\path");
        r.shot(true);
        check(Rows(data / "aimtrainerpp" / "shots.csv").size() == 2, "a relative folder falls back to local storage");
        folder.setValue("local");
        check(Has(r.panel(), kBests + "2|2|2|"), "folder changes keep the streak, Easy does not borrow from Normal", r.panel());
        r.leave("EasyMode");
        r.enter("ClassicMode");
        check(Has(r.panel(), kBests + "0|0|15|"), "the other folder's Normal record is kept", r.panel());
        r.command("aim_status");
        check(Has(r.said(), "0 made") && Has(r.said(), "shots.csv"), "aim_status shows the new drill's totals and file", r.said());
    }
    for (std::string name : {"Count", "Streak", "Lives", "ClassicMode", "RandomTargets"})
    {
        Rig r(box / ("no_" + name));
        r.hook("Function TAGame.LoadingScreen_TA.HandlePreLoadMap");
        r.unloadMap();
        r.loadMap(name);
        r.hook("Function TAGame.LoadingScreen_TA.HandlePostLoadMap");
        r.tick();
        r.spawn();
        r.tick();
        check(r.panel().empty() && !fs::exists(box / ("no_" + name) / "aimtrainerpp"), "other maps are ignored: no " + name);
    }
    {
        Rig r(box / "online");
        r.w().freeplay = false;
        r.tick();
        check(r.panel().empty(), "nothing outside freeplay");
        r.w().freeplay = true;
        r.enter("ClassicMode");
        r.w().freeplay = false;
        r.unloadMap();
        r.tick();
        r.hook("Function TAGame.Ball_TA.OnCarTouch");
        check(r.panel().empty() && r.w().badReads == 0, "leaving freeplay without a load event is safe", r.w().firstBadRead);
    }
}

int main(int argc, char **argv)
{
    if (argc != 2)
        return 2;
    const fs::path box = argv[1];
    Outcomes();
    ReturnEvidence();
    SurvivalMode();
    Hitches();
    Details();
    Storage(box / "storage");
    QueuedStorage(box / "queue");
    EndToEnd(box);
    LongFreezes();
    FreezeLaunches();
    LastLife();
    SavedRecords(box / "records");
    LiveRecords(box / "live");
    LateDestroy(box / "destroy");
    std::cout << checks << " checks, " << failures << " failures\n";
    return failures ? 1 : 0;
}
