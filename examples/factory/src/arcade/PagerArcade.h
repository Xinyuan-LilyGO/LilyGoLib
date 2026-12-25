#pragma once
#include "../../factory_features.h"
#if FACTORY_HAS_ARCADE
#include <lvgl.h>

namespace PagerArcade {
struct Canvas {
    lv_layer_t *layer;
    lv_area_t bounds;
    int width, height;
    void rect(int x, int y, int w, int h, uint32_t rgb) const;
    void line(int x1, int y1, int x2, int y2, uint32_t rgb) const;
};

struct Game {
    const char *name;
    const char *controls;
    int width, height;
    uint16_t interval;
    void (*start)();
    void (*key)(char, bool);
    bool (*tick)(uint32_t);
    void (*draw)(const Canvas &);
    void (*status)(char *, size_t);
    void (*leds)(uint32_t *, unsigned, uint32_t);
};

extern const Game tetris, sokoban, dinoRun, racing;
} // namespace PagerArcade
#endif
