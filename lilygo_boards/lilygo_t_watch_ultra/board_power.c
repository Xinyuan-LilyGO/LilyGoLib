/*
 * SPDX-FileCopyrightText: 2026 LilyGoLib Contributors
 *
 * SPDX-License-Identifier: MIT
 */

#include <stdint.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/i2c_master.h"
#include "esp_bit_defs.h"
#include "esp_board_entry.h"
#include "esp_board_periph.h"
#include "esp_check.h"
#include "gen_board_device_custom.h"

static const char *TAG = "watch_power";

static esp_err_t update_register(i2c_master_dev_handle_t pmic, uint8_t reg, uint8_t mask, uint8_t value)
{
    uint8_t current;
    ESP_RETURN_ON_ERROR(i2c_master_transmit_receive(pmic, &reg, 1, &current, 1, 100),
                        TAG, "Read PMIC register 0x%02x failed", reg);
    const uint8_t data[] = {reg, (current & ~mask) | value};
    return i2c_master_transmit(pmic, data, sizeof(data), 100);
}

static esp_err_t enable_board_rails(i2c_master_dev_handle_t pmic)
{
    const uint8_t id_reg = 0x03;
    uint8_t id;
    ESP_RETURN_ON_ERROR(i2c_master_transmit_receive(pmic, &id_reg, 1, &id, 1, 100), TAG, "Read PMIC ID failed");
    ESP_RETURN_ON_FALSE(id == 0x4A, ESP_ERR_INVALID_RESPONSE, TAG, "Unexpected AXP2101 ID 0x%02x", id);

    // 3.3 V rail settings from AXP2101 and the watch's initPMU().
    // Program voltage before enabling the rails, preserving unrelated bits.
    const struct {
        uint8_t reg;
        uint8_t mask;
        uint8_t value;
    } rails[] = {
        {0x92, 0x1F, 0x1C},  // ALDO1, MicroSD
        {0x93, 0x1F, 0x1C},  // ALDO2, AMOLED
        {0x97, 0x1F, 0x1C},  // BLDO2, amplifier
    };
    for (size_t i = 0; i < sizeof(rails) / sizeof(rails[0]); i++) {
        ESP_RETURN_ON_ERROR(update_register(pmic, rails[i].reg, rails[i].mask, rails[i].value),
                            TAG, "Set PMIC rail voltage failed");
    }
    const uint8_t enable_mask = BIT(0) | BIT(1) | BIT(5);
    return update_register(pmic, 0x90, enable_mask, enable_mask);
}

static int board_power_init(void *config, int config_size, void **device_handle)
{
    const dev_custom_board_power_config_t *cfg = config;
    if (config_size != sizeof(*cfg)) {
        return ESP_ERR_INVALID_ARG;
    }
    void *bus = NULL;
    ESP_RETURN_ON_ERROR(esp_board_periph_ref_handle(cfg->peripheral_name, &bus), TAG, "Get PMIC I2C bus failed");

    const i2c_device_config_t dev_config = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = cfg->i2c_addr,
        .scl_speed_hz = 100000,
    };
    i2c_master_dev_handle_t pmic = NULL;
    esp_err_t ret = i2c_master_bus_add_device(bus, &dev_config, &pmic);
    if (ret == ESP_OK) {
        ret = enable_board_rails(pmic);
        esp_err_t remove_ret = i2c_master_bus_rm_device(pmic);
        if (ret == ESP_OK) {
            ret = remove_ret;
        }
    }
    esp_err_t release_ret = esp_board_periph_unref_handle(cfg->peripheral_name);
    if (ret == ESP_OK) {
        ret = release_ret;
    }
    ESP_RETURN_ON_ERROR(ret, TAG, "Configure PMIC rails failed");

    vTaskDelay(pdMS_TO_TICKS(20));
    *device_handle = config;
    return ESP_OK;
}

static int board_power_deinit(void *device_handle)
{
    // The application can take over the PMIC on i2c_system after initialization.
    (void)device_handle;
    return ESP_OK;
}

CUSTOM_DEVICE_IMPLEMENT(board_power, board_power_init, board_power_deinit);
