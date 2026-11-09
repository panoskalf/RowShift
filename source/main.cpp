#include <algorithm>
#include <optional>
#include <array>
#include "raylib.h"
#if defined(PLATFORM_WEB)
#include <emscripten/emscripten.h>
#endif // #if defined(PLATFORM_WEB)
#include "core/game.hpp"

struct InputState {
    bool reset = false;
    bool up = false;
    bool down = false;
    std::optional<int> pointedRow;
};

struct App {
    rs::Game game;
    int selectedRow = 0;
};

const std::array<Color, rs::Colors> Palette = { GREEN, GOLD, SKYBLUE, PURPLE, PINK };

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

InputState pollInput(const Layout& layout) {
    InputState in;
    in.reset = IsKeyPressed(KEY_R);
    in.up = IsKeyPressed(KEY_UP);
    in.down = IsKeyPressed(KEY_DOWN);

    const bool touching = GetTouchPointCount() > 0;
    const Vector2 mouseDelta = GetMouseDelta();
    const bool mouseMoved = mouseDelta.x != 0.0f || mouseDelta.y != 0.0f;

    // Only let the mouse change selection when it moves
    if (touching || mouseMoved) {
        const Vector2 pos = touching ? GetTouchPosition(0) : GetMousePosition();
        if (pos.x >= layout.ox && pos.x < layout.ox + rs::Width * layout.cellSize &&
            pos.y >= layout.oy && pos.y < layout.oy + rs::Height * layout.cellSize ) {
            in.pointedRow = int((pos.y - layout.oy) / layout.cellSize);
        }
    }

    return in;
}

void updateApp(App& app, const InputState& input) {
    if (input.reset) {
        app.game.reset();
    }

    // Stop selection from going out of bounds
    if (input.up) {
        app.selectedRow = std::max(0, app.selectedRow - 1);
    }

    if (input.down) {
        app.selectedRow = std::min(rs::Height - 1, app.selectedRow + 1);
    }

    if (input.pointedRow.has_value()) {
        app.selectedRow = *input.pointedRow;
    }
}

void drawApp(const App& app, const Layout& layout) {
    const int font = int(layout.cellSize * 0.6f); // ~60% of a block's height
    const char* msg = "Drawing the board";
    const int tw = MeasureText(msg, font);

    BeginDrawing();
    ClearBackground(RAYWHITE);
    DrawText(msg, int(layout.ox + (rs::Width * layout.cellSize - tw) / 2),     // centered over the board
                  int(layout.oy - layout.cellSize * 1.2f), font, DARKGRAY);  // above the top row

    // Draw the board cells
    for (int y = 0; y < rs::Height; ++y) {
        for (int x = 0; x < rs::Width; ++x) {
            const uint8_t val = app.game.cell(y, x);
            if (val == rs::Empty) continue;
            DrawRectangleRounded({ layout.ox + x * layout.cellSize + 2, layout.oy + y * layout.cellSize + 2, layout.cellSize - 4, layout.cellSize - 4 }, 0.25f, 5, Palette[val]);
        }
    }

    // Draw the board outline
    DrawRectangleLinesEx( {layout.ox, layout.oy, rs::Width * layout.cellSize, rs::Height * layout.cellSize }, 2, DARKGRAY);
    // Highlight the selected row
    DrawRectangleLinesEx( {layout.ox, layout.oy + app.selectedRow * layout.cellSize, rs::Width * layout.cellSize, layout.cellSize}, 2, Fade(DARKBLUE, 0.5f));

    EndDrawing();
}

void UpdateFrame(App& app)
{
    const Layout layout = computeLayout();
    const InputState input = pollInput(layout);

    updateApp(app, input);
    drawApp(app, layout);
}

int main()
{
    // Static because lifecycle needs to persist across emscripten main loop calls
    static App app{};
    app.game.init(1337);

    InitWindow(400, 825, "ROW SHIFT");

#if defined(PLATFORM_WEB)
    // The browser calls one frame at a time so its event loop stays responsive.
    emscripten_set_main_loop_arg(
        [](void* context) {
            auto& app = *static_cast<App*>(context);
            UpdateFrame(app);
        },
        &app,
        0,
        1
    );
#else
    SetTargetFPS(60);
    while (!WindowShouldClose()) {
        UpdateFrame(app);
    }
#endif // #if defined(PLATFORM_WEB)

    CloseWindow();
    return 0;
}
