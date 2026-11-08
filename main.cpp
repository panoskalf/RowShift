#include <algorithm>
#include "raylib.h"
#if defined(PLATFORM_WEB)
#include <emscripten/emscripten.h>
#endif // #if defined(PLATFORM_WEB)
#include "core/game.hpp"

static rs::Game game;
static const Color Palette[rs::Colors] = { GREEN, GOLD, SKYBLUE, PURPLE, PINK };

// Cell size and board origins
struct Layout { float cellSize, ox, oy; };

static Layout computeLayout() {
    constexpr float SideMargin = 1.0f;
    constexpr float TopMargin = 2.0f; // HUD
    constexpr float BotMargin = 2.5f; // next-row preview

    // calculate cell size and board origins based on screen size
    const float sw = float(GetScreenWidth()), sh = float(GetScreenHeight());
    const float cellSize = std::min(sw / (rs::Width + 2 * SideMargin),
                                    sh / (rs::Height + TopMargin + BotMargin));

    return {cellSize, 
        (sw - rs::Width * cellSize) / 2, 
        (sh - rs::Height * cellSize) / 2 + cellSize * 0.5f 
    };
}

void UpdateFrame()
{
    BeginDrawing();
    ClearBackground(RAYWHITE);
    const Layout L = computeLayout();

    const int font = int(L.cellSize * 0.6f); // ~60% of a block's height 
    const char* msg = "Drawing the board";
    const int tw = MeasureText(msg, font);
    DrawText(msg, int(L.ox + (rs::Width * L.cellSize - tw) / 2),     // centered over the board
                  int(L.oy - L.cellSize * 1.2f), font, DARKGRAY);  // above the top row
    
    for (int y = 0; y < rs::Height; ++y) {
        for (int x = 0; x < rs::Width; ++x) {
            const uint8_t val = game.cell(y, x); 
            if (val == rs::Empty) continue;
            DrawRectangleRounded({ L.ox + x * L.cellSize + 2, L.oy + y * L.cellSize + 2, L.cellSize - 4, L.cellSize - 4 }, 0.25f, 4, Palette[val]);
        }
    }

    DrawRectangleLinesEx( {L.ox, L.oy, rs::Width * L.cellSize, rs::Height * L.cellSize }, 2, DARKGRAY);
    EndDrawing();
}

int main()
{
    game.init(1337);
    InitWindow(400, 825, "ROW SHIFT");
#if defined(PLATFORM_WEB)
    // The browser calls one frame at a time so its event loop stays responsive.
    emscripten_set_main_loop(UpdateFrame, 0, 1);
#else
    SetTargetFPS(60);
    while (!WindowShouldClose()) UpdateFrame();
#endif // #if defined(PLATFORM_WEB)
    CloseWindow();
    return 0;
}
