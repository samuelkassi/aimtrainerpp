#pragma once
#include "Overlay.h"
#include <charconv>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>

namespace aim::training
{
inline constexpr char resetName[] = "aimtrainerpp_reset_is_miss";
inline constexpr char overlayName[] = "aimtrainerpp_overlay";
inline constexpr char horizontalName[] = "aimtrainerpp_overlay_x";
inline constexpr char verticalName[] = "aimtrainerpp_overlay_y";
inline constexpr char sizeName[] = "aimtrainerpp_overlay_size";
inline constexpr char folderName[] = "aimtrainerpp_csv_folder";

inline bool absoluteFolder(const std::string &text)
{
    if (text.empty() || text.find_first_of("\"<>|*\r\n\t") != std::string::npos)
        return false;
    try
    {
        return std::filesystem::path(std::u8string(text.begin(), text.end())).is_absolute();
    }
    catch (const std::exception &)
    {
        return false;
    }
}

struct Preferences
{
    OverlayLayout layout;
    bool overlay = true, countReset = true;
    std::string folder = "local";
};

// Use the same bounds for saved settings, console edits and the F2 controls.
inline float settingNumber(const std::string &text, float fallback, float low, float high)
{
    float value{};
    const auto end = text.data() + text.size();
    auto parsed = std::from_chars(text.data(), end, value);
    return parsed.ec == std::errc{} && parsed.ptr == end && std::isfinite(value)
        ? std::clamp(value, low, high) : fallback;
}

// BakkesMod doubles every backslash when it saves a setting and does not undo it on
// load, so a path would grow at each launch. Keep the leading pair of a network path.
inline std::string folderText(const std::string &text)
{
    const size_t lead = std::min(text.find_first_not_of('\\'), text.size());
    std::string out = lead >= 2 ? "\\\\" : text.substr(0, lead);
    for (size_t i = lead; i < text.size(); ++i)
        if (text[i] != '\\' || out.empty() || out.back() != '\\')
            out += text[i];
    // Drop a trailing separator except on a drive root such as C:\.
    while (out.size() > 3 && (out.back() == '\\' || out.back() == '/'))
        out.pop_back();
    return out;
}

// Lines look like: name "value" //description
inline std::map<std::string, std::string> savedSettings(const std::filesystem::path &config, const std::string &prefix)
{
    std::map<std::string, std::string> values;
    std::ifstream in(config);
    for (std::string line; std::getline(in, line);)
    {
        const auto space = line.find(' ');
        if (!line.starts_with(prefix) || space == std::string::npos || space + 1 >= line.size() || line[space + 1] != '"')
            continue;
        std::string value;
        for (size_t i = space + 2; i < line.size(); ++i)
        {
            if (line[i] == '"')
            {
                values[line.substr(0, space)] = value;
                break;
            }
            if (line[i] == '\\' && i + 1 < line.size() && (line[i + 1] == '\\' || line[i + 1] == '"'))
                ++i;
            value += line[i];
        }
    }
    return values;
}
} // namespace aim::training
