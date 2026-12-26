#pragma once
#include "Tracker.h"
#include "bakkesmod/wrappers/canvaswrapper.h"
#include <algorithm>
#include <format>

namespace aim::training
{
// Canvas text and rectangle helpers follow Wall Dash Coach's drawing pattern.
inline void drawPanel(CanvasWrapper canvas, const Stats &stats, Mode mode, Settings options, bool warning)
{
    const float scale = std::clamp(canvas.GetSize().Y / 900.f, .68f, 2.f);
    const float left = 22 * scale, top = canvas.GetSize().Y * .17f;
    const LinearColor white(241, 247, 255, 255), muted(168, 187, 208, 255), mint(94, 232, 198, 255),
        amber(255, 191, 107, 255);
    auto rect = [&](float x, float y, float w, float h, LinearColor color) {
        canvas.SetColor(color);
        canvas.SetPosition(Vector2F{left + x * scale, top + y * scale});
        canvas.FillBox(Vector2F{w * scale, h * scale});
    };
    auto text = [&](float x, float y, std::string str, float font, LinearColor color, float width) {
        float size = font * scale;
        float measured = canvas.GetStringSize(str, size, size).X;
        if (measured > width * scale)
            size *= width * scale / measured;
        canvas.SetColor(color);
        canvas.SetPosition(Vector2F{left + x * scale, top + y * scale});
        canvas.DrawString(str, size, size, true);
    };
    auto speed = [](std::optional<double> n) { return n ? std::format("{:.1f} km/h", *n) : std::string("--"); };
    rect(0, 0, 338, warning ? 233.f : 207.f, {12, 20, 34, 212});
    rect(0, 0, 4, warning ? 233.f : 207.f, mint);
    text(17, 10, "AIM COMPANION", 1.13f, mint, 176);
    text(213, 10, label(mode), 1.13f, white, 115);
    text(17, 37, std::format("{} made", stats.made), 1.42f, white, 95);
    text(123, 37, std::format("{} missed", stats.missed), 1.42f, white, 104);
    text(240, 37, stats.made + stats.missed ? std::format("{:.1f}%", stats.accuracy()) : "--", 1.42f, mint, 84);
    rect(17, 69, 303, 1, {122, 154, 186, 120});
    text(17, 79, "Current streak", 1.f, muted, 137);
    text(166, 79, "Best streak (all time)", 1.f, muted, 158);
    text(17, 98, std::to_string(stats.streak), 1.47f, white, 136);
    text(166, 98, std::to_string(stats.best), 1.47f, amber, 140);
    text(17, 128, "Last shot", 1.f, muted, 137);
    text(166, 128, "Average make", 1.f, muted, 158);
    text(17, 147, speed(stats.last), 1.24f, white, 137);
    std::optional<double> avg;
    if (stats.measuredMakes)
        avg = stats.sum / stats.measuredMakes;
    text(166, 147, speed(avg), 1.24f, white, 158);
    auto on = [](bool state) { return state ? "on" : "off"; };
    text(17, 179,
         mode == Mode::Normal  ? std::format("Drops {}   Distance {}   Size {}", on(options.drops),
                                             on(options.distance), on(options.size))
         : mode == Mode::Lobby ? "Choose a drill"
                               : "Lobby switches inactive",
         1.f, muted, 306);
    if (warning)
        text(17, 204, "CSV warning  /  Check F6", 1.f, amber, 305);
}
} // namespace aim::training
