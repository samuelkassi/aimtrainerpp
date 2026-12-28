#include "bakkesmod/plugin/bakkesmodplugin.h"
#include "bakkesmod/wrappers/includes.h"
#include "bakkesmod/wrappers/Engine/WorldInfoWrapper.h"
#include "training/HistoryWorker.h"
#define AIM_VERSION "0.2.4"
#include "training/MapReader.h"
#include "training/Preferences.h"
#ifdef AIM_SETTINGS_WINDOW
#include "training/SettingsPage.h"
#endif
#include <chrono>
#include <mutex>

namespace aim::training
{
namespace
{
double now()
{
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
Point point(Vector v)
{
    return {v.X, v.Y, v.Z};
}
} // namespace

class Training
{
    std::shared_ptr<GameWrapper> game;
    std::shared_ptr<CVarManagerWrapper> console;
    std::filesystem::path root;
    HistoryWorker history;
    Panel panel;
    Stats stats;
    Tracker tracker;
    MapReader map;
    std::string session, destination;
    int next{};
    uintptr_t sequence{}, refused{};
    double retry{}, retryDelay{1};
    bool clearPending{};
    bool loading{}, rebind{};
    void save(std::optional<Shot> shot)
    {
        if (!shot)
            return;
        stats.record(*shot);
        history.append(std::move(*shot), session, ++next, stats);
        if (clearPending)
        {
            clearPending = false;
            newSession();
        }
    }
    void leave()
    {
        save(tracker.finish());
        sequence = 0;
        rebind = false;
        tracker = {};
        map = {};
        // Away from a drill the overall record applies, as in the lobby.
        stats.best = history.bestFor(Mode::Lobby, {});
    }
    void newSession()
    {
        session = sessionId();
        next = 0;
        int best = stats.best;
        stats = {};
        stats.best = best;
    }
    bool attach()
    {
        if (loading)
            return false;
        if (!game->IsInFreeplay() || !game->GetCurrentGameState())
        {
            if (sequence)
                leave();
            return false;
        }
        auto main = game->GetMainSequence();
        if (sequence && sequence == main.memory_address && (!rebind || map.bind(main)))
        {
            rebind = false;
            return true;
        }
        if (sequence)
            leave();
        if (!main || (main.memory_address == refused && now() < retry))
            return false;
        if (!map.bind(main))
        {
            retryDelay = refused == main.memory_address ? std::min(60., retryDelay * 2) : 1;
            refused = main.memory_address;
            retry = now() + retryDelay;
            return false;
        }
        refused = 0;
        sequence = main.memory_address;
        newSession();
        return true;
    }

  public:
    std::recursive_mutex gate;
    bool alive = true;
    Preferences prefs;
    struct View
    {
        Preferences prefs;
        std::string destination, session;
        bool warning;
        int made, missed;
    };
    View view() const
    {
        return {prefs, destination, sequence ? session : "", history.warning(),
                stats.made, stats.missed};
    }

    Training(std::shared_ptr<GameWrapper> g, std::shared_ptr<CVarManagerWrapper> c)
        : game(g), console(c), root(game->GetDataFolder() / "aimtrainerpp"), history(root, [c](std::string s) { c->log(s); })
    {
    }
    void select(const std::string &saved)
    {
        const auto folder = folderText(saved);
        prefs.folder = folder;
        try
        {
            auto path = folder == "local" ? std::filesystem::path{}
                                          : std::filesystem::path(std::u8string(folder.begin(), folder.end()));
            if (folder != "local" && !absoluteFolder(folder))
            {
                console->log("Aim Trainer ++ needs an absolute CSV folder. Using local storage.");
                prefs.folder = "local";
                path.clear();
            }
            destination = pathText((path.empty() ? root : path) / "shots.csv");
            history.select(path);
        }
        catch (const std::exception &)
        {
            console->log("Aim Trainer ++ could not use this path. Using local storage.");
            prefs.folder = "local";
            destination = pathText(root / "shots.csv");
            history.select({});
        }
        console->log("Aim Trainer ++ CSV: " + destination);
        stats.best = history.bestFor(tracker.mode(), tracker.settings());
    }
    void unload()
    {
        alive = false;
        leave();
        history.close();
    }
    void preLoad()
    {
        loading = true;
        refused = 0;
        leave();
    }
    void destroyed()
    {
        // Destruction may belong to the previous map. Only PreLoad starts a load.
        map = {};
        refused = 0;
        rebind = sequence != 0;
    }
    void postLoad()
    {
        loading = false;
        refused = 0;
    }
    void frame()
    {
        history.poll();
        if (attach())
            stats.best = history.bestFor(tracker.mode(), tracker.settings());
    }
    void hit()
    {
        if (!sequence || !attach())
            return;
        auto server = game->GetCurrentGameState();
        if (!server)
            return;
        auto info = server.GetWorldInfo();
        if (info)
            tracker.touch(now(), info.GetTimeSeconds());
    }
    void reset()
    {
        if (sequence)
            tracker.manualReset(now());
    }
    void tick(CarWrapper car)
    {
        if (!car || !attach())
            return;
        auto local = game->GetLocalCar();
        if (!local || local.memory_address != car.memory_address)
            return;
        auto server = game->GetCurrentGameState();
        if (!server)
            return;
        auto info = server.GetWorldInfo();
        if (!info)
            return;
        Frame f;
        f.time = now();
        f.world = info.GetTimeSeconds();
        f.car = point(car.GetLocation());
        map.read(f);
        if (auto ball = server.GetBall())
        {
            f.ball = ball.memory_address;
            f.position = point(ball.GetLocation());
            f.velocity = point(ball.GetVelocity());
        }
        // A drill entry can also finish the previous drill's last shot.
        const int previousDrill = tracker.drillNumber();
        save(tracker.step(f, prefs.countReset));
        save(tracker.settle(f.time));
        if (tracker.drillNumber() != previousDrill)
            newSession();
        stats.enter(tracker.mode(), tracker.settings());
        stats.best = history.bestFor(tracker.mode(), tracker.settings());
    }
    void clearSession(const std::string &expected = {})
    {
        if (!sequence || (!expected.empty() && expected != session))
            return;
        // Let the last return collect any delayed Count rise under its old ID.
        if (tracker.settling())
            clearPending = true;
        else
            newSession();
        console->log("Aim Trainer ++ started a fresh session. All-time best retained.");
    }
    void status()
    {
        console->log(
            std::format("Aim Trainer ++ " AIM_VERSION " | {} | {} made, {} missed | streak {} | session best {} | all-time best {} | {}",
                        sequence ? label(tracker.mode()) : "waiting for Aim Training", stats.made, stats.missed,
                        stats.streak, stats.sessionBest(tracker.mode(), tracker.settings()), stats.best,
                        destination));
    }
    void draw(CanvasWrapper canvas)
    {
        if (sequence && prefs.overlay)
            panel.draw(canvas, stats, tracker.mode(), tracker.settings(), history.warning(), prefs.layout);
    }
};
} // namespace aim::training

using aim::training::Training;
class AimTrainerPP : public BakkesMod::Plugin::BakkesModPlugin
#ifdef AIM_SETTINGS_WINDOW
    , public aim::training::SettingsPage
#endif
{
    std::shared_ptr<Training> training;

  public:
#ifdef AIM_SETTINGS_WINDOW
    void RenderSettings() override;
    std::weak_ptr<Training> settingsTarget;
#endif
    void onLoad() override;
    void onUnload() override
    {
        gameWrapper->UnregisterDrawables();
        if (auto live = std::move(training))
        {
            std::lock_guard guard(live->gate);
            live->unload();
        }
    }
};

#undef BAKKESMOD_STANDARD_PLUGIN_STUFF
#define BAKKESMOD_STANDARD_PLUGIN_STUFF BAKKESMOD_PLUGIN_API_VERSION, "TrainingPlugin.cpp"
BAKKESMOD_PLUGIN(AimTrainerPP, "Aim Trainer ++", AIM_VERSION, PLUGINTYPE_FREEPLAY)

#ifdef AIM_SETTINGS_WINDOW
void AimTrainerPP::RenderSettings()
{
    auto live = settingsTarget.lock();
    if (!live)
        return;
    Training::View view;
    {
        std::lock_guard guard(live->gate);
        if (!live->alive)
            return;
        view = live->view();
    }
    auto post = [this](auto action) {
        gameWrapper->Execute([weak = settingsTarget, action](GameWrapper *) {
            if (auto app = weak.lock())
            {
                std::lock_guard guard(app->gate);
                if (app->alive)
                    action(*app);
            }
        });
    };
    auto set = [&](std::string name, std::string value) {
        post([manager = cvarManager, name, value](Training &) {
            auto cvar = manager->getCvar(name);
            if (!cvar.IsNull())
                cvar.setValue(value);
        });
    };
    renderPage(view.prefs, view.destination, view.warning, !view.session.empty(), view.made, view.missed,
               set, [&] { post([id = view.session](Training &app) { app.clearSession(id); }); });
}
#endif

void AimTrainerPP::onLoad()
{
    using namespace aim::training;
    training = std::make_shared<Training>(gameWrapper, cvarManager);
#ifdef AIM_SETTINGS_WINDOW
    settingsTarget = training;
#endif
    auto run = [weak = std::weak_ptr<Training>(training)](auto action) {
        if (auto live = weak.lock())
        {
            std::lock_guard guard(live->gate);
            if (live->alive)
                action(*live);
        }
    };
    // BakkesMod only applies its saved settings when the game starts. Apply them here too, for a
    // plugin loaded later.
    const auto saved = aim::training::savedSettings(gameWrapper->GetBakkesModPath() / "cfg" / "config.cfg", "aimtrainerpp_");
    auto restore = [&saved](CVarWrapper var, const std::string &name) {
        const auto it = saved.find(name);
        if (it != saved.end() && var.getStringValue() != it->second)
            var.setValue(it->second);
    };
    auto numeric = [&](const char *name, const char *description, float initial, float low, float high, auto apply) {
        auto var = cvarManager->registerCvar(name, std::format("{}", initial), description, true, true, low, true, high);
        restore(var, name);
        auto update = [=](std::string, CVarWrapper value) {
            run([&](Training &app) {
                apply(app.prefs, aim::training::settingNumber(value.getStringValue(), initial, low, high));
            });
        };
        update({}, var);
        var.addOnValueChanged(update);
    };
    numeric(resetName, "Count resets as misses", 1, 0, 1,
            [](auto &p, float v) { p.countReset = v != 0; });
    numeric(overlayName, "Show Aim Trainer ++", 1, 0, 1,
            [](auto &p, float v) { p.overlay = v != 0; });
    const aim::training::OverlayLayout defaults;
    numeric(horizontalName, "Horizontal position", defaults.x, 0, 1,
            [](auto &p, float v) { p.layout.x = v; });
    numeric(verticalName, "Vertical position", defaults.y, 0, 1,
            [](auto &p, float v) { p.layout.y = v; });
    numeric(sizeName, "Overlay scale", defaults.size, defaults.minSize, defaults.maxSize,
            [](auto &p, float v) { p.layout.size = v; });
    auto folder = cvarManager->registerCvar(folderName, "local",
                                            "Absolute CSV folder or local for plugin data");
    restore(folder, folderName);
    auto choose = [run, manager = cvarManager, game = gameWrapper](std::string, CVarWrapper value) {
        const auto text = value.getStringValue();
        auto clean = folderText(text);
        run([&](Training &app) {
            app.select(clean);
            clean = app.prefs.folder;
        });
        if (clean == text)
            return;
        // Store the clean path, once this change has finished.
        game->Execute([manager, text, clean](GameWrapper *) {
            auto var = manager->getCvar(folderName);
            if (!var.IsNull() && var.getStringValue() == text)
                var.setValue(clean);
        });
    };
    choose({}, folder);
    folder.addOnValueChanged(choose);
    cvarManager->registerNotifier(
        "aim_status", [run](std::vector<std::string>) { run([](Training &app) { app.status(); }); },
        "Show current training statistics and file", 0);
    cvarManager->registerNotifier(
        "aim_session_reset", [run](std::vector<std::string>) { run([](Training &app) { app.clearSession(); }); },
        "Start a fresh training session", 0);

    auto hook = [&](std::string name, void (Training::*method)()) {
        gameWrapper->HookEvent(name,
                               [run, method](std::string) { run([method](Training &app) { (app.*method)(); }); });
    };
    hook("Function Engine.GameViewportClient.Tick", &Training::frame);
    hook("Function TAGame.Ball_TA.OnCarTouch", &Training::hit);
    hook("Function TAGame.PlayerController_TA.PlayerResetTraining", &Training::reset);
    hook("Function TAGame.LoadingScreen_TA.HandlePreLoadMap", &Training::preLoad);
    hook("Function TAGame.GameEvent_Soccar_TA.Destroyed", &Training::destroyed);
    hook("Function TAGame.LoadingScreen_TA.HandlePostLoadMap", &Training::postLoad);
    gameWrapper->HookEventWithCaller<CarWrapper>(
        "Function TAGame.Car_TA.SetVehicleInput",
        [run](CarWrapper car, void *, std::string) { run([&](Training &app) { app.tick(car); }); });
    gameWrapper->RegisterDrawable([run](CanvasWrapper canvas) { run([&](Training &app) { app.draw(canvas); }); });
}
