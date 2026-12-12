#include "collectors/network_traffic.hpp"
#include <cassert>
#include <cstdio>

int main() {
    NetworkTraffic traffic;
    using Counters = NetworkTraffic::Counters;
    auto check = [&](Counters sample, uint64_t down, uint64_t up) {
        auto actual = traffic.Update(std::move(sample));
        assert(actual.received == down);
        assert(actual.sent == up);
    };

    // No bytes transferred over a disconnect/reconnect with retained counters.
    check({{1, {1000000000, 300}}}, 0, 0);
    check({}, 0, 0);
    check({{1, {1000000000, 300}}}, 0, 0);

    // Adding and removing a NIC must not hide traffic on a continuing NIC.
    check({{1, {1000000100, 305}}, {2, {900, 40}}}, 100, 5);
    check({{2, {920, 50}}, {1, {1000000110, 310}}}, 30, 15);
    check({{2, {930, 51}}}, 10, 1);
    check({{2, {3, 60}}}, 0, 9);
    check({{2, {5, 62}}}, 2, 2);
    check({{3, {8000, 2000}}}, 0, 0);
    std::puts("PASS: initial sample, reconnect, concurrent adapters and counter resets");
}
