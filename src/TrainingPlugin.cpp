#include "bakkesmod/plugin/bakkesmodplugin.h"
#include "bakkesmod/wrappers/includes.h"
#include "bakkesmod/wrappers/Engine/WorldInfoWrapper.h"
#include "training/History.h"
#include "training/MapReader.h"
#include "training/Overlay.h"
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
    History history;
    Stats stats;
    Tracker tracker;
    MapReader map;
    std::string session;
    int next{};
    uintptr_t sequence{}, refused{};
    double retry{};
    bool loading{}, rebind{};
    void save(std::optional<Shot> shot)
    {
        if (!shot)
            return;
        stats.record(*shot);
        history.append(*shot, session, ++next, stats);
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
            refused = main.memory_address;
            retry = now() + 1;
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
    std::shared_ptr<bool> countReset = std::make_shared<bool>(true);
    std::shared_ptr<bool> overlay = std::make_shared<bool>(true);

    Training(std::shared_ptr<GameWrapper> g, std::shared_ptr<CVarManagerWrapper> c)
        : game(g), console(c), history(game->GetDataFolder() / "aimtrainerpp", [c](std::string s) { c->log(s); })
    {
    }
    void select(std::string folder)
    {
        try
        {
            auto path = folder == "local" ? std::filesystem::path{}
                                          : std::filesystem::path(std::u8string(folder.begin(), folder.end()));
            if (!path.empty() && !path.is_absolute())
            {
                console->log("Aim Trainer ++ needs an absolute CSV folder. Using local storage.");
                path.clear();
            }
            history.select(path);
            console->log("Aim Trainer ++ CSV: " + pathText(history.destination()));
        }
        catch (const std::exception &)
        {
            console->log("Aim Trainer ++ could not use this path. Using local storage.");
            history.select({});
        }
        stats.best = history.bestFor(tracker.mode(), tracker.settings());
    }
    void unload()
    {
        alive = false;
        leave();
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
        rebind = sequence != 0;
    }
    void postLoad()
    {
        loading = false;
        refused = 0;
    }
    void frame()
    {
        if (attach())
            save(tracker.settle(now()));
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
        save(tracker.step(f, *countReset));
        // Finish a pending shot under its original switches before changing records.
        stats.enter(tracker.mode(), tracker.settings());
        stats.best = history.bestFor(tracker.mode(), tracker.settings());
    }
    void clearSession()
    {
        if (!sequence)
            return;
        save(tracker.finish());
        // A shot still in flight belongs intact to the session where it ends.
        newSession();
        console->log("Aim Trainer ++ started a fresh session. All-time best retained.");
    }
    void status()
    {
        console->log(
            std::format("Aim Trainer ++ 0.1.5 | {} | {} made, {} missed | streak {} | session best {} | all-time best {} | {}",
                        sequence ? label(tracker.mode()) : "waiting for Aim Training", stats.made, stats.missed,
                        stats.streak, stats.sessionBest(tracker.mode(), tracker.settings()), stats.best,
                        pathText(history.destination())));
    }
    void draw(CanvasWrapper canvas)
    {
        if (sequence && *overlay)
            drawPanel(canvas, stats, tracker.mode(), tracker.settings(), history.warning());
    }
};
} // namespace aim::training

using aim::training::Training;
class AimTrainerPP : public BakkesMod::Plugin::BakkesModPlugin
{
    std::shared_ptr<Training> training;

  public:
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
BAKKESMOD_PLUGIN(AimTrainerPP, "Aim Trainer ++", "0.1.5", PLUGINTYPE_FREEPLAY)

void AimTrainerPP::onLoad()
{
    training = std::make_shared<Training>(gameWrapper, cvarManager);
    auto run = [weak = std::weak_ptr<Training>(training)](auto action) {
        if (auto live = weak.lock())
        {
            std::lock_guard guard(live->gate);
            if (live->alive)
                action(*live);
        }
    };
    cvarManager->registerCvar("aimtrainerpp_reset_is_miss", "1", "Count resets as misses", true, true, 0, true, 1)
        .bindTo(training->countReset);
    cvarManager->registerCvar("aimtrainerpp_overlay", "1", "Show Aim Trainer ++", true, true, 0, true, 1)
        .bindTo(training->overlay);
    auto folder = cvarManager->registerCvar("aimtrainerpp_csv_folder", "local",
                                            "Absolute CSV folder or local for plugin data");
    training->select(folder.getStringValue());
    folder.addOnValueChanged([run](std::string, CVarWrapper value) {
        run([&](Training &app) { app.select(value.getStringValue()); });
    });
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
