/*
 * SPDX-FileCopyrightText: 2026 LilyGoLib Contributors
 *
 * SPDX-License-Identifier: MIT
 */

#include <stdint.h>
#include <stdlib.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_check.h"
#include "esp_lcd_panel_interface.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_st7789.h"
#include "sdkconfig.h"
#include "dev_lcd_touch.h"
#include "esp_board_device.h"
#include "esp_board_entry.h"
#include "esp_board_manager.h"
#include "esp_lcd_touch_gt911.h"

#if CONFIG_ESP_BOARD_DEV_FS_FAT_SUPPORT
#include "dev_fs_fat.h"
#endif  /* CONFIG_ESP_BOARD_DEV_FS_FAT_SUPPORT */

typedef struct {
    uint8_t command;
    uint8_t param_count;
    uint8_t params[14];
} lilygo_st7789_cmd_t;

typedef struct st7789_panel_context {
    esp_lcd_panel_t *panel;
    esp_lcd_panel_io_handle_t io;
    esp_err_t (*init)(esp_lcd_panel_t *panel);
    esp_err_t (*del)(esp_lcd_panel_t *panel);
    struct st7789_panel_context *next;
} st7789_panel_context_t;

static const char *TAG = "LILYGO_T_DECK";
static portMUX_TYPE s_panel_context_lock = portMUX_INITIALIZER_UNLOCKED;
static st7789_panel_context_t *s_panel_contexts;

// Panel-specific commands from src/display/TDeckDisplayConfig.h.
static const lilygo_st7789_cmd_t s_panel_commands[] = {
    {0x13, 0, {0}},
    {0xB2, 5, {0x0C, 0x0C, 0x00, 0x33, 0x33}},
    {0xB7, 1, {0x75}},
    {0xBB, 1, {0x1A}},
    {0xC0, 1, {0x2C}},
    {0xC2, 1, {0x01}},
    {0xC3, 1, {0x13}},
    {0xC4, 1, {0x20}},
    {0xC6, 1, {0x0F}},
    {0xE0, 14, {0xD0, 0x0D, 0x14, 0x0D, 0x0D, 0x09, 0x38, 0x44, 0x4E, 0x3A, 0x17, 0x18, 0x2F, 0x30}},
    {0xE1, 14, {0xD0, 0x09, 0x0F, 0x08, 0x07, 0x14, 0x37, 0x44, 0x4D, 0x38, 0x15, 0x16, 0x2C, 0x3E}},
};

static void add_panel_context(st7789_panel_context_t *context)
{
    portENTER_CRITICAL(&s_panel_context_lock);
    context->next = s_panel_contexts;
    s_panel_contexts = context;
    portEXIT_CRITICAL(&s_panel_context_lock);
}

// Claim the context without holding the list lock across panel I/O.
static st7789_panel_context_t *take_panel_context(esp_lcd_panel_t *panel)
{
    portENTER_CRITICAL(&s_panel_context_lock);
    st7789_panel_context_t **entry = &s_panel_contexts;
    while (*entry != NULL && (*entry)->panel != panel) {
        entry = &(*entry)->next;
    }
    st7789_panel_context_t *context = *entry;
    if (context != NULL) {
        *entry = context->next;
        context->next = NULL;
    }
    portEXIT_CRITICAL(&s_panel_context_lock);
    return context;
}

static esp_err_t lilygo_st7789_init(esp_lcd_panel_t *panel)
{
    st7789_panel_context_t *context = take_panel_context(panel);
    if (context == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    // Send the board commands after the native init wakes the panel.
    esp_err_t ret = context->init(panel);
    const size_t command_count = sizeof(s_panel_commands) / sizeof(s_panel_commands[0]);
    for (size_t i = 0; ret == ESP_OK && i < command_count; i++) {
        const lilygo_st7789_cmd_t *command = &s_panel_commands[i];
        ret = esp_lcd_panel_io_tx_param(context->io, command->command, command->params, command->param_count);
    }
    if (ret == ESP_OK) {
        ret = esp_lcd_panel_set_gap(panel, 0, 0);
    }
    add_panel_context(context);
    return ret;
}

static esp_err_t lilygo_st7789_del(esp_lcd_panel_t *panel)
{
    st7789_panel_context_t *context = take_panel_context(panel);
    if (context == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t ret = context->del(panel);
    if (ret == ESP_OK) {
        free(context);
    } else {
        add_panel_context(context);
    }
    return ret;
}

#if CONFIG_ESP_BOARD_DEV_FS_FAT_SUPPORT
static esp_err_t set_sdcard_clock(void)
{
    void *generated_config = NULL;
    esp_err_t ret = esp_board_manager_get_device_config("fs_sdcard", &generated_config);
    if (ret == ESP_BOARD_ERR_DEVICE_NOT_FOUND) {
        return ESP_OK;
    }
    ESP_RETURN_ON_ERROR(ret, TAG, "Get MicroSD configuration");

    // The fs_fat YAML parser only accepts SDMMC_FREQ_* identifiers.
    dev_fs_fat_config_t config = *(const dev_fs_fat_config_t *)generated_config;
    if (config.frequency != SDMMC_FREQ_PROBING) {
        return ESP_OK;
    }
    config.frequency = 800;
    return esp_board_device_override_config("fs_sdcard", &config, sizeof(config));
}
#endif  /* CONFIG_ESP_BOARD_DEV_FS_FAT_SUPPORT */

esp_err_t esp_board_runtime_pre_init(void)
{
    // Match the LCD, MicroSD, and optional LoRa chip selects in the board pin map.
    const gpio_num_t chip_selects[] = {GPIO_NUM_12, GPIO_NUM_39, GPIO_NUM_9};
    gpio_config_t cs = {
        .mode = GPIO_MODE_OUTPUT,
    };
    for (size_t i = 0; i < sizeof(chip_selects) / sizeof(chip_selects[0]); i++) {
        gpio_num_t pin = chip_selects[i];
        ESP_RETURN_ON_ERROR(gpio_set_level(pin, 1), TAG, "Deselect SPI device");
        cs.pin_bit_mask |= 1ULL << pin;
    }
    ESP_RETURN_ON_ERROR(gpio_config(&cs), TAG, "Configure SPI chip selects");
    ESP_RETURN_ON_ERROR(gpio_pullup_en(GPIO_NUM_38), TAG, "Bias shared SPI MISO high");

#if CONFIG_ESP_BOARD_DEV_FS_FAT_SUPPORT
    return set_sdcard_clock();
#else
    return ESP_OK;
#endif  /* CONFIG_ESP_BOARD_DEV_FS_FAT_SUPPORT */
}

__attribute__((weak)) esp_err_t lcd_panel_factory_entry_t(
    esp_lcd_panel_io_handle_t io, const esp_lcd_panel_dev_config_t *panel_dev_config,
    esp_lcd_panel_handle_t *ret_panel)
{
    if (ret_panel == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    st7789_panel_context_t *context = malloc(sizeof(*context));
    if (context == NULL) {
        return ESP_ERR_NO_MEM;
    }

    esp_lcd_panel_handle_t panel;
    esp_err_t ret = esp_lcd_new_panel_st7789(io, panel_dev_config, &panel);
    if (ret != ESP_OK) {
        free(context);
        return ret;
    }

    *context = (st7789_panel_context_t) {
        .panel = panel,
        .io = io,
        .init = panel->init,
        .del = panel->del,
    };
    panel->init = lilygo_st7789_init;
    panel->del = lilygo_st7789_del;
    add_panel_context(context);
    *ret_panel = panel;
    return ESP_OK;
}

__attribute__((weak)) esp_err_t lcd_touch_factory_entry_t(
    esp_lcd_panel_io_handle_t io, const esp_lcd_touch_config_t *touch_dev_config,
    esp_lcd_touch_handle_t *ret_touch)
{
    return esp_lcd_touch_new_i2c_gt911(io, touch_dev_config, ret_touch);
}

static int lcd_touch_wake_init(void *config, int config_size, void **device_handle)
{
    (void)config_size;
    void *touch_config = NULL;
    ESP_RETURN_ON_ERROR(esp_board_manager_get_device_config("lcd_touch", &touch_config),
                        TAG, "Get GT911 configuration");
    const dev_lcd_touch_config_t *touch = touch_config;
    gpio_num_t pin = touch->touch_config.int_gpio_num;
    if (pin != GPIO_NUM_NC) {
        ESP_RETURN_ON_ERROR(gpio_set_level(pin, 1), TAG, "Set GT911 wake level");
        gpio_config_t gpio = {
            .pin_bit_mask = 1ULL << pin,
            .mode = GPIO_MODE_OUTPUT,
        };
        ESP_RETURN_ON_ERROR(gpio_config(&gpio), TAG, "Drive GT911 INT high");
        vTaskDelay(pdMS_TO_TICKS(8));
        ESP_RETURN_ON_ERROR(gpio_set_direction(pin, GPIO_MODE_INPUT), TAG, "Release GT911 INT");
    }
    *device_handle = config;
    return ESP_OK;
}

static int lcd_touch_wake_deinit(void *device_handle)
{
    (void)device_handle;
    return ESP_OK;
}

CUSTOM_DEVICE_IMPLEMENT(lcd_touch_wake, lcd_touch_wake_init, lcd_touch_wake_deinit);
