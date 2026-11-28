#include <algorithm>
#include <cstdint>
#include <optional>
#include <array>
#include <vector>
#include <cmath>
#include <random>
#include <cmath>
#include <cstdio>
#include "core/levels.hpp"
#include "core/tune.hpp"
#include "raylib.h"
#include "rlgl.h"
#if defined(PLATFORM_WEB)
#include <emscripten/emscripten.h>
#include <emscripten/html5.h>
#endif // #if defined(PLATFORM_WEB)
#include "core/game.hpp"

#ifndef GAME_VERSION
#define GAME_VERSION "dev"
#endif // #ifndef GAME_VERSION

namespace theme {
    constexpr Color Background  {0x07, 0x09, 0x0d, 0xff};   // window, frame line cuts, digits on a flashing block
    constexpr Color Text        {0xc9, 0xd6, 0xe6, 0xff};   // pushes label, idle row highlight
    constexpr Color MutedText   {0x5d, 0x6b, 0x7e, 0xff};   // rules, nominal alert
    constexpr Color Bright      {0xf2, 0xf6, 0xfb, 0xff};   // score
    constexpr Color Warning     {0xff, 0xd1, 0x66, 0xff};   // warning alert, pending move highlight
    constexpr Color Danger      {0xff, 0x5c, 0x5c, 0xff};   // critical alert, FF junk
    constexpr Color BlockFill   {0x0a, 0x0e, 0x13, 0xff};   // inside a block
    constexpr Color Button      {0x0b, 0x10, 0x16, 0xff};   // button fill
    constexpr Color Line        {0x1d, 0x26, 0x33, 0xff};   // button hover, dim lines
    constexpr std::array<Color, rs::Colors> Blocks = {{
        {0x3d, 0xff, 0x8a, 0xff},   // 1 green
        {0xff, 0xd1, 0x66, 0xff},   // 2 yellow
        {0x6f, 0xd3, 0xff, 0xff},   // 3 blue
        {0xff, 0x7e, 0xb6, 0xff},   // 4 pink
        {0xb4, 0x8c, 0xff, 0xff},   // 5 purple
    }};
}

// A short message that appears over the board for a brief time
struct Message {
    char text[32] = "";
    char title[16] = "";    // small optional line above the text for "LEVEL X"
    float life = 0.0f;      // 1 when shown, fades to 0
    float size = 0.8f;      // font size in cells
    Color color = theme::Bright;
};

constexpr float MessageFadePerSec = 0.8f;
constexpr float BannerFadePerSec = 0.3f; // level messages stay about 3.3s

// the ghost block that gets pushed and falls off
struct Ghost {
    uint8_t value = 0;
    int dir = 0;                // -1 left, +1 right
    float x0 = 0, x = 0, y = 0; // cells, relative to the board
    float vx = 0, vy = 0;       // cells per second
    float rot = 0, spin = 0;
    float t = 0;
    bool free = false;          // false: sliding with the row, true: falling
};

enum class Screen : uint8_t { Title, Playing, Paused, Over };

struct PendingMove {
    int row;
    std::optional<rs::MoveKind> kind;
    int amount = 0;
    std::optional<Vector2> dragOrigin;
    Vector2 pressPosition{};
    int64_t pressedAtMs = 0;
    std::optional<rs::Edge> pressedEdge{};
    bool tapCancelled = false;
    float dragCells = 0.0f;
    bool waiting = false; // released while the board was busy, applied when ready
};

// Always per frame
struct InputIntent {
    int selectionStep = 0;                  // Idle: -1, 0, +1 up or down
    std::optional<int> pointedRow;          // Idle
    bool beginMove = false;                 // Idle -> Holding
    bool commitMove = false;                // Holding -> Idle
    std::optional<rs::MoveKind> adjustKind; // Holding: Position or Color
    int adjustStep = 0;                     // Signed rotation steps
    std::optional<Vector2> dragOrigin;      // Initial or updated pointer anchor
    std::optional<rs::Edge> pressedEdge;    // Edge that a block was pressed, if any
    bool cancelTap = false;                 // Holding: pointer left the tap threshold
    bool pressPrimary = false;              // Primary button pressed
    bool pressSecondary = false;            // Secondary button pressed
    bool pause = false;                     // pause the game
    std::optional<float> dragCells;         // precise drag offset in cells
};

struct AlertStyle {
    Color color;
};

// Persistent across frames
struct App {
    rs::Game game;
    int selectedRow = rs::Height - 3;
    std::optional<PendingMove> pending;
    struct { Sound move{}, inc{}, push{}, clear{}, gain{}, critical{}, over{}; } sounds;
    int soundsRemaining = 0;
    int soundCooldownMs = 0;
    std::optional<float> clearSoundPitch;
    int64_t lastMs = 0;
    rs::Alert alert;
    Font font{};
    Screen screen = Screen::Title;
    int best = 0;   // best score this session
    std::vector<Ghost> ghosts; // blocks that where pushed out and don't really "exist" in Game
    std::array<float, rs::Height> slide{}; // for easing row movements
    Message message; // the message shown over the board, if any
    Message banner; // level messages
    std::array<Message, 3> waiting{}; // shown one by one after the current message fades
    int waitingCount = 0;
    Music music;
    bool hidden = false; // true when the app is on the background
    bool musicOn = true;
    bool soundOn = true;
    bool won = false;
};

// Cell size, board origins and rise in px
struct Layout {
    float cellSize, ox, oy, rise, frameTop;
    Rectangle frame; // the outlined area, the overflow row plus the 12 board rows
    Rectangle primaryButton; // START on the title, START NEW at game over, CONTINUE on pause
    Rectangle secondaryButton; // START NEW on pause
    Rectangle pauseButton; // Pause button on the HUD
    Rectangle soundButton; // left of pause
    Rectangle musicButton; // left of sound
};


static Layout computeLayout(const rs::Game& game) {
    constexpr float SideMargin = 1.0f;
    constexpr float TopMargin = 2.00f; // HUD: score, frame labels
    constexpr float BotMargin = 0.25f;

    // calculate cell size and board origins based on screen size
    const float sw = float(GetScreenWidth()), sh = float(GetScreenHeight());
    const float cellSize = std::min(sw / (rs::Width + 2 * SideMargin),
                                    sh / (rs::Height + TopMargin + BotMargin));
    const float ox = (sw - rs::Width * cellSize) / 2;
    const float oy = (sh - (rs::Height + TopMargin + BotMargin) * cellSize) / 2 + TopMargin * cellSize;
    const float frameTop = oy - cellSize;
    const Rectangle frame{ox, frameTop, rs::Width * cellSize, (rs::Height + 1) * cellSize};
    const float bw = 4.5f * cellSize;
    const float bh = 0.9f * cellSize;
    const Rectangle primaryButton{ox + (frame.width - bw) / 2, frameTop + 10.0f * cellSize, bw, bh}; // below the rules
    const Rectangle secondaryButton(ox + (frame.width - bw) / 2, frameTop + 11.0f * cellSize, bw, bh);

    // pause button on HUD
    const float hudY = frameTop - 0.6f * cellSize;
    const float pb = 0.7f * cellSize;
    const Rectangle pauseButton(ox + rs::Width * cellSize - pb, hudY - pb / 2, pb, pb);
    const float step = pb + 0.2f * cellSize; // button plus gap
    const Rectangle soundButton{pauseButton.x - step, pauseButton.y, pb, pb};
    const Rectangle musicButton{soundButton.x - step, pauseButton.y, pb, pb};
    // center the board in the space left after the margins
    return {cellSize, ox, oy, cellSize * game.riseMs() / game.rowMs(), frameTop, frame, primaryButton, secondaryButton,
            pauseButton, soundButton, musicButton};
}

static uint32_t randomSeed() {
    std::random_device rd;
    return rd(); // a 0 is fine, rs::Rng turns it into 1
}

// Pointer travel (in cells) after which a press no longer counts as a tap
constexpr float TapSlop = 0.25f;
constexpr float ColorDragCells = 0.7f; // how many cells to change 1 color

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
    // the movement since last step
    const Vector2 delta {
        pos.x - anchor.x,
        pos.y - anchor.y
    };

    const rs::MoveKind kind = pending.kind.value_or(
        std::abs(delta.x) >= std::abs(delta.y) ?
        rs::MoveKind::Position :
        rs::MoveKind::Color
    );

    // track the absolute horizontal offset from the initial press position
    if (kind == rs::MoveKind::Position) {
        in.dragCells = (pos.x - pending.pressPosition.x) / cellSize;
        return;
    }

    // handle vertical drag steps
    const float stepPx = ColorDragCells * cellSize;
    const int steps = - static_cast<int>(delta.y / stepPx);

    if (steps == 0) {
        return;
    }

    anchor.y -= steps * stepPx;
    in.adjustKind = kind;
    in.adjustStep = steps;
    in.dragOrigin = anchor;
}

InputIntent readMenuInput(const Layout& layout) {
    InputIntent in;
    const bool touching = GetTouchPointCount() > 0;
    const Vector2 pos = touching ? GetTouchPosition(0) : GetMousePosition();
    const bool mouseClicked = IsMouseButtonPressed(MOUSE_LEFT_BUTTON);
    in.pressPrimary = IsKeyPressed(KEY_ENTER) ||
                (mouseClicked && CheckCollisionPointRec(pos, layout.primaryButton));

    in.pressSecondary = (mouseClicked && CheckCollisionPointRec(pos, layout.secondaryButton));

    // the HUD button shows play while paused
    in.pause = IsKeyPressed(KEY_P) || IsKeyPressed(KEY_ESCAPE) ||
               (mouseClicked && CheckCollisionPointRec(pos, layout.pauseButton));

    return in;
}

InputIntent readBoardInput(const Layout& layout, const std::optional<PendingMove>& pending) {
    InputIntent in;
    const bool touching = GetTouchPointCount() > 0;
    const Vector2 pos = touching ? GetTouchPosition(0) : GetMousePosition();
    const bool pointerDown = IsMouseButtonDown(MOUSE_LEFT_BUTTON);
    const bool pointerPressed = IsMouseButtonPressed(MOUSE_LEFT_BUTTON);

    bool lostFocus = false;
#if !defined(PLATFORM_WEB)
    lostFocus = !IsWindowFocused(); // only for desktop
#endif

    in.pause = IsKeyPressed(KEY_P) || IsKeyPressed(KEY_ESCAPE) ||
    lostFocus ||
    (pointerPressed && CheckCollisionPointRec(pos, layout.pauseButton));

    if (in.pause) {
        return in;
    }

    const Rectangle board {
            layout.ox,
            layout.oy - layout.rise,
            rs::Width * layout.cellSize,
            rs::Height * layout.cellSize
    };

    const bool insideBoard = CheckCollisionPointRec(pos, board);

    // a released moved is final, only retry the commit until the board is ready
    if (pending && pending->waiting) {
        in.commitMove = true;
        return in;
    }

    // A pointer owned move ignores keyboard input.
    if (pending && pending->dragOrigin) {
        // the release position counts too, so a fast flick isn't a step short
        readDrag(in, *pending, pos, layout.cellSize);
        in.commitMove = !pointerDown;

        const float slop = TapSlop * layout.cellSize;
        in.cancelTap = std::hypot(pos.x - pending->pressPosition.x,
                                  pos.y - pending->pressPosition.y) > slop;

        // choose the axis with the larger movement
        if (in.cancelTap && !pending->kind) {
            const float dx = pos.x - pending->pressPosition.x;
            const float dy = pos.y - pending->pressPosition.y;
            in.adjustKind = std::abs(dx) >= std::abs(dy) ?
                    rs::MoveKind::Position :
                    rs::MoveKind::Color;
        }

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

    const bool up = IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_W);
    const bool down = IsKeyPressed(KEY_DOWN) || IsKeyPressed(KEY_S);
    const bool left = IsKeyPressed(KEY_LEFT) || IsKeyPressed(KEY_A);
    const bool right = IsKeyPressed(KEY_RIGHT) || IsKeyPressed(KEY_D);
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

    // push junk with left and right arrows, thanks Zbynek
    if (left != right) {
        in.pressedEdge = left ? rs::Edge::Left : rs::Edge::Right;
    }

    const Vector2 mouseDelta = GetMouseDelta();
    const bool mouseMoved = mouseDelta.x != 0.0f || mouseDelta.y != 0.0f;

    // select row with the mouse when it moves inside the board
    if (!pointerDown && !touching && mouseMoved && insideBoard) {
        in.pointedRow = rowAt(layout, pos.y);
    }

    return in;
}

static void showMessage(App& app, const char* text, float size = 0.8f, Color color = theme::Bright) {
    std::snprintf(app.message.text, sizeof(app.message.text), "%s", text);
    app.message.life = 1.0f;
    app.message.size = size;
    app.message.color = color;
}

static void queueBanner(App& app, const char* text, float size = 0.8f, Color color = theme::Bright, const char* title = "") {
    Message m;
    std::snprintf(m.text, sizeof(m.text), "%s", text);
    std::snprintf(m.title, sizeof(m.title), "%s", title);
    m.life = 1.0f;
    m.size = size;
    m.color = color;
    if (app.banner.life <= 0.0f) {
        app.banner = m;
    } else if (app.waitingCount < int(app.waiting.size())) {
        app.waiting[app.waitingCount++] = m;
    }
}

static void showLevel(App& app) {
    const int i = app.game.level();
    const auto& msgs = rs::Levels[i].messages;
    queueBanner(app, msgs[0] ? msgs[0] : "", 0.8f, theme::Bright, TextFormat("LEVEL %d", i + 1));
    if (msgs[1]) {
        queueBanner(app, msgs[1]);
    }
}

static void startRun(App& app) {
    app.game.init(randomSeed());
    app.pending.reset();
    app.selectedRow = rs::Height - 3;
    app.alert = rs::Alert::Nominal;
    app.soundCooldownMs = 0;
    app.soundsRemaining = 0;
    app.ghosts.clear();
    app.clearSoundPitch.reset();
    app.slide.fill(0.0f);
    app.message = {};
    app.waitingCount = 0;
    app.won = false;
    app.banner = {};
    showLevel(app);
}

static void pauseRun(App& app) {
    // clear pending drag
    if (app.pending && app.pending->dragOrigin &&
        app.pending->kind == rs::MoveKind::Position) {
        app.slide[app.pending->row] += app.pending->dragCells;
    }
    app.pending.reset();
    app.screen = Screen::Paused;
}

static void updateMusic(App& app) {
    const bool play = !app.hidden && app.musicOn;
    if(play && !IsMusicStreamPlaying(app.music)) {
        ResumeMusicStream(app.music);
    } else if (!play && IsMusicStreamPlaying(app.music)) {
        PauseMusicStream(app.music);
    }
}

// M / N or the HUD buttons, on every screen
static void updateAudioToggles(App& app, const Layout& layout) {
    const bool touching = GetTouchPointCount() > 0;
    const Vector2 pos = touching ? GetTouchPosition(0) : GetMousePosition();
    const bool clicked = IsMouseButtonPressed(MOUSE_LEFT_BUTTON);
    if (IsKeyPressed(KEY_M) || (clicked && CheckCollisionPointRec(pos, layout.musicButton))) {
        app.musicOn = !app.musicOn;
    }
    if (IsKeyPressed(KEY_N) || (clicked && CheckCollisionPointRec(pos, layout.soundButton))) {
        app.soundOn = !app.soundOn;
    }
}

// wrapper to ensure sounds are toggled
static void playSound(const App& app, const Sound& s) {
    if (app.soundOn) {
        PlaySound(s);
    }
}

void updateMenu(App& app, const InputIntent& input) {
    if (app.screen == Screen::Paused) {
        if (input.pressPrimary || input.pause) {
            app.screen = Screen::Playing; // CONTINUE
        } else if (input.pressSecondary) {
            app.best = std::max(app.best, app.game.score());
            startRun(app);
            app.screen = Screen::Playing; // START NEW
        }
        return;
    }

    if (input.pressPrimary) {
        startRun(app);
        app.screen = Screen::Playing;
    }
}

void updatePlaying(App& app, const InputIntent& input, int64_t nowMs) {
    if (input.pause) {
        pauseRun(app);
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

        // start a new move only if the board has settled (no clears or falls in progress)
        if(input.beginMove && onStack && app.game.phase() == rs::Phase::Play) {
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

    // set kind even if the step is 0
    if (app.pending && input.adjustKind) {
        PendingMove& p = *app.pending;

        if (!p.kind) {
            p.kind = input.adjustKind;        // first step picks the axis
        }

        if (*p.kind == *input.adjustKind) {   // other axis is ignored
            p.amount += input.adjustStep;
            // keyboard rotation start one step back and ease in
            if (*p.kind == rs::MoveKind::Position && !input.dragOrigin) {
                app.slide[p.row] -= input.adjustStep;
            }

            if (input.dragOrigin) {
                p.dragOrigin = input.dragOrigin;
            }
        }
    }

    // save the absolute drag offset
    if (app.pending && input.dragCells &&
        app.pending->kind == rs::MoveKind::Position) {
        app.pending->dragCells = *input.dragCells;
        app.pending->amount = static_cast<int>(std::lround(*input.dragCells));
    }

    if (app.pending && input.cancelTap) {
        app.pending->tapCancelled = true;
    }

    // Commit the pending move if it's complete
    if (input.commitMove && app.pending) {
        PendingMove& p = *app.pending;
        // the board got busy while the move was held (a new row arrived and made a match)
        if (p.kind && p.amount != 0 && app.game.phase() != rs::Phase::Play) {
            p.waiting = true;
            return;
        }
        bool moved = false;

        if (p.kind && p.amount != 0) {
            moved = app.game.applyMove( rs::Move{p.row, *p.kind, p.amount} );
            const int MoveSoundGapMs = 120;
            if (moved) {
                playSound(app, *p.kind == rs::MoveKind::Position ? app.sounds.move : app.sounds.inc);
                // wait before you play any other sound
                app.soundCooldownMs = std::max(app.soundCooldownMs, MoveSoundGapMs);
            }
        } else if (!p.kind && !p.tapCancelled && p.pressedEdge && nowMs - p.pressedAtMs < 250) {
            app.game.pushJunkBlock(p.row, *p.pressedEdge);
        }

        if (p.dragOrigin && p.kind == rs::MoveKind::Position) {
            if (moved) {
                // the row roated by amount, only leftover eases
                app.slide[p.row] += p.dragCells - float(p.amount);
            } else {
                // nothing rotated, ease back the short way
                app.slide[p.row] += std::remainder(p.dragCells, float(rs::Width));
            }
        }

        app.pending.reset();
    }
}

static AlertStyle alertStyle(rs::Alert a) {
    switch (a) {
    case rs::Alert::Nominal: return {theme::MutedText};
    case rs::Alert::Warning: return { theme::Warning};
    case rs::Alert::Critical: return { theme::Danger};
    }
    return {theme::MutedText}; // not reached
}

static void onEvent(App& app, const rs::Event& e) {
    switch (e.kind) {
        case rs::EventKind::RowArrived:
            for (int y = 0; y < rs::Height - 1; ++y) {
                app.slide[y] = app.slide[y + 1];
            }
            app.slide.back() = 0.0f;
            app.selectedRow = std::max(0, app.selectedRow - 1);
            if (app.pending) {
                app.pending->row = std::max(0, app.pending->row - 1);
            }
            // update ghosts blocks so that the don't jump down
            for (Ghost& g : app.ghosts) {
                g.y -= 1;
            }
            break;
        case rs::EventKind::GameOver:
            playSound(app, app.sounds.over);
            app.best = std::max(app.best, app.game.score());
            app.pending.reset();
            app.screen = Screen::Over;
            break;
        case rs::EventKind::AlertChanged:
            app.alert = e.alert;
            if (app.alert == rs::Alert::Critical) {
                playSound(app, app.sounds.critical);
                queueBanner(app, "CRITICAL!", 1, theme::Danger);
            }
            break;
        case rs::EventKind::PushGained:
            app.soundsRemaining += e.pushes;
            showMessage(app, TextFormat("%d = +%d PUSH", e.cells, e.pushes), 0.8, theme::Warning);
            break;
        case rs::EventKind::Cleared:
            app.clearSoundPitch = 1.0f + 0.12f * (e.chain - 1);
            ++app.soundsRemaining;
            if (e.chain > 1) {
                showMessage(app, TextFormat("CHAIN x%d", e.chain));
            }
            break;
        case rs::EventKind::NotJunk:
            showMessage(app, "CAN PUSH ONLY FF");
            break;
        case rs::EventKind::NoPushes:
            showMessage(app, "NO PUSHES LEFT");
            break;
        case rs::EventKind::JunkOut:
            showMessage(app, "+255");
            playSound(app, app.sounds.push);
            if (const auto push = app.game.push()) {
                Ghost g;
                g.value = rs::Junk;
                g.dir = (push->edge == rs::Edge::Left) ? -1 : 1;
                g.x = g.x0 = (push->edge == rs::Edge::Left) ? 0.0f : float(rs::Width - 1);
                g.y = float(push->row);
                g.spin = float(g.dir * GetRandomValue(90, 180)); // degrees per second, tips away from the board
                app.ghosts.push_back(g);
            }
            break;
        case rs::EventKind::LevelUp:
            showLevel(app);
            break;
        case rs::EventKind::Won:
            playSound(app, app.sounds.gain);
            app.won = true;
            app.best = std::max(app.best, app.game.score());
            app.pending.reset();
            app.screen = Screen::Over;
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

static void text(const Font& f, const char* s, Vector2 anchor, float alignX, float size, Color c){
    const Vector2 m = MeasureTextEx(f, s, size, 0.0f);
    DrawTextEx(f, s, {anchor.x - m.x * alignX, anchor.y - m.y / 2}, size, 0.0f, c);
}

static void textCentered(const Font& f, const char* s, Vector2 center, float size, Color c) {
    text(f, s, center, 0.5f, size, c);
}

// The size, at most 'size', at which s fits in maxWidth.
// With 0 spacing, text width grows linearly with size, so one measurement is enough
static float fitSize(const Font& f, const char* s, float size, float maxWidth) {
    const float w = MeasureTextEx(f, s, size, 0.0f).x;
    return w > maxWidth ? size * maxWidth / w : size;
}

// label includes its trailing space, e.g. "SCORE "
static void stat(const Font& f, const char* label, int value, Vector2 at, float alignX, float size, float maxW) {
    const char* num = TextFormat("%d", value);
    const char* all = TextFormat("%s%s", label, num);
    size = fitSize(f, all, size, maxW);
    const float x = at.x - MeasureTextEx(f, all, size, 0).x * alignX;   // left edge of the whole text
    text(f, label, {x, at.y}, 0.0f, size, theme::MutedText);
    text(f, num, {x + MeasureTextEx(f, label, size, 0).x, at.y}, 0.0f, size, theme::Bright);
}

static void drawButton(const Font& f, Rectangle r, const char* label) {
    const bool hover = CheckCollisionPointRec(GetMousePosition(), r);
    DrawRectangleRec(r, hover ? theme::Line : theme::Button);
    DrawRectangleLinesEx(r, 2, theme::Blocks[0]);
    textCentered(f, label, {r.x + r.width / 2, r.y + r.height / 2}, r.height * 0.5f, theme::Blocks[0]);
}

void drawCell(const Font& f, bool flash, const uint8_t val, float x, float y, float size, float alpha = 1.0f){
    // do not draw empty cells
    if (val == rs::Empty) {
        return;
    }
    const Color col = val == rs::Junk  ? theme::Danger : theme::Blocks[val];
    // 2 px at a 50 px cell, scaled with the cell, never under 1 px
    // used for clearance around blocks and border witdh
    const float thickness = std::max(1.0f, std::round(2 * (size / 50.0f)));

    const Rectangle r{x + thickness, y + thickness, size - 2 * thickness, size - 2 * thickness};
    if (flash) {    // solid while a match blinks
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
        DrawRectangleLinesEx(r, thickness, Fade(col, alpha));
    }
    // label centered in the block; dark on a flashing block, colored otherwise
    const char* label = laneLabel(val);
    const Vector2 c{x + size / 2, y + size / 2};
    textCentered(f, label, c, size * 0.5f, Fade(flash ? theme::Background : col, alpha));
}

// easing for row shifting drawing
static float easeInOutCubic(float p) {
    return p < 0.5f ? 4 * p * p * p : 1 - std::pow(-2 * p + 2, 3.0f) / 2;
}

static float fallOffset(const rs::Game& g, int x, int y) {
    if (g.phase() != rs::Phase::Falling) {
        return 0.0f;
    }
    const float t = g.phaseMs() / 1000.0f;
    // acceleration in rows / s ^ 2
    return std::max(0.0f, float(g.drop(y, x)) - rs::tune::HalfFallAccel * t * t);
}


// draw shifted cells in either direction. A block leaving one side reappears on the other
static void drawRowShifted(const App& app, const Layout& l, int y, const rs::Row& row, float shift) {
    for (int x = 0; x < rs::Width; ++x) {
        // a falling block keeps the slide of the row it fell from
        const int drop = app.game.phase() == rs::Phase::Falling ? app.game.drop(y, x) : 0;
        const float cellShift = drop > 0 ? app.slide[y - drop] : shift;
        float u = std::fmod(x + cellShift, float(rs::Width));
        if (u < 0) {
            u += rs::Width;
        }

        const bool flash = app.game.phase() == rs::Phase::Clearing &&
                           (app.game.phaseMs() / 60) % 2 == 0 &&
                           app.game.clearing(y, x);
        const float cs = l.cellSize;
        const float px = l.ox + u * cs;
        const float py = l.oy + (y - fallOffset(app.game, x, y)) * cs - l.rise;

        drawCell(app.font, flash, row.c[x], px, py, cs);
        if (u > rs::Width - 1) {
            drawCell(app.font, flash, row.c[x], px - rs::Width * cs, py, cs);
        }
    }
}


constexpr float KeyLabelScale = 0.65f; // label size relative to key height

// at least square, wider for long labels like SHIFT
static float keycapWidth(const Font& f, const char* label, float h) {
    return std::max(h, MeasureTextEx(f, label, h * KeyLabelScale, 0).x + h * 0.5f);
}

// returns the right edge
static float keycap(const Font& f, const char* label, float x, float cy, float h) {
    const float w = keycapWidth(f, label, h);
    const Rectangle r{x, cy - h / 2, w, h};
    DrawRectangleRec(r, theme::Button);
    DrawRectangleLinesEx(r, 1, theme::MutedText);
    textCentered(f, label, {x + w / 2, cy}, h * KeyLabelScale, theme::Bright);
    return x + w;
}

enum class PieceKind : uint8_t { None, Words, Key, Block, Points };

struct Piece {
    PieceKind kind = PieceKind::None;
    const char* s = "";        // text or key label
    Color c = theme::Text;
    uint8_t block = 0;         // block value, rs::Junk or Cycling
    const char* alt = nullptr; // key label alternative, WASD for arrows
};

// not a real value, changes every second
constexpr uint8_t Cycling = 0xF0;

constexpr Piece Words(const char* s, Color c = theme::Text) { return {PieceKind::Words, s, c}; }
constexpr Piece Key(const char* s, const char * alt = nullptr)  { return {PieceKind::Key, s, theme::Text, 0, alt}; }
constexpr Piece Block(uint8_t v)    { return {PieceKind::Block, "", theme::Text, v}; }
constexpr Piece Points{PieceKind::Points}; // score of the cycling blocks

struct RuleLine {
    std::array<Piece, 5> left{};
    std::array<Piece, 2> right{};   // starts at the second column
};

// gold = pushes, bright = points, red block = FF
static constexpr RuleLine Rules[] = {
    {{Block(Cycling), Block(Cycling), Block(Cycling), Words(" MATCH 3: "), Points}},
    {{Words("MATCH 4/7/10: "), Words("+1/+2/+3 PUSH", theme::Warning)}},
    {{Block(rs::Junk), Words(" NEVER MATCHES")}},
    {{Words("PUSH", theme::Warning), Words(" IT OUT: "), Words("+255", theme::Bright)}},
    {},
    {{Key("↑", "W"), Key("↓", "S")},              {Words("PICK ROW")}},
    {{Key("SHIFT"), Key("←", "A"), Key("→", "D")}, {Words("ROTATE")}},
    {{Key("SHIFT"), Key("↑", "W"), Key("↓", "S")}, {Block(Cycling)}},
    {{Key("←", "A"), Key("→", "D")},              {Words("PUSH ", theme::Warning), Block(rs::Junk)}},
    {{},                                {Words("OFF AN EDGE")}},
    {{Words("OR DRAG ROWS, TAP EDGES", theme::MutedText)}},
};

// returns where the next piece starts, draw = false only measures
static float drawPiece(const Font& f, const Piece& p, float x, float cy, float size, float h, uint8_t v,
                       bool draw = true) {
    switch (p.kind) {
    case PieceKind::None:
        return x;
    case PieceKind::Words:
        if (draw) text(f, p.s, {x, cy}, 0.0f, size, p.c);
        return x + MeasureTextEx(f, p.s, size, 0).x;
    case PieceKind::Key:
        if (draw) keycap(f, p.s, x, cy, h);
        return x + keycapWidth(f, p.s, h) + h * 0.15f;
    case PieceKind::Block:
        if (draw) drawCell(f, false, p.block == Cycling ? v : p.block, x, cy - h / 2, h);
        return x + h;
    case PieceKind::Points: {
        const char* s = TextFormat("+%d", 3 * rs::tune::PointsPerCell[v]);
        if (draw) text(f, s, {x, cy}, 0.0f, size, theme::Bright);
        return x + MeasureTextEx(f, s, size, 0).x;
    }
    }
    return x;
}

// measured with the highest points so the panel doesn't move when they change
static float lineWidth(const Font& f, const RuleLine& line, float size, float h, float column) {
    const uint8_t highest = rs::Colors - 1;
    float w = 0;
    for (const Piece& p : line.left) w = drawPiece(f, p, w, 0, size, h, highest, false);
    if (line.right[0].kind != PieceKind::None) {
        float r = column;
        for (const Piece& p : line.right) r = drawPiece(f, p, r, 0, size, h, highest, false);
        w = std::max(w, r);
    }
    return w;
}

// sizes in cells, START sits right below (move it if lines are added)
static void drawRules(const Font& f, float midX, float top, float cs, int64_t nowMs) {
    const float lineH  = 0.6f * cs;
    const float h      = 0.5f * cs;    // keys and blocks
    const float size   = 0.32f * cs;
    const float column = 2.6f * cs;
    const uint8_t v = uint8_t((nowMs / 1000) % rs::Colors); // rotate block colors every 1s
    const bool wasd = (nowMs / 2000) % 2 == 1; // alternate WASD and arrows every 2s

    // center the whole panel on its widest line
    float widest = 0;
    for (const RuleLine& line : Rules) {
        widest = std::max(widest, lineWidth(f, line, size, h, column));
    }
    const float x = midX - widest / 2;

    float cy = top + lineH / 2;
    for (const RuleLine& line : Rules) {
        float px = x;
        for (Piece p : line.left) {
            if (wasd && p.alt) {
                p.s = p.alt;
            }
            px = drawPiece(f, p, px, cy, size, h, v);
        }
        px = x + column;
        for (const Piece& p : line.right) px = drawPiece(f, p, px, cy, size, h, v);
        cy += lineH;
    }
}

static void drawOverlay(const App& app, const Layout& layout, int64_t nowMs) {
    const Rectangle& fr = layout.frame;
    const float cs = layout.cellSize;
    const float midX = fr.x + fr.width / 2;
    const float maxW = fr.width - cs;
    DrawRectangleRec(fr, Fade(theme::Background, 0.85f));

    const char* buttonText = nullptr;
    if (app.screen == Screen::Title) {
        textCentered(app.font, "ROW SHIFT", {midX, fr.y + 2.0f * cs},
                    fitSize(app.font, "ROW SHIFT", 0.9f * cs, maxW), theme::Bright);
        buttonText = "START";
    } else if (app.screen == Screen::Over) {
        const char* msg = app.won ? "YOU WIN" : "STACK OVERFLOW";
        const Color col = app.won ? theme::Blocks[0] : theme::Danger;
        textCentered(app.font, msg, {midX, fr.y + 2.0f * cs},
                    fitSize(app.font, msg, 0.9f * cs, maxW), col);
        stat(app.font, "BEST ", app.best, {midX, fr.y + 2.6f * cs}, 0.5f, 0.4f * cs, maxW);

        buttonText = "START NEW";
    } else if (app.screen == Screen::Paused) {
        textCentered(app.font, "BREAKPOINT", {midX, fr.y + 2.0f * cs},
                    fitSize(app.font, "BREAKPOINT", 0.9f * cs, maxW), theme::Bright);
        textCentered(app.font, "EXECUTION HALTED", {midX, fr.y + 2.6f * cs},
                    fitSize(app.font, "EXECUTION HALTED", 0.4f * cs, maxW), theme::MutedText);

        // Draw the button
        drawButton(app.font, layout.secondaryButton, "START NEW");

        buttonText = "CONTINUE";
    }

    drawRules(app.font, midX, fr.y + 3.0f * cs, cs, nowMs);

    // Draw the button
    drawButton(app.font, layout.primaryButton, buttonText);

    // Draw the version at the bottom right
    text(app.font, GAME_VERSION,
        {fr.x + fr.width - 0.2f * cs, fr.y + fr.height - 0.3f * cs},
        1.0f, fitSize(app.font, GAME_VERSION, 0.3f * cs, maxW),
        theme::MutedText);
}

// hover fill and outline shared by the HUD buttons
static void drawHudButtonFrame(Rectangle r) {
    if (CheckCollisionPointRec(GetMousePosition(), r)) {
        DrawRectangleRec(r, theme::Line);
    }
    DrawRectangleLinesEx(r, 2, theme::MutedText);
}

static void drawPauseButton(Rectangle r) {
    drawHudButtonFrame(r);
    const float bw = r.width * 0.16f;
    const float bh = r.height * 0.45f;
    const float top = r.y + (r.height - bh) / 2;
    DrawRectangleRec({r.x + r.width * 0.30f, top, bw, bh}, theme::Text);
    DrawRectangleRec({r.x + r.width * 0.54f, top, bw, bh}, theme::Text);
}

static void drawPlayButton(Rectangle r) {
    drawHudButtonFrame(r);
    const Vector2 top{r.x + r.width * 0.36f, r.y + r.height * 0.27f};
    const Vector2 bottom{r.x + r.width * 0.36f, r.y + r.height * 0.73f};
    const Vector2 tip{r.x + r.width * 0.70f, r.y + r.height * 0.50f};
    DrawTriangle(top, bottom, tip, theme::Text);   // counter-clockwise
}

static Color toggleColor(bool on) {
    return on ? theme::Text : Fade(theme::MutedText, 0.6f);
}

static void drawMusicButton(const Font& f, Rectangle r, bool on) {
    drawHudButtonFrame(r);
    textCentered(f, "\xE2\x99\xAB", {r.x + r.width / 2, r.y + r.height / 2}, r.height * 0.7f, toggleColor(on));
}

// a box and a cone
static void drawSoundButton(Rectangle r, bool on) {
    drawHudButtonFrame(r);
    const Color c = toggleColor(on);
    auto at = [&](float x, float y) { return Vector2{r.x + r.width * x, r.y + r.height * y}; };
    DrawRectangleRec({r.x + r.width * 0.24f, r.y + r.height * 0.38f, r.width * 0.16f, r.height * 0.24f}, c);
    DrawTriangle(at(0.30f, 0.50f), at(0.66f, 0.80f), at(0.66f, 0.20f), c);   // counter-clockwise
}

void drawHud(const App& app, const Layout& layout) {
    const float cs = layout.cellSize;
    const float y = layout.frameTop - 0.6f * cs;   // line center
    const float size = 0.45f * cs;
    const float scoreMaxW = layout.musicButton.x - 0.2f * cs - layout.ox;
    stat(app.font, "SCORE ", app.game.score(), {layout.ox, y}, 0.0f, size, scoreMaxW);

    drawMusicButton(app.font, layout.musicButton, app.musicOn);
    drawSoundButton(layout.soundButton, app.soundOn);
    if (app.screen == Screen::Playing) {
        drawPauseButton(layout.pauseButton);
    } else if (app.screen == Screen::Paused) {
        drawPlayButton(layout.pauseButton);
    }
}

void drawGhosts(const App& app, const Layout& layout) {
    const float cs = layout.cellSize;
    for (const Ghost& g : app.ghosts) {
        const float cx = layout.ox + (g.x + 0.5f) * cs; // ghost center, px
        const float cy = layout.oy + (g.y + 0.5f) * cs - layout.rise;
        rlPushMatrix(); // save the current origin
        rlTranslatef(cx, cy, 0); // move origin to ghost center
        rlRotatef(g.rot, 0, 0, 1); // rotate around it
        drawCell(app.font, false, g.value, -cs / 2, -cs / 2, cs); // draw centered on the origin
        rlPopMatrix(); // restore the old origin
    }
}

// draws empty labels on the background that rise but don't fall or slide
void drawEmptyBoard(const App& app, const Layout& layout) {
    const float cs = layout.cellSize;
    for (int x = 0; x < rs::Width; ++x) {
        // start from -1 because the board height is one cell higher
        for (int y = -1; y < rs::Height; ++y) {
            const Vector2 c{(layout.ox + x * cs) + cs / 2, layout.oy + y * cs - layout.rise + cs / 2};
            textCentered(app.font, laneLabel(rs::Empty), c, cs * 0.5f, Fade(theme::MutedText, 0.35f));
        }
    }
}

void drawBoard(const App& app, const Layout& layout, int64_t nowMs) {
    const float cs = layout.cellSize;
    BeginScissorMode(int(layout.ox), int(layout.frameTop), int(rs::Width * cs), int((rs::Height + 1) * cs));
    drawEmptyBoard(app, layout);
    // Draw the board cells
    const std::optional<rs::Push> push = app.game.push();
    for (int y = 0; y < rs::Height; ++y) {
        float shift = app.slide[y];
        rs::Row row = app.game.row(y);

        if (push && y == push->row) {
            const int dir = (push->edge == rs::Edge::Left) ? -1 : 1;
            const float p = std::min(1.0f, app.game.phaseMs() / float(rs::tune::PushMs));
            shift += -dir * (1 - easeInOutCubic(p));
        } else if (app.pending && app.pending->row == y && app.pending->kind) {
            if (*app.pending->kind == rs::MoveKind::Position) {
                shift += app.pending->dragOrigin ? app.pending->dragCells : float(app.pending->amount);
            } else { // color shift
                row = rs::Game::transformed(row, *app.pending->kind, app.pending->amount);
            }
        }

        drawRowShifted(app, layout, y, row, shift);
    }
    const rs::Row& next = app.game.nextRow();
    for (int x = 0; x < rs::Width; ++x) {
        const uint8_t val = next.c[x];
        drawCell(app.font, false, val, layout.ox + x * cs,
                      layout.oy + rs::Height * cs - layout.rise,
                      cs, 0.35f);
    }

    EndScissorMode();

    // draw any pushed Junk blocks that have disappeared from the game board
    drawGhosts(app, layout);

    // gradualy pulse a red tint on the two top rows if blocks are high
    if (app.game.topRow() <= 1) {
        // ~ 1.3 pulses a second
        const float a = 0.08f + 0.06f * float(std::sin(double(nowMs) / 120));
        DrawRectangleRec({layout.ox, layout.frameTop, rs::Width * cs, 2 * cs}, Fade(theme::Danger, a));
    }

    // Highlight the selected row
    const Color selCol = app.pending ? theme::Warning : theme::Text;
    const float rowY = layout.oy + app.selectedRow * cs - layout.rise;
    DrawRectangleRec({layout.ox, rowY, rs::Width * cs, cs}, Fade(selCol, 0.10f));
    // Draw arrows around the hightlighted row
    if (app.screen == Screen::Playing) {
        const float cy = rowY + cs / 2, s = cs * 0.2f;
        const float lx = layout.ox - cs * 0.15f;                  // tip of the left marker
        const float rx = layout.ox + rs::Width * cs + cs * 0.15f; // tip of the right marker
        DrawTriangle({lx, cy}, {lx - s, cy - s}, {lx - s, cy + s}, selCol);   // ▶ on the left
        DrawTriangle({rx, cy}, {rx + s, cy + s}, {rx + s, cy - s}, selCol);   // ◀ on the right
    }
}

static void frameLabel(const Font& f, const char* s, Vector2 anchor, float alignX, float size, Color c, float pad) {
    const Vector2 m = MeasureTextEx(f, s, size, 0.0f);
    DrawRectangleRec({anchor.x - m.x * alignX - pad, anchor.y - m.y / 2,
                    m.x + 2 * pad, m.y},
                    theme::Background);
    text(f, s, anchor, alignX, size, c);
}

void drawFrame(const App& app, const Layout& layout, int64_t nowMs) {
    const float cs = layout.cellSize;
    const float size = cs * 0.4f; // ~40% of a block's height
    const float pad = cs * 0.1f;

    // Draw the board outline, tinted by the alert level
    const bool dimNow = app.alert == rs::Alert::Critical && (nowMs / 500) % 2 == 1;
    DrawRectangleLinesEx(layout.frame, 2, dimNow ? theme::Line : alertStyle(app.alert).color);

    // System status label sitting on the top edge of the frame
    if (!dimNow) {
        frameLabel(app.font, TextFormat("LV%d ROW %d", app.game.level() + 1, app.game.rowNumber()), {layout.ox + cs * 0.3f, layout.frameTop}, 0.0f, size, alertStyle(app.alert).color, pad);
    }

    // Pushes left, on the top edge of the frame, right-aligned
    const char* pushMsg = TextFormat("PUSHES %d", app.game.pushes());
    frameLabel(app.font, pushMsg, {layout.ox + rs::Width * cs - cs * 0.3f, layout.frameTop}, 1.0f, size, theme::Warning, pad);

    // hold bar
    if (app.screen == Screen::Playing) {
        const Rectangle& fr = layout.frame;
        const float h = std::max(2.0f, std::round(cs * 0.08f)); // 4 px at 50px cell
        const float w = fr.width * app.game.holdMs() / rs::tune::HoldMaxMs;
        DrawRectangleRec({fr.x, fr.y + fr.height - h, w, h}, Fade(theme::Blocks[2], 0.85f));
    }
}

// heightFrac: where the message sits, as a share of the board height from the top
static void drawMessage(const App& app, const Message& m, const Layout& layout, float heightFrac) {
    if (m.life <= 0.0f) {
        return;
    }
    const float cs = layout.cellSize;
    const float boardW = rs::Width * cs;
    const float alpha = std::min(1.0f, m.life * 2); // solif first half, then fades
    const float size = fitSize(app.font, m.text, m.size * cs, boardW * 0.9f);
    const Vector2 c{
        layout.ox + boardW / 2,
        layout.oy + rs::Height * cs * heightFrac - (1 - m.life) * 0.8f * cs // rises 0.8 cells as it fades
    };
    textCentered(app.font, m.text, c, size, Fade(m.color, alpha));
    if (m.title[0] != '\0') {
        const float titleSize = 1.0f * cs; // fixed size, so that it doesn't shrink with a long message
        textCentered(app.font, m.title, {c.x, c.y - (size + titleSize) * 0.65f}, titleSize, Fade(theme::Text, alpha));
    }
}

void drawApp(const App& app, const Layout& layout, int64_t nowMs) {
    BeginDrawing();
    ClearBackground(theme::Background);
    drawHud(app, layout);
    drawBoard(app, layout, nowMs);
    drawMessage(app, app.banner, layout, 0.2f);
    drawMessage(app, app.message, layout, 0.4f);
    if (app.screen != Screen::Playing) {
        drawOverlay(app, layout, nowMs);
    }
    drawFrame(app, layout, nowMs);
#ifndef NDEBUG
    DrawText(TextFormat("phase %d %d ms", int(app.game.phase()), app.game.phaseMs()), 4, 4, 10, RED);
#endif //#ifndef NDEBUG
    EndDrawing();
}

// plays a sound for each clear and PUSH gained with some delay inbetween
static void updateQueuedSounds(App& app, int dtMs) {
    app.soundCooldownMs = std::max(0, app.soundCooldownMs - dtMs);

    if (app.soundsRemaining > 0 && app.soundCooldownMs == 0) {
        if (app.clearSoundPitch) {
            SetSoundPitch(app.sounds.clear, *app.clearSoundPitch);
            playSound(app, app.sounds.clear);
            app.clearSoundPitch.reset();
        } else {
            playSound(app, app.sounds.gain);
        }
        --app.soundsRemaining;
        const int delayMs = 120;
        app.soundCooldownMs = delayMs;
    }
}

static void updateGhosts(App& app, float dt) {
    for (Ghost& g : app.ghosts) {
        g.t += dt;
        if (!g.free) {
            // slide with the row
            const float p = std::min(1.0f, g.t / (rs::tune::PushMs / 1000.0f));
            g.x = g.x0 + g.dir * easeInOutCubic(p);
            if (p >= 1) {
                g.free = true;
                g.vx = g.dir * 0.2f;
                g.vy = -3.0f; // small hop over the edge
            }
        } else {
            // falling off the side
            g.vy += 2 * rs::tune::HalfFallAccel * dt;
            g.x += g.vx * dt;
            g.y += g.vy * dt;
            g.rot += g.spin *dt;
        }
    }
    std::erase_if(app.ghosts, [](const Ghost& g) { return g.y > rs::Height + 3; });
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
#if !defined(PLATFORM_WEB)
    app.hidden = !IsWindowFocused();
#endif //#if !defined(PLATFORM_WEB)
    app.lastMs = nowMs;
    if (app.screen == Screen::Playing) {
        app.game.tick(dtMs);
    }
    for (const rs::Event& e : app.game.events()) {
        onEvent(app, e);
    }
    app.game.clearEvents();

    const Layout layout = computeLayout(app.game);
    updateAudioToggles(app, layout);
    switch (app.screen) {
        case Screen::Title:
        case Screen::Paused:
        case Screen::Over: {
            const InputIntent input = readMenuInput(layout);
            updateMenu(app, input);
            break;
        }
        case Screen::Playing: {
            updateQueuedSounds(app, dtMs);
            updateGhosts(app, dtMs / 1000.0f);
            // update message
            app.message.life = std::max(0.0f, app.message.life - MessageFadePerSec * dtMs / 1000.0f);
            app.banner.life = std::max(0.0f, app.banner.life - BannerFadePerSec * dtMs / 1000.0f);
            if (app.banner.life <= 0.0f && app.waitingCount > 0) {
                app.banner = app.waiting[0];
                for (int i = 1; i < app.waitingCount; ++i) {
                    app.waiting[i - 1] = app.waiting[i];
                }
                --app.waitingCount;
            }

            // updated slide
            const float dt = dtMs / 1000.0f;
            for (int y = 0; y < rs::Height; ++y) {
                if (app.pending && app.pending->dragOrigin && app.pending->row == y) {
                    continue;
                }
                float& s = app.slide[y];
                // keeps 0.05% per second
                s *= std::pow(0.0005f, dt);
                // when close enough snap to 0
                if (std::abs(s) < 0.01f) {
                    s = 0.0f;
                }
            }
            const InputIntent input = readBoardInput(layout, app.pending);
            updatePlaying(app, input, nowMs);
            break;
        }
    }
    drawApp(app, layout, nowMs);
    updateMusic(app);
    UpdateMusicStream(app.music);
}

static Sound loadSound(const char* path) {
    const Sound s = LoadSound(path);
    if (!IsSoundValid(s)) {
        TraceLog(LOG_WARNING, "sound missing: %s", path);
    }
    return s;
}

static Music loadMusic(const char* path) {
    const Music m = LoadMusicStream(path);
    if (!IsMusicValid(m)) {
        TraceLog(LOG_WARNING, "music missing: %s", path);
    }
    return m;
}

#if defined(PLATFORM_WEB)
// keep consistent behavior with desktop
bool visibilityCallback(int /*eventType*/, const EmscriptenVisibilityChangeEvent* e, void* userData) {
    auto& app = *static_cast<App*>(userData);
    app.hidden = e->hidden;
    updateMusic(app); // don't wait for the next frame, the browser can do what it wants
    if (app.screen == Screen::Playing && e->hidden) {
        pauseRun(app);
    }
    return false;
}
#endif

int main()
{
    // Static because lifecycle needs to persist across emscripten main loop calls
    static App app{};
    startRun(app);

#if !defined(PLATFORM_WEB)
    // Web assets are preloaded at /assets; desktop copies them next to the executable.
    ChangeDirectory(GetApplicationDirectory());
    // make the desktop window resizable, in web that breaks resizing
    SetConfigFlags(FLAG_WINDOW_RESIZABLE);
#endif
    InitWindow(400, 825, "ROW SHIFT");
    SetExitKey(KEY_NULL); // esc will pause instead
    InitAudioDevice();
    // ASCII + arrows for the keycaps + the music note
    std::array<int, 95 + 4 + 1> glyphs{};
    for (int i = 0; i < 95; ++i) glyphs[i] = ' ' + i;
    for (int i = 0; i < 4; ++i) glyphs[95 + i] = 0x2190 + i;
    glyphs[99] = 0x266B; // music note
    app.font = LoadFontEx("assets/fonts/DepartureMono/DepartureMono-Regular.otf", 44, glyphs.data(), int(glyphs.size()));
    SetTextureFilter(app.font.texture, TEXTURE_FILTER_BILINEAR); // smooth when drawn smaller

    app.music = loadMusic("assets/music/leap.ogg");
    app.sounds.move = loadSound("assets/sounds/move.wav");
    app.sounds.inc = loadSound("assets/sounds/inc.wav");
    app.sounds.push = loadSound("assets/sounds/push.wav");
    app.sounds.clear = loadSound("assets/sounds/clear.wav");
    app.sounds.gain = loadSound("assets/sounds/gain.wav");
    app.sounds.critical = loadSound("assets/sounds/critical.wav");
    app.sounds.over = loadSound("assets/sounds/over.wav");

    SetMusicVolume(app.music, 0.30f);
    PlayMusicStream(app.music);

#if defined(PLATFORM_WEB)
    emscripten_set_visibilitychange_callback(&app, false, visibilityCallback);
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

    UnloadMusicStream(app.music);
    UnloadSound(app.sounds.move);
    UnloadSound(app.sounds.inc);
    UnloadSound(app.sounds.push);
    UnloadSound(app.sounds.clear);
    UnloadSound(app.sounds.gain);
    UnloadSound(app.sounds.critical);
    UnloadSound(app.sounds.over);
    UnloadFont(app.font);
    CloseAudioDevice();
    CloseWindow();
    return 0;
}
