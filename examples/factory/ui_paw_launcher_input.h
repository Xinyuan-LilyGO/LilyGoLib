/**
 * @file      ui_paw_launcher_input.h
 * @license   MIT
 * @copyright Copyright (c) 2026  ShenZhen XinYuan Electronic Technology Co., Ltd
 * @date      2026-12-06
 *
 * Tracks contact, cursor motion, and one-shot swipe fallback for the launcher.
 */
#pragma once
#include <stdint.h>

struct PawLauncherGesture {
    bool contact = false;
    bool hovered = false;
    int32_t x = 0, y = 0;
    int32_t dx = 0, dy = 0, travel = 0;

    void reset()
    {
        contact = false;
        hovered = false;
        dx = dy = travel = 0;
    }

    void begin(int32_t start_x, int32_t start_y)
    {
        reset();
        contact = true;
        x = start_x;
        y = start_y;
    }

    static int32_t clamp(int32_t value, int32_t low, int32_t high)
    {
        return value < low ? low : (value > high ? high : value);
    }

    void motion(int32_t mx, int32_t my, int32_t left, int32_t top,
                int32_t right, int32_t bottom)
    {
        if (!contact) return;
        x = clamp(x + mx, left, right);
        y = clamp(y + my, top, bottom);
        dx = clamp(dx + mx, -32767, 32767);
        dy = clamp(dy + my, -32767, 32767);
        travel = clamp(travel + (mx < 0 ? -mx : mx) + (my < 0 ? -my : my), 0, 32767);
    }

    /* Hover and the release fallback share one consumed-action flag. */
    void focus_changed() { if (contact) hovered = true; }

    void release(int32_t short_limit, int8_t &step_x, int8_t &step_y)
    {
        step_x = step_y = 0;
        const int32_t ax = dx < 0 ? -dx : dx;
        const int32_t ay = dy < 0 ? -dy : dy;
        if (contact && !hovered && travel <= short_limit && (ax >= 3 || ay >= 3)) {
            if (ax >= ay) step_x = dx > 0 ? 1 : -1;
            else step_y = dy > 0 ? 1 : -1;
        }
        reset();
    }
};
