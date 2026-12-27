#pragma once
// A stand-in for the BakkesMod SDK, only as big as the tests need. It lets the
// real plugin sources run without the game. The world lives in one table keyed
// by address. Reading an address that is no longer in the table is counted in
// world().badReads: in the game that would be a crash.
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

struct Vector
{
    float X = 0, Y = 0, Z = 0;
};
struct Vector2
{
    int X = 0, Y = 0;
};

struct Vector2F
{
    float X = 0, Y = 0;
};
struct LinearColor
{
    LinearColor(float r, float g, float b, float a) : R(r), G(g), B(b), A(a)
    {
    }
    float R, G, B, A;
};

namespace fake
{
struct Object
{
    std::string kind; // op, sequence, int, float, bool, string, vector, object, object_list, actor
    std::string name, text;
    int i = 0;
    float f = 0;
    bool b = false;
    Vector v, velocity;
    uintptr_t target = 0;
    std::vector<uintptr_t> objects, nested;
};
struct World
{
    std::map<uintptr_t, Object> table;
    uintptr_t next = 0x1000;
    uintptr_t server = 0, main = 0, car = 0, ball = 0, info = 0;
    bool freeplay = true, paused = false;
    float time = 0;
    int badReads = 0;
    std::string firstBadRead;
    std::filesystem::path data;
    // Work the plugin hands to the game thread. Tests decide when it runs.
    std::vector<std::function<void()>> queue;
    // Set while a settings page is being drawn. SDK calls made then are unsafe in the game.
    static inline thread_local bool rendering = false;
    int renderCalls = 0;
    void touched()
    {
        renderCalls += rendering;
    }

    uintptr_t add(Object o)
    {
        next += 0x10;
        table[next] = std::move(o);
        return next;
    }
    Object &at(uintptr_t address, const char *what)
    {
        touched();
        static Object dead;
        auto it = table.find(address);
        if (it != table.end())
            return it->second;
        if (!badReads++)
            firstBadRead = what;
        dead = {};
        return dead;
    }
};
inline std::mutex queueLock;
inline World &world()
{
    static World w;
    return w;
}
} // namespace fake

struct ObjectWrapper
{
    uintptr_t memory_address = 0;
    explicit ObjectWrapper(uintptr_t a) : memory_address(a)
    {
    }
    bool IsNull() const
    {
        return memory_address == 0;
    }
    explicit operator bool() const
    {
        return !IsNull();
    }
    fake::Object &self(const char *what) const
    {
        return fake::world().at(memory_address, what);
    }
};
struct ActorWrapper : ObjectWrapper
{
    using ObjectWrapper::ObjectWrapper;
    Vector GetLocation()
    {
        return self("GetLocation").v;
    }
    Vector GetVelocity()
    {
        return self("GetVelocity").velocity;
    }
};
struct CarWrapper : ActorWrapper
{
    using ActorWrapper::ActorWrapper;
};
struct BallWrapper : ActorWrapper
{
    using ActorWrapper::ActorWrapper;
};
struct WorldInfoWrapper : ActorWrapper
{
    using ActorWrapper::ActorWrapper;
    float GetTimeSeconds()
    {
        self("GetTimeSeconds");
        return fake::world().time;
    }
};
struct ServerWrapper : ActorWrapper
{
    using ActorWrapper::ActorWrapper;
    WorldInfoWrapper GetWorldInfo()
    {
        self("GetWorldInfo");
        return WorldInfoWrapper(fake::world().info);
    }
    BallWrapper GetBall()
    {
        self("GetBall");
        return BallWrapper(fake::world().ball);
    }
};

template <class T> struct ArrayWrapper
{
    std::vector<uintptr_t> items;
    int Count()
    {
        return static_cast<int>(items.size());
    }
    T Get(int index)
    {
        return T(items.at(index));
    }
};
struct SequenceObjectWrapper : ObjectWrapper
{
    using ObjectWrapper::ObjectWrapper;
};
struct SequenceVariableWrapper : SequenceObjectWrapper
{
    using SequenceObjectWrapper::SequenceObjectWrapper;
    bool is(const char *kind)
    {
        return self("variable type").kind == kind;
    }
    std::string GetVarName()
    {
        return self("GetVarName").name;
    }
    bool IsInt()
    {
        return is("int");
    }
    bool IsFloat()
    {
        return is("float");
    }
    bool IsBool()
    {
        return is("bool");
    }
    bool IsString()
    {
        return is("string");
    }
    bool IsVector()
    {
        return is("vector");
    }
    bool IsObjectList()
    {
        return is("object_list");
    }
    // As the SDK behaves: an object list is an object variable too.
    bool IsActor()
    {
        return is("object") || is("object_list");
    }
    int GetInt()
    {
        return self("GetInt").i;
    }
    float GetFloat()
    {
        return self("GetFloat").f;
    }
    bool GetBool()
    {
        return self("GetBool").b;
    }
    std::string GetString()
    {
        return self("GetString").text;
    }
    Vector GetVector()
    {
        return self("GetVector").v;
    }
    ArrayWrapper<SequenceVariableWrapper> GetObjectList()
    {
        return {self("GetObjectList").objects};
    }
    ActorWrapper GetActor()
    {
        return ActorWrapper(self("GetActor").target);
    }
};
struct SequenceWrapper : SequenceObjectWrapper
{
    using SequenceObjectWrapper::SequenceObjectWrapper;
    ArrayWrapper<SequenceObjectWrapper> GetSequenceObjects()
    {
        return {self("GetSequenceObjects").objects};
    }
    ArrayWrapper<SequenceWrapper> GetNestedSequences()
    {
        return {self("GetNestedSequences").nested};
    }
};

namespace fake
{
struct Shape
{
    float x, y, w, h;
    std::string text; // empty for a box
};
} // namespace fake
struct CanvasWrapper
{
    std::vector<std::string> *drawn = nullptr;
    std::vector<fake::Shape> *shapes = nullptr;
    Vector2 size{1600, 900};
    Vector2F at{};
    void SetPosition(Vector2)
    {
    }
    void SetPosition(Vector2F p)
    {
        at = p;
    }
    void SetColor(LinearColor)
    {
    }
    void FillBox(Vector2F b)
    {
        if (shapes)
            shapes->push_back({at.X, at.Y, b.X, b.Y, {}});
    }
    Vector2 GetSize()
    {
        return size;
    }
    Vector2F GetStringSize(std::string text, float x, float y)
    {
        return {8.f * x * text.size(), 14.f * y};
    }
    void SetColor(char, char, char, char)
    {
    }
    void FillBox(Vector2)
    {
    }
    void DrawString(std::string text, float x, float y, bool)
    {
        if (shapes)
        {
            auto s = GetStringSize(text, x, y);
            shapes->push_back({at.X, at.Y, s.X, s.Y, text});
        }
        if (drawn)
            drawn->push_back(std::move(text));
    }
};

class GameWrapper
{
  public:
    std::multimap<std::string, std::function<void(std::string)>> hooks;
    std::multimap<std::string, std::function<void(CarWrapper, void *, std::string)>> carHooks;
    std::vector<std::function<void(CanvasWrapper)>> drawables;

    void Execute(std::function<void(GameWrapper *)> f)
    {
        auto &w = fake::world();
        std::lock_guard guard(fake::queueLock);
        w.queue.push_back([f = std::move(f), this] { f(this); });
    }
    ServerWrapper GetCurrentGameState()
    {
        fake::world().touched();
        return ServerWrapper(fake::world().server);
    }
    SequenceWrapper GetMainSequence()
    {
        return SequenceWrapper(fake::world().main);
    }
    CarWrapper GetLocalCar()
    {
        return CarWrapper(fake::world().car);
    }
    bool IsInFreeplay()
    {
        return fake::world().freeplay;
    }
    bool IsPaused()
    {
        return fake::world().paused;
    }
    std::string GetCurrentMap()
    {
        return "Labs_Underpass_P";
    }
    std::filesystem::path GetBakkesModPath()
    {
        return fake::world().data / "bakkesmod";
    }
    std::filesystem::path GetDataFolder()
    {
        return fake::world().data;
    }
    void HookEvent(std::string name, std::function<void(std::string)> f)
    {
        hooks.emplace(std::move(name), std::move(f));
    }
    template <class T> void HookEventWithCaller(std::string name, std::function<void(T, void *, std::string)> f)
    {
        carHooks.emplace(std::move(name), std::move(f));
    }
    void RegisterDrawable(std::function<void(CanvasWrapper)> f)
    {
        drawables.push_back(std::move(f));
    }
    void UnregisterDrawables()
    {
        drawables.clear();
    }
};

// Values live in shared state, as in BakkesMod, so every copy sees a change.
class CVarWrapper
{
  public:
    struct State
    {
        std::string value;
        std::vector<std::shared_ptr<bool>> bools;
        std::vector<std::function<void(std::string, CVarWrapper)>> changed;
    };
    std::shared_ptr<State> state = std::make_shared<State>();
    bool null = false;
    bool IsNull()
    {
        return null;
    }
    std::string getStringValue()
    {
        return state->value;
    }
    void bindTo(std::shared_ptr<bool> b)
    {
        *b = state->value == "1";
        state->bools.push_back(std::move(b));
    }
    void addOnValueChanged(std::function<void(std::string, CVarWrapper)> f)
    {
        state->changed.push_back(std::move(f));
    }
    void setValue(std::string v)
    {
        fake::world().touched();
        auto old = std::exchange(state->value, std::move(v));
        for (auto &b : state->bools)
            *b = state->value == "1";
        for (auto &f : state->changed)
            f(old, *this);
    }
};

class CVarManagerWrapper
{
  public:
    std::map<std::string, CVarWrapper> cvars;
    // Values set here before the plugin loads act like a saved config.
    std::map<std::string, std::string> saved;
    CVarWrapper registerCvar(std::string name, std::string value, std::string = "", bool = true, bool = false, float = 0,
                             bool = false, float = 0, bool = true)
    {
        auto &c = cvars[name];
        c.state->value = saved.count(name) ? saved[name] : value;
        return c;
    }
    CVarWrapper getCvar(std::string name)
    {
        fake::world().touched();
        auto it = cvars.find(name);
        if (it != cvars.end())
            return it->second;
        CVarWrapper none;
        none.null = true;
        return none;
    }
    std::map<std::string, std::function<void(std::vector<std::string>)>> notifiers;
    std::vector<std::string> console;
    void registerNotifier(std::string name, std::function<void(std::vector<std::string>)> f, std::string, unsigned char)
    {
        notifiers[std::move(name)] = std::move(f);
    }
    void log(std::string text)
    {
        fake::world().touched();
        console.push_back(std::move(text));
    }
    void log(std::wstring text)
    {
        console.push_back(std::filesystem::path(text).string());
    }
};

namespace BakkesMod::Plugin
{
class BakkesModPlugin
{
  public:
    std::shared_ptr<CVarManagerWrapper> cvarManager;
    std::shared_ptr<GameWrapper> gameWrapper;
    virtual ~BakkesModPlugin() = default;
    virtual void onLoad()
    {
    }
    virtual void onUnload()
    {
    }
};
} // namespace BakkesMod::Plugin
#define BAKKESMOD_PLUGIN_API_VERSION 95
#define PLUGINTYPE_FREEPLAY 1
#define BAKKESMOD_STANDARD_PLUGIN_STUFF BAKKESMOD_PLUGIN_API_VERSION, __FILE__
#define BAKKESMOD_PLUGIN(type, title, version, kind)                                                                   \
    std::shared_ptr<BakkesMod::Plugin::BakkesModPlugin> MakePlugin()                                                   \
    {                                                                                                                  \
        return std::make_shared<type>();                                                                               \
    }
