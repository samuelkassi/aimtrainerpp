#pragma once
#include "History.h"
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

namespace aim::training
{
// The worker owns History exclusively. Folder selections and shots share one
// FIFO so a change of destination cannot redirect an earlier shot.
class HistoryWorker
{
    using Report = std::function<void(std::string)>;
    Report report;
    std::vector<std::string> messages;
    History disk;
    std::mutex mutex;
    std::condition_variable ready;
    std::deque<std::function<void()>> jobs;
    std::array<int, streakGroupCount> published{}, best{};
    bool workerError{}, closing{}, busy{}, diskWarning{}, warningShown{}, delayed{};
    std::thread worker;

    void run()
    {
        std::unique_lock lock(mutex);
        for (;;)
        {
            ready.wait(lock, [&] { return closing || !jobs.empty(); });
            if (jobs.empty())
                return;
            auto job = std::move(jobs.front());
            jobs.pop_front();
            busy = true;
            lock.unlock();
            try
            {
                job();
            }
            catch (const std::exception &error)
            {
                std::lock_guard guard(mutex);
                workerError = true;
                messages.emplace_back(std::string("Aim Trainer ++: Storage operation failed. Check shot history. ") + error.what());
            }
            lock.lock();
            for (int i = 0; i < streakGroupCount; ++i)
                published[i] = disk.record(i);
            diskWarning = disk.warning();
            busy = false;
            ready.notify_all();
        }
    }
    void submit(std::function<void()> job)
    {
        std::unique_lock lock(mutex);
        const bool idle = jobs.empty() && !busy;
        jobs.push_back(std::move(job));
        ready.notify_one();
        // Allow fast local writes to be visible immediately. Never wait on
        // a backlog or hold the game thread for a filesystem timeout.
        constexpr auto budget = std::chrono::milliseconds(16);
        if (idle && !ready.wait_for(lock, budget, [&] { return jobs.empty() && !busy; }))
        {
            delayed = true;
            messages.emplace_back("Aim Trainer ++: CSV storage is still busy. Pending shots will be saved in order.");
        }
        lock.unlock();
        poll();
    }

  public:
    HistoryWorker(std::filesystem::path root, Report callback)
        : report(std::move(callback)), disk(std::move(root), [this](std::string message) {
              std::lock_guard lock(mutex);
              messages.push_back(std::move(message));
          }), worker([this] { run(); })
    {
    }
    ~HistoryWorker() { close(); }
    void close()
    {
        if (!worker.joinable())
            return;
        {
            std::lock_guard lock(mutex);
            closing = true;
        }
        ready.notify_one();
        worker.join();
        poll();
    }
    void poll()
    {
        std::vector<std::string> out;
        {
            std::lock_guard lock(mutex);
            for (int i = 0; i < streakGroupCount; ++i)
                best[i] = std::max(best[i], published[i]);
            delayed = delayed && (busy || !jobs.empty());
            warningShown = diskWarning || workerError;
            out.swap(messages);
        }
        for (auto &line : out)
            report(std::move(line));
    }
    void select(const std::filesystem::path &folder)
    {
        submit([this, folder] { disk.select(folder); });
    }
    void append(Shot shot, std::string id, int index, Stats stats)
    {
        if (shot.result == "made")
        {
            auto &record = best[streakGroup(shot.mode, shot.settings)];
            record = std::max(record, stats.streak);
            best[0] = std::max(best[0], record);
        }
        submit([this, shot = std::move(shot), id = std::move(id), index, stats, when = std::time(nullptr)] {
            disk.append(shot, id, index, stats, when);
        });
    }
    int bestFor(Mode mode, Settings settings) const { return best[streakGroup(mode, settings)]; }
    bool warning() const { return warningShown || delayed; }
};
} // namespace aim::training
