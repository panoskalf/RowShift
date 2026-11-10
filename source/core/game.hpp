#pragma once
#include <array>
#include <cstdint>

namespace rs {
    inline constexpr int Width = 6, Height = 12;
    inline constexpr uint8_t Empty = 0xFF, Colors = 5;

    enum class MoveKind { Position, Color };
    enum class Edge { Left, Right };

    struct Move {
        int row;
        MoveKind kind;
        int amount; // next steps signed
    };

    struct Row { std::array<uint8_t, Width> c{}; };

    class Rng {
    public:
        explicit Rng(uint32_t seed = 1) : s_(seed ? seed : 1u) {}
        uint32_t next() { s_ ^= s_ << 13; s_ ^= s_ >> 17; s_ ^= s_ << 5; return s_; }
        uint32_t below(uint32_t n) { return uint32_t((uint64_t(next()) * n) >> 32); }
    private:
        uint32_t s_; // seed
    };

    using Mask = std::array<std::array<bool, Width>, Height>;
    inline int findMatches(const std::array<Row, Height>& board, Mask& mask) {
        int count = 0;
        mask.fill({});
        for (int y = 0; y < Height; ++y) {
            for (int x = 0; x < Width; ++x) {
                if (board[y].c[x] == Empty) continue;
                // Horizontal run
                int run = 1;
                while (x + run < Width && board[y].c[x + run] == board[y].c[x]) ++run;
                if (run >= 3) {
                    for (int i = 0; i < run; ++i) mask[y][x + i] = true;
                }
                // Vertical run
                run = 1;
                while (y + run < Height && board[y + run].c[x] == board[y].c[x]) ++run;
                if (run >= 3) {
                    for (int i = 0; i < run; ++i) mask[y + i][x] = true;
                }
            }
        }

        for (const auto& row : mask) {
            for (bool matched : row) {
                if (matched) ++count;
            }
        }
        return count;
    }

    class Game {
    private:
        std::array<Row, Height> rows_{};
        Rng rng_;
    public:
        void init(uint32_t seed) {
            rng_ = Rng(seed);
            for (auto& r : rows_) {
                r.c.fill(Empty);
            }
            Mask matches{}; // throw away
            do{
                for (int y = Height - 5; y < Height; ++y) {
                    for (int x = 0; x < Width; ++x) {
                        rows_[y].c[x] = uint8_t(rng_.below(Colors));
                    }
                }
            } while (findMatches(rows_, matches) > 0);
        }

        void reset()  { init(rng_.next()); }

        static Row transformed(const Row& r, MoveKind kind, int amount) {
            Row out = r;
            if (kind == MoveKind::Position) {
                amount %= Width;
                for (int i = 0; i < Width; ++i) {
                    out.c[i] = r.c[((i - amount % Width) + Width) % Width];
                }
            } else if (kind == MoveKind::Color) {
                amount %= Colors;
                for (int i = 0; i < Width; ++i) {
                    if (r.c[i] == Empty) {
                        continue; // out.c[i] already empty, copy ctor
                    }
                    out.c[i] = ((r.c[i] + amount % Colors) + Colors) % Colors;
                }
            }
            return out;
        }

        [[nodiscard]] bool applyMove(const Move& m) {
            if (m.row < 0 || m.row >= Height) return false;
            const int normalized = m.amount % (m.kind == MoveKind::Position ? Width : Colors);
            if (normalized == 0) return false;
            rows_[m.row] = transformed(rows_[m.row], m.kind, m.amount);
            gravity(); // Apply gravity after the move blocks might fall
            resolveMatches();
            return true;
        }

        // Shifts row toward the given edge, pushing the block out and leaving it empty.
        void pushBlock(const int row, Edge edge) {
            if (row < 0 || row >= Height) {
                return;
            }
            uint8_t& pushedCell = (edge == Edge::Left) ? rows_[row].c[0] : rows_[row].c[Width - 1];
            if (pushedCell == Empty) {
                return;
            }
            int pushDirection = (edge == Edge::Left) ? -1 : 1;
            pushedCell = Empty;
            rows_[row] = transformed(rows_[row], MoveKind::Position, pushDirection);
            gravity();
            resolveMatches();
        }

        const Row& row(int y) const { return rows_[y]; }

    private:
        void resolveMatches() {
            Mask matches;
            while (findMatches(rows_, matches) != 0) {
                for (int y = 0; y < Height; ++y) {
                    for (int x = 0; x < Width; ++x) {
                        if (matches[y][x]) {
                            rows_[y].c[x] = Empty;
                        }
                    }
                }
                gravity();
            }
        }

        void gravity() {
            for (int x = 0; x < Width; ++x) {
                int w = Height - 1;
                for (int r = Height - 1; r >= 0; --r) {
                    const uint8_t v = row(r).c[x];
                    if (v != Empty) {
                        if (r != w) {
                            rows_[w].c[x] = v;
                            rows_[r].c[x] = Empty;
                        }
                        --w;
                    }
                }
            }
        }

    };
};
