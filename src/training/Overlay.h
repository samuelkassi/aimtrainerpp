#pragma once
#include "Tracker.h"
#include "bakkesmod/wrappers/canvaswrapper.h"
#include <algorithm>
#include <format>
#include <tuple>
#include <vector>

namespace aim::training
{
struct OverlayLayout
{
    static constexpr float minSize = .25f, maxSize = 3.f;
    float x = .01f, y = .30f, size = 1.f;
};

inline auto panelKey(const Stats &s, Mode mode, Settings options, bool warning, float font)
{
    return std::tuple{s.made, s.missed, s.streak, s.sessionBest(mode, options), s.best, s.last,
                      s.measuredMakes, s.sum, streakGroup(mode, options), warning, font};
}

class Panel
{
    struct Cell
    {
        std::string text;
        LinearColor color;
    };
    using Row = std::vector<Cell>;
    std::vector<Row> rows;
    std::array<float, 3> columns{};
    float width{};
    using Key = decltype(panelKey({}, {}, {}, false, 0));
    std::optional<Key> measured;

  public:
    void draw(CanvasWrapper canvas, const Stats &stats, Mode mode, Settings options, bool warning,
              OverlayLayout layout)
    {
        const auto screen = canvas.GetSize();
        if (screen.X <= 0 || screen.Y <= 0)
            return;
        const float scale = screen.Y / 1080.f * layout.size, font = 1.7f * scale;
        const float pad = 8 * scale, gap = 14 * scale, line = 24 * scale;
        const auto state = panelKey(stats, mode, options, warning, font);
        if (!measured || *measured != state)
        {
            measured = state;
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

            rows = {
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
            width = 0;
            columns.fill(0);
            for (const auto &row : rows)
            {
                if (row.size() == 1)
                    width = std::max(width, canvas.GetStringSize(row.front().text, font, font).X);
                else
                {
                    for (size_t i = 0; i < row.size(); ++i)
                        columns[i] = std::max(columns[i], canvas.GetStringSize(row[i].text, font, font).X);
                }
            }
        }
        float span = 0;
        for (float column : columns)
            span += column + gap;
        const float w = std::max(width, span - gap) + 2 * pad, h = line * rows.size() + 2 * pad;
        const float fit = std::min({1.f, screen.X / w, screen.Y / h});
        const Vector2F box{w * fit, h * fit};
        const float left = std::clamp(layout.x * screen.X, 0.f, std::max(0.f, screen.X - box.X));
        const float top = std::clamp(layout.y * screen.Y, 0.f, std::max(0.f, screen.Y - box.Y));
        canvas.SetPosition(Vector2F{left, top});
        canvas.SetColor(LinearColor(20, 20, 20, 170));
        canvas.FillBox(box);
        float y = top + pad * fit;
        for (const auto &row : rows)
        {
            float x = left + pad * fit;
            for (size_t i = 0; i < row.size(); ++i)
            {
                canvas.SetColor(row[i].color);
                canvas.SetPosition(Vector2F{x, y});
                canvas.DrawString(row[i].text, font * fit, font * fit, true);
                x += (columns[i] + gap) * fit;
            }
            y += line * fit;
        }
    }
};
} // namespace aim::training
