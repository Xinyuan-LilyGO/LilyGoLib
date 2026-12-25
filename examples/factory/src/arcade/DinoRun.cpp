#include "PagerArcade.h"
#if FACTORY_HAS_ARCADE
#include "../../ui_define.h"
#include <algorithm>

namespace PagerArcade {
namespace {
constexpr int Width = 168, Height = 60, Ground = 50, DinoX = 22;
constexpr int StandHeight = 18, DuckHeight = 9;
constexpr uint32_t Ink = 0x264649, Sky = 0xffedc7;

// Each silhouette doubles as its collision mask. The two bottom rows animate the feet.
constexpr const char *standing[] = {
    "...........######", "..........##.#####", "..........########",
    "..........########", "..........####", "..........#######",
    "..........###", "#........####", "##.....######..#",
    "###...##########", ".############", "..###########",
    "...#########", "....#######", ".....##.###", ".....##..##",
};
constexpr const char *crouching[] = {
    "............######", "#..........##.#####", "###..##############",
    ".##################", "..#############", "...#########.#####",
    "....###..###",
};
constexpr const char *cactus[] = {
    "....##", "...####", "...####", "...####", "#..####",
    "##.####..#", "##.####.##", ".######.##", "...#######",
    "...######", "...####", "...####", "...####", "..######",
};
constexpr const char *birdUp[] = {
    ".....##", ".....###", ".....####", "..##..####",
    "##############", "..##############", "......####", "........##",
};
constexpr const char *birdDown[] = {
    "", "", "", "..###", "##############", "..##############",
    "......####", "......###", "......##", "......#",
};
struct Sprite {
    const char *const *rows;
    int height;
};
template<size_t N> constexpr Sprite sprite(const char *const (&rows)[N]) { return {rows, int(N)}; }

enum class Mode { Ready, Running, Paused, Over };
Mode mode;
bool bird, duckHeld;
float obstacleX, lift, velocity, distance;
int bestScore;
uint32_t lastTick;

bool ducking() { return duckHeld && lift == 0; }
int dinoTop() { return Ground - int(lift) - (ducking() ? DuckHeight : StandHeight); }
int obstacleTop() { return Ground - (bird ? 20 : sprite(cactus).height); }
Sprite dinoSprite() { return ducking() ? sprite(crouching) : sprite(standing); }
Sprite obstacleSprite()
{
    if (!bird) return sprite(cactus);
    return int(distance / 9) % 2 ? sprite(birdUp) : sprite(birdDown);
}
float speed() { return 70.0f + std::min(distance / 52.0f, 55.0f); }

void start()
{
    mode = Mode::Ready;
    bird = duckHeld = false;
    lift = velocity = distance = 0;
    obstacleX = Width - 10;
    lastTick = millis();
}

void key(char k, bool pressed)
{
    if (k == 's') { duckHeld = pressed && mode == Mode::Running; return; }
    if (!pressed) return;
    if (k == 'p' && (mode == Mode::Running || mode == Mode::Paused)) {
        mode = mode == Mode::Running ? Mode::Paused : Mode::Running;
        duckHeld = false;
        lastTick = millis();
        return;
    }
    if (k != ' ') return;
    if (mode == Mode::Ready || mode == Mode::Over) {
        start();
        mode = Mode::Running;
    } else if (mode == Mode::Running && lift == 0 && velocity == 0 && !duckHeld) {
        velocity = 122;
        hw_audio_beep(760, 40);
    }
}

bool collided()
{
    const int x = int(obstacleX);
    if (x >= DinoX + 19 || x + 16 <= DinoX) return false;
    const Sprite dino = dinoSprite(), hazard = obstacleSprite();
    const int top = dinoTop(), otherTop = obstacleTop();
    for (int y = std::max(top, otherTop); y < std::min(top + dino.height, otherTop + hazard.height); ++y) {
        const char *a = dino.rows[y - top], *b = hazard.rows[y - otherTop];
        const int right = std::min(DinoX + int(strlen(a)), x + int(strlen(b)));
        for (int col = std::max(DinoX, x); col < right; ++col)
            if (a[col - DinoX] == '#' && b[col - x] == '#') return true;
    }
    return false;
}

bool tick(uint32_t now)
{
    if (mode != Mode::Running) return false;
    unsigned elapsed = std::min<uint32_t>(now - lastTick, 120);
    lastTick = now;
    // Short steps prevent a delayed display refresh from skipping an obstacle.
    while (elapsed) {
        const unsigned ms = std::min(elapsed, 12u);
        elapsed -= ms;
        const float dt = ms / 1000.0f;
        if (velocity != 0 || lift > 0) {
            velocity -= 275.0f * dt;
            lift = std::max(0.0f, lift + velocity * dt);
            if (lift == 0) velocity = 0;
        }
        const float step = speed() * dt;
        distance += step;
        obstacleX -= step;
        if (collided()) {
            mode = Mode::Over;
            bestScore = std::max(bestScore, int(distance / 5));
            hw_audio_beep(160, 100);
            break;
        }
        if (obstacleX < -16) {
            obstacleX = Width + rand() % 25;
            bird = rand() % 2;
        }
    }
    return true;
}

void drawSprite(const Canvas &c, Sprite picture, int x, int y, uint32_t color)
{
    for (int row = 0; row < picture.height; ++row) {
        const char *line = picture.rows[row];
        int col = 0;
        while (line[col]) {
            if (line[col] != '#') { ++col; continue; }
            const int first = col;
            while (line[col] == '#') ++col;
            c.rect(x + first, y + row, col - first, 1, color);
        }
    }
}

void draw(const Canvas &c)
{
    c.rect(0, 0, Width, Height, Sky);
    c.rect(126, 5, 10, 10, 0xf6b967);
    for (int i = 0; i < 3; ++i) {
        const int x = (i * 63 + 198 - int(distance / 8) % 198) % 198 - 19;
        c.rect(x, 14 + i * 2, 17, 2, 0xfffaf0);
        c.rect(x + 4, 12 + i * 2, 8, 2, 0xfffaf0);
    }
    c.line(62, Ground, 85, 36, 0xdab99a);
    c.line(85, 36, 106, Ground, 0xdab99a);
    c.rect(0, Ground, Width, Height - Ground, 0xe3ba85);
    c.rect(0, Ground, Width, 1, 0x967351);
    for (int i = 0; i < 9; ++i)
        c.rect((i * 21 + 189 - int(distance) % 189) % 189 - 6, Ground + 3 + i % 4, 3, 1, 0xb68e62);
    drawSprite(c, obstacleSprite(), int(obstacleX), obstacleTop(), bird ? 0x98513e : 0x478465);
    const Sprite dino = dinoSprite();
    drawSprite(c, dino, DinoX, dinoTop(), Ink);
    const int feet = dinoTop() + dino.height;
    const int stride = mode == Mode::Running && lift == 0 ? int(distance / 6) % 2 : 0;
    c.rect(DinoX + 5, feet, 3, 2 - stride, Ink);
    c.rect(DinoX + 10, feet, 3, 1 + stride, Ink);
}

void status(char *out, size_t n)
{
    const char *hint = "";
    if (mode == Mode::Ready) hint = FACTORY_EMBED_ROTARY ? "Click to start" : "Space to start";
    if (mode == Mode::Paused) hint = "Paused";
    if (mode == Mode::Over) hint = FACTORY_EMBED_ROTARY ? "Game over - Click" : "Game over - Space retry";
    const int score = int(distance / 5);
    snprintf(out, n, "Score %d   Best %d   %s", score, std::max(score, bestScore), hint);
}

void leds(uint32_t *pixels, unsigned count, uint32_t now)
{
    if (!count) return;
    if (mode == Mode::Over) {
        std::fill_n(pixels, count, now / 220 % 2 ? 0xc54436 : 0x301512);
    } else if (mode != Mode::Running) {
        pixels[0] = 0x29433c;
    } else if (obstacleX + 16 > DinoX) {
        const float seconds = (obstacleX - DinoX - 18) / speed();
        const unsigned position = std::min(count - 1, unsigned(std::clamp(seconds / 1.6f, 0.0f, 1.0f) * count));
        pixels[position] = 0xdff5ed;
    }
}
} // namespace
const Game dinoRun = {"Dino Run", "Space jump   Hold S duck   P pause", Width, Height, 35,
                      start, key, tick, draw, status, leds};
} // namespace PagerArcade
#endif
