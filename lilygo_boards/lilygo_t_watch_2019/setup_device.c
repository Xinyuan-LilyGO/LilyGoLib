/*
 * SPDX-FileCopyrightText: 2026 LilyGoLib Contributors
 *
 * SPDX-License-Identifier: MIT
 */

#include <stdint.h>
#include <stdlib.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_lcd_panel_interface.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_st7789.h"

#include "esp_board_manager.h"

#if CONFIG_ESP_BOARD_DEV_FS_FAT_SUPPORT
#include "dev_fs_fat.h"
#include "esp_board_device.h"
#endif

typedef struct {
    uint8_t command;
    uint8_t param_count;
    uint8_t delay_ms;
    uint8_t params[14];
} st7789_command_t;

typedef struct st7789_context {
    esp_lcd_panel_handle_t panel;
    esp_lcd_panel_io_handle_t io;
    esp_err_t (*init)(esp_lcd_panel_t *panel);
    esp_err_t (*del)(esp_lcd_panel_t *panel);
    struct st7789_context *next;
} st7789_context_t;

static portMUX_TYPE s_context_lock = portMUX_INITIALIZER_UNLOCKED;
static st7789_context_t *s_contexts;

// Active T-Watch sequence in src/display/LilyGoDispInterface.cpp.
static const st7789_command_t s_panel_commands[] = {
    {0x11, 0, 120, {0}},
    {0xB2, 5, 0, {0x1F, 0x1F, 0x00, 0x33, 0x33}},
    {0x35, 1, 0, {0x00}},
    {0x36, 1, 0, {0x00}},
    {0x3A, 1, 0, {0x05}},
    {0xB7, 1, 0, {0x00}},
    {0xBB, 1, 0, {0x36}},
    {0xC0, 1, 0, {0x2C}},
    {0xC2, 1, 0, {0x01}},
    {0xC3, 1, 0, {0x13}},
    {0xC4, 1, 0, {0x20}},
    {0xC6, 1, 0, {0x13}},
    {0xD6, 1, 0, {0xA1}},
    {0xD0, 2, 0, {0xA4, 0xA1}},
    {0xD6, 1, 0, {0xA1}},
    {0xE0, 14, 0, {0xF0, 0x08, 0x0E, 0x09, 0x08, 0x04, 0x2F, 0x33, 0x45, 0x36, 0x13, 0x12, 0x2A, 0x2D}},
    {0xE1, 14, 0, {0xF0, 0x0E, 0x12, 0x0C, 0x0A, 0x15, 0x2E, 0x32, 0x44, 0x39, 0x17, 0x18, 0x2B, 0x2F}},
    {0xE4, 3, 0, {0x1D, 0x00, 0x00}},
};

static void add_context(st7789_context_t *context)
{
    portENTER_CRITICAL(&s_context_lock);
    context->next = s_contexts;
    s_contexts = context;
    portEXIT_CRITICAL(&s_context_lock);
}

// Claim the per-panel entry without holding the lock across driver calls.
static st7789_context_t *take_context(esp_lcd_panel_t *panel)
{
    portENTER_CRITICAL(&s_context_lock);
    st7789_context_t **entry = &s_contexts;
    while (*entry != NULL && (*entry)->panel != panel) {
        entry = &(*entry)->next;
    }
    st7789_context_t *context = *entry;
    if (context != NULL) {
        *entry = context->next;
    }
    portEXIT_CRITICAL(&s_context_lock);
    return context;
}

static esp_err_t watch_st7789_init(esp_lcd_panel_t *panel)
{
    st7789_context_t *context = take_context(panel);
    if (context == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    // The IDF driver configures RAMCTRL for little-endian RGB565.
    esp_err_t ret = context->init(panel);
    for (size_t i = 0; ret == ESP_OK && i < sizeof(s_panel_commands) / sizeof(s_panel_commands[0]); i++) {
        const st7789_command_t *command = &s_panel_commands[i];
        ret = esp_lcd_panel_io_tx_param(context->io, command->command, command->params, command->param_count);
        if (ret == ESP_OK && command->delay_ms) {
            vTaskDelay(pdMS_TO_TICKS(command->delay_ms));
        }
    }
    if (ret == ESP_OK) {
        ret = esp_lcd_panel_set_gap(panel, 0, 0);
    }
    add_context(context);
    return ret;
}

static esp_err_t watch_st7789_del(esp_lcd_panel_t *panel)
{
    st7789_context_t *context = take_context(panel);
    if (context == NULL) {
        return ESP_ERR_INVALID_STATE;
    }
    esp_err_t ret = context->del(panel);
    if (ret == ESP_OK) {
        free(context);
    } else {
        add_context(context);
    }
    return ret;
}

__attribute__((weak)) esp_err_t lcd_panel_factory_entry_t(esp_lcd_panel_io_handle_t io,
                                                        const esp_lcd_panel_dev_config_t *config,
                                                        esp_lcd_panel_handle_t *ret_panel)
{
    st7789_context_t *context = malloc(sizeof(*context));
    if (context == NULL) {
        return ESP_ERR_NO_MEM;
    }
    esp_lcd_panel_handle_t panel = NULL;
    esp_err_t ret = esp_lcd_new_panel_st7789(io, config, &panel);
    if (ret != ESP_OK) {
        free(context);
        return ret;
    }
    *context = (st7789_context_t) {
        .panel = panel,
        .io = io,
        .init = panel->init,
        .del = panel->del,
    };
    panel->init = watch_st7789_init;
    panel->del = watch_st7789_del;
    add_context(context);
    *ret_panel = panel;
    return ESP_OK;
}

#if __has_include("esp_lcd_touch_ft5x06.h")
#include "esp_lcd_touch_ft5x06.h"

__attribute__((weak)) esp_err_t lcd_touch_factory_entry_t(esp_lcd_panel_io_handle_t io,
                                                        const esp_lcd_touch_config_t *config,
                                                        esp_lcd_touch_handle_t *ret_touch)
{
    return esp_lcd_touch_new_i2c_ft5x06(io, config, ret_touch);
}
#endif

esp_err_t esp_board_runtime_pre_init(void)
{
#if CONFIG_ESP_BOARD_DEV_FS_FAT_SUPPORT
    const dev_fs_fat_config_t *generated_config = NULL;
    esp_err_t ret = esp_board_device_get_config("fs_sdcard", (void **)&generated_config);
    if (ret != ESP_OK) {
        return ret;
    }
    // The BMGR 0.7.6 YAML field accepts SDMMC_FREQ_* names. Set the BSP's 4 MHz
    // limit in the runtime copy whenever the YAML still uses the placeholder.
    if (generated_config->frequency == SDMMC_FREQ_PROBING) {
        dev_fs_fat_config_t config = *generated_config;
        config.frequency = 4000;
        return esp_board_device_override_config("fs_sdcard", &config, sizeof(config));
    }
#endif
    return ESP_OK;
}
