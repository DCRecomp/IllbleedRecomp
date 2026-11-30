// SPDX-License-Identifier: MIT
#pragma once

#include <chrono>
#include <cstdint>
#include <map>
#include <optional>
#include <utility>

namespace ib::native {

// The caller supplies the time, so a trace can be replayed without waiting on
// the wall clock (steady clock for host tasks, CPU cycles for the emulated
// machine). Events run by deadline; equal deadlines preserve insertion order.
template <typename TimeT>
class BasicEventQueue {
public:
    using Time = TimeT;
    using EventId = std::uint64_t;

    void schedule(Time deadline, EventId event) {
        pending_.emplace(deadline, event);
    }

    std::optional<EventId> takeDue(Time now) {
        const auto first = pending_.begin();
        if (first == pending_.end() || first->first > now) return std::nullopt;
        const auto event = first->second;
        pending_.erase(first);
        return event;
    }

    // Deadline of the next pending event.
    std::optional<Time> next() const {
        if (pending_.empty()) return std::nullopt;
        return pending_.begin()->first;
    }

    std::size_t size() const { return pending_.size(); }

private:
    std::multimap<Time, EventId> pending_; // multimap keeps equal keys in insertion order
};

using EventQueue = BasicEventQueue<std::chrono::steady_clock::time_point>;

}
