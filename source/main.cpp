#include <algorithm>
#include <optional>
#include <array>
#include "raylib.h"
#if defined(PLATFORM_WEB)
#include <emscripten/emscripten.h>
#endif // #if defined(PLATFORM_WEB)
#include "core/game.hpp"

struct PendingMove {
    int row;
    std::optional<rs::MoveKind> kind;
    int amount = 0;
};

// Always per frame
struct InputIntent {
    bool reset = false;
    int selectionStep = 0;                  // Idle: -1, 0, +1 up or down
    std::optional<int> pointedRow;          // Idle
    bool beginMove = false;                 // Idle -> Holding
    bool commitMove = false;                // Holding -> Idle
    std::optional<rs::MoveKind> adjustKind; // Holding: Position or Color
    int adjustStep = 0;                     // Holding: -1, 0, +1
};

// Persistent across frames
struct App {
    rs::Game game;
    int selectedRow = 0;
    std::optional<PendingMove> pending;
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

InputIntent readInput(const Layout& layout, bool moving) {
    InputIntent in;
    in.reset = IsKeyPressed(KEY_R);
    in.selectionStep = 0;
    
    const bool up = IsKeyPressed(KEY_UP);
    const bool down = IsKeyPressed(KEY_DOWN);
    const bool left = IsKeyPressed(KEY_LEFT);
    const bool right = IsKeyPressed(KEY_RIGHT);
    const bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
    
    if(shift) {
        if (!moving) {
            in.beginMove = true;
        }

        // opposing keys cancel each other
        if (left != right) {
            in.adjustKind = rs::MoveKind::Position;
            in.adjustStep = left ? -1 : 1;
        } else if (up != down) {
            in.adjustKind = rs::MoveKind::Color;
            in.adjustStep = down ? -1 : 1;
        }
    } else {
        if (moving) {
            in.commitMove = true;
        }
        if (up != down) in.selectionStep = up ? -1 : 1;        
    }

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

void updateApp(App& app, const InputIntent& input) {
    if (input.reset) {
        app.game.reset();
        app.pending.reset();
        return;
    }
    
    // 1. Start a move: lock the selected row, no kind yet
    if (input.beginMove) {
        app.pending = PendingMove{ app.selectedRow, std::nullopt, 0 };
    }

    // 2. Adjust the move in progress
    if (app.pending && input.adjustKind) {
        PendingMove& p = *app.pending;
        if (!p.kind) p.kind = input.adjustKind; // first step picks the axis
        if (*p.kind == *input.adjustKind) {     // other axis is ignored
            p.amount += input.adjustStep;
            if (p.amount == 0) p.kind.reset();  // back at start: axis free
        }
    }

    // 3. Shift released: apply to the game once
    if (input.commitMove && app.pending) {
        const PendingMove& p = *app.pending;
        if (p.kind) {
            (void)app.game.applyMove({ p.row, *p.kind, p.amount });
        }
        app.pending.reset();
    }

    // 4. Selection only while not moving (row is locked during a move)
    if (!app.pending) {
        if (input.selectionStep != 0) {
            app.selectedRow = std::clamp(app.selectedRow + input.selectionStep, 0, rs::Height - 1);
        }
        if (input.pointedRow) {
            app.selectedRow = *input.pointedRow;
        }
    }
}

void drawApp(const App& app, const Layout& layout) {
    const int font = int(layout.cellSize * 0.6f); // ~60% of a block's height
    const char* msg = "Hold shift + arrows\nto rotate";
    const int tw = MeasureText(msg, font);

    BeginDrawing();
    ClearBackground(RAYWHITE);
    DrawText(msg, int(layout.ox + (rs::Width * layout.cellSize - tw) / 2),     // centered over the board
                  int(layout.oy - layout.cellSize * 1.8f), font, DARKGRAY);  // above the top row

    // Draw the board cells
    for (int y = 0; y < rs::Height; ++y) {
        rs::Row row = app.game.row(y);
        if (app.pending && app.pending->row == y && app.pending->kind) {
            row = rs::Game::transformed(row, *app.pending->kind, app.pending->amount);
        }
        for (int x = 0; x < rs::Width; ++x) {
            const uint8_t val = row.c[x];
            if (val == rs::Empty) continue;
            DrawRectangleRounded({ layout.ox + x * layout.cellSize + 2, layout.oy + y * layout.cellSize + 2, layout.cellSize - 4, layout.cellSize - 4 }, 0.25f, 5, Palette[val]);
        }
    }

    // Highlight the selected row
    DrawRectangleLinesEx( {layout.ox, layout.oy + app.selectedRow * layout.cellSize, rs::Width * layout.cellSize, layout.cellSize}, 2, app.pending ? ORANGE : Fade(DARKBLUE, 0.5f));
    // Draw the board outline
    DrawRectangleLinesEx( {layout.ox, layout.oy, rs::Width * layout.cellSize, rs::Height * layout.cellSize }, 2, DARKGRAY);

    EndDrawing();
}

void UpdateFrame(App& app)
{
    const Layout layout = computeLayout();
    const bool movePending = app.pending.has_value();
    const InputIntent input = readInput(layout, movePending);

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
