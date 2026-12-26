#pragma once
#include "Tracker.h"
#include "bakkesmod/wrappers/kismet/SequenceWrapper.h"
#include "bakkesmod/wrappers/kismet/SequenceVariableWrapper.h"
#include <map>

namespace aim::training
{
// Bind only main-sequence variables. Nested sequences also have counters.
class MapReader
{
    uintptr_t score{}, lives{}, timer{}, normal{}, easy{}, survival{}, drops{}, distance{}, size{}, field{},
        reset{}, returned{};
    static bool flag(uintptr_t addr)
    {
        return SequenceVariableWrapper(addr).GetBool();
    }

  public:
    bool bind(SequenceWrapper main)
    {
        std::map<std::string, uintptr_t> ints, bools;
        auto objects = main.GetSequenceObjects();
        for (int i = 0; i < objects.Count(); ++i)
        {
            auto obj = objects.Get(i);
            if (!obj)
                continue;
            SequenceVariableWrapper v(obj.memory_address);
            if (v.IsInt())
                ints[v.GetVarName()] = obj.memory_address;
            else if (v.IsBool())
                bools[v.GetVarName()] = obj.memory_address;
        }
        score = ints["Count"];
        lives = ints["Lives"];
        timer = ints["CountdownValue"];
        normal = bools["ClassicMode"];
        easy = bools["EasyMode"];
        survival = bools["SurvivalMode"];
        drops = bools["RandomDrops"];
        distance = bools["RandomDistances"];
        size = bools["RandomTargets"];
        field = bools["ResetInField"];
        reset = bools["ResetButtonPressed"];
        returned = bools["ReturnedToSpawn"];
        return score && ints["Streak"] && lives && normal && size && timer && easy && survival && drops &&
               distance && field && reset && returned;
    }
    void read(Frame &f) const
    {
        f.count = SequenceVariableWrapper(score).GetInt();
        f.lives = SequenceVariableWrapper(lives).GetInt();
        f.countdown = SequenceVariableWrapper(timer).GetInt();
        f.mode = flag(survival) ? Mode::Survival
                 : flag(easy)   ? Mode::Easy
                 : flag(normal) ? Mode::Normal
                                : Mode::Lobby;
        f.settings = {flag(drops), flag(distance), flag(size)};
        f.inField = flag(field);
        f.resetting = flag(reset);
        f.returned = flag(returned);
    }
};
} // namespace aim::training
