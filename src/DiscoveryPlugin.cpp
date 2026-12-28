#include "discovery/Discovery.h"

class AimTrainerPP : public BakkesMod::Plugin::BakkesModPlugin
{
    std::shared_ptr<aim::Discovery> discovery;

  public:
    void onLoad() override;
    void onUnload() override
    {
        gameWrapper->UnregisterDrawables();
        if (discovery)
            discovery->stop();
        discovery.reset();
    }
};

#undef BAKKESMOD_STANDARD_PLUGIN_STUFF
#define BAKKESMOD_STANDARD_PLUGIN_STUFF BAKKESMOD_PLUGIN_API_VERSION, "DiscoveryPlugin.cpp"
BAKKESMOD_PLUGIN(AimTrainerPP, "Aim Trainer ++", AIM_DISCOVERY_VERSION, PLUGINTYPE_FREEPLAY)

void AimTrainerPP::onLoad()
{
    discovery = std::make_shared<aim::Discovery>(gameWrapper, cvarManager);
    std::weak_ptr<aim::Discovery> weak = discovery;
    cvarManager->registerNotifier(
        "aim_status",
        [weak](std::vector<std::string>) {
            if (auto d = weak.lock())
                d->status();
        },
        "Show discovery version and target evidence in the console", 0);
    gameWrapper->HookEventWithCaller<ActorWrapper>("Function Engine.Actor.OnSetLocation",
                                                   [weak](ActorWrapper, void *params, std::string) {
                                                       if (auto d = weak.lock())
                                                           d->placement(params);
                                                   });
    cvarManager->registerNotifier(
        "aim_log",
        [weak, console = cvarManager](std::vector<std::string> args) {
            auto d = weak.lock();
            if (!d)
                return;
            if (args.size() == 2 && args[1] == "1")
                d->start();
            else if (args.size() == 2 && args[1] == "0")
                d->stop();
            else
                console->log("Use aim_log 1 to start or aim_log 0 to stop.");
        },
        "Start or stop Aim Trainer ++ discovery", 0);
    cvarManager->registerNotifier(
        "aim_mark",
        [weak](std::vector<std::string> args) {
            std::string note;
            for (size_t i = 1; i < args.size(); ++i)
            {
                if (i > 1)
                    note += ' ';
                note += args[i];
            }
            if (auto d = weak.lock())
                d->mark(note);
        },
        "Add a note to events.csv", 0);

    gameWrapper->HookEvent("Function Engine.GameViewportClient.Tick", [weak](std::string) {
        if (auto d = weak.lock())
            d->frame();
    });
    gameWrapper->HookEventWithCaller<CarWrapper>("Function TAGame.Car_TA.SetVehicleInput",
                                                 [weak](CarWrapper car, void *, std::string) {
                                                     if (auto d = weak.lock())
                                                         d->tick(car);
                                                 });
    auto hook = [this, weak](std::string name, bool unload, bool touch) {
        gameWrapper->HookEvent(name, [weak, name, unload, touch](std::string) {
            if (auto d = weak.lock())
                d->event(name, unload, touch);
        });
    };
    hook("Function TAGame.Car_TA.OnHitBall", false, true);
    hook("Function TAGame.Ball_TA.OnCarTouch", false, true);
    hook("Function TAGame.PlayerController_TA.PlayerResetTraining", false, false);
    hook("Function TAGame.LoadingScreen_TA.HandlePreLoadMap", true, false);
    hook("Function TAGame.GameEvent_Soccar_TA.Destroyed", true, false);
    hook("Function TAGame.LoadingScreen_TA.HandlePostLoadMap", false, false);
    gameWrapper->RegisterDrawable([weak](CanvasWrapper canvas) {
        auto d = weak.lock();
        if (!d)
            return;
        auto text = d->clockText();
        if (text.empty())
            return;
        canvas.SetPosition(Vector2{24, 24});
        canvas.SetColor(0, 0, 0, static_cast<char>(210));
        canvas.FillBox(Vector2{330, 60});
        canvas.SetPosition(Vector2{34, 30});
        constexpr char white = static_cast<char>(255);
        canvas.SetColor(white, white, white, white);
        canvas.DrawString(text, 2.5f, 2.5f, true);
    });
}
