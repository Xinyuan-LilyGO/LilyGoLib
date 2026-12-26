/**
 * @file      BleKeyboard.h
 * @license   MIT
 * @copyright Copyright (c) 2026  ShenZhen XinYuan Electronic Technology Co., Ltd
 * @date      2026-12-26
 *
 * Provides the BLE HID keyboard used by the BLEKeyboard example.
 */
#pragma once

#include <Arduino.h>
#include <NimBLECharacteristic.h>
#include <NimBLEHIDDevice.h>

#include <stdint.h>
#include <string>

class BleKeyboard : public Print {
public:
    explicit BleKeyboard(const char *deviceName = "ESP32 Bluetooth Keyboard",
                         const char *deviceManufacturer = "Espressif",
                         uint8_t batteryLevel = 100);

    bool begin();
    void end();
    bool isConnected() const;

    size_t write(uint8_t value) override;
    size_t write(const uint8_t *buffer, size_t size) override;

private:
    bool sendReport(const uint8_t *report, size_t size);

    uint8_t batteryLevel_;
    std::string deviceName_;
    std::string deviceManufacturer_;
    NimBLEHIDDevice *hid_;
    NimBLECharacteristic *inputKeyboard_;
};
