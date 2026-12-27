#include "History.h"
#include <algorithm>
#include <chrono>
#include <charconv>
#include <ctime>
#include <fstream>
#include <format>
#include <vector>

namespace aim::training
{
namespace fs = std::filesystem;
namespace
{
constexpr std::string_view header =
    "shot_id,session_id,drill_id,date,time,mode,result,reason,touches,shot_speed_kmh,wall_speed_kmh,time_to_shot_"
    "s,streak_after,target_size,target_x,target_z,ball_x,ball_z,drop_type,spawn_distance,settings,random_drops,"
    "random_distances,random_targets";

std::vector<std::string> fields(const std::string &line)
{
    std::vector<std::string> result(1);
    bool quoted = false;
    for (char c : line)
    {
        if (c == '"')
            quoted = !quoted;
        else if (c == ',' && !quoted)
            result.emplace_back();
        else
            result.back() += c;
    }
    if (quoted)
        return {};
    return result;
}
int number(const std::string &s)
{
    int n{};
    auto end = s.data() + s.size();
    auto r = std::from_chars(s.data(), end, n);
    return r.ec == std::errc{} && r.ptr == end && n >= 0 ? n : -1;
}
std::string value(std::optional<double> v, int digits = 2)
{
    return v && std::isfinite(*v) ? std::format("{:.{}f}", *v, digits) : "";
}
std::string stamp()
{
    auto now = std::time(nullptr);
    std::tm date{};
    localtime_s(&date, &now);
    char out[32]{};
    std::strftime(out, sizeof(out), "%Y-%m-%d,%H:%M:%S", &date);
    return out;
}
std::string encode(const Shot &s, const std::string &id, int index, int streak)
{
    // Identifiers and labels are generated locally and contain no delimiters.
    auto settings = s.mode == Mode::Normal ? std::format("{},{},{},{}", s.settings.text(), int(s.settings.drops),
                                                         int(s.settings.distance), int(s.settings.size))
                                           : ",,,";
    return std::format("{}-{},{},{}-{},{}", id, index, id, id, s.drill, stamp()) +
           std::format(",{},{},{},{},{},{},{},{},,,,", label(s.mode), s.result, s.reason, s.touches,
                       value(s.speed), value(s.wallSpeed), value(s.timeToShot, 3), streak) +
           std::format("{},{},{},{},{}", value(s.x), value(s.z), s.drop, value(s.distance), settings);
}

// Never truncate an existing file or append a new schema under a different header.
bool writeLine(const fs::path &path, std::string_view line, bool csv)
{
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    if (ec)
        return false;
    bool existing = fs::exists(path, ec);
    if (ec)
        return false;
    bool empty = !existing || fs::file_size(path, ec) == 0;
    if (ec)
        return false;
    bool separator = false;
    if (!empty)
    {
        std::ifstream in(path, std::ios::binary);
        if (!in)
            return false;
        if (csv)
        {
            std::string first;
            if (!std::getline(in, first))
                return false;
            if (first.ends_with('\r'))
                first.pop_back();
            if (first.starts_with("\xEF\xBB\xBF"))
                first.erase(0, 3);
            if (first != header)
                return false;
        }
        in.clear();
        in.seekg(-1, std::ios::end);
        char last;
        if (!in.get(last))
            return false;
        separator = last != '\n';
    }
    std::ofstream out(path, std::ios::app | std::ios::binary);
    if (empty && csv)
        out << header << "\r\n";
    // An empty line only checks that the file can be written.
    if (!line.empty())
        out << (separator ? "\r\n" : "") << line << "\r\n";
    out.flush();
    out.close();
    return bool(out);
}
} // namespace

std::string sessionId()
{
    return std::to_string(std::chrono::system_clock::now().time_since_epoch().count());
}
std::string pathText(const fs::path &path)
{
    auto str = path.u8string();
    return {reinterpret_cast<const char *>(str.data()), str.size()};
}

History::History(fs::path local, Report callback) : root(std::move(local)), report(std::move(callback))
{
}

void History::warn(std::string text)
{
    warned = true;
    report("Aim Trainer ++: " + text);
}

void History::read(const fs::path &path, bool record)
{
    std::error_code ec;
    if (!fs::exists(path, ec) && !ec)
        return;
    std::ifstream in(path);
    if (!in)
        return warn("Cannot read " + pathText(path));
    std::string line;
    size_t width = 1, column = 0;
    if (!record)
    {
        if (!std::getline(in, line))
        {
            if (in.bad())
                warn("Cannot read header in " + pathText(path));
            return;
        }
        auto names = fields(line);
        auto pos = std::find(names.begin(), names.end(), "streak_after");
        if (pos == names.end())
            return warn("No streak_after column in " + pathText(path));
        width = names.size();
        column = pos - names.begin();
    }
    std::string session;
    int lastGroup = 0, lastStreak = 0, carried = 0;
    const bool grouped = record && path.filename() == "best-streaks.txt";
    if (grouped)
    {
        width = 2;
        column = 1;
    }
    while (std::getline(in, line))
    {
        if (line.empty())
            continue;
        auto row = fields(line);
        if (row.size() != width)
            continue;
        if (!record && width >= 13 &&
            (row[0].empty() || row[1].empty() || (row[6] != "made" && row[6] != "missed" && row[6] != "reset")))
            continue;
        int n = number(row[column]);
        if (n < 0)
            continue;
        if (record)
        {
            const int group = grouped ? number(row[0]) : 0;
            if (group < 0 || group >= static_cast<int>(records.size()) || (grouped && !group))
                continue;
            auto &r = records[group];
            r.persisted = std::max(r.persisted, n);
            r.best = std::max(r.best, n);
            continue;
        }
        records[0].best = std::max(records[0].best, n);
        if (width < 13)
            continue;
        int group = 0;
        if (row[5] == "Easy")
            group = streakGroup(Mode::Easy, {});
        else if (row[5] == "Survival")
            group = streakGroup(Mode::Survival, {});
        else if (row[5] == "Normal" && width >= 24)
        {
            auto bit = [](const std::string &s) { return s == "0" || s == "1"; };
            if (bit(row[21]) && bit(row[22]) && bit(row[23]))
                group = streakGroup(Mode::Normal, {row[21] == "1", row[22] == "1", row[23] == "1"});
        }
        // Older files could carry a streak across a change of drill settings.
        // Subtract the inherited part only while that exact run continues.
        if (session != row[1] || row[6] == "missed" || n - (row[6] == "made") != lastStreak)
            carried = 0;
        else if (group != lastGroup)
            carried = lastStreak;
        if (group && row[6] == "made")
            records[group].best = std::max(records[group].best, n - carried);
        session = row[1];
        lastGroup = group;
        lastStreak = n;
    }
    if (in.bad())
        warn("History read interrupted in " + pathText(path));
}

void History::remember(int group, int value)
{
    auto &[best, persisted] = records[group];
    best = std::max(best, value);
    if (best <= persisted)
        return;
    // Append each new high once. A torn write cannot replace the previous high.
    const auto path = root / (group ? "best-streaks.txt" : "best-streak.txt");
    if (writeLine(path, group ? std::format("{},{}", group, best) : std::to_string(best), false))
        persisted = best;
    else
        warn("Cannot persist the all-time record. Check the local data folder.");
}

int History::select(const fs::path &folder)
{
    warned = blocked = false;
    file = (folder.empty() ? root : folder) / "shots.csv";
    read(root / "best-streak.txt", true);
    read(root / "best-streaks.txt", true);
    read(root / "recovery" / "shots.csv", false);
    read(root / "shots.csv", false);
    if (file != root / "shots.csv")
    {
        read(file, false);
        if (!writeLine(file, {}, true))
        {
            blocked = true;
            report("Aim Trainer ++: Cannot save shots in " + pathText(file) + ". They go to the recovery folder until this is fixed.");
        }
    }
    for (int i = 1; i < static_cast<int>(records.size()); ++i)
    {
        remember(i, records[i].best);
        records[0].best = std::max(records[0].best, records[i].best);
    }
    remember(0, records[0].best);
    return records[0].best;
}

bool History::append(const Shot &s, const std::string &id, int index, const Stats &stats)
{
    auto line = encode(s, id, index, stats.streak);
    bool ok = writeLine(file, line, true);
    const auto fallback = root / "recovery" / "shots.csv";
    if (ok && blocked)
    {
        blocked = false;
        report("Aim Trainer ++: Shots are saving to " + pathText(file) + " again. Any from before are in " + pathText(fallback));
    }
    else if (!ok)
    {
        blocked = true;
        ok = file != fallback && writeLine(fallback, line, true);
        if (ok)
            report("Aim Trainer ++: Destination unavailable or incompatible. Saved shot in " + pathText(fallback));
        else
            warn("Both CSV writes failed. Unsaved row: " + line);
    }
    if (s.result == "made")
        remember(streakGroup(s.mode, s.settings), stats.streak);
    remember(0, stats.best);
    return ok;
}
} // namespace aim::training
