#include "PagerArcade.h"
#if FACTORY_HAS_ARCADE
#include "../../ui_define.h"
#include <algorithm>

namespace PagerArcade {
namespace {
constexpr int Cols = 10, Rows = 20;
constexpr uint16_t shapes[7][4] = {
    {0x00f0, 0x4444, 0x0f00, 0x2222}, // I
    {0x0066, 0x0066, 0x0066, 0x0066}, // O
    {0x0072, 0x0262, 0x0270, 0x0232}, // T
    {0x0036, 0x0462, 0x0360, 0x0231}, // S
    {0x0063, 0x0264, 0x0630, 0x0132}, // Z
    {0x0071, 0x0226, 0x0470, 0x0322}, // J
    {0x0074, 0x0622, 0x0170, 0x0223}, // L
};
constexpr uint32_t colors[] = {0x53dae3, 0xffd568, 0xb789ff, 0x76d77b, 0xf66778, 0x629bff, 0xffa45d};

uint8_t field[Rows][Cols], bag[7];
int bagIndex, piece, nextPiece, rotation, px, py;
int score, lines, cleared;
bool ended, paused;
uint32_t lastFall, clearTime;

int takePiece()
{
    if (bagIndex == 7) {
        for (int i = 0; i < 7; ++i) bag[i] = i;
        for (int i = 6; i > 0; --i) std::swap(bag[i], bag[rand() % (i + 1)]);
        bagIndex = 0;
    }
    return bag[bagIndex++];
}

bool fits(int x, int y, int turn)
{
    const uint16_t shape = shapes[piece][turn];
    for (int bit = 0; bit < 16; ++bit) {
        if (!(shape & (1u << bit))) continue;
        const int col = x + bit % 4, row = y + bit / 4;
        if (col < 0 || col >= Cols || row < 0 || row >= Rows || field[row][col]) return false;
    }
    return true;
}

void spawn()
{
    piece = nextPiece;
    nextPiece = takePiece();
    rotation = 0;
    px = 3;
    py = 0;
    ended = !fits(px, py, rotation);
    lastFall = millis();
    if (ended) hw_audio_beep(185, 120);
}

void start()
{
    memset(field, 0, sizeof(field));
    score = lines = cleared = 0;
    paused = false;
    bagIndex = 7;
    nextPiece = takePiece();
    spawn();
}

void lockPiece()
{
    for (int bit = 0; bit < 16; ++bit)
        if (shapes[piece][rotation] & (1u << bit))
            field[py + bit / 4][px + bit % 4] = piece + 1;

    int write = Rows;
    for (int row = Rows - 1; row >= 0; --row) {
        if (std::all_of(field[row], field[row] + Cols, [](uint8_t v) { return v != 0; })) continue;
        --write;
        if (write != row) memcpy(field[write], field[row], Cols);
    }
    if (write) {
        memset(field, 0, write * Cols);
        constexpr int points[] = {0, 100, 300, 500, 800};
        score += points[write] * (1 + lines / 10);
        lines += write;
        cleared = write;
        clearTime = millis();
        hw_audio_beep(550 + write * 130, 85);
    }
    spawn();
}

void descend()
{
    if (fits(px, py + 1, rotation)) ++py;
    else lockPiece();
}

bool tick(uint32_t now)
{
    if (ended || paused || now - lastFall < unsigned(std::max(95, 650 - (lines / 10) * 55))) return false;
    lastFall = now;
    descend();
    return true;
}

void key(char k, bool pressed)
{
    if (!pressed) return;
    if (k == 'r' || (ended && (k == ' ' || (FACTORY_EMBED_ROTARY && k == 'w')))) { start(); return; }
    if (ended) return;
    if (k == 'p') { paused = !paused; lastFall = millis(); return; }
    if (paused) return;
    if (k == 'a' && fits(px - 1, py, rotation)) --px;
    if (k == 'd' && fits(px + 1, py, rotation)) ++px;
    if (k == 's') { lastFall = millis(); descend(); }
    if (k == 'w') {
        const int turn = (rotation + 1) % 4;
        for (int dx : {0, -1, 1, -2, 2}) {
            if (fits(px + dx, py, turn)) { px += dx; rotation = turn; break; }
        }
    }
    if (k == ' ') {
        while (fits(px, py + 1, rotation)) { ++py; score += 2; }
        lockPiece();
    }
}

void block(const Canvas &c, int x, int y, uint32_t color)
{
    c.rect(x, y, 5, 5, 0x273545);
    c.rect(x, y, 4, 4, color);
}

void draw(const Canvas &c)
{
    c.rect(0, 0, 84, 104, 0x172432);
    c.rect(2, 2, 50, 100, 0x08131f);
    for (int row = 0; row < Rows; ++row)
        for (int col = 0; col < Cols; ++col)
            if (field[row][col]) block(c, 2 + col * 5, 2 + row * 5, colors[field[row][col] - 1]);
    int ghost = py;
    while (!ended && fits(px, ghost + 1, rotation)) ++ghost;
    c.rect(57, 5, 23, 25, 0x26384a);
    for (int bit = 0; bit < 16; ++bit) {
        const int x = bit % 4, y = bit / 4;
        if (shapes[nextPiece][0] & (1u << bit))
            block(c, 59 + x * 5, 11 + y * 5, colors[nextPiece]);
        if (!ended && (shapes[piece][rotation] & (1u << bit))) {
            c.rect(2 + (px+x)*5, 5 + (ghost+y)*5, 4, 1, 0x638299);
            block(c, 2 + (px+x)*5, 2 + (py+y)*5, colors[piece]);
        }
    }
}

void status(char *out, size_t n)
{
    const char *mode = ended ? (FACTORY_EMBED_ROTARY ? "Game over - Click" : "Game over - Space retry") : paused ? "Paused" : "Next on right";
    snprintf(out, n, "Score %d   Lines %d   %s", score, lines, mode);
}

void leds(uint32_t *pixels, unsigned count, uint32_t now)
{
    const uint32_t age = now - clearTime;
    if (ended) { std::fill_n(pixels, count, 0xa82a30); return; }
    if (paused) { pixels[0] = 0x314057; return; }
    if (cleared && age < unsigned(220 * cleared)) {
        std::fill_n(pixels, count, age % 220 < 120 ? 0xffdf88 : 0x20142b);
    } else {
        pixels[now / 170 % count] = colors[nextPiece];
    }
}
} // namespace

const Game tetris = {"Tetris", "A/D move   W rotate   S down   Space drop   P pause", 84, 104,
                     60, start, key, tick, draw, status, leds};
} // namespace PagerArcade
#endif
