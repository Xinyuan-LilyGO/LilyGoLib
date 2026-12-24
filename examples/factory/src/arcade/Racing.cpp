#include "PagerArcade.h"
#if FACTORY_HAS_ARCADE
#include "../../ui_define.h"
#include <algorithm>

namespace PagerArcade {
namespace {
enum class Race { Grid, Running, Paused, Crash, Finish };
struct Traffic { float y; unsigned lanes; uint32_t color; };
constexpr int PlayerY = 47, CarHeight = 10, RoadLength = 1000;
constexpr uint32_t paints[] = {0xf9b650, 0x9a88df, 0x61c3ab, 0xe18464};
Traffic traffic[2];
Race race;
int lane;
bool throttle, brake;
float speed, meters, scroll;
uint32_t lastTick;

void spawn(Traffic &row, float y)
{
    row.y = y;
    const int gap = rand() % 3;
    row.lanes = meters > 180 && rand() % 2 ? (7u ^ (1u << gap)) : (1u << gap);
    row.color = paints[rand() % 4];
}

void start()
{
    race = Race::Grid;
    lane = 1;
    speed = 55;
    meters = scroll = 0;
    throttle = brake = false;
    spawn(traffic[0], -14);
    spawn(traffic[1], -58);
    lastTick = millis();
}

void key(char k, bool pressed)
{
    if (!pressed) {
        if (k == 'w') throttle = false;
        if (k == 's') brake = false;
        return;
    }
    if (k == ' ' && (race == Race::Crash || race == Race::Finish)) start();
    if (race == Race::Grid && (k == ' ' || k == 'w')) {
        race = Race::Running;
        lastTick = millis();
    }
    if (k == 'p' && (race == Race::Paused || race == Race::Running)) {
        race = race == Race::Running ? Race::Paused : Race::Running;
        lastTick = millis();
        throttle = brake = false;
        return;
    }
    if (race != Race::Running) return;
    if (k == 'a') lane = std::max(0, lane-1);
    if (k == 'd') lane = std::min(2, lane+1);
    if (k == 'w') throttle = true;
    if (k == 's') brake = true;
}

bool tick(uint32_t now)
{
    const float dt = std::min<uint32_t>(now - lastTick, 120) / 1000.0f;
    lastTick = now;
    if (race != Race::Running) return false;
    const float target = brake ? 38.0f : throttle ? 180.0f : 78.0f;
    speed += std::clamp(target - speed, -95.0f * dt, 44.0f * dt);
    meters += speed * dt / 3.6f;
    const float travel = (13 + speed * 0.29f) * dt;
    scroll += travel;
    for (Traffic &row : traffic) {
        const float previous = row.y;
        row.y += travel;
        if ((row.lanes & (1u << lane)) && previous < PlayerY + CarHeight && row.y + CarHeight > PlayerY) {
            race = Race::Crash;
            hw_audio_beep(145, 120);
            return true;
        }
        if (row.y > 62) spawn(row, row.y - 88);
    }
    if (meters >= RoadLength) {
        meters = RoadLength;
        race = Race::Finish;
        hw_audio_beep(1150, 100);
    }
    return true;
}

void car(const Canvas &c, int laneNumber, int y, uint32_t paint)
{
    const int x = 49 + laneNumber * 22;
    c.rect(x-1, y+2, 10, 2, 0x15212c);
    c.rect(x-1, y+7, 10, 2, 0x15212c);
    c.rect(x, y+1, 8, 8, paint);
    c.rect(x+1, y, 6, 10, paint);
    c.rect(x+1, y+3, 6, 2, 0x274354);
    c.rect(x+2, y+7, 4, 1, 0x365a68);
    c.rect(x+1, y+1, 1, 1, 0xffebb2);
    c.rect(x+6, y+1, 1, 1, 0xffebb2);
}

void draw(const Canvas &c)
{
    c.rect(0, 0, 150, 60, 0x30685c);
    c.rect(40, 0, 70, 60, 0x33404f);
    c.rect(39, 0, 3, 60, 0xf0ddc3);
    c.rect(108, 0, 3, 60, 0xf0ddc3);
    for (int y = int(scroll) % 16 - 16; y < 60; y += 16) {
        c.rect(39, y, 3, 8, 0xce6c60);
        c.rect(108, y, 3, 8, 0xce6c60);
        c.rect(63, y, 1, 7, 0xf2deac);
        c.rect(86, y, 1, 7, 0xf2deac);
    }
    for (int i = 0; i < 6; ++i) {
        const int x = i % 2 ? 119 + i * 3 % 20 : 7 + i * 9 % 24;
        const int y = (int(scroll) + 13*i) % 74 - 11;
        c.rect(x+2, y+4, 2, 6, 0x795d46);
        c.rect(x, y+2, 7, 5, 0x244e46);
        c.rect(x+2, y, 4, 4, 0x559579);
    }
    for (const Traffic &row : traffic) {
        if (row.y <= -CarHeight || row.y >= 60) continue;
        for (int l = 0; l < 3; ++l) if (row.lanes & (1u << l)) car(c, l, int(row.y), row.color);
    }
    car(c, lane, PlayerY, race == Race::Crash ? 0xf45442 : 0x55d4ef);
}

void status(char *out, size_t n)
{
    const char *state = "";
    switch (race) {
    case Race::Grid: state = FACTORY_EMBED_ROTARY ? "Click to start" : "Space to start"; break;
    case Race::Running: state = "Finish at 1000 m"; break;
    case Race::Paused: state = "Paused"; break;
    case Race::Crash: state = FACTORY_EMBED_ROTARY ? "Crash! Click" : "Crash! Space retry"; break;
    case Race::Finish: state = FACTORY_EMBED_ROTARY ? "Finish! Click" : "Finish! Space race again"; break;
    }
    snprintf(out, n, "%d m   %d km/h   %s", int(meters), race == Race::Running ? int(speed) : 0, state);
}

void leds(uint32_t *pixels, unsigned count, uint32_t now)
{
    if (race == Race::Crash) { std::fill_n(pixels, count, now / 180 % 2 ? 0xdd362e : 0x381010); return; }
    if (race == Race::Finish) {
        for (unsigned i = 0; i < count; ++i) pixels[i] = (i + now / 140) % 2 ? 0xf4f7ed : 0x07090b;
        return;
    }
    if (race != Race::Running) { pixels[0] = 0xbc892d; return; }
    const unsigned active = 1 + unsigned((speed - 38) * (count - 1) / (180 - 38));
    for (unsigned i = 0; i < std::min(active, count); ++i)
        pixels[i] = i * 2 < count ? 0x39cf78 : i + 1 < count ? 0xffa93b : 0xfa4244;
}
} // namespace
const Game racing = {"Pixel Racing", "A/D lane   Hold W gas / S brake   P pause", 150, 60, 45,
                     start, key, tick, draw, status, leds};
} // namespace PagerArcade
#endif
