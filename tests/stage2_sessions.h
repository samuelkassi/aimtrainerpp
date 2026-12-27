// Tests for the 0.2.2 rule: every drill entry is a fresh session. Included by stage2.cpp.
// Written from the "Fresh sessions" section of stages/2-settings.md, the brief and the map's own logic:
// the exit signs only clear ResetInField (and set ReturnedToSpawn in Survival). The mode flag stays on
// until a different mode is picked.
#pragma once

struct Drills
{
    static constexpr const char *modes[] = {"ClassicMode", "EasyMode", "SurvivalMode"};
    Rig r;
    fs::path csv;
    explicit Drills(const fs::path &data) : r(data), csv(data / "aimtrainerpp" / "shots.csv")
    {
        r.tick();
    }
    int &integer(const std::string &name)
    {
        return r.w().table.at(r.var.at(name)).i;
    }
    bool survival()
    {
        return r.flag("SurvivalMode");
    }
    void enterNow(const std::string &mode)
    {
        for (auto m : modes)
            r.flag(m) = m == mode;
        r.count() = 0;
        r.flag("ResetInField") = true;
        if (survival())
        {
            integer("Lives") = 3;
            integer("CountdownValue") = 6;
            r.flag("ReturnedToSpawn") = false;
        }
        r.w().ball = r.w().add({"actor"});
        r.spawn();
        r.tick();
    }
    void enter(const std::string &mode)
    {
        enterNow(mode);
        r.settle();
    }
    void leaveNow()
    {
        r.flag("ResetInField") = false;
        if (survival())
            r.flag("ReturnedToSpawn") = true;
        r.w().table[r.w().car].v = {0, 9000, 53};
        r.tick();
    }
    void leave()
    {
        leaveNow();
        r.settle();
    }
    // One shot up to the tick that puts the ball back, without the pause that follows.
    void end(bool made)
    {
        r.hook("Function TAGame.Ball_TA.OnCarTouch");
        auto &b = r.w().table[r.w().ball];
        b.velocity = {0, -3000, 0};
        for (; b.v.Y > (made ? -3285 : -3625); b.v.Y -= 25)
            r.tick();
        r.count() = made ? r.count() + 1 : 0;
        if (survival())
        {
            integer("CountdownValue") = 6;
            if (!made)
                --integer("Lives");
        }
        r.spawn();
        r.tick();
    }
    void shot(bool made)
    {
        end(made);
        r.settle();
    }
    std::vector<std::vector<std::string>> rows()
    {
        return Rows(csv);
    }
    void fresh(int allTime, const std::string &name)
    {
        const auto p = r.panel();
        check(Has(p, "|0 made|0 missed|--|") && Has(p, "|Last shot|Average make|--|--|"), name + ": totals and speeds are clear", p);
        check(Has(p, std::format("{}0|0|{}|", kBests, allTime)), name + ": streaks are clear, record " + std::to_string(allTime), p);
        r.command("aim_status");
        check(Has(r.said(), std::format("0 made, 0 missed | streak 0 | session best 0 | all-time best {} |", allTime)), name + ": aim_status", r.said());
    }
    // Every row from `from` on is one session of its own, numbered from 1.
    void oneSession(size_t from, size_t count, const std::string &name)
    {
        const auto all = rows();
        check(all.size() == from + count, name + ": rows", std::format("{} wanted {}", all.size(), from + count));
        for (size_t i = from; i < all.size(); ++i)
        {
            const auto &row = all[i];
            check(row[1] == all[from][1] && row[2] == all[from][2] && row[0] == std::format("{}-{}", row[1], i - from + 1) &&
                      row[2].starts_with(row[1] + "-"),
                  name + ": ids of shot " + std::to_string(i - from + 1), row[0] + " " + row[1] + " " + row[2]);
        }
        for (size_t i = 1; from < all.size() && i < from; ++i)
            check(all[i][1] != all[from][1] && all[i][2] != all[from][2] && all[i][0] != all[from][0], name + ": shares no id with an earlier drill");
    }
};

void EveryEntry(const fs::path &box)
{
    // All nine moves from one mode to another, with the mode flag left on (as the map does) or cleared.
    const std::string order = "NNEESSNSEN";
    for (bool flagStays : {true, false})
    {
        const std::string style = flagStays ? "exit sign, " : "flags cleared, ";
        Drills d(box / (flagStays ? "sign" : "cleared"));
        Page p(d.r);
        d.fresh(0, style + "the lobby before any drill");
        std::map<char, int> record;
        int overall = 0;
        for (size_t i = 0; i < order.size(); ++i)
        {
            const char c = order[i];
            const std::string mode = c == 'N' ? "ClassicMode" : c == 'E' ? "EasyMode" : "SurvivalMode";
            const auto name = std::format("{}drill {} of {}", style, i + 1, order);
            const auto before = ReadText(d.csv);
            const size_t from = std::max<size_t>(d.rows().size(), 1);
            d.enterNow(mode);
            d.fresh(record[c], name + ", first tick");
            p.frame();
            check(Has(p.text, "0 made   0 missed"), name + ": the page agrees", p.text);
            d.r.settle();
            d.fresh(record[c], name + ", settled");
            check(ReadText(d.csv) == before, name + ": entering writes nothing");
            const int makes = 1 + int(i) % 4;
            for (int n = 0; n < makes; ++n)
                d.shot(true);
            d.shot(false);
            d.shot(true);
            record[c] = std::max(record[c], makes);
            overall = std::max(overall, makes);
            const auto totals = std::format("|{} made|1 missed|{:.1f}%|", makes + 1, 100. * (makes + 1) / (makes + 2));
            check(Has(d.r.panel(), totals) && Has(d.r.panel(), std::format("{}1|{}|{}|", kBests, makes, record[c])), name + ": its own totals", d.r.panel());
            if (flagStays)
                d.leave();
            else
                d.r.leave(mode);
            const auto lobby = d.r.panel();
            check(Has(lobby, "Lobby") && Has(lobby, totals) && Has(lobby, std::format("{}1|{}|{}|", kBests, makes, overall)) &&
                      Has(lobby, "108.0 km/h|108.0 km/h"),
                  name + ": stays on show in the lobby", lobby);
            check(ReadText(d.csv).starts_with(before), name + ": earlier rows are untouched");
            d.oneSession(from, makes + 2, name);
            const auto rows = d.rows();
            check(rows[from][12] == "1", name + ": the saved streak starts at 1", rows[from][12]);
        }
        check(d.r.w().badReads == 0 && d.r.w().renderCalls == 0, style + "nothing dead is read");
        // The files alone give the same records, so no run was joined across two drills.
        fs::remove(d.csv.parent_path() / "best-streak.txt");
        fs::remove(d.csv.parent_path() / "best-streaks.txt");
        History h(d.csv.parent_path(), [](std::string) {});
        h.select({});
        check(h.bestFor(Mode::Normal, {}) == record['N'] && h.bestFor(Mode::Easy, {}) == record['E'] && h.bestFor(Mode::Survival, {}) == record['S'],
              style + "records read back from the rows",
              std::format("{} {} {}", h.bestFor(Mode::Normal, {}), h.bestFor(Mode::Easy, {}), h.bestFor(Mode::Survival, {})));
    }
}

// The shot that ends as you leave counts in the drill it was taken in, however fast the next one starts.
void LastShots(const fs::path &box)
{
    int n = 0;
    for (std::string mode : Drills::modes)
        for (std::string next : Drills::modes)
            for (bool made : {true, false})
                for (int pause : {0, 1, 2}) // no lobby tick at all, one lobby tick, a normal stay
                {
                    if (!pause && mode == next)
                        continue; // without a lobby tick there is nothing to see
                    const auto name = std::format("{} then {}, last shot {}, pause {}", mode, next, made ? "made" : "missed", pause);
                    Drills d(box / std::to_string(n++));
                    d.enter(mode);
                    d.shot(true);
                    d.end(made);
                    check(d.rows().size() == 2, name + ": the last shot is still open");
                    if (pause)
                        d.leaveNow();
                    if (pause == 1)
                        check(Has(d.r.panel(), made ? "|2 made|0 missed|" : "|1 made|1 missed|"), name + ": the lobby counts it at once", d.r.panel());
                    if (pause == 2)
                        d.r.settle();
                    d.enterNow(next);
                    d.fresh(next != mode ? 0 : made ? 2 : 1, name);
                    d.oneSession(1, 2, name);
                    auto rows = d.rows();
                    check(rows.back()[6] == (made ? "made" : "missed") && rows.back()[12] == (made ? "2" : "0"), name + ": result and streak",
                          rows.back()[6] + " " + rows.back()[12]);
                    d.r.settle();
                    d.shot(true);
                    d.oneSession(3, 1, name + ", next drill");
                    check(Has(d.r.panel(), "|1 made|0 missed|100.0%|"), name + ": the next drill counts only its own", d.r.panel());
                }
}

// Nothing that happens inside a drill may start a session.
void SameDrill(const fs::path &box)
{
    for (std::string mode : Drills::modes)
        for (bool countReset : {true, false})
        {
            const auto name = mode + (countReset ? ", resets count" : ", resets excluded");
            const auto other = box / (mode + (countReset ? " away 1" : " away 0"));
            Drills d(box / (mode + (countReset ? "1" : "0")));
            auto &r = d.r;
            Console(r, kReset, countReset ? "1" : "0");
            d.enter(mode);
            d.shot(true);
            d.shot(true);
            MakeManualReset(r);
            MakeManualReset(r);
            // The map also raises and drops its own reset flag.
            r.flag("ResetButtonPressed") = true;
            r.tick();
            r.flag("ResetButtonPressed") = false;
            r.settle();
            check(Has(r.panel(), "|2 made|"), name + ": ball resets keep the makes", r.panel());
            check(Has(r.panel(), kBests + (countReset ? "0|2|2|" : "2|2|2|")), name + ": and the session best", r.panel());
            // Freezes, a late Destroyed event, overlay and folder changes.
            r.w().time += .7f;
            r.settle();
            r.hook("Function TAGame.GameEvent_Soccar_TA.Destroyed");
            r.settle();
            Console(r, kOverlay, "0");
            Console(r, kOverlay, "1");
            Console(r, kFolder, pathText(other));
            d.shot(true);
            Console(r, kFolder, "local");
            d.shot(true);
            check(Has(r.panel(), "|4 made|"), name + ": still the same totals", r.panel());
            const auto main = d.rows(), away = Rows(other / "shots.csv");
            check(away.size() == 2 && away[1][1] == main[1][1], name + ": one session over two folders");
            for (size_t i = 2; i < main.size(); ++i)
                check(main[i][1] == main[1][1] && main[i][2] == main[1][2], name + ": one session id", main[i][1]);
            check(main.back()[0] == std::format("{}-{}", main[1][1], main.size()), name + ": numbering runs on", main.back()[0]);
        }
    {
        // Survival: lost lives and an expired clock are part of the drill.
        Drills d(box / "lives");
        d.enter("SurvivalMode");
        d.shot(true);
        d.shot(false);
        d.integer("CountdownValue") = 1;
        d.r.tick();
        d.integer("CountdownValue") = 0;
        --d.integer("Lives");
        d.r.w().ball = d.r.w().add({"actor"});
        d.r.spawn();
        d.r.tick();
        d.integer("CountdownValue") = 6;
        d.r.settle();
        d.shot(true);
        check(Has(d.r.panel(), "|2 made|2 missed|50.0%|"), "Survival misses and timeouts stay in one session", d.r.panel());
        d.oneSession(1, 4, "Survival lives");
        check(d.rows()[3][7] == "timeout", "the timeout is logged as one", d.rows()[3][7]);
    }
}

void GameOver(const fs::path &box)
{
    for (std::string next : Drills::modes)
        for (bool returned : {false, true})
        {
            const auto name = "game over, then " + next + (returned ? ", ReturnedToSpawn set" : "");
            Drills d(box / (next + (returned ? "1" : "0")));
            d.enter("SurvivalMode");
            d.shot(true);
            d.shot(false);
            d.shot(false);
            // The last miss: the map clears the field flag a few ticks before it moves the ball.
            d.r.hook("Function TAGame.Ball_TA.OnCarTouch");
            auto &b = d.r.w().table[d.r.w().ball];
            b.velocity = {0, -3000, 0};
            for (; b.v.Y > -3625; b.v.Y -= 25)
                d.r.tick();
            d.integer("Lives") = 0;
            d.r.count() = 0;
            d.r.flag("ResetInField") = false;
            for (int i = 0; i < 4; ++i)
                d.r.tick();
            d.r.flag("ReturnedToSpawn") = returned;
            d.r.spawn();
            d.r.w().table[d.r.w().car].v = {0, 8702, 53};
            d.r.tick();
            d.r.settle();
            check(Has(d.r.panel(), "Lobby") && Has(d.r.panel(), "|1 made|3 missed|25.0%|") && Has(d.r.panel(), kBests + "0|1|1|"),
                  name + ": the lobby shows the finished game", d.r.panel());
            d.oneSession(1, 4, name);
            d.enter(next);
            d.fresh(next == "SurvivalMode" ? 1 : 0, name);
            d.shot(true);
            d.oneSession(5, 1, name + ", new drill");
        }
}

void LobbyTime(const fs::path &box)
{
    {
        // Leave with the ball in the air. It lands while you are in the lobby and is nobody's shot.
        Drills d(box / "air");
        d.enter("ClassicMode");
        d.shot(true);
        d.r.hook("Function TAGame.Ball_TA.OnCarTouch");
        auto &b = d.r.w().table[d.r.w().ball];
        b.velocity = {0, -3000, 0};
        for (; b.v.Y > -1500; b.v.Y -= 25)
            d.r.tick();
        const auto at = b.v;
        d.r.w().table[d.r.w().car].v = {0, 9000, 53};
        d.leaveNow();
        for (b.v = at; b.v.Y > -3625; b.v.Y -= 25)
            d.r.tick();
        d.r.count() = 0;
        b.v = {0, 0, 1100};
        b.velocity = {};
        d.r.tick();
        d.r.settle();
        check(d.rows().size() == 2 && Has(d.r.panel(), "|1 made|0 missed|"), "a ball that lands after you leave is not a shot", d.r.panel());
        d.enter("ClassicMode");
        d.fresh(1, "after a ball left in the air");
    }
    {
        // In and out without a shot.
        Drills d(box / "peek");
        d.enter("EasyMode");
        d.shot(true);
        const auto before = ReadText(d.csv);
        for (int i = 0; i < 30; ++i)
        {
            d.enterNow(Drills::modes[i % 3]);
            d.r.tick();
            d.leaveNow();
        }
        check(ReadText(d.csv) == before, "drills without a shot leave no rows");
        d.fresh(1, "the lobby after a drill without a shot");
        d.enter("EasyMode");
        d.shot(true);
        d.oneSession(2, 1, "after many short visits");
    }
    {
        // Lobby switches picked between drills, and a trip through the lobby that changes nothing.
        Drills d(box / "switches");
        for (int i = 0; i < 4; ++i)
        {
            d.r.flag("RandomDrops") = i & 1;
            d.r.flag("RandomTargets") = i & 2;
            d.enter("ClassicMode");
            d.fresh(0, "first visit to switch setup " + std::to_string(i));
            for (int n = 0; n <= i; ++n)
                d.shot(true);
            d.leave();
        }
        for (int i = 0; i < 4; ++i)
        {
            d.r.flag("RandomDrops") = i & 1;
            d.r.flag("RandomTargets") = i & 2;
            d.enter("ClassicMode");
            d.fresh(i + 1, "second visit to switch setup " + std::to_string(i));
            d.leave();
        }
    }
    {
        // Reset session in the lobby, and a click that is still on its way when the next drill starts.
        Drills d(box / "clicks");
        Page p(d.r);
        d.enter("ClassicMode");
        d.shot(true);
        d.shot(true);
        d.leave();
        p.click("Reset session");
        d.fresh(2, "Reset session in the lobby");
        d.enter("ClassicMode");
        d.shot(true);
        d.oneSession(3, 1, "after a lobby reset");
        d.leave();
        p.frame();
        ImGui::GetIO().MousePos = hooks::items["Reset session"].first.GetCenter();
        p.render();
        ImGui::GetIO().MouseDown[0] = true;
        p.render();
        ImGui::GetIO().MouseDown[0] = false;
        p.render();
        d.enter("ClassicMode");
        d.shot(true);
        d.shot(true);
        GameThread();
        check(Has(d.r.panel(), "|2 made|0 missed|"), "a lobby click that arrives late does not clear the new drill", d.r.panel());
        d.oneSession(4, 2, "after the late click");
        d.r.command("aim_session_reset");
        d.shot(true);
        d.oneSession(6, 1, "a manual reset inside a drill");
    }
    {
        // Map reload and plugin reload in the middle of a drill.
        Drills d(box / "reload");
        d.enter("ClassicMode");
        d.shot(true);
        d.r.reload();
        d.fresh(1, "the lobby after a map reload");
        d.enter("ClassicMode");
        d.shot(true);
        d.oneSession(2, 1, "after a map reload");
        d.r.plugin->onUnload();
        d.r.load();
        d.r.settle();
        d.fresh(1, "the plugin loaded in the middle of a drill");
        d.shot(true);
        d.shot(true);
        d.oneSession(3, 2, "after a plugin reload");
        check(d.r.w().badReads == 0, "nothing dead is read", d.r.w().firstBadRead);
    }
}

void DrillSessions(const fs::path &box)
{
    EveryEntry(box / "every");
    LastShots(box / "last");
    SameDrill(box / "same");
    GameOver(box / "over");
    LobbyTime(box / "lobby");
}
