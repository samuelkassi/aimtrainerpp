// Stage 2 independent tests for settings, overlay placement and CSV warnings.
// Runs the real plugin with its real ImGui settings page. Buttons, sliders and the text box are
// worked with a simulated mouse and keyboard. Synthetic data only.
// usage: stage2.exe <empty sandbox folder> <settings|drills>, from the project root
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "bakkesmod/fake.h"
#include "support.h"
#include "bakkesmod/plugin/PluginSettingsWindow.h"
#include "third_party/imgui/imgui.h"
#include "third_party/imgui/imgui_internal.h"
#include "training/Preferences.h"
#include <atomic>

namespace hooks
{
std::map<ImGuiID, ImRect> boxes;
std::map<std::string, std::pair<ImRect, int>> items;
} // namespace hooks
void ImGuiTestEngineHook_PreNewFrame(ImGuiContext *)
{
    hooks::boxes.clear();
    hooks::items.clear();
}
void ImGuiTestEngineHook_PostNewFrame(ImGuiContext *)
{
}
void ImGuiTestEngineHook_ItemAdd(ImGuiContext *, const ImRect &bb, ImGuiID id)
{
    if (id)
        hooks::boxes[id] = bb;
}
void ImGuiTestEngineHook_ItemInfo(ImGuiContext *, ImGuiID id, const char *label, ImGuiItemStatusFlags flags)
{
    hooks::items[label] = {hooks::boxes[id], flags};
}
void ImGuiTestEngineHook_Log(ImGuiContext *, const char *, ...)
{
}

const char *kReset = "aimtrainerpp_reset_is_miss", *kOverlay = "aimtrainerpp_overlay", *kX = "aimtrainerpp_overlay_x",
           *kY = "aimtrainerpp_overlay_y", *kSize = "aimtrainerpp_overlay_size", *kFolder = "aimtrainerpp_csv_folder";

// Everything queued for the game thread runs now.
void GameThread()
{
    std::vector<std::function<void()>> work;
    {
        std::lock_guard guard(fake::queueLock);
        work.swap(fake::world().queue);
    }
    for (auto &f : work)
        f();
}

struct Page
{
    Rig &rig;
    ImGuiContext *context;
    std::string text; // what the page showed on the last frame

    explicit Page(Rig &r) : rig(r), context(ImGui::CreateContext())
    {
        ImGui::SetCurrentContext(context);
        auto &io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = {1000, 900};
        io.DeltaTime = 1.f / 60;
        io.KeyMap[ImGuiKey_Enter] = VK_RETURN;
        io.KeyMap[ImGuiKey_A] = 'A';
        io.KeyMap[ImGuiKey_Backspace] = VK_BACK;
        unsigned char *pixels;
        int w, h;
        io.Fonts->GetTexDataAsRGBA32(&pixels, &w, &h);
        frame();
    }
    ~Page()
    {
        ImGui::DestroyContext(context);
    }
    BakkesMod::Plugin::PluginSettingsWindow *window()
    {
        return dynamic_cast<BakkesMod::Plugin::PluginSettingsWindow *>(rig.plugin.get());
    }
    void render()
    {
        ImGui::NewFrame();
        ImGui::SetNextWindowPos({0, 0});
        ImGui::SetNextWindowSize({1000, 900});
        ImGui::Begin("BakkesMod", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove);
        ImGui::LogToBuffer();
        fake::World::rendering = true;
        window()->SetImGuiContext(reinterpret_cast<uintptr_t>(context));
        window()->RenderSettings();
        fake::World::rendering = false;
        text = context->LogBuffer.c_str();
        ImGui::LogFinish();
        ImGui::End();
        ImGui::Render();
    }
    void frame()
    {
        render();
        GameThread();
    }
    bool has(const std::string &label)
    {
        return hooks::items.count(label) != 0;
    }
    bool ticked(const std::string &label)
    {
        return has(label) && hooks::items[label].second & ImGuiItemStatusFlags_Checked;
    }
    void press(ImVec2 at)
    {
        auto &io = ImGui::GetIO();
        io.MousePos = at;
        frame();
        io.MouseDown[0] = true;
        frame();
    }
    void release()
    {
        ImGui::GetIO().MouseDown[0] = false;
        frame();
        frame();
    }
    void click(const std::string &label)
    {
        frame(); // the page may have just grown or shrunk
        if (!has(label))
            return check(false, "the page has " + label);
        press(hooks::items[label].first.GetCenter());
        release();
    }
    // The point on a slider for a fraction of its range.
    ImVec2 onSlider(const std::string &label, float fraction)
    {
        auto box = hooks::items[label].first;
        const float bar = box.GetWidth(); // the label to the right is not part of the box
        const float inset = ImGui::GetStyle().GrabMinSize / 2 + 2;
        return {box.Min.x + inset + (bar - 2 * inset) * fraction, box.GetCenter().y};
    }
    void drag(const std::string &label, float fraction)
    {
        frame();
        if (!has(label))
            return check(false, "the page has " + label);
        press(onSlider(label, .5f));
        ImGui::GetIO().MousePos = onSlider(label, fraction);
        frame();
        release();
    }
    void key(int code, bool ctrl = false)
    {
        auto &io = ImGui::GetIO();
        io.KeyCtrl = ctrl;
        io.KeysDown[code] = true;
        frame();
        io.KeysDown[code] = false;
        io.KeyCtrl = false;
        frame();
    }
    void write(const std::string &s)
    {
        ImGui::GetIO().AddInputCharactersUTF8(s.c_str());
        frame();
    }
    void typeFolder(const std::string &folder)
    {
        click("##folder");
        key('A', true);
        key(VK_BACK);
        write(folder);
        // Click away so the box lets go of the keyboard.
        press({990, 890});
        release();
    }
    // Ctrl+click turns a slider into a number box.
    void typeSlider(const std::string &label, const std::string &number)
    {
        frame();
        ImGui::GetIO().KeyCtrl = true;
        press(onSlider(label, .5f));
        ImGui::GetIO().MouseDown[0] = false;
        frame();
        ImGui::GetIO().KeyCtrl = false;
        write(number);
        key(VK_RETURN);
    }
};
std::string Value(Rig &r, const std::string &name)
{
    return r.plugin->cvarManager->cvars.at(name).getStringValue();
}
float Number(Rig &r, const std::string &name)
{
    return std::strtof(Value(r, name).c_str(), nullptr);
}
void Console(Rig &r, const std::string &name, const std::string &value)
{
    r.plugin->cvarManager->cvars.at(name).setValue(value);
}
std::vector<fake::Shape> Shapes(Rig &r, Vector2 screen = {1920, 1080})
{
    std::vector<fake::Shape> out;
    for (auto &d : r.plugin->gameWrapper->drawables)
        d(CanvasWrapper{nullptr, &out, screen});
    return out;
}
bool Near(float a, float b, float slack = .01f)
{
    return std::abs(a - b) <= slack;
}
std::string Text(float f)
{
    return std::format("{}", f);
}
void MakeManualReset(Rig &r)
{
    r.hook("Function TAGame.PlayerController_TA.PlayerResetTraining");
    r.w().ball = r.w().add({"actor"});
    r.spawn();
    r.w().table[r.w().car].v = {0, 10233, 83};
    r.count() = 0;
    r.tick();
    r.spawn();
    r.settle();
}

void Controls(const fs::path &box)
{
    Rig r(box / "controls");
    r.w().freeplay = false; // the main menu
    r.tick();
    Page p(r);
    check(p.window() != nullptr, "the plugin offers a settings page");
    expect(p.window()->GetPluginName(), "Aim Trainer ++", "name in the F2 plugin list");
    for (auto label : {"Count resets as misses", "Show overlay", "Horizontal position", "Vertical position", "Size", "Restore layout",
                       "##folder", "Apply folder", "Use default folder"})
        check(p.has(label), std::string("away from the map the page still has ") + label);
    check(!p.has("Reset session") && Has(p.text, "Load Coco's Aim Training"), "no session reset away from the map", p.text);
    check(p.ticked("Count resets as misses") && p.ticked("Show overlay"), "both switches start on");
    check(Number(r, kX) == .01f && Number(r, kY) == .3f && Number(r, kSize) == 1, "layout defaults match the README");

    for (auto [label, name] : {std::pair{"Count resets as misses", kReset}, std::pair{"Show overlay", kOverlay}})
    {
        p.click(label);
        check(Value(r, name) == "0" && !p.ticked(label), std::string(label) + " switches off", Value(r, name));
        p.click(label);
        check(Value(r, name) == "1" && p.ticked(label), std::string(label) + " switches back on", Value(r, name));
        Console(r, name, "0");
        p.frame();
        check(!p.ticked(label), std::string(label) + " follows the console");
        Console(r, name, "1");
    }
    struct Slider
    {
        const char *label, *name;
        float low, high;
    };
    for (auto s : {Slider{"Horizontal position", kX, 0, 1}, Slider{"Vertical position", kY, 0, 1}, Slider{"Size", kSize, .25f, 3}})
    {
        for (float part : {.25f, .6f, .9f})
        {
            p.drag(s.label, part);
            const float want = s.low + part * (s.high - s.low);
            check(Near(Number(r, s.name), want, (s.high - s.low) * .02f), std::string(s.label) + " slider to " + Text(part), Value(r, s.name));
        }
        p.drag(s.label, -.5f);
        check(Number(r, s.name) == s.low, std::string(s.label) + " stops at its lowest", Value(r, s.name));
        p.drag(s.label, 1.5f);
        check(Number(r, s.name) == s.high, std::string(s.label) + " stops at its highest", Value(r, s.name));
        for (auto [typed, want] : {std::pair{"50", .5f}, std::pair{"-20", s.low}, std::pair{"99999", s.high}})
        {
            p.typeSlider(s.label, typed);
            check(Near(Number(r, s.name), want, .001f), std::string(s.label) + " typed as " + typed, Value(r, s.name));
        }
        // Only the slider being moved may change.
        const auto x = Value(r, kX), y = Value(r, kY), size = Value(r, kSize);
        p.drag(s.label, .4f);
        check((s.name == kX || Value(r, kX) == x) && (s.name == kY || Value(r, kY) == y) && (s.name == kSize || Value(r, kSize) == size),
              std::string(s.label) + " moves nothing else");
    }
    Console(r, kReset, "0");
    Console(r, kOverlay, "0");
    p.frame();
    p.click("Restore layout");
    check(Number(r, kX) == .01f && Number(r, kY) == .3f && Number(r, kSize) == 1, "Restore layout");
    check(Value(r, kReset) == "0" && Value(r, kOverlay) == "0" && Value(r, kFolder) == "local", "Restore layout leaves the other settings");
    check(r.w().renderCalls == 0, "drawing the page makes no game or console calls", std::to_string(r.w().renderCalls));

    // Settings are applied on the game thread, not while drawing.
    Console(r, kOverlay, "1");
    p.frame();
    ImGui::GetIO().MousePos = hooks::items["Show overlay"].first.GetCenter();
    p.render();
    ImGui::GetIO().MouseDown[0] = true;
    p.render();
    ImGui::GetIO().MouseDown[0] = false;
    p.render();
    check(Value(r, kOverlay) == "1", "a click waits for the game thread");
    GameThread();
    check(Value(r, kOverlay) == "0", "and is then applied");

    // The README lists every setting and command.
    const auto readme = ReadText("README.md");
    for (auto &[name, c] : r.plugin->cvarManager->cvars)
        check(Has(readme, "`" + name + " "), "README lists " + name);
    for (auto &[name, n] : r.plugin->cvarManager->notifiers)
        check(Has(readme, "`" + name + "`"), "README lists " + name);
}

void Placement(const fs::path &box)
{
    Rig r(box / "placement");
    r.tick();
    r.enter("ClassicMode");
    auto s = Shapes(r);
    check(!s.empty() && s[0].text.empty(), "the panel has a background");
    check(Near(s[0].x, 19.2f) && Near(s[0].y, 324), "default place is the Stage 1 place at 1080p", Text(s[0].x) + " " + Text(s[0].y));
    const auto plain = s[0];
    for (auto [x, y] : {std::pair{0.f, 0.f}, std::pair{.4f, .1f}, std::pair{.25f, .5f}})
    {
        Console(r, kX, Text(x));
        Console(r, kY, Text(y));
        s = Shapes(r);
        check(Near(s[0].x, x * 1920, .1f) && Near(s[0].y, y * 1080, .1f), std::format("top left corner at {} {}", x, y));
        check(Near(s[0].w, plain.w) && Near(s[0].h, plain.h), "moving does not resize");
    }
    Console(r, kX, "0");
    Console(r, kY, "0");
    for (float size : {.25f, .5f, 1.5f, 2.f})
    {
        Console(r, kSize, Text(size));
        s = Shapes(r);
        check(Near(s[0].w, plain.w * size, .2f) && Near(s[0].h, plain.h * size, .2f), "size " + Text(size) + " scales both ways",
              Text(s[0].w) + " x " + Text(s[0].h));
    }
    // Wherever it goes, all of it stays on the screen, with the text inside the background.
    WriteText(box / "unavailable", "file");
    Console(r, kFolder, pathText(box / "unavailable" / "aim"));
    r.shot(true); // the longest panel, with a CSV warning
    check(Has(r.panel(), "CSV warning"), "the panel shows the warning", r.panel());
    for (Vector2 screen : {Vector2{1920, 1080}, Vector2{1600, 900}, Vector2{1280, 720}, Vector2{800, 600}, Vector2{3440, 1440}, Vector2{3840, 2160},
                           Vector2{1080, 1920}})
        for (float x : {0.f, .01f, .5f, 1.f})
            for (float y : {0.f, .3f, .95f, 1.f})
                for (float size : {.25f, 1.f, 3.f})
                {
                    Console(r, kX, Text(x));
                    Console(r, kY, Text(y));
                    Console(r, kSize, Text(size));
                    s = Shapes(r, screen);
                    const auto b = s.at(0);
                    bool onScreen = b.x >= -.1f && b.y >= -.1f && b.x + b.w <= screen.X + .1f && b.y + b.h <= screen.Y + .1f, inside = true;
                    for (size_t i = 1; i < s.size(); ++i)
                        inside &= s[i].x >= b.x && s[i].y >= b.y && s[i].x + s[i].w <= b.x + b.w + .1f && s[i].y + s[i].h <= b.y + b.h + .1f;
                    const auto where = std::format("{}x{} at {} {} size {}", screen.X, screen.Y, x, y, size);
                    check(onScreen, "panel on screen, " + where, std::format("{} {} {} {}", b.x, b.y, b.w, b.h));
                    check(inside && s.size() > 12, "text inside the panel, " + where);
                    bool overlap = false;
                    for (size_t i = 1; i < s.size(); ++i)
                        for (size_t j = i + 1; j < s.size(); ++j)
                            overlap |= s[i].x < s[j].x + s[j].w && s[j].x < s[i].x + s[i].w && s[i].y + .1f < s[j].y + s[j].h &&
                                       s[j].y + .1f < s[i].y + s[i].h;
                    check(!overlap, "no text overlaps, " + where);
                }
    check(Shapes(r, {0, 0}).empty(), "a minimised window draws nothing");

    // Dragging moves the panel at once.
    Console(r, kSize, "1");
    Page p(r);
    p.press(p.onSlider("Horizontal position", .2f));
    const float before = Shapes(r)[0].x;
    ImGui::GetIO().MousePos = p.onSlider("Horizontal position", .5f);
    p.frame();
    check(Shapes(r)[0].x > before + 300, "the panel follows the slider while it is held");
    p.release();
    p.click("Show overlay");
    check(Shapes(r).empty(), "Show overlay hides the panel");
    r.shot(true);
    p.frame();
    check(Has(p.text, "2 made"), "shots count while the panel is hidden", p.text);
}

void Sessions(const fs::path &box)
{
    const auto csv = box / "sessions" / "aimtrainerpp" / "shots.csv";
    Rig r(box / "sessions");
    r.tick();
    Page p(r);
    check(p.has("Reset session"), "Reset session appears on the map");
    r.enter("ClassicMode");
    r.shot(true);
    r.shot(true);
    r.shot(false);
    p.frame();
    check(Has(p.text, "2 made   1 missed"), "the page shows session totals", p.text);
    const auto saved = ReadText(csv);
    p.click("Reset session");
    check(Has(p.text, "0 made   0 missed"), "Reset session clears the totals", p.text);
    check(Has(r.panel(), kBests + "0|0|2|"), "and keeps the all-time best", r.panel());
    check(ReadText(csv) == saved, "and leaves the saved shots alone");
    r.shot(true);
    auto rows = Rows(csv);
    check(rows.size() == 5 && rows[4][1] != rows[3][1] && rows[4][0] == rows[4][1] + "-1", "the next shot starts a new session");

    // A click can reach the game thread late.
    auto clickOnly = [&] {
        p.frame();
        ImGui::GetIO().MousePos = hooks::items["Reset session"].first.GetCenter();
        p.render();
        ImGui::GetIO().MouseDown[0] = true;
        p.render();
        ImGui::GetIO().MouseDown[0] = false;
        p.render();
    };
    clickOnly();
    r.command("aim_session_reset");
    r.shot(true);
    GameThread();
    p.frame();
    check(Has(p.text, "1 made   0 missed"), "a late click does not clear a newer session", p.text);
    clickOnly();
    r.reload();
    r.enter("ClassicMode");
    r.shot(true);
    GameThread();
    p.frame();
    check(Has(p.text, "1 made   0 missed"), "a late click does not clear the session after a reload", p.text);

    // The shot in the air belongs, whole, to the session where it ends.
    r.hook("Function TAGame.Ball_TA.OnCarTouch");
    auto &b = r.w().table[r.w().ball];
    b.velocity = {0, -3000, 0};
    for (; b.v.Y > -3625; b.v.Y -= 25)
    {
        if (b.v.Y == -1000)
            p.click("Reset session");
        r.tick();
    }
    r.spawn();
    r.tick();
    r.settle();
    rows = Rows(csv);
    p.frame();
    check(rows.back()[8] == "1" && rows.back()[9] == "108.00" && Has(p.text, "0 made   1 missed"), "a reset with the ball in the air keeps the shot whole",
          p.text);

    // Same button, same result in every setup.
    r.shot(true);
    r.leave("ClassicMode");
    r.enter("EasyMode");
    r.shot(true);
    p.click("Reset session");
    r.leave("EasyMode");
    check(Has(r.panel(), kBests + "0|0|2|"), "the session best of every setup is cleared", r.panel());

    // Leaving the map takes the button away, and a click still on its way does nothing.
    clickOnly();
    r.hook("Function TAGame.LoadingScreen_TA.HandlePreLoadMap");
    r.unloadMap();
    GameThread();
    p.frame();
    check(!p.has("Reset session"), "no Reset session while loading");
    check(r.w().badReads == 0 && r.w().renderCalls == 0, "nothing dead is read and the page makes no game calls", r.w().firstBadRead);
}

#include "stage2_sessions.h"

void ResetRule(const fs::path &box)
{
    const auto csv = box / "rule" / "aimtrainerpp" / "shots.csv";
    Rig r(box / "rule");
    r.enter("ClassicMode");
    Page p(r);
    r.shot(true);
    p.click("Count resets as misses");
    MakeManualReset(r);
    p.frame();
    auto rows = Rows(csv);
    check(rows.back()[6] == "reset" && rows.back()[12] == "1" && Has(p.text, "1 made   0 missed"), "switched off, a reset is saved but not counted", p.text);
    p.click("Count resets as misses");
    p.frame();
    check(Has(p.text, "1 made   0 missed") && Rows(csv).back()[6] == "reset", "switching back on does not recount old resets", p.text);
    MakeManualReset(r);
    p.frame();
    check(Rows(csv).back()[6] == "missed" && Has(p.text, "1 made   1 missed"), "switched on, a reset is a miss", p.text);
}

void Folders(const fs::path &box)
{
    const auto data = box / "folders", local = data / "aimtrainerpp";
    Rig r(data);
    r.enter("ClassicMode");
    r.shot(true);
    Page p(r);
    check(Has(p.text, pathText(local / "shots.csv")), "the page shows where shots go", p.text);
    const auto before = ReadText(local / "shots.csv");
    const char *bad = "Enter an absolute folder path without quotes.";
    for (std::string wrong : {"", "aim", "..\\aim", "\"C:\\aim\"", "C:\\a|b", "C:aim", "\\aim"})
    {
        p.typeFolder(wrong);
        p.click("Apply folder");
        check(Has(p.text, bad) && Value(r, kFolder) == "local", "refuses folder '" + wrong + "'", Value(r, kFolder));
    }
    p.typeFolder("C");
    check(!Has(p.text, bad), "the message goes away when typing");

    const fs::path away = box / fs::path(std::u8string(u8"my drive \u00e9t\u00e9"));
    WriteText(away / "shots.csv", kHeader + "\r\n" + OldRow(9));
    p.typeFolder(pathText(away));
    check(Value(r, kFolder) == "local", "typing alone changes nothing");
    p.click("Apply folder");
    expect(Value(r, kFolder), pathText(away), "Apply folder, with spaces and accents");
    check(Has(p.text, pathText(away / "shots.csv")) && !Has(p.text, bad), "the page shows the new place", p.text);
    check(Has(r.panel(), kBests + "1|1|9|"), "records in the new folder count, the streak goes on", r.panel());
    r.shot(true);
    check(Rows(away / "shots.csv").size() == 3 && ReadText(local / "shots.csv") == before, "shots go to the new folder, the old file is untouched");
    p.click("Use default folder");
    check(Value(r, kFolder) == "local" && Has(p.text, pathText(local / "shots.csv")), "Use default folder");
    r.shot(true);
    check(Rows(local / "shots.csv").size() == 3 && Rows(away / "shots.csv").size() == 3, "shots go home again and nothing moved");

    // Changes made in the console show up in the box.
    Console(r, kFolder, pathText(away));
    p.frame();
    p.click("Apply folder");
    check(Value(r, kFolder) == pathText(away) && !Has(p.text, bad), "the box follows the console");
    Console(r, kFolder, "relative\\path");
    p.frame();
    check(Has(p.text, pathText(local / "shots.csv")), "a relative console path falls back to local storage", p.text);
    expect(Value(r, kFolder), "local", "rejected console text cannot be stored in config");
    p.click("Apply folder");
    check(!Has(p.text, bad) && Value(r, kFolder) == "local", "the folder box matches the effective local setting", p.text);
    Console(r, kFolder, "C:\\" + std::string(5000, 'x'));
    p.frame();
    p.click("Apply folder");
    check(Has(p.text, bad), "a path too long for the box does not overflow it");

    // A folder that cannot be written.
    WriteText(box / "a file", "not a folder");
    p.typeFolder(pathText(box / "a file"));
    p.click("Apply folder");
    r.shot(true);
    p.frame();
    check(Has(p.text, "CSV warning") && Rows(local / "recovery" / "shots.csv").size() == 2, "a bad folder warns and the shot is safe", p.text);
    p.click("Use default folder");
    check(!Has(p.text, "CSV warning"), "the warning clears with a good folder");
    check(ReadText(box / "a file") == "not a folder", "the file in the way is untouched");
    check(r.w().renderCalls == 0, "drawing makes no game calls", std::to_string(r.w().renderCalls));
}

void SavedSettings(const fs::path &box)
{
    std::map<std::string, std::string> saved;
    {
        Rig r(box / "saved");
        r.tick();
        Page p(r);
        p.drag("Horizontal position", .7f);
        p.drag("Vertical position", .1f);
        p.drag("Size", .5f);
        p.click("Count resets as misses");
        for (auto &[name, c] : r.plugin->cvarManager->cvars)
            saved[name] = c.getStringValue();
        const auto old = Shapes(r);
        auto game = r.plugin->gameWrapper;
        // Clicks and frames around an unload.
        ImGui::GetIO().MousePos = hooks::items["Reset session"].first.GetCenter();
        p.render();
        ImGui::GetIO().MouseDown[0] = true;
        p.render();
        ImGui::GetIO().MouseDown[0] = false;
        p.render();
        r.plugin->onUnload();
        GameThread();
        p.frame();
        check(hooks::items.empty(), "after an unload the page is empty");
        r.load(saved);
        r.tick();
        p.frame();
        const auto now = Shapes(r);
        check(Near(now[0].x, old[0].x) && Near(now[0].y, old[0].y) && Near(now[0].w, old[0].w), "the layout survives a restart");
        check(!p.ticked("Count resets as misses") && p.ticked("Show overlay"), "the switches survive a restart");
        r.enter("ClassicMode");
        MakeManualReset(r);
        check(Rows(box / "saved" / "aimtrainerpp" / "shots.csv").back()[6] == "reset", "a saved reset rule applies from the first shot");
    }
    {
        // BakkesMod can also set saved values after the plugin has loaded.
        Rig r(box / "late");
        r.tick();
        for (auto &[name, v] : saved)
            Console(r, name, v);
        check(Shapes(r)[0].x > 900, "settings applied after loading work too");
    }
    struct Odd
    {
        std::string value;
        float x, size;
        bool on;
    };
    // Outside the range means the nearest end. Nonsense means the default.
    for (auto &o : {Odd{"5", 1, 3, true}, Odd{"-3", 0, .25f, false}, Odd{"", .01f, 1, true}, Odd{"abc", .01f, 1, true}, Odd{"nan", .01f, 1, true},
                    Odd{"inf", .01f, 1, true}, Odd{"0.5abc", .01f, 1, true}, Odd{"1e40", .01f, 1, true}})
        for (bool atStart : {true, false})
        {
            std::map<std::string, std::string> odd{{kX, o.value}, {kSize, o.value}, {kOverlay, o.value}};
            Rig r(box / "odd", atStart ? odd : std::map<std::string, std::string>{});
            if (!atStart)
                for (auto &[name, v] : odd)
                    Console(r, name, v);
            r.tick();
            Page p(r);
            const auto name = "setting '" + o.value + (atStart ? "' at start" : "' from the console");
            check(p.ticked("Show overlay") == o.on, name + ", switch");
            Console(r, kOverlay, "1");
            const auto s = Shapes(r, {19200, 1080});
            Console(r, kSize, "1");
            const float normal = Shapes(r, {19200, 1080})[0].w;
            check(Near(s[0].w, normal * o.size, 1), name + ", size", Text(s[0].w / normal));
            check(Near(s[0].x, std::min(o.x * 19200, 19200 - s[0].w), 1), name + ", position", Text(s[0].x));
        }
}

// BakkesMod, as seen in config.cfg and bakkesmod.log on 26 Dec 2026: settings are saved when the
// game closes with every backslash doubled, and are read back at game start without undoing that.
// A plugin loaded by hand later gets nothing.
void CloseGame(Rig &r)
{
    std::string text = "// saved by BakkesMod\r\nsv_other \"1\" //Other\r\n";
    for (auto &[name, c] : r.plugin->cvarManager->cvars)
    {
        std::string value;
        for (char ch : c.getStringValue())
            value += (ch == '\\' || ch == '"') ? std::string("\\") + ch : std::string(1, ch);
        text += name + " \"" + value + "\" //Description with \"quotes\" and C:\\\\path\r\n";
    }
    WriteText(r.w().data / "bakkesmod" / "cfg" / "config.cfg", text);
    r.plugin->onUnload();
}
void OpenGame(Rig &r, bool byHand)
{
    r.load();
    if (!byHand)
        for (auto &row : Rows(r.w().data / "bakkesmod" / "cfg" / "config.cfg"))
        {
            const auto &line = row[0];
            const auto open = line.find(" \""), close = line.find("\" //");
            if (line.starts_with("aimtrainerpp_"))
                Console(r, line.substr(0, open), line.substr(open + 2, close - open - 2));
        }
    GameThread();
    r.tick();
}

void Restarts(const fs::path &box)
{
    for (bool byHand : {true, false})
    {
        const std::string how = byHand ? ", loaded by hand" : ", loaded with the game";
        const auto root = box / (byHand ? "hand" : "auto");
        const auto away = root / "my drive" / "aim";
        Rig r(root);
        r.tick();
        Page p(r);
        p.drag("Horizontal position", .7f);
        p.drag("Vertical position", .1f);
        p.drag("Size", .5f);
        p.click("Count resets as misses");
        p.typeFolder(pathText(away));
        p.click("Apply folder");
        std::map<std::string, std::string> want;
        for (auto &[name, c] : r.plugin->cvarManager->cvars)
            want[name] = c.getStringValue();
        for (int i = 1; i <= 6; ++i)
        {
            CloseGame(r);
            OpenGame(r, byHand);
            for (auto &[name, v] : want)
                check(Value(r, name) == v, std::format("{} after restart {}{}", name, i, how), Value(r, name).substr(0, 200));
        }
        p.frame();
        check(Has(p.text, "CSV destination: " + pathText(away / "shots.csv")), "the page shows the folder as typed" + how, p.text);
        check(!p.ticked("Count resets as misses") && Shapes(r)[0].x > 900, "switches and layout are back" + how);
        r.enter("ClassicMode");
        r.shot(true);
        check(Rows(away / "shots.csv").size() == 2 && !fs::exists(root / "aimtrainerpp" / "shots.csv"), "shots still go to the chosen folder" + how);
    }
    {
        Rig r(box / "broken");
        for (std::string text : {"", "aimtrainerpp_overlay_x", "aimtrainerpp_overlay_x \"0.5", "aimtrainerpp_overlay_x 0.5\r\naimtrainerpp_nothing \"1\"\r\n"})
        {
            WriteText(box / "broken" / "bakkesmod" / "cfg" / "config.cfg", text);
            r.load();
            check(Number(r, kX) == .01f, "a damaged config line is ignored", Value(r, kX));
        }
    }
    {
        // Paths as people type them, and as earlier restarts may have left them.
        Rig r(box / "paths");
        r.tick();
        const auto base = pathText(box / "paths");
        std::string twice;
        for (char c : base)
            twice += c == '\\' ? "\\\\\\\\" : std::string(1, c);
        for (auto [typed, want] : {std::pair{base + "\\", base}, std::pair{base + "\\\\", base}, std::pair{base + "/", base}, std::pair{twice, base},
                                   std::pair{std::string("local"), std::string("local")}})
        {
            Console(r, kFolder, typed);
            GameThread();
            expect(Value(r, kFolder), want, "folder setting '" + typed + "' is stored clean");
        }
        for (auto [typed, want] : {std::pair{"C:\\", "C:\\"}, std::pair{"C:\\\\\\\\", "C:\\"}, std::pair{"\\\\\\\\server\\\\aim", "\\\\server\\aim"},
                                   std::pair{"\\\\server\\aim\\", "\\\\server\\aim"}, std::pair{"\\aim", "\\aim"}, std::pair{"", ""}, std::pair{"\\", "\\"}})
            expect(folderText(typed), want, std::string("clean path for ") + typed);
    }
}

void FolderWarnings(const fs::path &box)
{
    WriteText(box / "blocked", "not a folder");
    WriteText(box / "foreign" / "shots.csv", "name,score\r\nsomething,1\r\n");
    WriteText(box / "ours" / "shots.csv", kHeader + "\r\n" + OldRow(4) + "torn");
    const auto ours = ReadText(box / "ours" / "shots.csv");
    for (auto [folder, bad] : {std::pair{pathText(box / "blocked" / "aim"), true}, std::pair{pathText(box / "blocked"), true},
                               std::pair{pathText(box / "a?b" / "aim"), true}, std::pair{pathText(box / "foreign"), true},
                               std::pair{pathText(box / "new" / "deep"), false}, std::pair{pathText(box / "ours"), false}})
    {
        Rig r(box / "data");
        r.enter("ClassicMode");
        Page p(r);
        p.typeFolder(folder);
        p.click("Apply folder");
        check(Has(p.text, "CSV warning") == bad, "warning as soon as a folder is applied: " + folder.substr(folder.size() - 7), p.text);
        check(!bad || Has(r.panel(), "CSV warning"), "and on the panel");
        p.click("Use default folder");
        check(!Has(p.text, "CSV warning"), "gone again with the default folder");
    }
    check(ReadText(box / "ours" / "shots.csv") == ours, "checking a folder does not change its shots");
    check(ReadText(box / "foreign" / "shots.csv") == "name,score\r\nsomething,1\r\n", "or someone else's file");
    check(ReadText(box / "blocked") == "not a folder", "or a file in the way");
    check(!fs::exists(box / "data" / "aimtrainerpp" / "shots.csv"), "the default folder stays empty until a shot is made");
}

// Finding 13: the CSV warning ends once shots reach the chosen file again. It stays for anything
// that saving the next shot does not put right.
void WarningEnds(const fs::path &box)
{
    // Excel lets others read an open file but not write to it.
    auto excel = [](const fs::path &file, DWORD share = FILE_SHARE_READ) {
        HANDLE h = CreateFileW(file.c_str(), GENERIC_READ, share, nullptr, OPEN_EXISTING, 0, nullptr);
        check(h != INVALID_HANDLE_VALUE, "the test can hold the file open");
        return h;
    };
    {
        const auto dir = box / "default_locked";
        WriteText(dir / "shots.csv", kHeader + "\r\n" + OldRow(8));
        History h(dir, [](std::string) {});
        HANDLE lock = excel(dir / "shots.csv");
        check(h.select({}) == 8 && h.warning(), "an existing default file locked for writing warns on selection");
        CloseHandle(lock);
        check(h.select({}) == 8 && !h.warning(), "default selection clears the warning once accessible");
    }
    for (bool custom : {false, true})
    {
        const std::string name = custom ? "custom folder: " : "default folder: ";
        const auto data = box / (custom ? "custom" : "default"), local = data / "aimtrainerpp";
        const auto file = (custom ? data / "my shots" : local) / "shots.csv", recovery = local / "recovery" / "shots.csv";
        Rig r(data);
        Page p(r);
        if (custom)
            Console(r, kFolder, pathText(file.parent_path()));
        auto warns = [&](bool want, const std::string &when) {
            p.frame();
            check(Has(p.text, "CSV warning") == want, name + "page, " + when, p.text);
            check(Has(r.panel(), "CSV warning") == want, name + "panel, " + when, r.panel());
        };
        auto told = [&] {
            int n = 0;
            for (auto &line : r.plugin->cvarManager->console)
                n += Has(line, "Shots are saving to") && Has(line, "recovery");
            return n;
        };
        r.enter("ClassicMode");
        r.shot(true);
        warns(false, "before");
        for (int round = 1; round <= 2; ++round)
        {
            const auto main = Rows(file).size();
            HANDLE h = excel(file);
            r.shot(true);
            r.shot(false);
            warns(true, "file open in Excel");
            CloseHandle(h);
            r.settle();
            warns(true, "closed, but no shot has been saved yet");
            check(told() == round - 1, name + "nothing is announced early", std::to_string(told()));
            r.shot(true);
            warns(false, "the next shot reached the file");
            check(told() == round, name + "F6 says so once, and where the others are", std::to_string(told()));
            r.shot(true);
            warns(false, "and it stays off");
            check(told() == round, name + "said only once", std::to_string(told()));
            check(Rows(file).size() == main + 2 && Rows(recovery).size() == size_t(1 + 2 * round), name + "every shot is in one of the two files");
        }
    }
    {
        // A folder that could not be used when it was applied, and then can.
        WriteText(box / "later" / "blocked", "not a folder");
        Rig r(box / "later");
        Console(r, kFolder, pathText(box / "later" / "blocked"));
        r.enter("EasyMode");
        check(Has(r.panel(), "CSV warning"), "a blocked folder warns");
        fs::remove(box / "later" / "blocked");
        r.shot(true);
        check(!Has(r.panel(), "CSV warning") && Rows(box / "later" / "blocked" / "shots.csv").size() == 2, "a folder that works again ends the warning", r.panel());
    }
    Stats s;
    s.best = s.streak = 1;
    Shot shot;
    shot.mode = Mode::Easy;
    shot.result = "made";
    shot.reason = "target";
    {
        // The history itself could not be read, so the records may be too low. That is not over.
        const auto dir = box / "unread";
        WriteText(dir / "shots.csv", kHeader + "\r\n" + OldRow(8));
        History h(dir, [](std::string) {});
        HANDLE lock = excel(dir / "shots.csv", 0);
        h.select({});
        CloseHandle(lock);
        h.append(shot, "S", 1, s);
        check(h.warning(), "an unread history keeps its warning");
        h.select({});
        check(!h.warning() && h.bestFor(Mode::Lobby, {}) == 8, "until it is read");
    }
    {
        // A record that could not be stored.
        const auto dir = box / "record";
        fs::create_directories(dir / "best-streaks.txt");
        History h(dir, [](std::string) {});
        h.select({});
        h.append(shot, "S", 1, s);
        h.append(shot, "S", 2, s);
        check(h.warning() && Rows(dir / "shots.csv").size() == 3, "an unsaved record keeps its warning");
    }
    {
        // A shot that reached neither file is really lost, so the warning stays.
        const auto dir = box / "lost";
        std::string log;
        History h(dir, [&](std::string text) { log += text + "\n"; });
        h.select({});
        h.append(shot, "S", 1, s);
        WriteText(dir / "recovery", "in the way");
        HANDLE lock = excel(dir / "shots.csv");
        check(!h.append(shot, "S", 2, s) && Has(log, "Unsaved row: S-2,"), "a lost shot is printed in F6", log);
        CloseHandle(lock);
        log.clear();
        h.append(shot, "S", 3, s);
        check(h.warning() && Rows(dir / "shots.csv").size() == 3, "and keeps its warning");
        check(!Has(log, "Any from before are in"), "resuming writes never claims an unsaved row is in recovery", log);
    }
}

// The game draws the page on its own thread while shots are being tracked.
void Threads(const fs::path &box)
{
    Rig r(box / "threads");
    r.tick();
    r.enter("ClassicMode");
    Page p(r);
    std::atomic<bool> stop = false;
    std::atomic<int> frames = 0;
    std::thread game([&] {
        for (int i = 0; !stop; ++i)
        {
            GameThread();
            r.tick();
            r.panel();
            if (i % 50 == 0)
                r.command("aim_session_reset");
            if (i % 70 == 0)
                Console(r, kFolder, i % 140 ? "local" : pathText(box / "threads" / "away"));
            std::this_thread::sleep_for(std::chrono::microseconds(200));
        }
    });
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(3);
    auto &io = ImGui::GetIO();
    while (std::chrono::steady_clock::now() < until)
    {
        const char *labels[] = {"Show overlay", "Reset session", "Restore layout", "Count resets as misses"};
        const int n = frames++;
        if (n % 4 == 0 && p.has(labels[n / 4 % 4]))
            io.MousePos = hooks::items[labels[n / 4 % 4]].first.GetCenter();
        io.MouseDown[0] = n % 4 == 2;
        p.render();
    }
    stop = true;
    game.join();
    GameThread();
    check(frames > 100 && r.w().badReads == 0 && r.w().renderCalls == 0, "page and game on two threads", std::to_string(frames));
}

int main(int argc, char **argv)
{
    if (argc != 3)
        return 2;
    const fs::path box = argv[1];
    const std::string part = argv[2];
    if (part == "drills")
    {
        DrillSessions(box);
        std::cout << "drills: " << checks << " checks, " << failures << " failures\n";
        return failures ? 1 : 0;
    }
    if (part != "settings")
        return 2;
    Controls(box);
    Placement(box);
    Sessions(box);
    ResetRule(box);
    Folders(box);
    SavedSettings(box);
    Restarts(box / "restarts");
    FolderWarnings(box / "warnings");
    WarningEnds(box / "ends");
    Threads(box);
    std::cout << "settings: " << checks << " checks, " << failures << " failures\n";
    return failures ? 1 : 0;
}
