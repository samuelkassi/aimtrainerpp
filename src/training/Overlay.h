#pragma once
#include "Tracker.h"
#include "bakkesmod/wrappers/canvaswrapper.h"
#include <algorithm>
#include <format>
#include <vector>

namespace aim::training
{
// Match the default Rings ++ canvas layout at 1080p.
inline void drawPanel(CanvasWrapper canvas, const Stats &stats, Mode mode, Settings options, bool warning)
{
    const auto screen = canvas.GetSize();
    const float scale = screen.Y / 1080.f, font = 1.7f * scale;
    const float pad = 8 * scale, gap = 14 * scale, line = 24 * scale;
    const LinearColor white(255, 255, 255, 255), faint(255, 255, 255, 150),
        green(40, 200, 70, 255), red(230, 60, 60, 255);
    auto speed = [](std::optional<double> n) { return n ? std::format("{:.1f} km/h", *n) : std::string("--"); };
    std::optional<double> avg;
    if (stats.measuredMakes)
        avg = stats.sum / stats.measuredMakes;
    auto on = [](bool state) { return state ? "on" : "off"; };
    const auto switches = mode == Mode::Normal
        ? std::format("Drops {}   Distance {}   Size {}", on(options.drops), on(options.distance), on(options.size))
        : mode == Mode::Lobby ? "Choose a drill" : "Lobby switches inactive";

    struct Cell
    {
        std::string text;
        LinearColor color;
    };
    using Row = std::vector<Cell>;
    std::vector<Row> rows{
        {{std::format("Aim Trainer ++   {}", label(mode)), white}},
        {{std::format("{} made", stats.made), stats.made ? green : white},
         {std::format("{} missed", stats.missed), stats.missed ? red : white},
         {stats.made + stats.missed ? std::format("{:.1f}%", stats.accuracy()) : "--", white}},
        {{"Current streak", faint}, {"Session best", faint}, {"All-time best", faint}},
        {{std::to_string(stats.streak), white}, {std::to_string(stats.sessionBest(mode, options)), white},
         {std::to_string(stats.best), white}},
        {{"Last shot", faint}, {"Average make", faint}},
        {{speed(stats.last), white}, {speed(avg), white}},
        {{switches, faint}}
    };
    if (warning)
        rows.push_back({{"CSV warning  /  Check F6", red}});

    // Title, switches and warnings span the full width.
    float width = 0;
    std::vector<float> columns;
    for (const auto &row : rows)
    {
        if (row.size() == 1)
            width = std::max(width, canvas.GetStringSize(row.front().text, font, font).X);
        else
        {
            if (columns.size() < row.size())
                columns.resize(row.size());
            for (size_t i = 0; i < row.size(); ++i)
                columns[i] = std::max(columns[i], canvas.GetStringSize(row[i].text, font, font).X);
        }
    }
    float span = 0;
    for (float column : columns)
        span += column + gap;
    const Vector2F box{std::max(width, span - gap) + 2 * pad, line * rows.size() + 2 * pad};
    const float left = std::clamp(.01f * screen.X, 0.f, std::max(0.f, screen.X - box.X));
    const float top = std::clamp(.30f * screen.Y, 0.f, std::max(0.f, screen.Y - box.Y));
    canvas.SetPosition(Vector2F{left, top});
    canvas.SetColor(LinearColor(20, 20, 20, 170));
    canvas.FillBox(box);
    float y = top + pad;
    for (const auto &row : rows)
    {
        float x = left + pad;
        for (size_t i = 0; i < row.size(); ++i)
        {
            canvas.SetColor(row[i].color);
            canvas.SetPosition(Vector2F{x, y});
            canvas.DrawString(row[i].text, font, font, true);
            x += columns[i] + gap;
        }
        y += line;
    }
}
} // namespace aim::training
