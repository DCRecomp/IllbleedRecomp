// SPDX-License-Identifier: MIT
#include "ib/event_queue.hpp"

#include <chrono>
#include <iostream>

int main() {
    using ib::native::EventQueue;
    using namespace std::chrono_literals;
    const EventQueue::Time start{};

    for (int replay = 0; replay < 2; ++replay) {
        EventQueue queue;
        queue.schedule(start + 5ms, 20);
        queue.schedule(start + 2ms, 40);
        queue.schedule(start + 5ms, 10);

        if (queue.takeDue(start + 1ms) ||
            queue.takeDue(start + 2ms) != 40 ||
            queue.takeDue(start + 4ms) ||
            queue.takeDue(start + 5ms) != 20 ||
            queue.takeDue(start + 6ms) != 10 ||
            queue.takeDue(start + 6ms)) {
            std::cerr << "event deadline or insertion order mismatch\n";
            return 1;
        }
    }

    // Emulated time in CPU cycles: an event scheduled later with an earlier
    // deadline runs first when both are due in the same step.
    ib::native::BasicEventQueue<std::uint64_t> cycles;
    cycles.schedule(500, 1);
    cycles.schedule(300, 2);
    cycles.schedule(500, 3);
    if (cycles.next() != 300u || cycles.takeDue(600) != 2u || cycles.takeDue(600) != 1u ||
        cycles.takeDue(600) != 3u || cycles.takeDue(600) || cycles.size() != 0) {
        std::cerr << "cycle queue order mismatch" << '\n';
        return 1;
    }
}
