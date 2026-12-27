#pragma once
#include "Tracker.h"
#include <array>
#include <filesystem>
#include <functional>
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
    void read(const std::filesystem::path &path, bool record);
    void remember(int group, int value);
    void warn(std::string text);

  public:
    History(std::filesystem::path local, Report callback);
    int select(const std::filesystem::path &folder);
    int bestFor(Mode mode, Settings settings) const
    {
        return records[streakGroup(mode, settings)].best;
    }
    bool append(const Shot &shot, const std::string &session, int number, const Stats &stats);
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
