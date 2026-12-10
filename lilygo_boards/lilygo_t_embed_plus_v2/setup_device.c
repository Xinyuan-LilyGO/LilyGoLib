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
#include "driver/i2c_master.h"
#include "esp_bit_defs.h"
#include "esp_check.h"
#include "esp_lcd_panel_interface.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_st7789.h"

#include "esp_io_expander.h"
#if __has_include("esp_io_expander_tca95xx_16bit.h")
#include "esp_io_expander_tca95xx_16bit.h"
#define LILYGO_HAS_TCA95XX_16BIT 1
#endif

#include "esp_board_device.h"

#include "esp_board_entry.h"

static const char *TAG = "lilygo_t_embed_plus_v2";

static int spi_cs_idle_init(void *config, int config_size, void **device_handle)
{
    (void)config_size;
    const gpio_num_t idle_high_pins[] = {GPIO_NUM_41, GPIO_NUM_13, GPIO_NUM_12, GPIO_NUM_47, GPIO_NUM_45};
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

#if defined(LILYGO_HAS_TCA95XX_16BIT)
static esp_err_t clear_xl9555_polarity(i2c_master_bus_handle_t bus, uint16_t address)
{
    const i2c_device_config_t config = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = address,
        .scl_speed_hz = 100000,
    };
    i2c_master_dev_handle_t device = NULL;
    ESP_RETURN_ON_ERROR(i2c_master_bus_add_device(bus, &config, &device),
                        TAG, "Add XL9555 polarity register device failed");

    // The TCA95xx driver initializes direction and output registers.
    const uint8_t polarity_port0[] = {0x04, 0};
    const uint8_t polarity_port1[] = {0x05, 0};
    esp_err_t ret = i2c_master_transmit(device, polarity_port0, sizeof(polarity_port0), 100);
    if (ret == ESP_OK) {
        ret = i2c_master_transmit(device, polarity_port1, sizeof(polarity_port1), 100);
    }
    esp_err_t remove_ret = i2c_master_bus_rm_device(device);
    return ret == ESP_OK ? remove_ret : ret;
}
#endif

__attribute__((weak)) esp_err_t io_expander_factory_entry_t(i2c_master_bus_handle_t bus, uint16_t address,
                                                           esp_io_expander_handle_t *expander)
{
#if defined(LILYGO_HAS_TCA95XX_16BIT)
    ESP_RETURN_ON_ERROR(clear_xl9555_polarity(bus, address), TAG, "Clear XL9555 polarity failed");
    ESP_RETURN_ON_ERROR(esp_io_expander_new_i2c_tca95xx_16bit(bus, address, expander),
                        TAG, "Create XL9555 failed");

    // Preload P00-P07 and P10 while they are still inputs. Use the driver
    // callbacks so its cached output register tracks the initial latch state.
    uint32_t outputs;
    ESP_RETURN_ON_ERROR((*expander)->read_output_reg(*expander, &outputs),
                        TAG, "Read XL9555 output latch failed");
    return (*expander)->write_output_reg(*expander, outputs & ~(BIT(9) - 1));
#else
    (void)bus;
    (void)address;
    (void)expander;
    return ESP_ERR_NOT_SUPPORTED;
#endif
}

static esp_err_t reset_lcd(void)
{
    esp_io_expander_handle_t *expander = NULL;
    ESP_RETURN_ON_ERROR(esp_board_device_get_handle("gpio_expander_xl9555", (void **)&expander),
                        TAG, "Get XL9555 handle failed");
    ESP_RETURN_ON_FALSE(expander != NULL && *expander != NULL, ESP_ERR_INVALID_STATE,
                        TAG, "XL9555 is unavailable");
    const uint32_t lcd_reset_pin = IO_EXPANDER_PIN_NUM_2;
    ESP_RETURN_ON_ERROR(esp_io_expander_set_level(*expander, lcd_reset_pin, 0), TAG, "Assert LCD reset failed");
    vTaskDelay(pdMS_TO_TICKS(20));
    ESP_RETURN_ON_ERROR(esp_io_expander_set_level(*expander, lcd_reset_pin, 1), TAG, "Release LCD reset failed");
    vTaskDelay(pdMS_TO_TICKS(120));
    return ESP_OK;
}

typedef struct {
    uint8_t command;
    uint8_t param_count;
    uint8_t delay_ms;
    uint8_t params[14];
} lilygo_st7789_cmd_t;

typedef struct st7789_panel_context {
    esp_lcd_panel_t *panel;
    esp_lcd_panel_io_handle_t io;
    esp_err_t (*init)(esp_lcd_panel_t *panel);
    esp_err_t (*del)(esp_lcd_panel_t *panel);
    struct st7789_panel_context *next;
} st7789_panel_context_t;

static portMUX_TYPE s_panel_context_lock = portMUX_INITIALIZER_UNLOCKED;
static st7789_panel_context_t *s_panel_contexts;

// Initialization sequence from src/LilyGo_T_Embed_Plus_V2.cpp.
static const lilygo_st7789_cmd_t s_panel_commands[] = {
    {0x11, 0, 120, {0}},
    {0x13, 0, 0, {0}},
    {0x3A, 1, 0, {0x05}},
    {0xB2, 5, 0, {0x0B, 0x0B, 0x00, 0x33, 0x33}},
    {0xB7, 1, 0, {0x75}},
    {0xBB, 1, 0, {0x28}},
    {0xC0, 1, 0, {0x2C}},
    {0xC2, 1, 0, {0x01}},
    {0xC3, 1, 0, {0x1F}},
    {0xC6, 1, 0, {0x13}},
    {0xD0, 1, 0, {0xA7}},
    {0xD0, 2, 0, {0xA4, 0xA1}},
    {0xD6, 1, 0, {0xA1}},
    {0xE0, 14, 0, {0xF0, 0x05, 0x0A, 0x06, 0x06, 0x03, 0x2B, 0x32, 0x43, 0x36, 0x11, 0x10, 0x2B, 0x32}},
    {0xE1, 14, 0, {0xF0, 0x08, 0x0C, 0x0B, 0x09, 0x24, 0x2B, 0x22, 0x43, 0x38, 0x15, 0x16, 0x2F, 0x37}},
    {0x21, 0, 0, {0}},
    {0x29, 0, 120, {0}},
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

    // Let the native driver set RAMCTRL and initialize its register state.
    esp_err_t ret = context->init(panel);
    const size_t command_count = sizeof(s_panel_commands) / sizeof(s_panel_commands[0]);
    for (size_t i = 0; ret == ESP_OK && i < command_count; i++) {
        const lilygo_st7789_cmd_t *command = &s_panel_commands[i];
        ret = esp_lcd_panel_io_tx_param(context->io, command->command, command->params, command->param_count);
        if (ret == ESP_OK && command->delay_ms != 0) {
            vTaskDelay(pdMS_TO_TICKS(command->delay_ms));
        }
    }
    if (ret == ESP_OK) {
        ret = esp_lcd_panel_set_gap(panel, 0, 35);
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

__attribute__((weak)) esp_err_t lcd_panel_factory_entry_t(
    esp_lcd_panel_io_handle_t io, const esp_lcd_panel_dev_config_t *panel_dev_config,
    esp_lcd_panel_handle_t *ret_panel)
{
    if (ret_panel == NULL) {
        return ESP_ERR_INVALID_ARG;
    }
    ESP_RETURN_ON_ERROR(reset_lcd(), TAG, "Reset ST7789 failed");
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
