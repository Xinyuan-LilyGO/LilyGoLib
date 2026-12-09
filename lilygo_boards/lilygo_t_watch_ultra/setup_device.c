/*
 * SPDX-FileCopyrightText: 2026 LilyGoLib Contributors
 *
 * SPDX-License-Identifier: MIT
 */

#include <stdint.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_bit_defs.h"
#include "esp_board_device.h"
#include "esp_board_entry.h"
#include "esp_board_manager.h"
#include "esp_check.h"
#include "esp_io_expander.h"
#include "esp_lcd_panel_ops.h"

#if CONFIG_ESP_BOARD_DEV_FS_FAT_SUPPORT
#include "dev_fs_fat.h"
#endif

static const char *TAG = "lilygo_t_watch_ultra";

#if __has_include("esp_lcd_co5300.h")
#include "esp_lcd_co5300.h"

// LilyGoWatchUltra.cpp's 2.06-inch panel table. LilyGoDispQSPI sends it twice.
#define ULTRA_CO5300_COMMANDS \
    {0xFE, (const uint8_t[]){0x00}, 1, 0}, \
    {0xC4, (const uint8_t[]){0x80}, 1, 0}, \
    {0x3A, (const uint8_t[]){0x55}, 1, 0}, \
    {0x35, (const uint8_t[]){0x00}, 1, 0}, \
    {0x53, (const uint8_t[]){0x20}, 1, 0}, \
    {0x63, (const uint8_t[]){0xFF}, 1, 0}, \
    {0x2A, (const uint8_t[]){0x00, 0x16, 0x01, 0xAF}, 4, 0}, \
    {0x2B, (const uint8_t[]){0x00, 0x00, 0x01, 0xF5}, 4, 0}, \
    {0x11, NULL, 0, 120}, \
    {0x29, NULL, 0, 120}, \
    {0x51, (const uint8_t[]){0x00}, 1, 0}

static const co5300_lcd_init_cmd_t s_panel_commands[] = {
    ULTRA_CO5300_COMMANDS,
    ULTRA_CO5300_COMMANDS,
};
#undef ULTRA_CO5300_COMMANDS

__attribute__((weak)) esp_err_t lcd_panel_factory_entry_t(esp_lcd_panel_io_handle_t io,
                                                        const esp_lcd_panel_dev_config_t *config,
                                                        esp_lcd_panel_handle_t *ret_panel)
{
    static const co5300_vendor_config_t vendor_config = {
        .init_cmds = s_panel_commands,
        .init_cmds_size = sizeof(s_panel_commands) / sizeof(s_panel_commands[0]),
        .flags.use_qspi_interface = 1,
    };
    esp_lcd_panel_dev_config_t panel_config = *config;
    panel_config.vendor_config = (void *)&vendor_config;
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_co5300(io, &panel_config, ret_panel), TAG, "Create CO5300 failed");
    // POR plus the XL9555 display enable match the BSP's reset policy.
    return esp_lcd_panel_set_gap(*ret_panel, 22, 0);
}
#endif

#if __has_include("esp_io_expander_tca95xx_16bit.h")
#include "esp_io_expander_tca95xx_16bit.h"

__attribute__((weak)) esp_err_t io_expander_factory_entry_t(i2c_master_bus_handle_t bus, uint16_t address,
                                                           esp_io_expander_handle_t *ret_expander)
{
    // XL9555 uses the TCA9555 register layout.
    return esp_io_expander_new_i2c_tca95xx_16bit(bus, address, ret_expander);
}
#endif

#if __has_include("esp_lcd_touch_cst92xx.h")
#include "esp_lcd_touch_cst92xx.h"

__attribute__((weak)) esp_err_t lcd_touch_factory_entry_t(esp_lcd_panel_io_handle_t io,
                                                        const esp_lcd_touch_config_t *config,
                                                        esp_lcd_touch_handle_t *ret_touch)
{
    // The driver communicates through this IO handle at the address set in YAML.
    return esp_lcd_touch_new_i2c_cst92xx(io, config, ret_touch);
}
#endif

static int touch_reset_init(void *config, int config_size, void **device_handle)
{
    (void)config_size;
    esp_io_expander_handle_t *expander = NULL;
    ESP_RETURN_ON_ERROR(esp_board_device_get_handle("gpio_expander_xl9555", (void **)&expander),
                        TAG, "Get XL9555 failed");
    ESP_RETURN_ON_FALSE(expander && *expander, ESP_ERR_INVALID_STATE, TAG, "XL9555 not ready");
    ESP_RETURN_ON_ERROR(esp_io_expander_set_level(*expander, IO_EXPANDER_PIN_NUM_8, 0),
                        TAG, "Assert CST9217 reset failed");
    vTaskDelay(pdMS_TO_TICKS(20));
    ESP_RETURN_ON_ERROR(esp_io_expander_set_level(*expander, IO_EXPANDER_PIN_NUM_8, 1),
                        TAG, "Release CST9217 reset failed");
    vTaskDelay(pdMS_TO_TICKS(60));
    *device_handle = config;
    return ESP_OK;
}

static int touch_reset_deinit(void *device_handle)
{
    (void)device_handle;
    return ESP_OK;
}

CUSTOM_DEVICE_IMPLEMENT(touch_reset, touch_reset_init, touch_reset_deinit);

static esp_err_t deselect_spi_devices(void)
{
    // Keep NFC, MicroSD and LoRa deselected before using their shared SPI bus.
    // The BSP also releases the LoRa reset line at startup.
    const gpio_num_t pins[] = {GPIO_NUM_4, GPIO_NUM_21, GPIO_NUM_36, GPIO_NUM_47};
    gpio_config_t config = {
        .mode = GPIO_MODE_OUTPUT,
    };
    for (size_t i = 0; i < sizeof(pins) / sizeof(pins[0]); i++) {
        ESP_RETURN_ON_ERROR(gpio_set_level(pins[i], 1), TAG, "Set SPI idle level failed");
        config.pin_bit_mask |= BIT64(pins[i]);
    }
    return gpio_config(&config);
}

esp_err_t esp_board_runtime_pre_init(void)
{
    ESP_RETURN_ON_ERROR(deselect_spi_devices(), TAG, "Configure SPI chip selects failed");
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
