/**
 * Factory games for the T-Vibe Pager keyboard and T-Embed rotary encoder.
 *
 * The original Factory examples use Arduino_GFX and a different application
 * shell.  These versions use the Factory's LVGL page helpers so they can run
 * on the pager without a touch panel.
 */
#include "factory_features.h"
#if FACTORY_HAS_ARCADE
#include "ui_define.h"
#include "src/arcade/PagerImages.h"
#include "src/arcade/PagerArcade.h"

#include <algorithm>
#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

namespace {

enum game_kind_t {
    GAME_SNAKE,
    GAME_MAZE,
#if defined(ARDUINO_T_VIBE_PAGER)
    GAME_POKER,
    GAME_PIANO,
#endif
    GAME_ARCADE,
};

static game_kind_t active_game = GAME_SNAKE;
static lv_obj_t *game_page = nullptr;
static lv_obj_t *game_board = nullptr;
static lv_obj_t *game_status = nullptr;
static lv_timer_t *game_timer = nullptr;
static const PagerArcade::Game *arcade = nullptr;
#if defined(ARDUINO_T_VIBE_PAGER)
static void stop_piano_audio();
#else
static lv_obj_t *game_controls = nullptr;
static int direction, menu_choice;
static bool in_menu, ducking, accelerating;
#endif

static lv_obj_t *make_label(lv_obj_t *parent, const char *text, lv_color_t color)
{
    lv_obj_t *label = lv_label_create(parent);
    lv_label_set_text(label, text ? text : "");
    lv_obj_set_style_text_color(label, color, 0);
    lv_obj_set_style_text_font(label, &lv_font_montserrat_12, 0);
    lv_obj_set_width(label, LV_PCT(100));
    return label;
}

static void close_game_page()
{
    if (!game_page) return;
#if defined(ARDUINO_T_VIBE_PAGER)
    ui_ws2812_app_exit();
    hw_set_keyboard_read_callback(nullptr);
    if (active_game == GAME_PIANO) stop_piano_audio();
    disable_keyboard();
#else
    game_controls = nullptr;
#endif
    if (game_timer) {
        lv_timer_delete(game_timer);
        game_timer = nullptr;
    }
    ui_destroy_app_page(game_page);
    game_page = nullptr;
    game_board = nullptr;
    game_status = nullptr;
    arcade = nullptr;
}

static void game_back_cb(lv_event_t *)
{
    close_game_page();
    menu_show();
}

// Reserve space for the status and controls above and below the playfield.
static int board_cell;
static void create_board(int columns, int rows, lv_event_cb_t draw, bool fit = false)
{
    lv_obj_update_layout(game_page);
    const int width = lv_obj_get_content_width(game_page);
    const int height = std::max(1, int(lv_obj_get_content_height(game_page)) - 42);
    board_cell = std::max(1, std::min(width / columns, height / rows));
    game_board = lv_obj_create(game_page);
    lv_obj_remove_style_all(game_board);
    if (fit) {
        const int w = std::min(width, height * columns / rows);
        lv_obj_set_size(game_board, w, w * rows / columns);
    } else {
        lv_obj_set_size(game_board, columns * board_cell, rows * board_cell);
    }
    lv_obj_set_style_bg_color(game_board, UI_COLOR_CARD_BG, 0);
    lv_obj_set_style_bg_opa(game_board, LV_OPA_COVER, 0);
    lv_obj_remove_flag(game_board, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_event_cb(game_board, draw, LV_EVENT_DRAW_MAIN, nullptr);
}

static void draw_rect(lv_layer_t *layer, int x, int y, int width, int height, lv_color_t color)
{
    lv_draw_rect_dsc_t style;
    lv_draw_rect_dsc_init(&style);
    style.bg_color = color;
    lv_area_t bounds = {x, y, x + width - 1, y + height - 1};
    lv_draw_rect(layer, &style, &bounds);
}

/* ------------------------------------------------------------------------- */
/* Snake                                                                    */

constexpr uint8_t SNAKE_W = 24;
constexpr uint8_t SNAKE_H = 12;
constexpr uint16_t SNAKE_CELLS = SNAKE_W * SNAKE_H;

static uint16_t snake_body[SNAKE_CELLS] = {};
static uint16_t snake_length = 0;
static uint16_t snake_food = 0;
static int8_t snake_dx = 1;
static int8_t snake_dy = 0;
static int8_t snake_next_dx = 1;
static int8_t snake_next_dy = 0;
static uint16_t snake_score = 0;
static uint16_t snake_best = 0;
static bool snake_running = false;
static bool snake_finished = false;
static uint32_t snake_food_time;
static unsigned snake_led_head;

static void snake_leds(uint32_t *pixels, unsigned count, uint32_t now)
{
    if (snake_finished) {
        const uint32_t color = snake_length == SNAKE_CELLS ? 0xffbe18 : 0xe02008;
        if (now % 750 < 400) std::fill_n(pixels, count, color);
        return;
    }
    if (now - snake_food_time < 240) {
        std::fill_n(pixels, count, 0xffb32b);
        return;
    }
    const unsigned head = snake_led_head % count;
    pixels[(head + count - 1) % count] = 0x0e702e;
    pixels[head] = snake_running ? 0x58ff72 : 0x24683e;
}

static uint16_t snake_cell_index(uint8_t x, uint8_t y)
{
    return static_cast<uint16_t>(y * SNAKE_W + x);
}

static void draw_snake(lv_event_t *event)
{
    lv_layer_t *layer = lv_event_get_layer(event);
    lv_area_t area;
    lv_obj_get_coords(game_board, &area);
    auto draw_cell = [&](uint16_t index, lv_color_t color) {
        draw_rect(layer, area.x1 + index % SNAKE_W * board_cell,
                  area.y1 + index / SNAKE_W * board_cell,
                  board_cell - 1, board_cell - 1, color);
    };
    if (snake_length < SNAKE_CELLS) draw_cell(snake_food, lv_color_hex(0xF36738));
    for (uint16_t i = 0; i < snake_length; ++i) {
        draw_cell(snake_body[i], i == 0 ? UI_COLOR_ACCENT : lv_color_hex(0x258B59));
    }
}

static void snake_render()
{
    const char *state = snake_running ? "Running" : (FACTORY_EMBED_ROTARY ? "Ready" : "Press Space");
    if (snake_finished) state = snake_length == SNAKE_CELLS ? "You won!" : "Game over";
    lv_label_set_text_fmt(game_status, "Score %u    Best %u    %s", snake_score, snake_best, state);
    lv_obj_invalidate(game_board);
}

static bool snake_occupied(uint16_t index)
{
    for (uint16_t i = 0; i < snake_length; ++i) {
        if (snake_body[i] == index) return true;
    }
    return false;
}

static void snake_place_food()
{
    if (snake_length >= SNAKE_CELLS) {
        snake_finished = true;
        snake_running = false;
        return;
    }
    for (uint16_t attempt = 0; attempt < SNAKE_CELLS * 2; ++attempt) {
        const uint16_t candidate = static_cast<uint16_t>(rand() % SNAKE_CELLS);
        if (!snake_occupied(candidate)) {
            snake_food = candidate;
            return;
        }
    }
    for (uint16_t candidate = 0; candidate < SNAKE_CELLS; ++candidate) {
        if (!snake_occupied(candidate)) {
            snake_food = candidate;
            return;
        }
    }
}

static void snake_reset()
{
    snake_length = 4;
    snake_led_head = 0;
    snake_food_time = millis() - 240;
    const uint8_t y = SNAKE_H / 2;
    snake_body[0] = snake_cell_index(6, y);
    snake_body[1] = snake_cell_index(5, y);
    snake_body[2] = snake_cell_index(4, y);
    snake_body[3] = snake_cell_index(3, y);
    snake_dx = 1;
    snake_dy = 0;
    snake_next_dx = 1;
    snake_next_dy = 0;
    snake_score = 0;
    snake_running = false;
    snake_finished = false;
    if (game_timer) lv_timer_set_period(game_timer, 180);
    snake_place_food();
    snake_render();
}

static void snake_turn(int8_t dx, int8_t dy)
{
    if (dx == -snake_dx && dy == -snake_dy) return;
    snake_next_dx = dx;
    snake_next_dy = dy;
    if (!snake_finished) snake_running = true;
}

static void snake_tick(lv_timer_t *)
{
    if (!snake_running || snake_finished) return;
    snake_dx = snake_next_dx;
    snake_dy = snake_next_dy;
    const uint16_t head = snake_body[0];
    const int x = static_cast<int>(head % SNAKE_W) + snake_dx;
    const int y = static_cast<int>(head / SNAKE_W) + snake_dy;
    if (x < 0 || y < 0 || x >= SNAKE_W || y >= SNAKE_H) {
        snake_finished = true;
        snake_running = false;
        snake_render();
        hw_audio_beep(180, 100);
        return;
    }
    const uint16_t next = snake_cell_index(static_cast<uint8_t>(x), static_cast<uint8_t>(y));
    const bool ate = next == snake_food;
    if (snake_occupied(next) && (ate || next != snake_body[snake_length - 1])) {
        snake_finished = true;
        snake_running = false;
        snake_render();
        hw_audio_beep(180, 100);
        return;
    }
    const uint16_t new_length = snake_length + (ate ? 1 : 0);
    for (uint16_t i = new_length - 1; i > 0; --i) {
        snake_body[i] = snake_body[i - 1];
    }

    ++snake_led_head;
    snake_body[0] = next;
    snake_length = new_length;
    if (ate) {
        snake_food_time = millis();
        snake_score += 10;
        snake_best = std::max(snake_best, snake_score);
        lv_timer_set_period(game_timer, std::max(75, 180 - (snake_score / 30) * 8));
        hw_audio_beep(880, 45);
        snake_place_food();
    }
    snake_render();
}

/* ------------------------------------------------------------------------- */
/* Maze                                                                     */

constexpr uint8_t MAZE_W = 10;
constexpr uint8_t MAZE_H = 5;
constexpr uint8_t WALL_UP = 1;
constexpr uint8_t WALL_RIGHT = 2;
constexpr uint8_t WALL_DOWN = 4;
constexpr uint8_t WALL_LEFT = 8;

static bool maze_trail[MAZE_W][MAZE_H];
static uint8_t maze_walls[MAZE_W][MAZE_H] = {};
static uint8_t maze_x = 0;
static uint8_t maze_y = 0;
static uint16_t maze_steps = 0;
static bool maze_paused = false;
static unsigned maze_level = 1;
static bool maze_finished = false;
static uint32_t maze_wall_hit;

static void maze_leds(uint32_t *pixels, unsigned count, uint32_t now)
{
    if (maze_finished) {
        for (unsigned i = 0; i < count; ++i) {
            pixels[i] = (i + now / 100) % 3 == 0 ? 0xffe680 : 0x17bca0;
        }
    } else if (now - maze_wall_hit < 250) {
        pixels[0] = pixels[count - 1] = 0xff4110;
    } else {
        // The far corner is the exit. Light up the row as the player approaches it.
        const unsigned position = (maze_x + maze_y) * (count - 1) / (MAZE_W + MAZE_H - 2);
        std::fill_n(pixels, position, 0x063c5c);
        pixels[count - 1] = 0x765317;
        pixels[position] = maze_paused ? 0x432907 : 0x27dbff;
    }
}

static void maze_generate()
{
    for (uint8_t x = 0; x < MAZE_W; ++x) {
        for (uint8_t y = 0; y < MAZE_H; ++y) {
            maze_walls[x][y] = WALL_UP | WALL_RIGHT | WALL_DOWN | WALL_LEFT;
        }
    }
    bool visited[MAZE_W][MAZE_H] = {};
    uint16_t stack[MAZE_W * MAZE_H] = {};
    uint16_t depth = 0;
    stack[depth++] = 0;
    visited[0][0] = true;
    while (depth) {
        const uint16_t current = stack[depth - 1];
        const uint8_t x = current % MAZE_W;
        const uint8_t y = current / MAZE_W;
        uint8_t directions[4] = {0, 1, 2, 3};
        for (int i = 3; i > 0; --i) {
            const int j = rand() % (i + 1);
            const uint8_t temp = directions[i];
            directions[i] = directions[j];
            directions[j] = temp;
        }
        bool advanced = false;
        for (uint8_t i = 0; i < 4; ++i) {
            const uint8_t direction = directions[i];
            int nx = x;
            int ny = y;
            if (direction == 0) --ny;
            if (direction == 1) ++nx;
            if (direction == 2) ++ny;
            if (direction == 3) --nx;
            if (nx < 0 || ny < 0 || nx >= MAZE_W || ny >= MAZE_H || visited[nx][ny]) continue;
            if (direction == 0) {
                maze_walls[x][y] &= static_cast<uint8_t>(~WALL_UP);
                maze_walls[nx][ny] &= static_cast<uint8_t>(~WALL_DOWN);
            } else if (direction == 1) {
                maze_walls[x][y] &= static_cast<uint8_t>(~WALL_RIGHT);
                maze_walls[nx][ny] &= static_cast<uint8_t>(~WALL_LEFT);
            } else if (direction == 2) {
                maze_walls[x][y] &= static_cast<uint8_t>(~WALL_DOWN);
                maze_walls[nx][ny] &= static_cast<uint8_t>(~WALL_UP);
            } else {
                maze_walls[x][y] &= static_cast<uint8_t>(~WALL_LEFT);
                maze_walls[nx][ny] &= static_cast<uint8_t>(~WALL_RIGHT);
            }
            visited[nx][ny] = true;
            stack[depth++] = static_cast<uint16_t>(ny * MAZE_W + nx);
            advanced = true;
            break;
        }
        if (!advanced) --depth;
    }
}

static void draw_maze(lv_event_t *event)
{
    lv_layer_t *layer = lv_event_get_layer(event);
    lv_area_t area;
    lv_obj_get_coords(game_board, &area);
    const int size = board_cell;
    for (int y = 0; y < MAZE_H; ++y) {
        for (int x = 0; x < MAZE_W; ++x) {
            const int left = area.x1 + x * size;
            const int top = area.y1 + y * size;
            const uint8_t walls = maze_walls[x][y];
            const lv_color_t ink = UI_COLOR_TEXT_SECONDARY;
            if (walls & WALL_UP) draw_rect(layer, left, top, size, 2, ink);
            if (walls & WALL_LEFT) draw_rect(layer, left, top, 2, size, ink);
            if (y == MAZE_H - 1) draw_rect(layer, left, top + size - 2, size, 2, ink);
            if (x == MAZE_W - 1) draw_rect(layer, left + size - 2, top, 2, size, ink);
            if (maze_trail[x][y]) draw_rect(layer, left + size / 2, top + size / 2, 2, 2, ink);
        }
    }
    auto marker = [&](int x, int y, lv_color_t color) {
        draw_rect(layer, area.x1 + x * size + size / 4, area.y1 + y * size + size / 4,
                  size / 2, size / 2, color);
    };
    marker(MAZE_W - 1, MAZE_H - 1, lv_color_hex(0x39B367));
    marker(maze_x, maze_y, lv_color_hex(0xAD66EB));
}

static void maze_render()
{
    const char *state = maze_finished ? "Solved!" : maze_paused ? "Paused" : "Find the green exit";
    lv_label_set_text_fmt(game_status, "Level %u    Steps %u    %s", maze_level, maze_steps, state);
    lv_obj_invalidate(game_board);
}

static void maze_reset()
{
    maze_generate();
    maze_x = 0;
    maze_y = 0;
    maze_steps = 0;
    maze_wall_hit = millis() - 250;
    memset(maze_trail, 0, sizeof(maze_trail));
    maze_paused = false;
    maze_finished = false;
    maze_render();
}

static void maze_move(int8_t dx, int8_t dy)
{
    if (maze_finished || maze_paused) return;
    const uint8_t walls = maze_walls[maze_x][maze_y];
    if ((dx < 0 && (walls & WALL_LEFT)) || (dx > 0 && (walls & WALL_RIGHT)) ||
        (dy < 0 && (walls & WALL_UP)) || (dy > 0 && (walls & WALL_DOWN))) {
        maze_wall_hit = millis();
        return;
    }
    const int nx = static_cast<int>(maze_x) + dx;
    const int ny = static_cast<int>(maze_y) + dy;
    if (nx < 0 || ny < 0 || nx >= MAZE_W || ny >= MAZE_H) return;
    maze_trail[maze_x][maze_y] = true;
    maze_x = static_cast<uint8_t>(nx);
    maze_y = static_cast<uint8_t>(ny);
    maze_steps++;
    maze_wall_hit = millis() - 250;
    if (maze_x == MAZE_W - 1 && maze_y == MAZE_H - 1) {
        maze_finished = true;
        hw_audio_beep(880, 100);
    }
    maze_render();
}

/* ------------------------------------------------------------------------- */
#if defined(ARDUINO_T_VIBE_PAGER)
/* PokerS3                                                                  */

static constexpr const char *poker_ranks[] = {
    "2", "3", "4", "5", "6", "7", "8", "9", "10", "J", "Q", "K", "A"
};
static const lv_image_dsc_t *const poker_suits[] = {
    &pager_club, &pager_diamond, &pager_heart, &pager_spade
};
static constexpr const char *poker_hand_names[] = {
    "HIGH CARD", "PAIR", "TWO PAIRS", "3 OF A KIND",
    "STRAIGHT", "FLUSH", "FULL HOUSE", "4 OF A KIND"
};
static const uint8_t poker_multipliers[] = {1, 2, 6, 8, 16, 20, 30, 60};
struct PokerCardView {
    lv_obj_t *face, *top_rank, *bottom_rank, *picture, *hold;
};
static PokerCardView poker_cards[5];
static lv_obj_t *poker_table = nullptr;
static lv_obj_t *poker_payouts = nullptr;
static lv_obj_t *poker_payout_line[8];
static int poker_result = -1;
static char poker_message[80] = "Press D to deal";
static lv_obj_t *poker_score_label = nullptr;
static int poker_hand[5] = {-1, -1, -1, -1, -1};
static bool poker_held[5] = {};
static bool poker_choosing = false;
static uint32_t poker_score = 20;
static uint16_t poker_win = 0;
static uint16_t poker_bet = 2;
static uint32_t poker_dealt_time;
static uint32_t poker_bet_time;

static void poker_leds(uint32_t *pixels, unsigned count, uint32_t now)
{
    static constexpr uint32_t suits[] = {0x248a62, 0xff842c, 0xe83a56, 0x5077d4};
    const unsigned cards = std::min(5u, count);
    for (unsigned i = 0; i < cards; ++i) {
        if (poker_hand[i] < 0 || now - poker_dealt_time < 65 * i) {
            pixels[i] = 0x123c3a;
        } else if (poker_choosing) {
            pixels[i] = poker_held[i] ? 0xffd450 : suits[poker_hand[i] / 13];
        } else {
            pixels[i] = (i + now / 140) % 3 ? suits[poker_hand[i] / 13] :
                         (poker_result >= 2 ? 0xffd450 : 0x421641);
        }
    }
    if (count > cards) {
        pixels[cards] = now - poker_bet_time < 280 ? 0xffb624 : 0x583277;
    }
}

static int poker_evaluate()
{
    int counts[13] = {};
    bool flush = true;
    for (int i = 0; i < 5; ++i) {
        if (poker_hand[i] < 0) return 0;
        counts[poker_hand[i] % 13]++;
        if (i > 0 && poker_hand[i] / 13 != poker_hand[0] / 13) flush = false;
    }
    int pairs = 0;
    bool three = false;
    bool four = false;
    int distinct = 0;
    int low = 13;
    int high = 0;
    for (int i = 0; i < 13; ++i) {
        if (counts[i] == 2) pairs++;
        if (counts[i] == 3) three = true;
        if (counts[i] == 4) four = true;
        if (counts[i]) {
            distinct++;
            if (i < low) low = i;
            if (i > high) high = i;
        }
    }
    const bool straight = distinct == 5 &&
                          (high - low == 4 || (counts[12] && counts[0] && counts[1] &&
                                                counts[2] && counts[3]));
    if (four) return 7;
    if (three && pairs) return 6;
    if (flush) return 5;
    if (straight) return 4;
    if (three) return 3;
    if (pairs == 2) return 2;
    if (pairs) return 1;
    return 0;
}

static void poker_update_card(int index)
{
    const int card = poker_hand[index];
    const bool back = card < 0;
    const bool held = poker_choosing && poker_held[index];
    const lv_color_t ink = !back && (card / 13 == 1 || card / 13 == 2) ?
                           lv_color_hex(0xB6253B) : lv_color_hex(0x1C2631);
    auto &v = poker_cards[index];
    lv_obj_set_style_bg_color(v.face, back ? lv_color_hex(0x224354) : lv_color_hex(0xFFFCF4), 0);
    lv_obj_set_style_border_color(v.face, held ? UI_COLOR_ACCENT : lv_color_hex(0xA5ADAB), 0);
    lv_obj_set_style_border_width(v.face, held ? 3 : 1, 0);
    for (lv_obj_t *corner : {v.top_rank, v.bottom_rank}) {
        lv_label_set_text(corner, back ? "" : poker_ranks[card % 13]);
        lv_obj_set_style_text_color(corner, ink, 0);
    }
    lv_image_set_src(v.picture, back ? &pager_card_back : poker_suits[card / 13]);
    lv_obj_set_style_image_recolor(v.picture, back ? lv_color_hex(0xE2D4AD) : ink, 0);
    lv_image_set_scale(v.picture, back ? 216 : 256);
    lv_label_set_text_fmt(v.hold, "%d  %s", index + 1, poker_choosing ? (held ? "HOLD" : "SWAP") : "");
    lv_obj_set_style_text_color(v.hold, held ? UI_COLOR_ACCENT : UI_COLOR_TEXT_SECONDARY, 0);
}

static void poker_render()
{
    for (int i = 0; i < 5; ++i) poker_update_card(i);
    lv_label_set_text_fmt(poker_score_label, "Score %lu    Win %u    Bet %u",
                          static_cast<unsigned long>(poker_score), poker_win, poker_bet);
    lv_label_set_text(game_status, poker_message);
    for (int i = 0; i < 8; ++i) {
        lv_label_set_text_fmt(poker_payout_line[i], "%s  %u", poker_hand_names[i],
                              poker_bet * poker_multipliers[i] / 2);
        lv_obj_set_style_text_color(poker_payout_line[i], i == poker_result ?
                                    UI_COLOR_ACCENT : UI_COLOR_TEXT_PRIMARY, 0);
    }
}

static void poker_update_labels(const char *message)
{
    snprintf(poker_message, sizeof(poker_message), "%s", message);
    poker_render();
}

static void poker_reset_hand()
{
    for (int i = 0; i < 5; ++i) {
        poker_hand[i] = -1;
        poker_held[i] = false;
    }
    poker_choosing = false;
    poker_score = 20;
    poker_result = -1;
    poker_win = 0;
    poker_bet = 2;
    poker_bet_time = millis() - 280;
    poker_update_labels("Ready. Press D or Space to deal.");
}

static void poker_deal_or_draw()
{
    if (!poker_choosing && poker_score < 2) {
        poker_reset_hand();
        return;
    }
    if (!poker_choosing) {
        poker_score -= poker_bet;
        bool used[52] = {};
        for (int i = 0; i < 5; ++i) {
            int card;
            do {
                card = rand() % 52;
            } while (used[card]);
            used[card] = true;
            poker_hand[i] = card;
            poker_held[i] = false;
        }
        poker_win = 0;
        poker_result = -1;
        poker_choosing = true;
        poker_dealt_time = millis();
        poker_update_labels("Select 1-5 to HOLD, then press D to draw.");
        hw_audio_beep(660, 45);
        return;
    }
    bool used[52] = {};
    for (int i = 0; i < 5; ++i) used[poker_hand[i]] = true;
    for (int i = 0; i < 5; ++i) {
        if (poker_held[i]) continue;
        int card;
        do {
            card = rand() % 52;
        } while (used[card]);
        used[card] = true;
        poker_hand[i] = card;
    }
    poker_choosing = false;
    const int rank = poker_evaluate();
    poker_result = rank;
    poker_win = rank == 0 ? poker_bet / 2 : poker_bet * poker_multipliers[rank] / 2;
    poker_score += poker_win;
    if (poker_bet > poker_score) poker_bet = 2;
    char result[64];
    snprintf(result, sizeof(result), "%s  +%u   %s", poker_hand_names[rank], poker_win,
             poker_score < 2 ? "D to reset" : "D to deal again");
    poker_update_labels(result);
    hw_audio_beep(rank >= 4 ? 880 : 440, 80);
}

static void poker_bet_more()
{
    if (poker_choosing) return;
    poker_bet = static_cast<uint16_t>(poker_bet >= 1024 || poker_bet * 2 > poker_score ? 2 : poker_bet * 2);
    poker_bet_time = millis();
    poker_update_labels("Bet changed. Press D or Space to deal.");
}

static void poker_toggle_hold(int index)
{
    if (!poker_choosing || index < 0 || index >= 5) return;
    poker_held[index] = !poker_held[index];
    poker_update_card(index);
    hw_audio_beep(poker_held[index] ? 880 : 440, 30);
}

static void create_poker_ui()
{
    poker_score_label = make_label(game_page, "", UI_COLOR_TEXT_PRIMARY);
    lv_obj_update_layout(game_page);
    const int width = lv_obj_get_content_width(game_page);
    const int gap = 5;
    const int card_width = (width - 4 * gap) / 5;
    poker_table = lv_obj_create(game_page);
    lv_obj_remove_style_all(poker_table);
    lv_obj_set_size(poker_table, width, 98);
    lv_obj_remove_flag(poker_table, LV_OBJ_FLAG_SCROLLABLE);
    for (int i = 0; i < 5; ++i) {
        auto &v = poker_cards[i];
        const int x = i * (card_width + gap);
        v.face = lv_obj_create(poker_table);
        lv_obj_remove_style_all(v.face);
        lv_obj_remove_flag(v.face, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_pos(v.face, x, 0);
        lv_obj_set_size(v.face, card_width, 78);
        lv_obj_set_style_bg_opa(v.face, LV_OPA_COVER, 0);
        lv_obj_set_style_radius(v.face, 6, 0);
        v.picture = lv_image_create(v.face);
        lv_obj_set_style_image_recolor_opa(v.picture, LV_OPA_COVER, 0);
        lv_obj_center(v.picture);
        v.top_rank = lv_label_create(v.face);
        v.bottom_rank = lv_label_create(v.face);
        lv_obj_set_style_text_font(v.top_rank, &lv_font_montserrat_18, 0);
        lv_obj_set_style_text_font(v.bottom_rank, &lv_font_montserrat_16, 0);
        lv_obj_align(v.top_rank, LV_ALIGN_TOP_LEFT, 5, 1);
        lv_obj_align(v.bottom_rank, LV_ALIGN_BOTTOM_RIGHT, -5, -1);
        v.hold = lv_label_create(poker_table);
        lv_obj_set_pos(v.hold, x, 80);
        lv_obj_set_width(v.hold, card_width);
        lv_obj_set_style_text_font(v.hold, &lv_font_montserrat_12, 0);
        lv_obj_set_style_text_align(v.hold, LV_TEXT_ALIGN_CENTER, 0);
    }
    poker_payouts = lv_obj_create(game_page);
    lv_obj_remove_style_all(poker_payouts);
    lv_obj_set_size(poker_payouts, width, 98);
    lv_obj_remove_flag(poker_payouts, LV_OBJ_FLAG_SCROLLABLE);
    for (int i = 0; i < 8; ++i) {
        poker_payout_line[i] = make_label(poker_payouts, "", UI_COLOR_TEXT_PRIMARY);
        lv_obj_set_width(poker_payout_line[i], width / 2 - 4);
        lv_obj_set_pos(poker_payout_line[i], (i / 4) * (width / 2), (i % 4) * 23);
    }
    lv_obj_add_flag(poker_payouts, LV_OBJ_FLAG_HIDDEN);
    make_label(game_page, "D/Space deal/draw   B bet   1-5 hold   H payouts   R reset", UI_COLOR_TEXT_SECONDARY);
    poker_render();
}

/* ------------------------------------------------------------------------- */
/* Piano                                                                    */

// C through C two octaves higher. The first 15 bindings are the white keys.
static constexpr char piano_keys[] = "asdfghjklzxcvbnqwertyuiop";
static constexpr uint8_t piano_notes[] = {
    0, 2, 4, 5, 7, 9, 11, 12, 14, 16, 17, 19, 21, 23, 24,
    1, 3, 6, 8, 10, 13, 15, 18, 20, 22
};
static_assert(sizeof(piano_keys) - 1 == sizeof(piano_notes), "Each key needs a note");
static constexpr int piano_white_count = 15;
static constexpr int piano_sample_rate = 22050;
static lv_obj_t *piano_keys_ui[sizeof(piano_notes)];
static int piano_octave = 3;
static int piano_current = -1;
static int piano_last_note = -1;
static uint32_t piano_release_time;

static void piano_leds(uint32_t *pixels, unsigned count, uint32_t now)
{
    // A pitch class keeps its color across octaves. Low to high keys span the row.
    static constexpr uint32_t notes[] = {0xff4050, 0xff6540, 0xffa32e, 0xffcb33,
        0xb8e332, 0x51de67, 0x23d3a5, 0x21cddd, 0x4289ff, 0x7859ea, 0xb74dde, 0xf34d96};
    pixels[(piano_octave - 1) % count] = 0x172c52;
    if (piano_last_note < 0) return;
    const uint32_t elapsed = now - piano_release_time;
    if (piano_current < 0 && elapsed >= 180) return;
    const unsigned note = piano_notes[piano_last_note];
    const unsigned position = note * (count - 1) / 24;
    const uint8_t intensity = piano_current >= 0 ? 255 : (180 - elapsed) * 255 / 180;
    const lv_color_t color = lv_color_mix(lv_color_hex(notes[note % 12]), lv_color_black(), intensity);
    pixels[position] = lv_color_to_int(color) & 0xffffff;
}
static TaskHandle_t piano_task = nullptr;
static SemaphoreHandle_t piano_stopped = nullptr;
static AudioOutputIf *piano_output = nullptr;

// Keep the codec open between notes. The UI sends pitch changes and key releases.
static void piano_audio_task(void *)
{
    uint32_t pitch = 0;
    float phase = 0;
    float amplitude = 0;
    float step = 0;
    int16_t samples[128 * 2];
    for (;;) {
        uint32_t command;
        if (xTaskNotifyWait(0, UINT32_MAX, &command, 0) == pdTRUE) {
            if (command == UINT32_MAX) break;
            pitch = command;
            if (pitch) step = 2.0f * PI * pitch / piano_sample_rate;
        }
        const float target = pitch ? 10000.0f : 0.0f;
        for (size_t frame = 0; frame < 128; ++frame) {
            amplitude += (target - amplitude) * 0.012f;
            int16_t sample = static_cast<int16_t>(sinf(phase) * amplitude);
            samples[frame * 2] = samples[frame * 2 + 1] = sample;
            phase += step;
            if (phase >= 2.0f * PI) phase -= 2.0f * PI;
        }
        if (piano_output->write(reinterpret_cast<const uint8_t *>(samples), sizeof(samples)) < 0) {
            vTaskDelay(1);
        }
    }
    xSemaphoreGive(piano_stopped);
    vTaskDelete(nullptr);
}

static bool start_piano_audio()
{
    if (hw_player_running()) hw_set_play_stop();
    if (hw_player_running()) return false;
    piano_output = instance.getAudioOutput();
    if (!piano_output || !piano_output->open(16, 2, piano_sample_rate)) return false;
    piano_stopped = xSemaphoreCreateBinary();
    if (piano_stopped && xTaskCreate(piano_audio_task, "piano", 4096, nullptr, 2, &piano_task) == pdPASS) {
        return true;
    }
    if (piano_stopped) vSemaphoreDelete(piano_stopped);
    piano_stopped = nullptr;
    piano_output->close();
    return false;
}

static void stop_piano_audio()
{
    if (!piano_task) return;
    xTaskNotify(piano_task, UINT32_MAX, eSetValueWithOverwrite);
    xSemaphoreTake(piano_stopped, portMAX_DELAY);
    vSemaphoreDelete(piano_stopped);
    piano_stopped = nullptr;
    piano_task = nullptr;
    piano_output->close();
}

static void piano_select(int index)
{
    if (piano_current >= 0) {
        lv_obj_set_style_bg_color(piano_keys_ui[piano_current],
                                  piano_current < piano_white_count ? lv_color_white() : lv_color_hex(0x303238), 0);
        if (index < 0) piano_release_time = millis();
    }
    piano_current = index;
    if (index >= 0) piano_last_note = index;
    uint32_t hz = 0;
    if (index >= 0) {
        const char *names[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
        const int note = piano_notes[index];
        const int midi = 12 * (piano_octave + 1) + note;
        hz = lroundf(440.0f * exp2f((midi - 69) / 12.0f));
        lv_obj_set_style_bg_color(piano_keys_ui[index], UI_COLOR_ACCENT, 0);
        lv_label_set_text_fmt(game_status, "Octave %d    %s%d    %u Hz", piano_octave,
                              names[note % 12], piano_octave + note / 12, static_cast<unsigned>(hz));
    } else {
        lv_label_set_text_fmt(game_status, "Octave %d", piano_octave);
    }
    if (piano_task) xTaskNotify(piano_task, hz, eSetValueWithOverwrite);
    else lv_label_set_text(game_status, "Audio output unavailable");
}

static void create_piano_ui()
{
    lv_obj_update_layout(game_page);
    const int white = lv_obj_get_content_width(game_page) / piano_white_count;
    const int black = std::max(1, white * 2 / 3);
    lv_obj_t *keys = lv_obj_create(game_page);
    lv_obj_remove_style_all(keys);
    lv_obj_set_size(keys, white * piano_white_count, 80);
    lv_obj_remove_flag(keys, LV_OBJ_FLAG_SCROLLABLE);
    int white_index = 0;
    for (size_t i = 0; i < sizeof(piano_notes); ++i) {
        const bool natural = i < piano_white_count;
        if (!natural) {
            while (piano_notes[white_index] < piano_notes[i]) ++white_index;
        }
        lv_obj_t *key = lv_obj_create(keys);
        piano_keys_ui[i] = key;
        lv_obj_remove_style_all(key);
        lv_obj_remove_flag(key, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_set_pos(key, natural ? static_cast<int>(i) * white : white_index * white - black / 2, 0);
        lv_obj_set_size(key, natural ? white - 1 : black, natural ? 80 : 49);
        lv_obj_set_style_bg_color(key, natural ? lv_color_white() : lv_color_hex(0x303238), 0);
        lv_obj_set_style_bg_opa(key, LV_OPA_COVER, 0);
        lv_obj_t *label = lv_label_create(key);
        lv_obj_set_style_text_color(label, natural ? lv_color_black() : lv_color_white(), 0);
        lv_label_set_text_fmt(label, "%c", toupper(piano_keys[i]));
        lv_obj_align(label, LV_ALIGN_BOTTOM_MID, 0, -2);
    }
    make_label(game_page, "Hold a letter to play    M / Space octave down / up", UI_COLOR_TEXT_SECONDARY);
    piano_current = -1;
    piano_last_note = -1;
    start_piano_audio();
    piano_select(-1);
}
#endif

/* ------------------------------------------------------------------------- */
/* Shared input and app entry points                                        */

static void refresh_arcade()
{
    char status[96];
    arcade->status(status, sizeof(status));
    if (strcmp(lv_label_get_text(game_status), status)) lv_label_set_text(game_status, status);
    lv_obj_invalidate(game_board);
}

static void draw_arcade(lv_event_t *event)
{
    lv_area_t bounds;
    lv_obj_get_coords(game_board, &bounds);
    arcade->draw({lv_event_get_layer(event), bounds, arcade->width, arcade->height});
}

static void arcade_tick(lv_timer_t *)
{
    if (arcade->tick(millis())) refresh_arcade();
}

#if defined(ARDUINO_T_VIBE_PAGER)
static void game_keyboard_callback(int state, char &character)
{
    if (!game_page || character == '\0') return;
    const bool pressed = state == 1;
    const char key = static_cast<char>(tolower(static_cast<unsigned char>(character)));
    if (pressed) lv_display_trigger_activity(nullptr);
    if (key == '\b' && pressed) {
        // Restore the menu input group after the board finishes processing this key.
        lv_async_call([](void *) { if (game_page) game_back_cb(nullptr); }, nullptr);
        return;
    }
    if (arcade) {
        arcade->key(key, pressed);
        refresh_arcade();
        return;
    }
    if (active_game == GAME_SNAKE) {
        if (!pressed) return;
        if (key == 'w') snake_turn(0, -1);
        else if (key == 'a') snake_turn(-1, 0);
        else if (key == 's') snake_turn(0, 1);
        else if (key == 'd') snake_turn(1, 0);
        else if (key == ' ') {
            if (snake_finished) snake_reset();
            else snake_running = !snake_running;
            snake_render();
        }
        return;
    }
    if (active_game == GAME_MAZE) {
        if (!pressed) return;
        if (key == 'w') maze_move(0, -1);
        else if (key == 'a') maze_move(-1, 0);
        else if (key == 's') maze_move(0, 1);
        else if (key == 'd') maze_move(1, 0);
        else if (key == ' ') {
            if (maze_finished) {
                ++maze_level;
                maze_reset();
            } else {
                maze_paused = !maze_paused;
                maze_render();
            }
        }
        return;
    }
    if (active_game == GAME_POKER) {
        if (!pressed) return;
        if (key == 'h') {
            const bool show = lv_obj_has_flag(poker_payouts, LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_flag(poker_table, LV_OBJ_FLAG_HIDDEN, show);
            lv_obj_set_flag(poker_payouts, LV_OBJ_FLAG_HIDDEN, !show);
            return;
        }
        if (lv_obj_has_flag(poker_table, LV_OBJ_FLAG_HIDDEN)) return;
        if (key == 'd' || key == ' ') poker_deal_or_draw();
        else if (key == 'b') poker_bet_more();
        else if (key >= '1' && key <= '5') poker_toggle_hold(key - '1');
        else if (key == 'r') poker_reset_hand();
        return;
    }
    if (active_game != GAME_PIANO) return;
    if (pressed && (key == 'm' || key == ' ')) {
        piano_octave = std::clamp(piano_octave + (key == 'm' ? -1 : 1), 1, 6);
        piano_select(piano_current);
        return;
    }
    const char *binding = strchr(piano_keys, key);
    if (!binding) return;
    const int index = binding - piano_keys;
    if (pressed && index != piano_current) piano_select(index);
    if (!pressed && index == piano_current) piano_select(-1);
}
#else
static void show_controls()
{
    static const char *const headings[] = {LV_SYMBOL_UP, LV_SYMBOL_RIGHT, LV_SYMBOL_DOWN, LV_SYMBOL_LEFT};
    static const char *const choices[] = {LV_SYMBOL_PLAY "  Resume", LV_SYMBOL_REFRESH "  Restart",
        LV_SYMBOL_HOME "  Exit", LV_SYMBOL_LEFT "  Undo"};
    if (in_menu) {
        lv_label_set_text_fmt(game_controls, LV_SYMBOL_LEFT "      %s      " LV_SYMBOL_RIGHT, choices[menu_choice]);
    } else if (active_game == GAME_MAZE || arcade == &PagerArcade::sokoban) {
        lv_label_set_text_fmt(game_controls, "%s   Move      " LV_SYMBOL_LIST "  Hold", headings[direction]);
    } else {
        const char *action = active_game == GAME_SNAKE ? (snake_running ? "Pause" : "Play") :
            arcade == &PagerArcade::tetris ? "Rotate / hold briefly to drop" :
            arcade == &PagerArcade::dinoRun ? (ducking ? "Duck" : "Jump") :
            accelerating ? "Cruise" : "Gas";
        lv_label_set_text_fmt(game_controls, "%s      " LV_SYMBOL_LIST "  Hold", action);
    }
}

static void rotary_turn(int delta)
{
    if (in_menu) {
        const int count = arcade == &PagerArcade::sokoban ? 4 : 3;
        menu_choice = (menu_choice + delta + count) % count;
    } else if (active_game == GAME_SNAKE) {
        snake_turn(-delta * snake_dy, delta * snake_dx);
        snake_render();
    } else if (active_game == GAME_MAZE || arcade == &PagerArcade::sokoban) {
        direction = (direction + delta + 4) % 4;
    } else if (arcade == &PagerArcade::dinoRun) {
        ducking = delta < 0;
        arcade->key('s', ducking);
        if (!ducking) arcade->key(' ', true);
        refresh_arcade();
    } else {
        arcade->key(delta < 0 ? 'a' : 'd', true);
        refresh_arcade();
    }
    show_controls();
}

static void rotary_click(uint32_t duration)
{
    if (in_menu) {
        in_menu = false;
        if (menu_choice == 2) {
            lv_async_call([](void *) { if (game_page) game_back_cb(nullptr); }, nullptr);
            return;
        }
        if (menu_choice == 1) {
            direction = 1;
            ducking = accelerating = false;
            if (active_game == GAME_SNAKE) snake_reset();
            else if (active_game == GAME_MAZE) maze_reset();
            else if (arcade == &PagerArcade::sokoban) arcade->key('r', true);
            else arcade->start();
        } else if (menu_choice == 3) arcade->key('z', true);
        if (game_timer) {
            lv_timer_reset(game_timer);
            lv_timer_resume(game_timer);
        }
    } else if (active_game == GAME_SNAKE) {
        if (snake_finished) snake_reset();
        snake_running = !snake_running;
        snake_render();
    } else if (active_game == GAME_MAZE) {
        static const int8_t dx[] = {0, 1, 0, -1}, dy[] = {-1, 0, 1, 0};
        if (maze_finished) { ++maze_level; maze_reset(); }
        else maze_move(dx[direction], dy[direction]);
    } else if (arcade == &PagerArcade::sokoban) {
        arcade->key("wdsa"[direction], true);
    } else if (arcade == &PagerArcade::tetris) {
        arcade->key(duration >= 250 ? ' ' : 'w', true);
    } else if (arcade == &PagerArcade::dinoRun) {
        ducking = false;
        arcade->key('s', false);
        arcade->key(' ', true);
    } else {
        arcade->key(' ', true);
        accelerating = !accelerating;
        arcade->key('w', accelerating);
    }
    if (arcade) refresh_arcade();
    show_controls();
}

static void rotary_event(lv_event_t *event)
{
    static uint32_t pressed_at;
    if (!game_page || lv_event_get_target_obj(event) != game_board) return;
    const auto code = lv_event_get_code(event);
    if (code == LV_EVENT_KEY) {
        const auto key = lv_event_get_key(event);
        if (key == LV_KEY_LEFT) rotary_turn(-1);
        else if (key == LV_KEY_RIGHT) rotary_turn(1);
    } else if (code == LV_EVENT_PRESSED) pressed_at = millis();
    else if (code == LV_EVENT_SHORT_CLICKED) rotary_click(millis() - pressed_at);
    else if (code == LV_EVENT_LONG_PRESSED) {
        in_menu = true;
        menu_choice = 0;
        if (game_timer) lv_timer_pause(game_timer);
        show_controls();
    }
}
#endif

static void open_game_page(lv_obj_t *parent, game_kind_t kind, const char *title)
{
    active_game = kind;
    game_page = ui_create_app_page(parent, title, game_back_cb);
    lv_obj_set_style_pad_row(game_page, 4, 0);
    lv_obj_set_flex_align(game_page, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
#if defined(ARDUINO_T_VIBE_PAGER)
    // The pager scans raw events in instance.loop(). Keep gameplay keys out of LVGL navigation.
    hw_disable_keyboard();
    hw_flush_keyboard();
    hw_set_keyboard_read_callback(game_keyboard_callback);
#else
    ui_app_page_disable_nav_auto_hide(game_page);
    auto *root = static_cast<lv_obj_t *>(lv_obj_get_user_data(game_page));
    lv_obj_add_flag(lv_obj_get_child(root, 0), LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(lv_obj_get_child(root, 1), LV_OBJ_FLAG_HIDDEN);
    lv_obj_set_size(game_page, LV_PCT(100), LV_PCT(100));
    lv_obj_align(game_page, LV_ALIGN_TOP_MID, 0, 0);
    lv_obj_set_style_pad_all(game_page, 2, 0);
    lv_obj_remove_flag(game_page, LV_OBJ_FLAG_SCROLLABLE);
    in_menu = ducking = accelerating = false;
    direction = 1;
#endif
    game_status = make_label(game_page, "", UI_COLOR_TEXT_PRIMARY);
#if FACTORY_EMBED_ROTARY
    lv_label_set_long_mode(game_status, LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_obj_set_style_text_align(game_status, LV_TEXT_ALIGN_CENTER, 0);
#endif
    switch (kind) {
    case GAME_SNAKE:
        create_board(SNAKE_W, SNAKE_H, draw_snake);
        game_timer = lv_timer_create(snake_tick, 180, nullptr);
        snake_reset();
#if defined(ARDUINO_T_VIBE_PAGER)
        make_label(game_page, "W/A/S/D move    Space pause or restart", UI_COLOR_TEXT_SECONDARY);
        ui_ws2812_app_enter(snake_leds);
#endif
        break;
    case GAME_MAZE:
        create_board(MAZE_W, MAZE_H, draw_maze);
        maze_level = 1;
        maze_reset();
#if defined(ARDUINO_T_VIBE_PAGER)
        make_label(game_page, "W/A/S/D move    Space pause or next maze", UI_COLOR_TEXT_SECONDARY);
        ui_ws2812_app_enter(maze_leds);
#endif
        break;
#if defined(ARDUINO_T_VIBE_PAGER)
    case GAME_POKER:
        create_poker_ui();
        ui_ws2812_app_enter(poker_leds);
        break;
    case GAME_PIANO:
        create_piano_ui();
        ui_ws2812_app_enter(piano_leds);
        break;
#endif
    case GAME_ARCADE:
        arcade->start();
        create_board(arcade->width, arcade->height, draw_arcade, true);
        refresh_arcade();
        if (arcade->tick) game_timer = lv_timer_create(arcade_tick, arcade->interval, nullptr);
#if defined(ARDUINO_T_VIBE_PAGER)
        make_label(game_page, arcade->controls, UI_COLOR_TEXT_SECONDARY);
        ui_ws2812_app_enter(arcade->leds);
#endif
        break;
    }
#if FACTORY_EMBED_ROTARY
    game_controls = make_label(game_page, "", UI_COLOR_ACCENT);
    lv_obj_set_style_text_align(game_controls, LV_TEXT_ALIGN_CENTER, 0);
    show_controls();
    auto *group = lv_group_get_default();
    lv_group_remove_all_objs(group);
    lv_group_add_obj(group, game_board);
    lv_group_set_editing(group, true);
    lv_obj_add_event_cb(game_board, rotary_event, LV_EVENT_ALL, nullptr);
#endif
}

template<const PagerArcade::Game &game>
void open_arcade(lv_obj_t *parent)
{
    arcade = &game;
    open_game_page(parent, GAME_ARCADE, game.name);
}

static void ui_snake_enter(lv_obj_t *parent)
{
    open_game_page(parent, GAME_SNAKE, "Snake");
}

static void ui_maze_enter(lv_obj_t *parent)
{
    open_game_page(parent, GAME_MAZE, "Maze");
}

#if defined(ARDUINO_T_VIBE_PAGER)
static void ui_poker_enter(lv_obj_t *parent)
{
    open_game_page(parent, GAME_POKER, "PokerS3");
}

static void ui_piano_enter(lv_obj_t *parent)
{
    open_game_page(parent, GAME_PIANO, "Piano");
}
#endif

} // namespace

void PagerArcade::Canvas::rect(int x, int y, int w, int h, uint32_t rgb) const
{
    const int pixel_w = lv_area_get_width(&bounds), pixel_h = lv_area_get_height(&bounds);
    const int left = std::clamp(x, 0, width) * pixel_w / width;
    const int top = std::clamp(y, 0, height) * pixel_h / height;
    const int right = std::clamp(x + w, 0, width) * pixel_w / width;
    const int bottom = std::clamp(y + h, 0, height) * pixel_h / height;
    if (right > left && bottom > top)
        draw_rect(layer, bounds.x1 + left, bounds.y1 + top, right - left, bottom - top, lv_color_hex(rgb));
}

void PagerArcade::Canvas::line(int x1, int y1, int x2, int y2, uint32_t rgb) const
{
    const int w = lv_area_get_width(&bounds), h = lv_area_get_height(&bounds);
    lv_draw_line_dsc_t line;
    lv_draw_line_dsc_init(&line);
    line.color = lv_color_hex(rgb);
    line.width = std::max(1, h / height);
    line.p1.x = bounds.x1 + x1 * w / width;
    line.p1.y = bounds.y1 + y1 * h / height;
    line.p2.x = bounds.x1 + x2 * w / width;
    line.p2.y = bounds.y1 + y2 * h / height;
    lv_draw_line(layer, &line);
}

app_t ui_tetris_main = {open_arcade<PagerArcade::tetris>, nullptr, nullptr};
app_t ui_sokoban_main = {open_arcade<PagerArcade::sokoban>, nullptr, nullptr};
app_t ui_dino_main = {open_arcade<PagerArcade::dinoRun>, nullptr, nullptr};
app_t ui_racing_main = {open_arcade<PagerArcade::racing>, nullptr, nullptr};

app_t ui_snake_main = {
    .setup_func_cb = ui_snake_enter,
    .exit_func_cb = nullptr,
    .user_data = nullptr,
};

app_t ui_maze_main = {
    .setup_func_cb = ui_maze_enter,
    .exit_func_cb = nullptr,
    .user_data = nullptr,
};

#if defined(ARDUINO_T_VIBE_PAGER)
app_t ui_poker_main = {
    .setup_func_cb = ui_poker_enter,
    .exit_func_cb = nullptr,
    .user_data = nullptr,
};

app_t ui_piano_main = {
    .setup_func_cb = ui_piano_enter,
    .exit_func_cb = nullptr,
    .user_data = nullptr,
};
#endif

#endif
