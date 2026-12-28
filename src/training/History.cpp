#include "History.h"
#include "Csv.h"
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
std::string stamp(std::time_t now)
{
    std::tm date{};
    localtime_s(&date, &now);
    char out[32]{};
    std::strftime(out, sizeof(out), "%Y-%m-%d,%H:%M:%S", &date);
    return out;
}
std::string encode(const Shot &s, const std::string &id, int index, int streak, std::time_t when)
{
    // Identifiers and labels are generated locally and contain no delimiters.
    auto settings = s.mode == Mode::Normal ? std::format("{},{},{},{}", s.settings.text(), int(s.settings.drops),
                                                         int(s.settings.distance), int(s.settings.size))
                                           : ",,,";
    return std::format("{}-{},{},{}-{},{}", id, index, id, id, s.drill, stamp(when)) +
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

void History::read(const fs::path &path, Format format)
{
    std::error_code ec;
    if (!fs::exists(path, ec) && !ec)
        return;
    std::ifstream in(path);
    if (!in)
        return warn("Cannot read " + pathText(path));
    std::string line;
    if (format == Format::Shots)
    {
        if (!std::getline(in, line))
        {
            if (in.bad())
                warn("Cannot read header in " + pathText(path));
            return;
        }
        if (line.starts_with("\xEF\xBB\xBF"))
            line.erase(0, 3);
        // Accept complete legacy prefixes, but never infer a score from an
        // unrelated table just because one of its columns has the right name.
        const auto width = fields(line).size();
        if (width < 13 || !(line == header || (header.starts_with(line) && header[line.size()] == ',')))
            return warn("Unrecognized shot history in " + pathText(path));
        readShots(in, width);
    }
    else
        readRecords(in, format == Format::Groups);
    if (in.bad())
        warn("History read interrupted in " + pathText(path));
}

void History::readRecords(std::istream &in, bool grouped)
{
    for (std::string line; std::getline(in, line);)
    {
        auto row = fields(line);
        if (row.size() != (grouped ? 2u : 1u))
            continue;
        const int group = grouped ? number(row[0]) : 0;
        const int n = number(row.back());
        if (n < 0 || group < 0 || group >= streakGroupCount || (grouped && !group))
            continue;
        auto &r = records[group];
        r.persisted = std::max(r.persisted, n);
        r.best = std::max(r.best, n);
    }
}

void History::readShots(std::istream &in, size_t width)
{
    std::string session;
    int lastGroup = 0, lastStreak = 0, carried = 0;
    for (std::string line; std::getline(in, line);)
    {
        auto row = fields(line);
        if (row.size() != width || row[0].empty() || row[1].empty() ||
            (row[6] != "made" && row[6] != "missed" && row[6] != "reset"))
            continue;
        int n = number(row[12]);
        if (n < 0)
            continue;
        int group = 0;
        if (row[5] == "Easy")
            group = streakGroup(Mode::Easy, {});
        else if (row[5] == "Survival")
            group = streakGroup(Mode::Survival, {});
        else if (row[5] == "Normal" && width >= 24)
        {
            auto bit = [](const std::string &s) { return s == "0" || s == "1"; };
            if (!bit(row[21]) || !bit(row[22]) || !bit(row[23]))
                continue;
            group = streakGroup(Mode::Normal, {row[21] == "1", row[22] == "1", row[23] == "1"});
        }
        else if (row[5] != "Normal")
            continue;
        if ((row[6] == "missed" && n != 0) || (row[6] == "made" && n == 0))
            continue;
        // Older files could carry a streak across a change of drill settings.
        // Subtract the inherited part only while that exact run continues.
        if (session != row[1] || row[6] == "missed" || n - (row[6] == "made") != lastStreak)
            carried = 0;
        else if (group != lastGroup)
            carried = lastStreak;
        if (row[6] == "made")
            records[group].best = std::max(records[group].best, n - carried);
        session = row[1];
        lastGroup = group;
        lastStreak = n;
    }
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

bool History::writeMain(std::string_view line)
{
    // An offline share can take seconds to fail. Send queued shots straight
    // to recovery during the cooldown. Fast failures (e.g. Excel) retry normally.
    using namespace std::chrono;
    const auto start = steady_clock::now();
    if (start < retryAt)
        return false;
    if (writeLine(file, line, true))
        return true;
    const auto end = steady_clock::now();
    if (end - start > milliseconds(250))
        retryAt = end + seconds(30);
    return false;
}

int History::select(const fs::path &folder)
{
    warned = blocked = false;
    retryAt = {};
    file = (folder.empty() ? root : folder) / "shots.csv";
    read(root / "best-streak.txt", Format::Overall);
    read(root / "best-streaks.txt", Format::Groups);
    read(root / "recovery" / "shots.csv", Format::Shots);
    read(root / "shots.csv", Format::Shots);
    const bool custom = file != root / "shots.csv";
    if (custom)
        read(file, Format::Shots);
    std::error_code ec;
    if ((custom || fs::exists(file, ec)) && !writeMain({}))
    {
        blocked = true;
        report("Aim Trainer ++: Cannot save shots in " + pathText(file) + ". Will try local recovery.");
    }
    for (int i = 1; i < static_cast<int>(records.size()); ++i)
    {
        remember(i, records[i].best);
        records[0].best = std::max(records[0].best, records[i].best);
    }
    remember(0, records[0].best);
    return records[0].best;
}

bool History::append(const Shot &s, const std::string &id, int index, const Stats &stats, std::time_t when)
{
    auto line = encode(s, id, index, stats.streak, when);
    bool ok = writeMain(line);
    const auto fallback = root / "recovery" / "shots.csv";
    if (ok && blocked)
    {
        blocked = false;
        report("Aim Trainer ++: Shots are saving to " + pathText(file) + " again. Check F6 for unsaved rows. "
               "Successful recovery writes stay in " + pathText(fallback));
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
