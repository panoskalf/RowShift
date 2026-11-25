#pragma once
#include <array>
#include <cstdint>

namespace rs {
    enum class Alert : uint8_t { Nominal, Warning, Critical };

    struct Level {
        int endRow; // the row when next level starts
        int rowMs; // time for one row to rise
        int positionCost; // cost per position move added to RowMs
        int colorCost; // cost per color shift added to RowMs
        int ffOne, ffTwo; // chances of 1st and 2nd ff per mille
        Alert alert; // frame color
        std::array<const char*, 2> messages; // succession of messages to show, a missing one is nullptr
    };

    inline constexpr std::array<Level, 8> Levels = {{
        {  15,    5000,   0,   0,  300,    0,  Alert::Nominal,  {"MATCH 4 = 1 PUSH", "PUSH FF OFF EDGE"}},
        {  30,    4800,   0,   0,  500,    0,  Alert::Nominal,  {"MORE FF!", "7 = 2 PUSHES"}},
        {  50,    4600,  60, 120,  600,    0,  Alert::Nominal,  {"MOVES COST TIME", "PLAN AHEAD"}},
        {  75,    4400,  60, 120,  700,  100,  Alert::Nominal,  {"DOUBLE FF!", "10 = 3 PUSHES"}},
        { 105,    4200, 100, 200,  800,  150,  Alert::Warning,  {"MOVES COST ++"}},
        { 140,    4000, 100, 200,  900,  200,  Alert::Warning,  {"FF STORM"}},
        { 180,    4000, 120, 240,  600,  100,  Alert::Warning,  {"BREATHE... SAVE PUSHES"}},
        { 256,    3600, 120, 240, 1000,  150,  Alert::Critical, {"OVERFLOW AHEAD", "HOLD ON!"}},
    }};

    // reaching the last level's end wins
    inline constexpr int WinRow = Levels.back().endRow;
    static_assert(WinRow == 256, "last level must end at row 256 (is the array size right?)");
}