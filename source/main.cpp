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

namespace theme {
    constexpr Color Background  {0x07, 0x09, 0x0d, 0xff};   // window, frame line cuts, digits on a flashing block
    constexpr Color Text        {0xc9, 0xd6, 0xe6, 0xff};   // pushes label, idle row highlight
    constexpr Color MutedText   {0x5d, 0x6b, 0x7e, 0xff};   // rules, nominal alert
    constexpr Color Bright      {0xf2, 0xf6, 0xfb, 0xff};   // score
    constexpr Color Warning     {0xff, 0xd1, 0x66, 0xff};   // warning alert, pending move highlight
    constexpr Color Danger      {0xff, 0x5c, 0x5c, 0xff};   // critical alert, FF junk
    constexpr Color BlockFill   {0x0a, 0x0e, 0x13, 0xff};   // inside a block
    constexpr std::array<Color, rs::Colors> Blocks = {{
        {0x3d, 0xff, 0x8a, 0xff},   // 1 green
        {0xff, 0xd1, 0x66, 0xff},   // 2 yellow
        {0x6f, 0xd3, 0xff, 0xff},   // 3 blue
        {0xff, 0x7e, 0xb6, 0xff},   // 4 pink
        {0xb4, 0x8c, 0xff, 0xff},   // 5 purple
    }};
}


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

// Alert text stucture to write
struct AlertText {
    const char* text = "Nominal";
    Color color = theme::MutedText;
};

// Persistent across frames
struct App {
    rs::Game game;
    int selectedRow = rs::Height - 3;
    std::optional<PendingMove> pending;
    Sound tapSound{};
    int64_t lastMs = 0;
    AlertText alert;
};

// Cell size, board origins and rise in px
struct Layout { float cellSize, ox, oy, rise; };

static Layout computeLayout(const rs::Game& game) {
    constexpr float SideMargin = 1.0f;
    constexpr float TopMargin = 3.25f; // HUD: rules, score, frame labels
    constexpr float BotMargin = 0.25f;

    // calculate cell size and board origins based on screen size
    const float sw = float(GetScreenWidth()), sh = float(GetScreenHeight());
    const float cellSize = std::min(sw / (rs::Width + 2 * SideMargin),
                                    sh / (rs::Height + TopMargin + BotMargin));

    // center the board in the space left after the margins
    return {cellSize,
        (sw - rs::Width * cellSize) / 2,
        (sh - (rs::Height + TopMargin + BotMargin) * cellSize) / 2 + TopMargin * cellSize,
        cellSize * game.riseMs() / game.rowMs()
    };
}

// Pointer travel (in cells) after which a press no longer counts as a tap
constexpr float TapSlop = 0.25f;

// Board row under the pointer, clamped like keyboard selection
static int rowAt(const Layout& layout, float y) {
    return std::clamp(static_cast<int>((y - layout.oy + layout.rise) / layout.cellSize), 0, rs::Height - 1);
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
            layout.oy - layout.rise,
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
    app.alert = {};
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

        // Push the junk cell with keyboard
        if (input.pressedEdge && !input.beginMove) {
            app.game.pushJunkBlock(app.selectedRow, *input.pressedEdge);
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
            app.game.pushJunkBlock(p.row, *p.pressedEdge);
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
        case rs::EventKind::AlertChanged:
            if (e.alert == rs::Alert::Nominal) {
                app.alert.text = "Nominal";
                app.alert.color = theme::MutedText;
            } else if (e.alert == rs::Alert::Warning) {
                app.alert.text = "Warning!";
                app.alert.color = theme::Warning;
            } else if (e.alert == rs::Alert::Critical) {
                app.alert.text = "Critical";
                app.alert.color = theme::Danger;
            }
            break;
        default: break;
    }
}

// The only place that knows bytes vs labels: value 0 shows as "01", junk as "FF", empty as "00"
static const char* laneLabel(uint8_t v) {
    if (v == rs::Junk) return "FF";
    if (v == rs::Empty) return "00";
    static constexpr const char* Labels[rs::Colors] = {"01", "02", "03", "04", "05"};
    return Labels[v];
}

void drawCell(bool flash, const uint8_t val, float x, float y, float size, float alpha = 1.0f){
    const Color col = val == rs::Empty ? theme::MutedText : 
                      val == rs::Junk  ? theme::Danger    : theme::Blocks[val];
    const Rectangle r{x, y, size, size};
    if (val != rs::Empty) {
        if (flash) {                                     // solid while a match blinks
            DrawRectangleRec(r, Fade(col, alpha));
        } else {
            DrawRectangleRec(r, Fade(theme::BlockFill, alpha));
            if (val == rs::Junk) {
                const Color top = Fade(col, 0.65f * alpha);
                const Color bottom = Fade(col, 0.1f * alpha);
                DrawRectangleGradientEx(r, top, bottom, top, bottom);
            } else {
                DrawRectangleRec(r, Fade(col, 0.2f * alpha));    // 20% tint
            }
            DrawRectangleLinesEx(r, 2, Fade(col, alpha));
        }
    }
    // label centered in the block; dark on a flashing block, colored otherwise
    const char* label = laneLabel(val);
    const int fs = int(size * 0.5f);
    const int tw = MeasureText(label, fs);
    DrawText(label, int(x + (size - tw) / 2), int(y + (size - fs) / 2), fs,
             Fade(flash ? theme::Background : col, alpha));
}

void drawApp(const App& app, const Layout& layout) {
    const float cs = layout.cellSize;
    const int font = int(cs * 0.4f); // ~40% of a block's height
    const int ruleFont = int(cs * 0.25f);
    const int scoreFont = int(cs * 0.6f);
    const char* rulesMsg = "Pick a row - up/down arrows\nShift position - shift + <- -> or drag\nShift Color - shift + up/down\nPush junk out - Q/E or tap edge";
    const Vector2 ts = MeasureTextEx(GetFontDefault(), rulesMsg, float(ruleFont), ruleFont / 10.0f);
    const float frameTop = layout.oy - cs;

    // Above the frame, top to bottom: rules, score, then the labels on the frame edge
    const char* scoreMsg = TextFormat("Score: %d", app.game.score());
    const Vector2 ss = MeasureTextEx(GetFontDefault(), scoreMsg, float(scoreFont), scoreFont / 10.0f);
    const float sx = layout.ox + (rs::Width * cs - ss.x) / 2;
    const float sy = frameTop - ss.y - cs * 0.4f;   // clear of the System and Pushes labels
    const float ry = sy - ts.y - cs * 0.15f;

    // flag for periodic matching cells flash
    const bool blinkOn = (app.game.phaseMs() / 60) % 2 == 0; // switches every 60ms

    BeginDrawing();
    ClearBackground(theme::Background);

#ifndef NDEBUG
    DrawText(TextFormat("phase %d %d ms", int(app.game.phase()), app.game.phaseMs()), 4, 4, 10, RED);
#endif //#ifndef NDEBUG
    DrawText(rulesMsg, int(layout.ox + (rs::Width * cs - ts.x) / 2), int(ry), ruleFont, theme::MutedText);
    DrawText(scoreMsg, int(sx), int(sy), scoreFont, theme::Bright);

    BeginScissorMode(int(layout.ox), int(frameTop), int(rs::Width * cs), int((rs::Height + 1) * cs));
    // Draw the board cells
    for (int y = 0; y < rs::Height; ++y) {
        rs::Row row = app.game.row(y);
        if (app.pending && app.pending->row == y && app.pending->kind) {
            row = rs::Game::transformed(row, *app.pending->kind, app.pending->amount);
        }
        for (int x = 0; x < rs::Width; ++x) {
            const bool flash = blinkOn && app.game.phase() == rs::Phase::Clearing && app.game.clearing(y, x);
            const uint8_t val = row.c[x];
            drawCell(flash, val, 
                          layout.ox + x * cs + 2,
                          layout.oy + y * cs + 2 - layout.rise, 
                          cs - 4);
        }
    }
    const rs::Row& next = app.game.nextRow();
    for (int x = 0; x < rs::Width; ++x) {
        const uint8_t val = next.c[x];
        drawCell(false, val, layout.ox + x * cs + 2, 
                      layout.oy + rs::Height * cs + 2 - layout.rise, 
                      cs - 4, 0.35f);
    }

    EndScissorMode();

    // Highlight the selected row
    DrawRectangleLinesEx( {layout.ox, 
                layout.oy + app.selectedRow * cs - layout.rise, 
                rs::Width * cs, cs}, 2, (app.pending ? theme::Warning : theme::Text));
    // Draw the board outline, tinted by the alert level
    DrawRectangleLinesEx( {layout.ox, 
                frameTop, rs::Width * cs, (rs::Height +1) * cs }, 2, app.alert.color);

    // System status label sitting on the top edge of the frame
    const char* alertMsg = TextFormat("System: %s", app.alert.text);
    const Vector2 as = MeasureTextEx(GetFontDefault(), alertMsg, float(font), font / 10.0f);
    const float ax = layout.ox + cs * 0.3f;
    const float ay = frameTop - as.y / 2;
    const float pad = cs * 0.1f;
    DrawRectangleRec({ax - pad, ay, as.x + 2 * pad, as.y}, theme::Background); // cut the line under the text
    DrawText(alertMsg, int(ax), int(ay), font, app.alert.color);

    // Pushes left, on the top edge of the frame, right-aligned
    const char* pushMsg = TextFormat("Pushes: %d", app.game.pushes());
    const Vector2 ps = MeasureTextEx(GetFontDefault(), pushMsg, float(font), font / 10.0f);
    const float px = layout.ox + rs::Width * cs - cs * 0.3f - ps.x;
    const float py = frameTop - ps.y / 2;
    DrawRectangleRec({px - pad, py, ps.x + 2 * pad, ps.y}, theme::Background); // cut the line under the text
    DrawText(pushMsg, int(px), int(py), font, theme::Text);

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
    app.game.tick(dtMs);
    for (const rs::Event& e : app.game.events()) {
        onEvent(app, e);
    }
    app.game.clearEvents();

    const Layout layout = computeLayout(app.game);
    const InputIntent input = readInput(layout, app.pending);

    updateApp(app, input, nowMs);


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
