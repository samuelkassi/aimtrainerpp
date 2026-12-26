#pragma once
#include "Tracker.h"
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
    int best{}, persisted{};
    bool warned{};
    void read(const std::filesystem::path &path, bool record);
    void remember(int value);
    void warn(std::string text);

  public:
    History(std::filesystem::path local, Report callback);
    int select(const std::filesystem::path &folder);
    bool append(const Shot &shot, const std::string &session, int number, const Stats &stats);
    const std::filesystem::path &destination() const
    {
        return file;
    }
    bool warning() const
    {
        return warned;
    }
};
} // namespace aim::training
