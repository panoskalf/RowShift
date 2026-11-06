#include "raylib.h"
#include <emscripten/emscripten.h>

Vector2 player = {400.0f, 225.0f};
bool dragging = false;
Vector2 dragOffset = {};

void UpdateFrame()
{
    const float step = 220.0f * GetFrameTime();
    if (IsKeyDown(KEY_RIGHT)) player.x += step;
    if (IsKeyDown(KEY_LEFT)) player.x -= step;
    if (IsKeyDown(KEY_DOWN)) player.y += step;
    if (IsKeyDown(KEY_UP)) player.y -= step;

    // Raylib also maps a single finger touch to the left mouse button.
    const Vector2 pointer = GetMousePosition();
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT) && CheckCollisionPointCircle(pointer, player, 20.0f))
    {
        dragging = true;
        dragOffset = {player.x - pointer.x, player.y - pointer.y};
    }
    if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT)) dragging = false;
    if (dragging) player = {pointer.x + dragOffset.x, pointer.y + dragOffset.y};

    if (player.x < 20.0f) player.x = 20.0f;
    if (player.x > 780.0f) player.x = 780.0f;
    if (player.y < 20.0f) player.y = 20.0f;
    if (player.y > 430.0f) player.y = 430.0f;

    const bool shifting = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);

    BeginDrawing();
    ClearBackground(RAYWHITE);
    DrawText("SHIFT starter", 20, 20, 30, DARKGRAY);
    DrawText("Arrow keys: move | Hold Shift: change color", 20, 60, 20, DARKGRAY);
    DrawText("Drag the circle with your mouse or finger", 20, 90, 20, DARKGRAY);
    DrawCircleV(player, 20.0f, shifting ? ORANGE : SKYBLUE);
    EndDrawing();
}

int main()
{
    InitWindow(800, 450, "SHIFT starter");

    // The browser calls one frame at a time so its event loop stays responsive.
    emscripten_set_main_loop(UpdateFrame, 0, 1);
    return 0;
}
