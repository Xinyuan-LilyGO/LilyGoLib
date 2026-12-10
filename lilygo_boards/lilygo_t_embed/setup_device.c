/*
 * SPDX-FileCopyrightText: 2026 LilyGoLib Contributors
 *
 * SPDX-License-Identifier: MIT
 */

#include <stdint.h>
#include <stdlib.h>
#include "freertos/FreeRTOS.h"
#include "esp_lcd_panel_interface.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_st7789.h"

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

static portMUX_TYPE s_panel_context_lock = portMUX_INITIALIZER_UNLOCKED;
static st7789_panel_context_t *s_panel_contexts;

// Panel-specific commands from src/LilyGo_T_Embed.cpp.
static const lilygo_st7789_cmd_t s_panel_commands[] = {
    {0xB2, 5, {0x0B, 0x0B, 0x00, 0x33, 0x33}},
    {0xB7, 1, {0x75}},
    {0xBB, 1, {0x28}},
    {0xC0, 1, {0x2C}},
    {0xC2, 1, {0x01}},
    {0xC3, 1, {0x1F}},
    {0xC6, 1, {0x13}},
    {0xD0, 1, {0xA7}},
    {0xD0, 2, {0xA4, 0xA1}},
    {0xD6, 1, {0xA1}},
    {0xE0, 14, {0xF0, 0x05, 0x0A, 0x06, 0x06, 0x03, 0x2B, 0x32, 0x43, 0x36, 0x11, 0x10, 0x2B, 0x32}},
    {0xE1, 14, {0xF0, 0x08, 0x0C, 0x0B, 0x09, 0x24, 0x2B, 0x22, 0x43, 0x38, 0x15, 0x16, 0x2F, 0x37}},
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
