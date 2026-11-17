#pragma once
#include <cstdint>
#include <array>
#include "fall.hpp"

namespace rs::tune {
    // board dimensions 
    inline constexpr int Width = 6, Height = 12;
    inline constexpr uint8_t Colors = 5;
    // rise 
    inline constexpr int RowMsStart = 9000, RowMsMin = 5500, RowMsDecayPct = 99; // x0.99 per row
    inline constexpr int StartingRows = 5;
    // speeds up tick to reach StartingRows
    inline constexpr bool MinRowsActive = true;
    inline constexpr int MinRowsSpeedupFactor = 10;
    // Junk ramp per mille (1/1000)
    inline constexpr int JunkFromRow = 3, JunkBase = 200, JunkRamp = 25;
    // Phases timing
    inline constexpr int ClearMs = 320, PushMs = 240, PushPauseMs = 80;
    // fall half acceleration rows/s^2
    inline constexpr int HalfFallAccel = 12;
    // do the calculations in compile time
    inline constexpr std::array<int, Height> FallMs = fall::calcFallMs<Height>(HalfFallAccel);
    // scoring (easy to tune later)
    inline constexpr int PointsPerCell[Colors] = { 1, 2, 3, 4, 5 };
    inline constexpr int PointsPerJunk = 255;
    // stop the rise after clears
    inline constexpr int HoldMaxMs = 2000, HoldPerClearMs = 1000;
    // moves cause additional rise to avoid mashing
    inline constexpr int RotateCost = 100, ColorCost = 200;
}