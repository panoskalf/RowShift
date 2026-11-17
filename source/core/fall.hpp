#pragma once
#include <array>
#include <climits>
#include <cstdlib>

namespace rs::fall {
    // calculate how many ms a fall of d rows would take without using sqrt
    constexpr int fallMsFor(int d, int cache, int halfAccel) {
        int ms = cache;
        while (halfAccel * (2 * ms + 1) * (2 * ms + 1) <= 4000000 * d) {
            ++ms;
        }
        return ms;
    }

    // check calculations are within limits and follow a logical sequence
    // does not guarantee correct values
    template <std::size_t N>
    constexpr bool valid(const std::array<int, N>& t) {
        // verify fall of 0 rows
        if(t[0] != 0) return false; 
        for (std::size_t i = 1; i < N; ++i) {
            if (t[i] <= t[i - 1]) return false;
        }
        return true;
    }

    // calculate all possible fall durations for this board
    template <int N>
    constexpr std::array<int, N> calcFallMs(int halfAccel) {
        // verify N not too big
        static_assert(4000000LL * (N - 1) <= INT_MAX);      
        std::array<int, N> t{};
        for (int i = 0; i < N; ++i) {
            t[i] = fallMsFor(i, i > 0 ? t[i - 1] : 0, halfAccel);
        }
        if (!valid(t)) std::abort();
        return t;
    }
}