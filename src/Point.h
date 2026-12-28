#pragma once
#include <cmath>

namespace aim
{
struct Point
{
    float x, y, z;
    float length() const
    {
        return std::sqrt(x * x + y * y + z * z);
    }
    float distance(Point other) const
    {
        return Point{x - other.x, y - other.y, z - other.z}.length();
    }
};
} // namespace aim
