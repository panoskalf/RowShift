#pragma once
#include <array>
#include <stdint.h>
#include <algorithm>

namespace rs {
    inline constexpr int Width = 6, Height = 12;
    inline constexpr uint8_t Empty = 0xFF, Junk = 0xFE, Colors = 5;

    namespace tune {
        inline constexpr int RowMsStart = 9000, RowMsMin = 5500, RowMsDecayPct = 99; // x0.99 per row
        inline constexpr int StartingRows = 5;
        // speeds up tick to reach StartingRows
        inline constexpr bool MinRowsActive = true;
        inline constexpr int MinRowsSpeedupFactor = 10;
        // Junk ramp per mille (1/1000)
        inline constexpr int JunkFromRow = 3, JunkBase = 200, JunkRamp = 25;
        // Phases timing
        inline constexpr int ClearMs = 320, PushMs = 240, PushPauseMs = 80;
        // ms to fall d rows at 48 rows/s^2: sqrt(d / 24)s
        inline constexpr std::array<int, Height> FallMs = {0, 204, 289, 354, 408, 456, 500, 540, 577, 612, 645, 677};
        // scoring (easy to tune later)
        inline constexpr int PointsPerCell[Colors] = { 1, 2, 3, 4, 5 };
        inline constexpr int PointsPerJunk = 255;
        // stop the rise after clears
        inline constexpr int HoldMaxMs = 3000, HoldPerClearMs = 2000;
        // moves cause additional rise to avoid mashing
        inline constexpr int RotateCost = 100, ColorCost = 200;
    }

    enum class MoveKind : uint8_t { Position, Color };
    enum class Edge : uint8_t { Left, Right };
    enum class Phase : uint8_t { Play, Pushing, Falling, Clearing, Over };
    enum class EventKind : uint8_t { GameOver, RowArrived, AlertChanged, PushGained, ChainEnded, JunkOut, Cleared };
    enum class Alert : uint8_t { Nominal, Warning, Critical };
    enum class PushResult : uint8_t { Ok, Busy, NotJunk, NoPushes };

    struct Event {
        EventKind kind;
        Alert alert = Alert::Nominal; // only valid on kind AlertChanged
        int pushes = 0;
        int cells = 0;
        int chain = 0;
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
        typedef std::array<std::array<bool, Width>, Height> ClearBitMask;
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
        int fallMs_ = 0;
        ClearBitMask clearing_{};
        std::array<Row, Height> drop_{};
        uint8_t maxDrop_ = 0;
        uint8_t chain_ = 0;
        int score_ = 0;
        int pushes_ = 0;
        int cellsCleared_ = 0;
        int holdMs_ = 0;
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
            fallMs_ = 0;
            clearing_ = {};
            drop_ = {};
            maxDrop_ = 0;
            chain_ = 0;
            score_ = 0;
            pushes_ = 0;
            cellsCleared_ = 0;
            chain_ = 0;
            holdMs_ = 0;
            next_ = makeRow();
        }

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
            riseMs_ += rowMs_ * (m.kind == MoveKind::Position ? tune::RotateCost : tune::ColorCost) / 1000;
            gravity();
            enterFalling();
            return true;
        }

        // Shifts row toward the given edge, pushing a junk block out and leaving it empty.
        PushResult pushJunkBlock(const int row, Edge edge) {
            if (phase_ != Phase::Play) {
                return PushResult::Busy;
            }
            if (row < 0 || row >= Height) {
                return PushResult::Busy;
            }
            uint8_t& pushedCell = (edge == Edge::Left) ? rows_[row].c[0] : rows_[row].c[Width - 1];
            // only junk can be pushed out
            if (pushedCell != Junk) {
                return PushResult::NotJunk;
            }
            if (pushes_ > 0) {
                int pushDirection = (edge == Edge::Left) ? -1 : 1;
                pushedCell = Empty;
                pushes_--;
                score_ += tune::PointsPerJunk;
                rows_[row] = transformed(rows_[row], MoveKind::Position, pushDirection);
                events_.push({.kind = EventKind::JunkOut, .pushes = pushes_});
                setPhase(Phase::Pushing);
                return PushResult::Ok;
            }
            return PushResult::NoPushes;
        }

        void tick(int dtMs) {
            phaseMs_ += dtMs;
            switch (phase_) {
                case Phase::Play: 
                tickPlay(dtMs);
                break;
                case Phase::Pushing:
                if (phaseMs_ >= tune::PushMs + tune::PushPauseMs) {
                    gravity();
                    enterFalling();
                }
                break;
                case Phase::Falling:
                if (phaseMs_ >= fallMs_) {
                    checkMatches();
                }
                break;
                case Phase::Clearing:
                if (phaseMs_ >= tune::ClearMs) {
                    removeCleared();
                    gravity();
                    enterFalling();
                }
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
        int pushes() const { return pushes_; }
        bool clearing(int y, int x) const { return clearing_[y][x]; }
        int drop(int y, int x) const { return drop_[y].c[x]; };
        int score() const { return score_; }
        int holdMs() const { return holdMs_; }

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

        // matches per color
        typedef std::array<uint8_t, Colors> MatchReport;
        static int findMatches(const std::array<Row, Height>& board, ClearBitMask& mask, MatchReport* report = nullptr) {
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

            for (int y = 0; y < Height; ++y) {
                for (int x = 0; x < Width; ++x) {
                    if (mask[y][x]) {
                        ++count;
                        if (report){
                            (*report)[board[y].c[x]]++;
                        }
                    }
                }
            }
            return count;
        }

        // returns maxDrop; drop may be nullptr when nobody needs the distances
        static int gravityOn(std::array<Row, Height>& rows, std::array<Row, Height>* drop = nullptr) {
            uint8_t maxDrop = 0;
            for (int x = 0; x < Width; ++x) {
                int w = Height - 1;
                for (int r = Height - 1; r >= 0; --r) {
                    const uint8_t v = rows[r].c[x];
                    if (v != Empty) {
                        if (r != w) {
                            rows[w].c[x] = v;
                            rows[r].c[x] = Empty;
                            if (drop) {
                                (*drop)[w].c[x] = uint8_t(w - r);
                            }
                            maxDrop = std::max(maxDrop, uint8_t(w - r));
                        }
                        --w;
                    }
                }
            }
            return maxDrop;
        }

        void gravity() {
            drop_ = {};
            maxDrop_ = gravityOn(rows_, &drop_);
        }

        void enterFalling() {
            fallMs_ = tune::FallMs[maxDrop_];
            setPhase(Phase::Falling);
        }

        void setPhase(Phase p) { phase_ = p; phaseMs_ = 0; }

        void tickPlay(int dtMs) {
            if (holdMs_ > 0) {
                holdMs_ = std::max(0, holdMs_ - dtMs);
            } else {
                if (tune::MinRowsActive && (topRow() > Height - tune::StartingRows)) {
                    dtMs = dtMs * tune::MinRowsSpeedupFactor;
                }
                riseMs_ += dtMs;
            }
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
            events_.push({.kind = EventKind::RowArrived});
            checkMatches();
            next_ = makeRow(); // new match-free preview after matches are made 

            if (alert_ != alert()) {
                alert_ = alert();
                events_.push({.kind = EventKind::AlertChanged, .alert = alert_});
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

        // the board as it will look once every pending clear and fall has happened
        static std::array<Row, Height> settled(std::array<Row, Height> r) { // by value, we need a copy
            ClearBitMask m{};
            gravityOn(r);
            while (findMatches(r, m) != 0) {
                for (int y = 0; y < Height; ++y) {
                    for (int x = 0; x < Width; ++x) {
                        if (m[y][x]) {
                            r[y].c[x] = Empty;
                        }
                    }
                }
                gravityOn(r);
            }
            return r;
        }

        // Makes a new deterministic row that does not cause horizontal or vertical matches
        // when added at the bottom of the board.
        // Adds 0 to 2 Junk blocks in every row on the first cells that would make a match, 
        // if none exist chooses random cells to replace.
        Row makeRow() {
            Row r{};
            // the state machine delays settling, calculate the settled board
            // and prevent a matching new row to that.
            std::array<Row, Height> s = settled(rows_);
            const Row& a = s[Height - 1];
            const Row& b = s[Height - 2];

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

        void checkMatches() {
            MatchReport report{};
            const int cells = findMatches(rows_, clearing_, &report);
            if (cells == 0) {
                if (chain_ > 1) {
                    events_.push({.kind = EventKind::ChainEnded, .chain = chain_});
                }
                const int pushesGained = (cellsCleared_ >= 4) ? 1 + (cellsCleared_ - 4) / 3 : 0;
                if (pushesGained > 0) {
                    events_.push({.kind = EventKind::PushGained, .pushes = pushesGained});
                    pushes_ += pushesGained;
                }
                // regardless of chain clear once
                if (cellsCleared_ > 0) {
                    holdMs_ = std::min(tune::HoldMaxMs, holdMs_ + tune::HoldPerClearMs);
                }
                chain_ = 0;
                cellsCleared_ = 0;
                setPhase(Phase::Play);
            } else {
                ++chain_;
                cellsCleared_ += cells;
                for (int i = 0; i < Colors; ++i) {
                    score_ += (report[i] * tune::PointsPerCell[i]) * chain_;
                } 
                events_.push({.kind = EventKind::Cleared, .cells = cells, .chain = chain_});
                setPhase(Phase::Clearing);
            }
        }

        void removeCleared() {
            for (int y = 0; y < Height; ++y) {
                for (int x = 0; x < Width; ++x) {
                    if (clearing_[y][x]) {
                        rows_[y].c[x] = Empty;
                    }
                }
            }
            clearing_ = {};
        }

    };
}
