#pragma once
#include "../../factory_features.h"
#if FACTORY_HAS_ARCADE
#include <lvgl.h>
LV_IMAGE_DECLARE(pager_snake_icon);
LV_IMAGE_DECLARE(pager_maze_icon);
LV_IMAGE_DECLARE(pager_tetris_icon);
LV_IMAGE_DECLARE(pager_sokoban_icon);
LV_IMAGE_DECLARE(pager_dino_icon);
LV_IMAGE_DECLARE(pager_racing_icon);
#if defined(ARDUINO_T_VIBE_PAGER)
LV_IMAGE_DECLARE(pager_poker_icon);
LV_IMAGE_DECLARE(pager_piano_icon);
LV_IMAGE_DECLARE(pager_club);
LV_IMAGE_DECLARE(pager_diamond);
LV_IMAGE_DECLARE(pager_heart);
LV_IMAGE_DECLARE(pager_spade);
LV_IMAGE_DECLARE(pager_card_back);
#endif
#endif
