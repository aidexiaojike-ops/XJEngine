#pragma once
#include <cmath>
#include <cstdint>
#include <map>
#include <limits>

namespace XJ {
// Owned by one runtime slot; no wall clock, threads, or callbacks after destruction.
class XJScriptTimers {
    struct Entry { double interval, remaining; bool repeat, ready; };
    std::map<int64_t, Entry> entries;
    int64_t next = 0;
public:
    int64_t Start(double seconds, bool repeat) {
        if (!std::isfinite(seconds) || seconds <= 0 || entries.size() >= 256 || next == std::numeric_limits<int64_t>::max()) return 0;
        entries.emplace(++next, Entry{seconds, seconds, repeat, false});
        return next;
    }
    void Advance(double dt) {
        if (!std::isfinite(dt) || dt <= 0) return;
        for (auto& [id, e] : entries) {
            if (e.ready && !e.repeat) continue;
            e.remaining -= dt;
            if (e.remaining <= 0) {
                e.ready = true;
                if (e.repeat) e.remaining = e.interval - std::fmod(-e.remaining, e.interval);
            }
        }
    }
    bool Consume(int64_t id) {
        auto it = entries.find(id);
        if (it == entries.end() || !it->second.ready) return false;
        if (it->second.repeat) it->second.ready = false; else entries.erase(it);
        return true;
    }
    bool Cancel(int64_t id) { return entries.erase(id) != 0; }
};
}
