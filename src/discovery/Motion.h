#pragma once
#include <algorithm>
#include <cmath>

// Raw observations only. No shot or score interpretation in discovery.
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
struct Sample
{
    Point position, velocity;
    float world;
};
struct BallMotion
{
    Sample last{};
    bool valid = false, nearWall = false, backWall = false;

    struct Changes
    {
        bool jump, reached3300, reached3600, gap;
    };
    Changes observe(Sample next)
    {
        // World time can repeat across substeps. Allow one physics step
        // and 25 uu for contact corrections even when the timestamp repeats.
        const float elapsed = next.world - last.world;
        const bool gap = valid && elapsed > 0.05f;
        const float dt = std::clamp(elapsed, 1.f / 120.f, 0.05f);
        float speed = std::max(last.velocity.length(), next.velocity.length());
        // A long gap cannot prove uninterrupted flight. Keep large changes
        // as candidates and label them separately from continuous samples.
        bool jump = valid && last.position.distance(next.position) > speed * dt + 25.f;
        if (jump)
            nearWall = backWall = false;
        bool first = !nearWall && next.position.y <= -3300;
        bool second = !backWall && next.position.y <= -3600;
        nearWall |= first;
        backWall |= second;
        last = next;
        valid = true;
        return {jump, first, second, gap};
    }

    // At a discontinuity the centre can disappear before crossing the logging
    // plane. Project only one short step to the trigger face minus ball radius.
    // Never treat a projection as an observed crossing.
    bool possibleContact(float plane, float world) const
    {
        if (!valid || last.velocity.y >= 0 || (plane == -3300 ? nearWall : backWall))
            return false;
        const float contact = plane == -3300 ? -3282.f : -3618.f;
        float dt = std::clamp(world - last.world, 1.f / 120.f, 1.f / 30.f);
        return last.position.y + last.velocity.y * dt <= contact;
    }
};
} // namespace aim
