/*
 * SPDX-FileCopyrightText: 2026 LilyGoLib Contributors
 *
 * SPDX-License-Identifier: MIT
 */

#include <stdint.h>

#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_bit_defs.h"
#include "esp_check.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"

#include "esp_io_expander.h"
#if __has_include("esp_io_expander_tca95xx_16bit.h")
#include "esp_io_expander_tca95xx_16bit.h"
#define LILYGO_HAS_TCA95XX_16BIT 1
#endif
#include "esp_lcd_st7796.h"

#include "esp_board_entry.h"

static const char *TAG = "lilygo_t_lora_pager";

static int spi_cs_idle_init(void *config, int config_size, void **device_handle)
{
    (void)config_size;
    const gpio_num_t idle_high_pins[] = {GPIO_NUM_38, GPIO_NUM_39, GPIO_NUM_36, GPIO_NUM_21, GPIO_NUM_47};
    gpio_config_t gpio = {
        .mode = GPIO_MODE_OUTPUT,
    };

    // Set the output latches before enabling the outputs.
    for (size_t i = 0; i < sizeof(idle_high_pins) / sizeof(idle_high_pins[0]); i++) {
        ESP_RETURN_ON_ERROR(gpio_set_level(idle_high_pins[i], 1), TAG, "Set SPI idle level failed");
        gpio.pin_bit_mask |= BIT64(idle_high_pins[i]);
    }
    ESP_RETURN_ON_ERROR(gpio_config(&gpio), TAG, "Configure SPI idle pins failed");
    *device_handle = config;
    return ESP_OK;
}

static int spi_cs_idle_deinit(void *device_handle)
{
    // Keep inactive targets deselected after the SPI bus is released.
    (void)device_handle;
    return ESP_OK;
}

CUSTOM_DEVICE_IMPLEMENT(spi_cs_idle, spi_cs_idle_init, spi_cs_idle_deinit);

__attribute__((weak)) esp_err_t io_expander_factory_entry_t(i2c_master_bus_handle_t bus, uint16_t address,
                                                           esp_io_expander_handle_t *expander)
{
#if defined(LILYGO_HAS_TCA95XX_16BIT)
    ESP_RETURN_ON_ERROR(esp_io_expander_new_i2c_tca95xx_16bit(bus, address, expander),
                        TAG, "Create XL9555 failed");

    // Preload P01 low while it is an input, using the cached output register.
    uint32_t outputs;
    ESP_RETURN_ON_ERROR((*expander)->read_output_reg(*expander, &outputs),
                        TAG, "Read XL9555 output latch failed");
    return (*expander)->write_output_reg(*expander, outputs & ~IO_EXPANDER_PIN_NUM_1);
#else
    (void)bus;
    (void)address;
    (void)expander;
    return ESP_ERR_NOT_SUPPORTED;
#endif
}

// From src/LilyGo_LoRa_Pager.cpp. The panel driver supplies reset, sleep-out
// and RGB565 setup. BMGR applies the landscape MADCTL, inversion and display-on.
static const st7796_lcd_init_cmd_t s_panel_commands[] = {
    {0xF0, (const uint8_t[]){0xC3}, 1, 0},
    {0xF0, (const uint8_t[]){0xC3}, 1, 0},
    {0xF0, (const uint8_t[]){0x96}, 1, 0},
    {0xB4, (const uint8_t[]){0x01}, 1, 0},
    {0xB6, (const uint8_t[]){0x80, 0x02, 0x3B}, 3, 0},
    {0xE8, (const uint8_t[]){0x40, 0x8A, 0x00, 0x00, 0x29, 0x19, 0xA5, 0x33}, 8, 0},
    {0xC1, (const uint8_t[]){0x06}, 1, 0},
    {0xC2, (const uint8_t[]){0xA7}, 1, 0},
    {0xC5, (const uint8_t[]){0x18}, 1, 120},
    {0xE0, (const uint8_t[]){0xF0, 0x09, 0x0B, 0x06, 0x04, 0x15, 0x2F, 0x54, 0x42, 0x3C, 0x17, 0x14, 0x18, 0x1B, 0x00}, 15, 0},
    {0xE1, (const uint8_t[]){0xE0, 0x09, 0x0B, 0x06, 0x04, 0x03, 0x2B, 0x43, 0x42, 0x3B, 0x16, 0x14, 0x17, 0x1B, 0x00}, 15, 120},
    {0xF0, (const uint8_t[]){0x3C}, 1, 0},
    {0xF0, (const uint8_t[]){0x69}, 1, 120},
};

__attribute__((weak)) esp_err_t lcd_panel_factory_entry_t(esp_lcd_panel_io_handle_t io,
                                                         const esp_lcd_panel_dev_config_t *panel_config,
                                                         esp_lcd_panel_handle_t *ret_panel)
{
    st7796_vendor_config_t vendor = {
        .init_cmds = s_panel_commands,
        .init_cmds_size = sizeof(s_panel_commands) / sizeof(s_panel_commands[0]),
    };
    esp_lcd_panel_dev_config_t config = *panel_config;
    config.vendor_config = &vendor;

    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_st7796(io, &config, ret_panel), TAG, "Create ST7796 failed");
    // BMGR deletes the returned panel if setting the gap fails.
    return esp_lcd_panel_set_gap(*ret_panel, 0, 49);
}
