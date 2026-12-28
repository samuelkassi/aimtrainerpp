// Tests for the separate records of 0.1.3 and 0.1.4 and the review fixes of 0.1.1.
#pragma once

void LongFreezes()
{
    // A freeze that hides the end of a shot. The ball is mid-flight on one sample and back at spawn on the next.
    for (float from : {-1000.f, -2500.f, -3500.f})
        for (float gap : {.06f, .15f, .3f, .6f, 1.f, 2.f})
        {
            const auto name = std::format(" across a {:.0f} ms freeze from y {:.0f}", gap * 1000, from);
            Sim miss;
            miss.enter(Mode::Normal);
            miss.make();
            miss.hit(3000, from);
            miss.f.count = 0;
            miss.place();
            miss.tick(gap);
            miss.wait(.4f);
            miss.make();
            expect(miss.log(), "made/target missed/wall made/target", "miss" + name);
            Sim made;
            made.enter(Mode::Normal);
            made.hit(3000, from);
            ++made.f.count;
            made.place();
            made.tick(gap);
            made.wait(.4f);
            made.miss();
            expect(made.log(), "made/target missed/wall", "make" + name);
        }
}

// Freezes that end on a moving launch, and freezes in which the ball only flew or bounced.
void FreezeLaunches()
{
    struct Launch { const char *name; aim::Point at, velocity; };
    const Launch launches[] = {{"powershot", {0, 0, 1100}, {0, 1100, 600}},
                               {"left", {-3000, -2500, 1100}, {1000, 1500, -100}},
                               {"far spawn", {0, 3071, 1100}, {}}};
    for (auto &l : launches)
        for (float gap : {.06f, .15f, .3f, .6f, 1.f})
            for (bool made : {false, true})
            {
                Sim s;
                s.enter(Mode::Normal);
                s.make();
                s.hit(3000, -3500);
                s.f.count = made ? 2 : 0; // the score dropping to 0 also ends a shot
                s.place();
                s.f.position = l.at;
                s.f.velocity = l.velocity;
                s.tick(gap);
                s.wait(.4f);
                s.miss();
                expect(s.log(), std::string("made/target ") + (made ? "made/target" : "missed/wall") + " missed/wall",
                       std::format("{} after a {:.0f} ms freeze on a {}", l.name, gap * 1000, made ? "make" : "miss"));
            }
    for (float gap : {.06f, .15f, .3f, .6f, 1.f})
        for (float back : {500.f, 2000.f, 4000.f})
        {
            Sim s;
            s.enter(Mode::Normal);
            s.hit(1500, -900);
            s.f.position.y += back * gap * .9f; // bounced early in the freeze and flew back
            s.f.velocity = {0, back, 0};
            s.f.car.y -= 2200 * gap;
            s.tick(gap);
            s.f.position.y -= 1500 * gap; // hit forward again in a second freeze
            s.f.velocity = {0, -1500, 0};
            s.f.car.y -= 2200 * gap;
            s.tick(gap);
            check(s.shots.empty(), std::format("bouncing back at {:.0f} uu/s in a {:.0f} ms freeze is not a shot", back, gap * 1000), s.log());
        }
}

void LastLife()
{
    for (float y : {500.f, -2000.f, -3200.f})
    {
        // A reset runs the same steps as a miss, so it also costs the last life.
        Sim s;
        s.enter(Mode::Survival);
        s.miss();
        s.miss();
        s.hit(2400, y);
        s.tracker.manualReset(s.f.time + .001);
        ++s.f.ball;
        s.f.position = {0, 0, 99.5f};
        s.f.velocity = {};
        s.f.car = {0, 10233, 83};
        s.tick();
        s.f.lives = 0;
        s.f.count = 0;
        s.f.inField = false;
        s.tick();
        ++s.f.ball;
        s.f.position = {0, 0, 1100};
        s.tick();
        s.f.mode = Mode::Lobby;
        s.wait(1);
        expect(s.log(), "missed/wall missed/wall missed/reset", "a reset on the last life counts once, from y " + std::to_string(y));
    }
    for (bool lobby : {false, true})
    {
        Sim s;
        s.enter(Mode::Survival);
        s.miss();
        s.miss();
        s.hit(2400, -3625);
        s.f.lives = 0;
        s.f.count = 0;
        s.f.inField = false;
        if (lobby)
            s.f.mode = Mode::Lobby;
        for (int i = 0; i < 4; ++i)
            s.tick();
        s.f.position = {0, 0, 1100};
        s.f.velocity = {};
        s.f.car = {0, 8702, 53};
        s.tick();
        s.f.mode = Mode::Lobby;
        s.wait(1);
        s.enter(Mode::Normal);
        s.make();
        s.miss();
        expect(s.log(), "missed/wall missed/wall missed/wall made/target missed/wall",
               std::string("last wall miss, then Normal, mode flag ") + (lobby ? "cleared first" : "cleared last"));
    }
}

struct Setup
{
    Mode mode;
    Settings settings;
    std::string row(const std::string &session, const std::string &result, int streak) const
    {
        const auto tail = mode == Mode::Normal ? std::format("{},{},{},{}", settings.text(), int(settings.drops),
                                                             int(settings.distance), int(settings.size))
                                               : ",,,";
        return std::format("{0}-1,{0},{0}-1,2026-12-26,10:00:00,{1},{2},x,1,90.00,,1.000,{3},,,,,,default,0.00,{4}\r\n",
                           session, label(mode), result, streak, tail);
    }
};
std::vector<Setup> Setups()
{
    std::vector<Setup> all{{Mode::Easy, {}}, {Mode::Survival, {}}};
    for (int i = 0; i < 8; ++i)
        all.push_back({Mode::Normal, {bool(i & 1), bool(i & 2), bool(i & 4)}});
    return all;
}

void SavedRecords(const fs::path &box)
{
    auto open = [](const fs::path &p) { return History(p, [](std::string) {}); };
    const auto all = Setups();
    {
        std::string text = kHeader + "\r\n";
        for (size_t i = 0; i < all.size(); ++i)
            text += all[i].row("s" + std::to_string(i), "made", 1) + all[i].row("t" + std::to_string(i), "made", int(i) + 5);
        WriteText(box / "all" / "shots.csv", text);
        for (std::string pass : {"first read", "second read", "without the CSV"})
        {
            if (pass == "without the CSV")
                fs::remove(box / "all" / "shots.csv");
            auto h = open(box / "all");
            h.select({});
            for (size_t i = 0; i < all.size(); ++i)
                check(h.bestFor(all[i].mode, all[i].settings) == int(i) + 5,
                      std::format("record for {} {}, {}", label(all[i].mode), all[i].settings.text(), pass),
                      std::to_string(h.bestFor(all[i].mode, all[i].settings)));
            check(h.bestFor(Mode::Lobby, {true, true, true}) == 14, "the lobby has the overall record, " + pass);
            check(h.bestFor(Mode::Easy, {true, true, true}) == 5, "Easy ignores the switches, " + pass);
            check(h.bestFor(Mode::Survival, {true, false, true}) == 6, "Survival ignores the switches, " + pass);
        }
    }
    {
        // Rows written before 0.1.3 could carry a run into another setup.
        const Setup a{Mode::Normal, {}}, b{Mode::Normal, {true, false, false}}, easy{Mode::Easy, {}};
        WriteText(box / "mixed" / "shots.csv",
                  kHeader + "\r\n" + a.row("s", "made", 1) + a.row("s", "made", 2) + a.row("s", "made", 3) + b.row("s", "made", 4) +
                      b.row("s", "reset", 4) + b.row("s", "made", 5) + easy.row("s", "reset", 5) + easy.row("s", "made", 6) +
                      easy.row("s", "missed", 0) + easy.row("s", "made", 1) + easy.row("s", "made", 2) + easy.row("s", "made", 3) +
                      easy.row("s", "made", 4));
        auto h = open(box / "mixed");
        h.select({});
        check(h.bestFor(a.mode, a.settings) == 3, "old run, first setup keeps its 3", std::to_string(h.bestFor(a.mode, a.settings)));
        check(h.bestFor(b.mode, b.settings) == 2, "old run, second setup only gets its own 2",
              std::to_string(h.bestFor(b.mode, b.settings)));
        check(h.bestFor(Mode::Easy, {}) == 4, "a run after a miss counts in full", std::to_string(h.bestFor(Mode::Easy, {})));
        check(h.bestFor(Mode::Lobby, {}) == 4 && open(box / "mixed").select({}) == 4,
              "the lobby record and its persisted value discount inherited streaks");
    }
    {
        const auto dir = box / "foreign";
        WriteText(dir / "away" / "shots.csv", "player,streak_after\r\nother,987\r\n");
        auto h = open(dir);
        check(h.select(dir / "away") == 0, "a foreign streak column cannot seed the lobby record");
        check(open(dir).select({}) == 0, "a foreign streak cannot persist into a fresh session");
    }
    {
        // Rows from the current build start again at 1 after a change of setup.
        const Setup a{Mode::Normal, {}}, b{Mode::Survival, {}};
        WriteText(box / "new" / "shots.csv", kHeader + "\r\n" + a.row("s", "made", 1) + b.row("s", "made", 1) + b.row("s", "made", 2) +
                                                 b.row("s", "made", 3) + a.row("s", "made", 1) + a.row("s", "made", 2));
        auto h = open(box / "new");
        h.select({});
        check(h.bestFor(a.mode, {}) == 2 && h.bestFor(b.mode, {}) == 3, "nothing is taken off a run that started fresh",
              std::format("{} {}", h.bestFor(a.mode, {}), h.bestFor(b.mode, {})));
    }
    {
        // The numbers in best-streaks.txt are on disk already, so their meaning cannot change.
        WriteText(box / "ids" / "best-streaks.txt", "1,21\r\n2,22\r\n3,23\r\n4,24\r\n5,25\r\n6,26\r\n7,27\r\n8,28\r\n9,29\r\n10,30\r\n");
        auto h = open(box / "ids");
        h.select({});
        check(h.bestFor(Mode::Easy, {}) == 21 && h.bestFor(Mode::Survival, {}) == 22, "saved numbers for Easy and Survival");
        for (int i = 0; i < 8; ++i)
            check(h.bestFor(Mode::Normal, {bool(i & 4), bool(i & 2), bool(i & 1)}) == 23 + i, "saved number for Normal " + std::to_string(i));
    }
    {
        WriteText(box / "damaged" / "best-streaks.txt", "1,9\r\n0,50\r\n11,50\r\n-1,50\r\n2,-4\r\n2\r\nx,y\r\n1,2,3\r\n2,7");
        auto h = open(box / "damaged");
        h.select({});
        check(h.bestFor(Mode::Easy, {}) == 9 && h.bestFor(Mode::Survival, {}) == 7, "good lines of a damaged record file count");
        check(h.bestFor(Mode::Lobby, {}) == 9, "bad lines do not", std::to_string(h.bestFor(Mode::Lobby, {})));
        Stats s;
        s.streak = s.best = 10;
        h.append(Example(Mode::Survival), "S", 1, s);
        auto again = open(box / "damaged");
        fs::remove(box / "damaged" / "shots.csv");
        again.select({});
        check(again.bestFor(Mode::Survival, {}) == 10 && again.bestFor(Mode::Easy, {}) == 9, "a record added after a torn line is kept");
    }
}

void LiveRecords(const fs::path &box)
{
    {
        // The acceptance list in the stage file.
        const Setup plain{Mode::Normal, {}};
        WriteText(box / "accept" / "aimtrainerpp" / "shots.csv", kHeader + "\r\n" + plain.row("s", "made", 12));
        Rig r(box / "accept");
        auto shows = [&](const std::string &want, const std::string &name) {
            check(Has(r.panel(), kBests + want), name, r.panel());
            std::string n = want.substr(0, want.size() - 1);
            std::vector<std::string> v(1);
            for (char c : n)
                if (c == '|')
                    v.emplace_back();
                else
                    v.back() += c;
            r.command("aim_status");
            check(Has(r.said(), std::format("streak {} | session best {} | all-time best {} |", v[0], v[1], v[2])),
                  name + ", aim_status", r.said());
        };
        r.enter("ClassicMode");
        for (int i = 0; i < 3; ++i)
            r.shot(true);
        shows("3|3|12|", "three makes");
        r.shot(false);
        shows("0|3|12|", "after a miss");
        r.shot(true);
        r.leave("ClassicMode");
        shows("1|3|12|", "in the lobby");
        r.flag("RandomDrops") = true;
        r.enter("ClassicMode");
        shows("0|0|0|", "a different setup starts fresh");
        r.shot(true);
        shows("1|1|1|", "a first record for a setup");
        r.leave("ClassicMode");
        shows("1|1|12|", "the lobby shows the drill that just ended and the overall record");
        r.enter("SurvivalMode");
        shows("0|0|0|", "Survival has its own");
        r.shot(true);
        r.shot(true);
        shows("2|2|2|", "Survival record");
        r.leave("SurvivalMode");
        r.flag("RandomDrops") = false;
        r.enter("ClassicMode");
        shows("0|0|12|", "coming back to a setup starts a fresh session");
        for (int i = 0; i < 13; ++i)
            r.shot(true);
        shows("13|13|13|", "a new all-time best");
        r.shot(false);
        shows("0|13|13|", "a miss clears only the current streak");
        r.command("aim_session_reset");
        shows("0|0|13|", "session reset");
        r.shot(true);
        shows("1|1|13|", "first make after a session reset");
        r.reload();
        shows("0|0|13|", "the lobby after a reload");
        // Leave the map from Survival, whose record is lower than the overall one.
        r.enter("ClassicMode");
        r.shot(true);
        r.shot(true);
        r.shot(true);
        r.leave("ClassicMode");
        r.enter("SurvivalMode");
        r.w().freeplay = false;
        r.hook("Function TAGame.LoadingScreen_TA.HandlePreLoadMap");
        r.unloadMap();
        r.hook("Function TAGame.LoadingScreen_TA.HandlePostLoadMap");
        r.tick();
        r.command("aim_status");
        check(Has(r.said(), "all-time best 13 |"), "aim_status outside the map shows the overall best", r.said());
        check(r.w().badReads == 0, "nothing dead is read", r.w().firstBadRead);
    }
}

void LateDestroy(const fs::path &box)
{
    {
        // Finding 7: the old game object is destroyed after the new map has loaded.
        Rig r(box / "late");
        r.reload();
        r.hook("Function TAGame.GameEvent_Soccar_TA.Destroyed");
        r.enter("ClassicMode");
        r.shot(true);
        r.hook("Function TAGame.GameEvent_Soccar_TA.Destroyed");
        r.shot(true);
        check(Has(r.panel(), "2 made"), "tracking goes on after a late Destroyed, in the same session", r.panel());
        auto rows = Rows(box / "late" / "aimtrainerpp" / "shots.csv");
        check(rows.size() == 3 && rows[1][1] == rows[2][1], "both shots logged in one session");
    }
    {
        // Destroyed first, then the map goes away without a load event.
        Rig r(box / "early");
        r.enter("ClassicMode");
        r.shot(true);
        r.hook("Function TAGame.GameEvent_Soccar_TA.Destroyed");
        r.unloadMap();
        for (int i = 0; i < 3; ++i)
            r.hook("Function Engine.GameViewportClient.Tick");
        r.hook("Function TAGame.Ball_TA.OnCarTouch");
        r.command("aim_status");
        check(r.panel().empty() && r.w().badReads == 0, "Destroyed before an unload reads nothing dead", r.w().firstBadRead);
        r.loadMap();
        r.enter("ClassicMode");
        r.shot(true);
        check(Has(r.panel(), "1 made"), "a new map after that is a new session", r.panel());
    }
}
