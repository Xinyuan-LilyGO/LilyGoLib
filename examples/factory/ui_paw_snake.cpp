/**
 * @file      ui_paw_snake.cpp
 * @license   MIT
 * @copyright Copyright (c) 2026  ShenZhen XinYuan Electronic Technology Co., Ltd
 * @date      2026-12-08
 *
 * Runs a small snake game controlled by the T-Deck V2 PAW sensor.
 */
#include "ui_define.h"

#if FACTORY_HAS_PAW_A350
namespace {
constexpr int COLS = 12;
constexpr int ROWS = 8;
constexpr int CAPACITY = COLS * ROWS;
constexpr int GESTURE_THRESHOLD = 10;
constexpr uint32_t TICK_MS = 250;
struct Cell { int8_t x, y; };
Cell snake[CAPACITY];
int length, direction_x, direction_y, next_x, next_y, food_x, food_y;
int32_t motion_x, motion_y;
bool running, ended, won;
lv_obj_t *content, *board, *score_label, *status_label;
lv_obj_t *cells[CAPACITY];
lv_timer_t *timer;
lv_group_t *previous_group, *game_group;

bool occupied(int x, int y, int count)
{
    for (int i = 0; i < count; ++i) if (snake[i].x == x && snake[i].y == y) return true;
    return false;
}

void place_food()
{
    int free_count = CAPACITY - length;
    if (!free_count) { won = ended = true; running = false; return; }
    int selected = (int)lv_rand(0, free_count - 1);
    for (int y = 0; y < ROWS; ++y) for (int x = 0; x < COLS; ++x) {
        if (!occupied(x, y, length) && selected-- == 0) { food_x = x; food_y = y; return; }
    }
}

void render()
{
    if (!content) return;
    lv_label_set_text_fmt(score_label, "Score: %d", length - 3);
    lv_label_set_text(status_label, ended ? (won ? "You win! BOOT: restart" : "Game over. BOOT: restart") :
                      (running ? "Swipe: steer  BOOT: pause" : "Paused. BOOT: resume"));
    for (int y = 0; y < ROWS; ++y) for (int x = 0; x < COLS; ++x) {
        const bool head = snake[0].x == x && snake[0].y == y;
        const bool body = occupied(x, y, length);
        lv_color_t color = head ? UI_COLOR_TEXT_PRIMARY : body ? UI_COLOR_ACCENT :
                           (x == food_x && y == food_y) ? UI_COLOR_WARNING : UI_COLOR_CARD_BG;
        lv_obj_set_style_bg_color(cells[y * COLS + x], color, 0);
    }
}

void restart()
{
    length = 3;
    snake[0] = {5, 4}; snake[1] = {4, 4}; snake[2] = {3, 4};
    direction_x = next_x = 1; direction_y = next_y = 0;
    motion_x = motion_y = 0;
    running = true; ended = won = false;
    place_food(); render();
}

void step(lv_timer_t *)
{
    if (!running || ended) return;
    if (!main_screen || lv_obj_has_flag(main_screen, LV_OBJ_FLAG_HIDDEN)) {
        running = false; render(); return;
    }
    direction_x = next_x; direction_y = next_y;
    const int x = snake[0].x + direction_x, y = snake[0].y + direction_y;
    const bool grow = x == food_x && y == food_y;
    if (x < 0 || x >= COLS || y < 0 || y >= ROWS || occupied(x, y, length - (grow ? 0 : 1))) {
        ended = true; running = false;
        hw_audio_beep(220, 180);
        render(); return;
    }
    if (grow) ++length;
    for (int i = length - 1; i > 0; --i) snake[i] = snake[i - 1];
    snake[0] = {(int8_t)x, (int8_t)y};
    if (grow) {
        place_food();
        hw_audio_beep(won ? 1200 : 880, won ? 160 : 60);
    }
    render();
}

void motion(int8_t x, int8_t y)
{
    if (!running || ended || !hw_pointer_contact()) return;
    lv_display_trigger_activity(NULL);
    int32_t dx = x, dy = y;
    switch (lv_display_get_rotation(NULL)) {
    case LV_DISPLAY_ROTATION_90: dx = -y; dy = x; break;
    case LV_DISPLAY_ROTATION_180: dx = -x; dy = -y; break;
    case LV_DISPLAY_ROTATION_270: dx = y; dy = -x; break;
    default: break;
    }
    motion_x += dx; motion_y += dy;
    int32_t ax = motion_x < 0 ? -motion_x : motion_x;
    int32_t ay = motion_y < 0 ? -motion_y : motion_y;
    if (ax < GESTURE_THRESHOLD && ay < GESTURE_THRESHOLD) return;
    int nx = 0, ny = 0;
    if (ax >= ay) nx = motion_x > 0 ? 1 : -1;
    else ny = motion_y > 0 ? 1 : -1;
    motion_x = motion_y = 0;
    if (nx != -direction_x || ny != -direction_y) { next_x = nx; next_y = ny; }
}

void contact(bool touching)
{
    if (!touching) motion_x = motion_y = 0;
}

void button(uint8_t id, uint8_t state)
{
    if (id != BUTTON_CENTER || state != BUTTON_EVENT_CLICK) return;
    lv_display_trigger_activity(NULL);
    if (ended) restart();
    else { running = !running; motion_x = motion_y = 0; render(); }
}

void close_game(lv_event_t *)
{
    if (!content) return;
    hw_clear_trackball_callback(motion);
    hw_set_pointer_contact_callback(NULL);
    hw_set_button_callback(NULL);
    if (timer) { lv_timer_delete(timer); timer = NULL; }
    ui_destroy_app_page(content);
    content = board = score_label = status_label = NULL;
    set_default_group(previous_group);
    if (game_group) { lv_group_delete(game_group); game_group = NULL; }
    previous_group = NULL;
    menu_show();
}

void enter(lv_obj_t *parent)
{
    previous_group = lv_group_get_default();
    content = ui_create_app_page(parent, "PAW Snake", close_game);
    game_group = lv_group_create();
    set_default_group(game_group);
    lv_obj_set_flex_flow(content, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(content, LV_FLEX_ALIGN_START, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_all(content, 4, 0);
    lv_obj_set_style_pad_row(content, 3, 0);
    lv_obj_remove_flag(content, LV_OBJ_FLAG_SCROLLABLE);
    score_label = lv_label_create(content);
    lv_obj_set_style_text_color(score_label, UI_COLOR_TEXT_PRIMARY, 0);
    status_label = lv_label_create(content);
    lv_obj_set_style_text_color(status_label, UI_COLOR_TEXT_SECONDARY, 0);
    lv_obj_set_style_text_font(status_label, &lv_font_montserrat_12, 0);
    board = lv_obj_create(content);
    lv_obj_remove_style_all(board);
    const int width = lv_display_get_horizontal_resolution(NULL);
    const int height = lv_display_get_vertical_resolution(NULL);
    int cell = (width - 24) / COLS;
    int height_cell = (height - 85) / ROWS;
    if (cell > height_cell) cell = height_cell;
    if (cell < 4) cell = 4;
    lv_obj_set_size(board, COLS * cell, ROWS * cell);
    lv_obj_remove_flag(board, LV_OBJ_FLAG_SCROLLABLE);
    for (int y = 0; y < ROWS; ++y) for (int x = 0; x < COLS; ++x) {
        lv_obj_t *tile = lv_obj_create(board);
        lv_obj_remove_style_all(tile);
        lv_obj_set_pos(tile, x * cell, y * cell);
        lv_obj_set_size(tile, cell - 1, cell - 1);
        lv_obj_set_style_bg_opa(tile, LV_OPA_COVER, 0);
        lv_obj_remove_flag(tile, (lv_obj_flag_t)(LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE));
        cells[y * COLS + x] = tile;
    }
    restart();
    hw_set_pointer_contact_callback(contact);
    hw_set_trackball_callback(motion, "paw-snake");
    hw_set_button_callback(button);
    timer = lv_timer_create(step, TICK_MS, NULL);
}

void exit(lv_obj_t *) { close_game(NULL); }
} // namespace

app_t ui_paw_snake_main = { .setup_func_cb = enter, .exit_func_cb = exit, .user_data = nullptr };
#endif
