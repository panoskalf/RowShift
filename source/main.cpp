#include <algorithm>
#include <cstdint>
#include <optional>
#include <array>
#include "raylib.h"
#if defined(PLATFORM_WEB)
#include <emscripten/emscripten.h>
#endif // #if defined(PLATFORM_WEB)
#include "core/game.hpp"
#include <cmath>

struct PendingMove {
    int row;
    std::optional<rs::MoveKind> kind;
    int amount = 0;
    std::optional<Vector2> dragOrigin;
    Vector2 pressPosition{};
    int64_t pressedAtMs = 0;
    std::optional<rs::Edge> pressedEdge{};
    bool tapCancelled = false;
};

// Always per frame
struct InputIntent {
    bool reset = false;
    int selectionStep = 0;                  // Idle: -1, 0, +1 up or down
    std::optional<int> pointedRow;          // Idle
    bool beginMove = false;                 // Idle -> Holding
    bool commitMove = false;                // Holding -> Idle
    std::optional<rs::MoveKind> adjustKind; // Holding: Position or Color
    int adjustStep = 0;                     // Signed rotation steps
    std::optional<Vector2> dragOrigin;      // Initial or updated pointer anchor
    std::optional<rs::Edge> pressedEdge;    // Edge that a block was pressed, if any
    bool cancelTap = false;                 // Holding: pointer left the tap threshold
};

// Persistent across frames
struct App {
    rs::Game game;
    int selectedRow = rs::Height - 3;
    std::optional<PendingMove> pending;
    Sound tapSound{};
    int64_t lastMs = 0;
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

    // center the board in the space left after the margins
    return {cellSize,
        (sw - rs::Width * cellSize) / 2,
        (sh - (rs::Height + TopMargin + BotMargin) * cellSize) / 2 + TopMargin * cellSize
    };
}

// Pointer travel (in cells) after which a press no longer counts as a tap
constexpr float TapSlop = 0.25f;

// Board row under the pointer, clamped like keyboard selection
static int rowAt(const Layout& layout, float y) {
    return std::clamp(static_cast<int>((y - layout.oy) / layout.cellSize), 0, rs::Height - 1);
}

// Clamped like rowAt: float rounding at the board edge must not yield -1 or Width.
static int columnAt(const Layout& layout, float x) {
    return std::clamp(static_cast<int>((x - layout.ox) / layout.cellSize), 0, rs::Width - 1);
}

// Read drag for mouse or touch input
static void readDrag(InputIntent& in, const PendingMove& pending, Vector2 pos, float cellSize) {
    Vector2 anchor = *pending.dragOrigin;
    const Vector2 delta {
        pos.x - anchor.x,
        pos.y - anchor.y
    };

    const rs::MoveKind kind = pending.kind.value_or(
        std::abs(delta.x) > std::abs(delta.y) ?
        rs::MoveKind::Position :
        rs::MoveKind::Color
    );

    const int steps = kind == rs::MoveKind::Position ?
                static_cast<int>(delta.x / cellSize) :
                - static_cast<int>(delta.y / cellSize);

    if (steps == 0) {
        return;
    }

    if(kind == rs::MoveKind::Position) {
        anchor.x += steps * cellSize;
    } else if(kind == rs::MoveKind::Color) {
        anchor.y -= steps * cellSize;
    }

    in.adjustKind = kind;
    in.adjustStep = steps;
    in.dragOrigin = anchor;
}


InputIntent readInput(const Layout& layout, const std::optional<PendingMove>& pending) {
    InputIntent in;
    in.reset = IsKeyPressed(KEY_R);

    const bool touching = GetTouchPointCount() > 0;
    const Vector2 pos = touching ? GetTouchPosition(0) : GetMousePosition();
    const bool pointerDown = IsMouseButtonDown(MOUSE_LEFT_BUTTON);
    const bool pointerPressed = IsMouseButtonPressed(MOUSE_LEFT_BUTTON);
    const Rectangle board {
            layout.ox,
            layout.oy,
            rs::Width * layout.cellSize,
            rs::Height * layout.cellSize
    };

    const bool insideBoard = CheckCollisionPointRec(pos, board);

    // A pointer owned move ignores keyboard input.
    if (pending && pending->dragOrigin) {
        // the release position counts too, so a fast flick isn't a step short
        readDrag(in, *pending, pos, layout.cellSize);
        in.commitMove = !pointerDown;

        const float slop = TapSlop * layout.cellSize;
        in.cancelTap = std::hypot(pos.x - pending->pressPosition.x,
                                  pos.y - pending->pressPosition.y) > slop;

        return in;
    }

    // Only a fresh press inside the board starts a pointer move.
    if (!pending && pointerPressed && insideBoard) {
        in.pointedRow = rowAt(layout, pos.y);
        in.beginMove = true;
        in.dragOrigin = pos;

        const int column = columnAt(layout, pos.x);

        if (column == 0) {
            in.pressedEdge = rs::Edge::Left;
        } else if (column == rs::Width - 1) {
            in.pressedEdge = rs::Edge::Right;
        }
        return in;
    }

    const bool up = IsKeyPressed(KEY_UP);
    const bool down = IsKeyPressed(KEY_DOWN);
    const bool left = IsKeyPressed(KEY_LEFT);
    const bool right = IsKeyPressed(KEY_RIGHT);
    const bool pushLeft = IsKeyPressed(KEY_Q);
    const bool pushRight = IsKeyPressed(KEY_E);
    const bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);

    // Any remaining pending move belongs to the keyboard
    if(pending || shift) {
        if (!shift) {
            in.commitMove= true;
            return in;
        }

        in.beginMove = !pending;

        // opposing keys cancel each other
        if (left != right) {
            in.adjustKind = rs::MoveKind::Position;
            in.adjustStep = left ? -1 : 1;
        } else if (up != down) {
            in.adjustKind = rs::MoveKind::Color;
            in.adjustStep = down ? -1 : 1;
        }
        return in;
    }

    // select row with arrow keys
    if (up != down) {
        in.selectionStep = up ? -1 : 1;
    }

    if (pushLeft != pushRight) {
        in.pressedEdge = pushLeft ? rs::Edge::Left : rs::Edge::Right;
    }

    const Vector2 mouseDelta = GetMouseDelta();
    const bool mouseMoved = mouseDelta.x != 0.0f || mouseDelta.y != 0.0f;

    // select row with the mouse when it moves inside the board
    if (!pointerDown && !touching && mouseMoved && insideBoard) {
        in.pointedRow = rowAt(layout, pos.y);
    }

    return in;
}

void reset(App& app) {
    app.game.reset();
    app.pending.reset();
    app.selectedRow = rs::Height - 3;
}

void updateApp(App& app, const InputIntent& input, int64_t nowMs) {
    if (input.reset) {
        reset(app);
        return;
    }

    // Select before starting, so a press grabs the pointed row.
    if (!app.pending) {
        // selection should not go above top row
        const int topRow = app.game.topRow();
        const int bottomRow = rs::Height - 1;

        if (input.selectionStep != 0) {
            app.selectedRow = std::clamp(app.selectedRow + input.selectionStep, topRow, bottomRow);
        }

        if (input.pointedRow) {
            app.selectedRow = std::clamp(*input.pointedRow, topRow, bottomRow);
        }

        const bool onStack = (!input.pointedRow ||              // keyboard input 
                              *input.pointedRow >= topRow) ?    // point to populated row
                              true : false;

        if(input.beginMove && onStack) {
            app.pending = PendingMove{ app.selectedRow, std::nullopt, 0, input.dragOrigin };

            if (input.dragOrigin) {
                app.pending->pressPosition = *input.dragOrigin;
                app.pending->pressedAtMs = nowMs;
                app.pending->pressedEdge = input.pressedEdge;
            }
        }

        // Push the cell with keyboard
        if (input.pressedEdge && !input.beginMove) {
            app.game.pushBlock(app.selectedRow, *input.pressedEdge);
        }
    }

    if (app.pending && input.adjustKind && input.adjustStep != 0) {
        PendingMove& p = *app.pending;

        if (!p.kind) {
            p.kind = input.adjustKind;        // first step picks the axis
        }

        if (*p.kind == *input.adjustKind) {   // other axis is ignored
            p.amount += input.adjustStep;

            if (input.dragOrigin) {
                p.dragOrigin = input.dragOrigin;
            }
        }
    }

    if (app.pending && input.cancelTap) {
        app.pending->tapCancelled = true;
    }

    // Commit the pending move if it's complete
    if (input.commitMove && app.pending) {
        PendingMove& p = *app.pending;

        if (p.kind && p.amount != 0) {
            (void)app.game.applyMove( rs::Move{p.row, *p.kind, p.amount} );
        } else if (!p.kind && !p.tapCancelled && p.pressedEdge && nowMs - p.pressedAtMs < 250) {
            app.game.pushBlock(p.row, *p.pressedEdge);
        }

        app.pending.reset();
    }
}

static void onEvent(App& app, const rs::Event& e) {
    switch (e.kind) {
        case rs::EventKind::RowArrived:
            app.selectedRow = std::max(0, app.selectedRow - 1);
            if (app.pending) {
                app.pending->row = std::max(0, app.pending->row - 1);
            }
            break;
        case rs::EventKind::GameOver:
            reset(app); // for now just restart
            break;
        default: break;
    }
}

void drawApp(const App& app, const Layout& layout) {
    const int font = int(layout.cellSize * 0.6f); // ~60% of a block's height
    const char* msg = "Drag or Shift + arrows\n Release to commit";
    const int tw = MeasureText(msg, font);

    BeginDrawing();
    ClearBackground(RAYWHITE);

#ifndef NDEBUG
    DrawText(TextFormat("phase %d %d ms", int(app.game.phase()), app.game.phaseMs()), 4, 4, 10, RED);
#endif //#ifndef NDEBUG

    DrawText(msg, int(layout.ox + (rs::Width * layout.cellSize - tw) / 2),   // centered over the board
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
    const int64_t nowMs = static_cast<int64_t>(GetTime() * 1000.0);
    int dtMs = static_cast<int>(std::clamp<int64_t>(nowMs - app.lastMs, 0, 50));
#ifndef NDEBUG 
    if (IsKeyDown(KEY_F1)) {
        dtMs *= 10;
    }
#endif // #ifndef NDEBUG   
    app.lastMs = nowMs;

    const Layout layout = computeLayout();
    const InputIntent input = readInput(layout, app.pending);

    updateApp(app, input, nowMs);

    app.game.tick(dtMs);
    for (const rs::Event& e : app.game.events()) {
        onEvent(app, e);
    }
    app.game.clearEvents();

    drawApp(app, layout);
}

int main()
{
    // Static because lifecycle needs to persist across emscripten main loop calls
    static App app{};
    app.game.init(1337);

    InitWindow(400, 825, "ROW SHIFT");
    InitAudioDevice();

    // Web assets are preloaded at /assets; desktop copies them next to the executable.
#if !defined(PLATFORM_WEB)
    ChangeDirectory(GetApplicationDirectory());
#endif
    app.tapSound = LoadSound("assets/tap.wav");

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

    UnloadSound(app.tapSound);
    CloseAudioDevice();
    CloseWindow();
    return 0;
}
