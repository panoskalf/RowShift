#pragma once
#include <array>
#include <cstdint>

namespace rs {
    inline constexpr int Width = 6, Height = 12;
    inline constexpr uint8_t Empty = 0xFF, Colors = 5;

    struct Row { std::array<uint8_t, Width> c{}; };

    class Rng {
    public:
        explicit Rng(uint32_t seed = 1) : s_(seed ? seed : 1u) {}
        uint32_t next() { s_ ^= s_ << 13; s_ ^= s_ >> 17; s_ ^= s_ << 5; return s_; }
        uint32_t below(uint32_t n) { return uint32_t((uint64_t(next()) * n) >> 32); }
    private:
        uint32_t s_; // seed
    };

    class Game {
    public:
        void init(uint32_t seed) {
            rng_ = Rng(seed);
            for (auto& r : rows_) {
                r.c.fill(Empty);
            }
            for (int y = Height - 5; y < Height; ++y) {
                for (int x = 0; x < Width; ++x) {
                    rows_[y].c[x] = uint8_t(rng_.below(Colors));
                }
            }
        }
        void reset()  { init(rng_.next()); }
        uint8_t cell(int y, int x) const { return rows_[y].c[x]; }
    private:
        std::array<Row, Height> rows_{};
        Rng rng_;
    };
};

