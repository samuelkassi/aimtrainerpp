#pragma once
#include "Tracker.h"
#include <array>
#include <ctime>
#include <chrono>
#include <filesystem>
#include <functional>
#include <istream>
#include <string_view>

namespace aim::training
{
std::string pathText(const std::filesystem::path &path);
std::string sessionId();
class History
{
    using Report = std::function<void(std::string)>;
    std::filesystem::path root, file;
    Report report;
    struct Record
    {
        int best{}, persisted{};
    };
    std::array<Record, streakGroupCount> records{};
    // A blocked file is over once a shot reaches it. Other warnings last until the next select.
    bool warned{}, blocked{};
    std::chrono::steady_clock::time_point retryAt{};
    bool writeMain(std::string_view line);
    enum class Format { Overall, Groups, Shots };
    void read(const std::filesystem::path &path, Format format);
    void readRecords(std::istream &in, bool grouped);
    void readShots(std::istream &in, size_t width);
    void remember(int group, int value);
    void warn(std::string text);

  public:
    History(std::filesystem::path local, Report callback);
    int select(const std::filesystem::path &folder);
    int record(int group) const { return records[group].best; }
    int bestFor(Mode mode, Settings settings) const
    {
        return records[streakGroup(mode, settings)].best;
    }
    bool append(const Shot &shot, const std::string &session, int number, const Stats &stats,
                std::time_t when = std::time(nullptr));
    const std::filesystem::path &destination() const
    {
        return file;
    }
    bool warning() const
    {
        return warned || blocked;
    }
};
} // namespace aim::training
