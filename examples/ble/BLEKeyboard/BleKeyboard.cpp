/**
 * @file      BleKeyboard.cpp
 * @license   MIT
 * @copyright Copyright (c) 2026  ShenZhen XinYuan Electronic Technology Co., Ltd
 * @date      2026-12-26
 *
 * Implements the BLE HID keyboard used by the BLEKeyboard example.
 */
#include "BleKeyboard.h"

#include <HIDTypes.h>
#include <NimBLEAdvertisementData.h>
#include <NimBLEConnInfo.h>
#include <NimBLEDevice.h>
#include <NimBLEServer.h>

namespace {

constexpr uint8_t KEYBOARD_REPORT_ID = 1;
constexpr size_t KEYBOARD_REPORT_SIZE = 8;

bool keyboardConnected = false;

const uint8_t hidReportDescriptor[] = {
    USAGE_PAGE(1),      0x01,
    USAGE(1),           0x06,
    COLLECTION(1),      0x01,
    REPORT_ID(1),       KEYBOARD_REPORT_ID,
    USAGE_PAGE(1),      0x07,
    USAGE_MINIMUM(1),   0xE0,
    USAGE_MAXIMUM(1),   0xE7,
    LOGICAL_MINIMUM(1), 0x00,
    LOGICAL_MAXIMUM(1), 0x01,
    REPORT_SIZE(1),     0x01,
    REPORT_COUNT(1),    0x08,
    HIDINPUT(1),        0x02,
    REPORT_COUNT(1),    0x01,
    REPORT_SIZE(1),     0x08,
    HIDINPUT(1),        0x01,
    REPORT_COUNT(1),    0x05,
    REPORT_SIZE(1),     0x01,
    USAGE_PAGE(1),      0x08,
    USAGE_MINIMUM(1),   0x01,
    USAGE_MAXIMUM(1),   0x05,
    HIDOUTPUT(1),       0x02,
    REPORT_COUNT(1),    0x01,
    REPORT_SIZE(1),     0x03,
    HIDOUTPUT(1),       0x01,
    REPORT_COUNT(1),    0x06,
    REPORT_SIZE(1),     0x08,
    LOGICAL_MINIMUM(1), 0x00,
    LOGICAL_MAXIMUM(1), 0x65,
    USAGE_PAGE(1),      0x07,
    USAGE_MINIMUM(1),   0x00,
    USAGE_MAXIMUM(1),   0x65,
    HIDINPUT(1),        0x00,
    END_COLLECTION(0),
};

class KeyboardServerCallbacks : public NimBLEServerCallbacks {
    void onConnect(NimBLEServer *server, NimBLEConnInfo &connInfo) override
    {
        (void)server;
        (void)connInfo;
        keyboardConnected = true;
    }

    void onDisconnect(NimBLEServer *server, NimBLEConnInfo &connInfo, int reason) override
    {
        (void)server;
        (void)connInfo;
        (void)reason;
        keyboardConnected = false;
        NimBLEDevice::startAdvertising();
    }

    void onAuthenticationComplete(NimBLEConnInfo &connInfo) override
    {
        if (!connInfo.isEncrypted()) {
            NimBLEDevice::getServer()->disconnect(connInfo.getConnHandle());
        }
    }
};

KeyboardServerCallbacks serverCallbacks;

bool keyForCharacter(uint8_t character, uint8_t &modifier, uint8_t &key)
{
    modifier = 0;
    if (character >= 'a' && character <= 'z') {
        key = static_cast<uint8_t>(0x04 + character - 'a');
        return true;
    }
    if (character >= 'A' && character <= 'Z') {
        modifier = 0x02;
        key = static_cast<uint8_t>(0x04 + character - 'A');
        return true;
    }
    if (character >= '1' && character <= '9') {
        key = static_cast<uint8_t>(0x1E + character - '1');
        return true;
    }
    if (character == '0') {
        key = 0x27;
        return true;
    }

    switch (character) {
    case ' ':
        key = 0x2C;
        return true;
    case '\n':
        key = 0x28;
        return true;
    case '\t':
        key = 0x2B;
        return true;
    case '\b':
        key = 0x2A;
        return true;
    case '-': key = 0x2D; return true;
    case '_': modifier = 0x02; key = 0x2D; return true;
    case '=': key = 0x2E; return true;
    case '+': modifier = 0x02; key = 0x2E; return true;
    case '[': key = 0x2F; return true;
    case '{': modifier = 0x02; key = 0x2F; return true;
    case ']': key = 0x30; return true;
    case '}': modifier = 0x02; key = 0x30; return true;
    case '\\': key = 0x31; return true;
    case '|': modifier = 0x02; key = 0x31; return true;
    case ';': key = 0x33; return true;
    case ':': modifier = 0x02; key = 0x33; return true;
    case '\'': key = 0x34; return true;
    case '"': modifier = 0x02; key = 0x34; return true;
    case '`': key = 0x35; return true;
    case '~': modifier = 0x02; key = 0x35; return true;
    case ',': key = 0x36; return true;
    case '<': modifier = 0x02; key = 0x36; return true;
    case '.': key = 0x37; return true;
    case '>': modifier = 0x02; key = 0x37; return true;
    case '/': key = 0x38; return true;
    case '?': modifier = 0x02; key = 0x38; return true;
    case '!': modifier = 0x02; key = 0x1E; return true;
    case '@': modifier = 0x02; key = 0x1F; return true;
    case '#': modifier = 0x02; key = 0x20; return true;
    case '$': modifier = 0x02; key = 0x21; return true;
    case '%': modifier = 0x02; key = 0x22; return true;
    case '^': modifier = 0x02; key = 0x23; return true;
    case '&': modifier = 0x02; key = 0x24; return true;
    case '*': modifier = 0x02; key = 0x25; return true;
    case '(' : modifier = 0x02; key = 0x26; return true;
    case ')' : modifier = 0x02; key = 0x27; return true;
    default:
        return false;
    }
}

} // namespace

BleKeyboard::BleKeyboard(const char *deviceName,
                         const char *deviceManufacturer,
                         uint8_t batteryLevel)
    : batteryLevel_(batteryLevel),
      deviceName_(deviceName ? deviceName : "ESP32 Bluetooth Keyboard"),
      deviceManufacturer_(deviceManufacturer ? deviceManufacturer : "Espressif"),
      hid_(nullptr),
      inputKeyboard_(nullptr)
{
}

bool BleKeyboard::begin()
{
    if (hid_) {
        return true;
    }

    NimBLEDevice::init(deviceName_);
    NimBLEServer *server = NimBLEDevice::createServer();
    server->setCallbacks(&serverCallbacks, false);

    hid_ = new NimBLEHIDDevice(server);
    inputKeyboard_ = hid_->getInputReport(KEYBOARD_REPORT_ID);
    hid_->setManufacturer(deviceManufacturer_);
    hid_->setPnp(0x02, 0x05AC, 0x820A, 0x0210);
    hid_->setHidInfo(0x00, 0x01);
    hid_->setReportMap((uint8_t *)hidReportDescriptor, sizeof(hidReportDescriptor));
    hid_->startServices();

    NimBLEDevice::setSecurityAuth(false, false, false);

    NimBLEAdvertising *advertising = server->getAdvertising();
    advertising->reset();
    advertising->clearData();
    advertising->setPreferredParams(160, 320);

    NimBLEAdvertisementData advData;
    advData.setFlags(BLE_HS_ADV_F_BREDR_UNSUP | BLE_HS_ADV_F_DISC_GEN);
    advData.setName(deviceName_, true);
    advData.addServiceUUID(NimBLEUUID((uint16_t)0x1812));
    advData.setAppearance(HID_KEYBOARD);

    NimBLEAdvertisementData scanResponseData;
    if (!deviceManufacturer_.empty()) {
        scanResponseData.setManufacturerData(deviceManufacturer_);
    }

    advertising->setAdvertisementData(advData);
    advertising->setScanResponseData(scanResponseData);
    advertising->enableScanResponse(true);
    advertising->setConnectableMode(BLE_GAP_CONN_MODE_UND);
    advertising->start();

    hid_->setBatteryLevel(batteryLevel_);
    return true;
}

void BleKeyboard::end()
{
    NimBLEDevice::deinit(true);
    keyboardConnected = false;
    hid_ = nullptr;
    inputKeyboard_ = nullptr;
}

bool BleKeyboard::isConnected() const
{
    return keyboardConnected;
}

bool BleKeyboard::sendReport(const uint8_t *report, size_t size)
{
    if (!isConnected() || !inputKeyboard_) {
        return false;
    }
    inputKeyboard_->setValue(report, size);
    inputKeyboard_->notify();
    delay(7);
    return true;
}

size_t BleKeyboard::write(uint8_t value)
{
    uint8_t modifier = 0;
    uint8_t key = 0;
    if (!keyForCharacter(value, modifier, key)) {
        return 0;
    }

    uint8_t report[KEYBOARD_REPORT_SIZE] = {modifier, 0, key, 0, 0, 0, 0, 0};
    if (!sendReport(report, sizeof(report))) {
        return 0;
    }
    const uint8_t releaseReport[KEYBOARD_REPORT_SIZE] = {0};
    sendReport(releaseReport, sizeof(releaseReport));
    return 1;
}

size_t BleKeyboard::write(const uint8_t *buffer, size_t size)
{
    size_t written = 0;
    while (size--) {
        if (*buffer != '\r') {
            if (!write(*buffer)) {
                break;
            }
            ++written;
        }
        ++buffer;
    }
    return written;
}
