#include "PagerArcade.h"
#if FACTORY_HAS_ARCADE
#include "../../ui_define.h"
#include <algorithm>

namespace PagerArcade {
namespace {
constexpr int Width = 9, Height = 7;
constexpr char levels[][Height][Width + 1] = {
    {"#########", "#       #", "# @     #", "#  $ .  #", "#   #   #", "#       #", "#########"},
    {"#########", "#    .  #", "#   $   #", "# #  #  #", "# @ $ . #", "#       #", "#########"},
    {"#########", "# ..    #", "# ##  # #", "#  $ $  #", "#  @    #", "#       #", "#########"},
    {"#########", "#   #  .#", "# $   $ #", "# . #   #", "#   $   #", "# @   . #", "#########"},
    {"#########", "#    .. #", "# # #   #", "# $  $  #", "#   # $ #", "# .  @  #", "#########"},
    {"#########", "#  .# . #", "#       #", "# $$# $ #", "#  @ $  #", "# .   . #", "#########"},
};
constexpr int LevelCount = sizeof(levels) / sizeof(levels[0]);
bool boxes[Width * Height];
struct Move { int8_t delta; bool pushed; };
Move history[128];
int level, player, moves, targets, filled, historyEnd, historySize;

char tile(int pos) { return levels[level][pos / Width][pos % Width]; }

void loadLevel()
{
    moves = targets = filled = historyEnd = historySize = 0;
    for (int i = 0; i < Width * Height; ++i) {
        const char ch = tile(i);
        boxes[i] = ch == '$';
        if (ch == '@') player = i;
        if (ch == '.') ++targets;
    }
}

void start() { level = 0; loadLevel(); }

void shiftBox(int from, int to)
{
    filled += int(tile(to) == '.') - int(tile(from) == '.');
    boxes[from] = false;
    boxes[to] = true;
}

void move(int delta)
{
    const int to = player + delta;
    if (tile(to) == '#') return;
    const bool push = boxes[to];
    if (push) {
        const int beyond = to + delta;
        if (tile(beyond) == '#' || boxes[beyond]) return;
        shiftBox(to, beyond);
        if (tile(beyond) == '.') hw_audio_beep(filled == targets ? 990 : 660, 65);
    }
    history[historyEnd] = {static_cast<int8_t>(delta), push};
    historyEnd = (historyEnd + 1) % 128;
    historySize = std::min(historySize + 1, 128);
    ++moves;
    player = to;
}

void undo()
{
    if (!historySize) return;
    historyEnd = (historyEnd + 127) % 128;
    const Move last = history[historyEnd];
    if (last.pushed) shiftBox(player + last.delta, player);
    player -= last.delta;
    --historySize;
    --moves;
}

void key(char k, bool pressed)
{
    if (!pressed) return;
    if (k == 'z') { undo(); return; }
    if (k == 'r') { loadLevel(); return; }
    if (filled == targets) {
        if (k == ' ' || FACTORY_EMBED_ROTARY) { level = (level + 1) % LevelCount; loadLevel(); }
        return;
    }
    if (k == 'a') move(-1);
    if (k == 'd') move(1);
    if (k == 'w') move(-Width);
    if (k == 's') move(Width);
}

void draw(const Canvas &c)
{
    c.rect(0, 0, 90, 70, 0x252e31);
    for (int i = 0; i < Width * Height; ++i) {
        const int x = i % Width * 10, y = i / Width * 10;
        if (tile(i) == '#') {
            c.rect(x, y, 10, 9, 0x526779);
            c.rect(x + 1, y, 8, 2, 0x7894a3);
            c.rect(x + 4, y + 4, 6, 1, 0x364755);
        } else if (tile(i) == '.') {
            c.rect(x + 2, y + 4, 6, 2, 0x76e8b4);
            c.rect(x + 4, y + 2, 2, 6, 0x76e8b4);
        }
        if (boxes[i]) {
            c.rect(x + 1, y + 1, 8, 8, 0x7a4930);
            c.rect(x + 2, y + 2, 6, 6, tile(i) == '.' ? 0x67bd85 : 0xe6af68);
            for (int j = 0; j < 4; ++j) c.rect(x + 2 + j, y + 5 - j, 2, 2, 0x865c3c);
        }
        if (i == player) {
            c.rect(x + 3, y + 1, 5, 2, 0xffcb50);
            c.rect(x + 2, y + 3, 7, 1, 0xffdf72);
            c.rect(x + 3, y + 4, 4, 2, 0xeac19e);
            c.rect(x + 2, y + 6, 6, 3, 0x57add1);
        }
    }
}

void status(char *out, size_t n)
{
    const char *state = filled != targets ? "" : FACTORY_EMBED_ROTARY ? "Solved! Click" :
        level + 1 == LevelCount ? "All clear! Space replay" : "Solved! Space next";
    snprintf(out, n, "Level %d/%d   Boxes %d/%d   Moves %d   %s", level+1, LevelCount, filled, targets, moves, state);
}

void leds(uint32_t *pixels, unsigned count, uint32_t now)
{
    std::fill_n(pixels, count, 0x172d2b);
    std::fill_n(pixels, count * filled / targets, 0x38d989);
    if (filled == targets) pixels[now / 120 % count] = 0xfbe7a9;
}
} // namespace
const Game sokoban = {"Sokoban", "W/A/S/D move   Z undo   R reset   Space next", 90, 70,
                      0, start, key, nullptr, draw, status, leds};
} // namespace PagerArcade
#endif
