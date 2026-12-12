#pragma once

#include <cstdint>
#include <unordered_map>
#include <utility>

struct Traffic {
    uint64_t received = 0;
    uint64_t sent = 0;
};

class NetworkTraffic {
public:
    using Counters = std::unordered_map<uint64_t, Traffic>;

    // Only compare the same interface in consecutive successful samples.
    // A new, reconnected or reset interface must establish a new baseline.
    Traffic Update(Counters current) {
        Traffic delta{};
        for (const auto& [id, now] : current) {
            auto previous = m_previous.find(id);
            if (previous == m_previous.end()) continue;
            const auto& before = previous->second;
            if (now.received >= before.received) delta.received += now.received - before.received;
            if (now.sent >= before.sent) delta.sent += now.sent - before.sent;
        }
        m_previous = std::move(current);
        return delta;
    }

private:
    Counters m_previous;
};
