#pragma once
#include <string>
#include <vector>

namespace aim::training
{
inline std::vector<std::string> fields(const std::string &line)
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
} // namespace aim::training
