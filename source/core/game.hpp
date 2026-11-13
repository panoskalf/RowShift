#pragma once
#include <array>
#include <stdint.h>
#include <algorithm>

namespace rs {
    namespace tune {
        inline constexpr int RowMsStart = 9000, RowMsMin = 5500, RowMsDecayPct = 99; // x0.99 per row
        inline constexpr int StartingRows = 5;
        // Junk ramp per mille (1/1000)
        inline constexpr int JunkFromRow = 3, JunkBase = 200, JunkRamp = 25;
    }

    inline constexpr int Width = 6, Height = 12;
    inline constexpr uint8_t Empty = 0xFF, Junk = 0xFE, Colors = 5;

    enum class MoveKind : uint8_t { Position, Color };
    enum class Edge : uint8_t { Left, Right };
    enum class Phase : uint8_t { Play, Over };
    enum class EventKind : uint8_t {
        GameOver, RowArrived, AlertChanged
    };
    enum class Alert : uint8_t { Nominal, Warning, Critical };

    struct Event {
        EventKind kind;
        Alert alert = Alert::Nominal; // only valid on kind AlertChanged
    };

    class EventQueue {
    public:
        static constexpr int Capacity = 10;
        void push(Event e) { if (count_ < Capacity) items_[count_++] = e; }
        void clear() { count_ = 0; }
        const Event* begin() const { return items_.data(); }
        const Event* end() const { return items_.data() + count_; }
    private:
        std::array<Event, Capacity> items_{};
        int count_ = 0;
    };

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

    class Game {
    private:
        std::array<Row, Height> rows_{};
        Rng rng_;
        Phase phase_ = Phase::Play;
        int phaseMs_ = 0;
        EventQueue events_;
        int riseMs_ = 0;
        int rowMs_ = tune::RowMsStart;
        int rowsLoaded_ = 0;
        Row next_;
        Alert alert_ = Alert::Nominal;
    public:
        void init(uint32_t seed) {
            rng_ = Rng(seed);
            for (auto& r : rows_) {
                r.c.fill(Empty);
            }

            alert_ = Alert::Nominal;
            // avoid restarts with junk on starting board
            rowsLoaded_ = 0;
            for (int i = 0; i < tune::StartingRows; ++i) {
                Row newRow = makeRow();
                for (int y = Height - 1 - i; y < Height - 1; ++y) {
                    rows_[y] = rows_[y + 1];
                }
                rows_[Height - 1] = newRow;
            }

            setPhase(Phase::Play);
            rowMs_ = tune::RowMsStart;
            riseMs_ = 0;
            next_ = makeRow();
        }

        void reset() { init(rng_.next()); }

        // Wraps a signed move amount into [0, N), N = Width or Colors depending on kind.
        static int normalizeAmount(MoveKind kind, int amount) {
            const int n = (kind == MoveKind::Position) ? Width : Colors;
            return ((amount % n) + n) % n;
        }

        static Row transformed(const Row& r, MoveKind kind, int amount) {
            amount = normalizeAmount(kind, amount);
            Row out = r;
            if (kind == MoveKind::Position) {
                for (int i = 0; i < Width; ++i) {
                    out.c[i] = r.c[(i - amount + Width) % Width];
                }
            } else if (kind == MoveKind::Color) {
                for (int i = 0; i < Width; ++i) {
                    if (r.c[i] == Empty || r.c[i] == Junk) {
                        continue;
                    }
                    out.c[i] = (r.c[i] + amount) % Colors;
                }
            }
            return out;
        }

        [[nodiscard]] bool applyMove(const Move& m) {
            if (phase_ != Phase::Play) {
                return false;
            }
            if (m.row < 0 || m.row >= Height) {
                return false;
            }
            const int normalized = normalizeAmount(m.kind, m.amount);
            if (normalized == 0) return false;
            rows_[m.row] = transformed(rows_[m.row], m.kind, normalized);
            settle();
            return true;
        }

        // Shifts row toward the given edge, pushing a junk block out and leaving it empty.
        void pushJunkBlock(const int row, Edge edge) {
            if (phase_ != Phase::Play) {
                return;
            }
            if (row < 0 || row >= Height) {
                return;
            }
            uint8_t& pushedCell = (edge == Edge::Left) ? rows_[row].c[0] : rows_[row].c[Width - 1];
            // only junk can be pushed out
            if (pushedCell != Junk) {
                return;
            }
            int pushDirection = (edge == Edge::Left) ? -1 : 1;
            pushedCell = Empty;
            rows_[row] = transformed(rows_[row], MoveKind::Position, pushDirection);
            settle();
        }

        void tick(int dtMs) {
            phaseMs_ += dtMs;
            switch (phase_) {
                case Phase::Play: 
                tickPlay(dtMs);
                break;
                case Phase::Over: 
                break;
            }
        }
        
        const Row& row(int y) const { return rows_[y]; }
        Phase phase() const { return phase_; }
        int phaseMs() const { return phaseMs_; }
        const EventQueue& events() const { return events_; }
        void clearEvents() { events_.clear(); } 
        int riseMs() const { return riseMs_; }
        int rowMs() const { return rowMs_; }
        const Row& nextRow() const { return next_; }
        int topRow() const {
            for (int y = 0; y < Height; ++y) {
                if (!rowEmpty(y)) {
                    return y;
                }
            }
            return Height - 1;
        }

    private:
        // per mille chances of a 1st and a 2nd Junk spawning
        struct JunkOdds {int one, two; };

        static JunkOdds junkOdds(int rowsLoaded) {
            if (rowsLoaded < tune::JunkFromRow) {
                return {0, 0};
            }
            const int actual = rowsLoaded - tune::JunkFromRow;
            const int rowsTillFull = (1000 - tune::JunkBase + tune::JunkRamp - 1) / tune::JunkRamp;
            const int one = std::min(1000, tune::JunkBase + actual * tune::JunkRamp);
            const int two = actual < rowsTillFull ? 0 : 
                        std::min(1000, tune::JunkBase + (actual - rowsTillFull) * tune::JunkRamp);
            return {one, two};
        }

        static bool cellsMatch(uint8_t a, uint8_t b) {
            return a != Empty && a != Junk && a == b;
        }

        static bool makesThree(uint8_t a, uint8_t b, uint8_t c) {
            return cellsMatch(a, b) && cellsMatch(b, c);
        }

        using Mask = std::array<std::array<bool, Width>, Height>;

        static int findMatches(const std::array<Row, Height>& board, Mask& mask) {
            int count = 0;
            mask.fill({});
            for (int y = 0; y < Height; ++y) {
                for (int x = 0; x < Width; ++x) {
                    // Horizontal run
                    int run = 1;
                    while (x + run < Width && cellsMatch(board[y].c[x], board[y].c[x + run])) ++run;
                    if (run >= 3) {
                        for (int i = 0; i < run; ++i) mask[y][x + i] = true;
                    }
                    // Vertical run
                    run = 1;
                    while (y + run < Height && cellsMatch(board[y].c[x], board[y + run].c[x])) ++run;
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

        // Drops blocks into gaps left by a move, then clears matches and drops again until stable.
        void settle() {
            gravity();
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

        void setPhase(Phase p) { phase_ = p; phaseMs_ = 0; }

        void tickPlay(int dtMs) {
            riseMs_ += dtMs;
            while (phase_ == Phase::Play && riseMs_ >= rowMs_) {
                riseMs_ -= rowMs_;
                arriveRow();
            }
        }

        void arriveRow() {
            // no room left, top row would be pushed out
            if (!rowEmpty(0)) {
                setPhase(Phase::Over);
                events_.push({EventKind::GameOver});
                return;
            }

            for (int y = 0; y < Height - 1; ++y) {
                rows_[y] = rows_[y + 1];
            }
            rows_[Height - 1] = next_;
            ++rowsLoaded_;
            rowMs_ = std::max(tune::RowMsMin, rowMs_ * tune::RowMsDecayPct / 100);
            events_.push({EventKind::RowArrived});
            settle();
            next_ = makeRow(); // new match-free preview after matches are made 

            if (alert_ != alert()) {
                alert_ = alert();
                events_.push({EventKind::AlertChanged, alert_});
            }
        }

        bool rowEmpty(int row) const {
            for (uint8_t v : rows_[row].c) {
                if (v != Empty) {
                    return false;
                }
            }
            return true;
        }

        // Makes a new deterministic row that does not cause horizontal or vertical matches
        // when added at the bottom of the board.
        // Adds 0 to 2 Junk blocks in every row on the first cells that would make a match, 
        // if none exist chooses random cells to replace.
        Row makeRow() {
            Row r{};
            const Row& a = rows_[Height - 1];
            const Row& b = rows_[Height - 2];

            const JunkOdds odds = junkOdds(rowsLoaded_);
            const int roll1 = int(rng_.below(1000));
            const int roll2 = int(rng_.below(1000));

            bool addJunk1 = roll1 < odds.one;
            bool addJunk2 = addJunk1 && roll2 < odds.two;
            int at1 = int(rng_.below(Width));
            int at2 = int(rng_.below(Width - 1));

            for (int x = 0; x < Width; ++x) {
                uint8_t newVal = static_cast<uint8_t>(rng_.below(Colors));
                while ((x >= 2 && makesThree(newVal, r.c[x - 1], r.c[x - 2])) || //horizontal
                       (makesThree(newVal, a.c[x], b.c[x]))) { // vertical
                    if (addJunk1) {
                        addJunk1 = false;
                        newVal = Junk;
                        at1 = x;
                    } else if (addJunk2) {
                        addJunk2 = false;
                        newVal = Junk;
                    } else {
                        newVal = (newVal + 1) % Colors;
                    }
                }
                r.c[x] = newVal;
            }

            if (addJunk1) {
                r.c[at1] = Junk;
            }
            if (addJunk2) {
                r.c[(at1 + 1 + at2) % Width] = Junk; // always a different col
            }

            return r;
        }

        // Signal different alert based on odds of Junk spawning
        Alert alert() const {
            const JunkOdds o = junkOdds(rowsLoaded_);
            return o.two >= 1000 ? Alert::Critical : 
                   o.one >= 1000 ? Alert::Warning : Alert::Nominal;
        }

    };
}
