/**
 * @file      LilyGo_T_Deck_V2.cpp
 * @license   MIT
 * @copyright Copyright (c) 2025  ShenZhen XinYuan Electronic Technology Co., Ltd
 * @date      2025-07-24
 *
 * Implements the T-Deck V2 board hardware interface and device services.
 */

#ifdef ARDUINO_T_DECK_V2
#include "LilyGoLog.h"
#include "LilyGo_T_Deck_V2.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/event_groups.h"
#include "driver/gpio.h"
#include "LilyGoLib.h"
#include "core/LilyGoGeneral.h"
#include <SensorWireHelper.h>
#include "driver/rtc_io.h"
#include <cbuf.h>
#include "display/TDeckDisplayConfig.h"

#ifndef LILYGO_DECK_V2_SD_SPI_FREQ
#define LILYGO_DECK_V2_SD_SPI_FREQ 40000000U
#endif

extern "C" void lilygo_right_button_long_press(void) __attribute__((weak));

LILYGO_DEFINE_RADIO();

EventGroupHandle_t LilyGoDeckV2::_event;
static bool _sd_insert_detected = false;
static bool _sd_pre_insert_detected = false;
static bool _si4735_enabled  = false;
static bool _paw_finger_detected = false;
static bool _auto_mount_sd = true;
static uint32_t _devices_probe = 0;

static cbuf _key_buf(32);
extern void setupMSC(lock_callback_t lock_cb, lock_callback_t ulock_cb);

// 5x7 character map
static constexpr char keymap2[7][5] = {
    {'q', 'e', 'r', 'u', 'o'},      // Column 0: q, e, r, u, o
    {'w', 's', 'g', 'h', 'l'},      // Column 1: w, s, g, h, l
    {'\0', 'd', 't', 'y', 'i'},     // Column 2: symbol (special key), d, t, y, i
    {'a', 'p', '\0', '\n', '\0'},   // Column 3: a, p, Right Shift (special key), Enter (special key), Backspace (special key)
    {'\0', 'x', 'v', 'b', '$'},     // Column 4: ALT (special keys), x, v, b, $
    {' ', 'z', 'c', 'n', 'm'},      // Column 5: space, z, c, n, m
    {'\0', '\0', 'f', 'j', 'k'}     // Column 6: Mic (special key), Left Shift (special key), f, j, k
};

// AZERTY map on the same physical matrix as keymap2.
static constexpr char azerty_keymap2[7][5] = {
    {'a', 'e', 'r', 'u', 'o'},
    {'z', 's', 'g', 'h', 'l'},
    {'\0', 'd', 't', 'y', 'i'},
    {'q', 'p', '\0', '\n', 'm'},
    {'\0', 'x', 'v', 'b', '\0'},
    {' ', 'w', 'c', 'n', '$'},
    {'\0', '\0', 'f', 'j', 'k'}
};

// 5x7 symbol map (uniform modifiers)
static constexpr char symbol_map2[7][5] = {
    {'#', '2', '3', '_', '+'},      // Column 0: #, 2, 3, _, +
    {'1', '4', '/', ':', '"'},      // Column 1: 1, 4, /, :, "
    {'\0', '5', '(', ')', '-'},     // Column 2: special keys, 5, (,), -
    {'*', '@', '\0', '\0', '\0'},   // Column 3: *, @, special key, special key, special key
    {'\0', '8', '?', '!', '\0'},    // Column 4: special keys, 8, ?, !, special keys
    {'\0', '7', '9', ',', '.'},     // Column 5: special keys, 7, 9, ,, .
    {'0', '\0', '6', ';', '\''}     // Column 6: 0, special key, 6, ;, '
};

// AZERTY symbol labels follow the physical keys shown on the T-Deck.
// The speaker key has no character representation and remains a special key.
static constexpr char azerty_symbol_map2[7][5] = {
    {'#', '2', '3', '_', '+'},
    {'1', '4', '/', ':', '"'},
    {'\0', '5', '(', ')', '-'},
    {'*', '@', '\0', '\0', '\0'},
    {'\0', '8', '?', '!', '\0'},
    {'\0', '7', '9', ',', '`'},
    {'0', '\0', '6', ';', '\''}
};

static const LilyGoKeyboardConfig keyboardConfig = {
    .layout = {
        .kb_rows = 7,
        .kb_cols = 5,
        .current_keymap = &keymap2[0][0],
        .current_symbol_map = &symbol_map2[0][0],
        .has_symbol_key = true,
        .space_as_symbol_key = false,
        .azerty_keymap = &azerty_keymap2[0][0],
        .azerty_symbol_map = &azerty_symbol_map2[0][0]
    },
    .modifiers = {
        .symbol_key_value = 0x14,
        .alt_key_value = 0x28,
        .caps_key_value = 0x20,
        .caps_b_key_value = 0x3D,
        .fn_key_value = 0xFF,
        .ctrl_key_value = 0xFF,
        .shift_key_value = 0xFF,
        // TCA8418 key values are normalized to row * 10 + column.  QWERTY
        // keeps its dedicated Backspace key at row 3, column 4.
        .backspace_value = 34,
        // The physical QWERTY '$' key is Speaker in QWERTY and Backspace in
        // AZERTY.  Its normalized matrix code is row 4, column 4.
        .speaker_key_value = 44,
        .azerty_backspace_value = 44,
        // The physical QWERTY Backspace key is M in AZERTY and Speaker with SYM.
        .azerty_speaker_key_value = 34,
        .microphone_key_value = 60,
    }
};

static bool _lock_callback(void)
{
    return instance.lockSPI();
}

static bool _unlock_callback(void)
{
    instance.unlockSPI();
    return true;
}

static void clickHandler(Button2 &btn)
{
    instance.sendEvent(DeviceEvent::button(BUTTON_CENTER, BUTTON_EVENT_CLICK));
}

static void longClickHandler(Button2 &btn)
{
    instance.sendEvent(DeviceEvent::button(BUTTON_CENTER, BUTTON_EVENT_LONG_PRESSED));
}

static void doubleClickHandler(Button2 &btn)
{
    instance.sendEvent(DeviceEvent::button(BUTTON_CENTER, BUTTON_EVENT_DOUBLE_CLICK));
}

LilyGoDeckV2::LilyGoDeckV2() : LilyGo_Display(SPI_DRIVER, false),
    LilyGoDispArduinoSPI(DISP_WIDTH, DISP_HEIGHT,
                        lilygo::tdeck_display::st7789InitList,
                        sizeof(lilygo::tdeck_display::st7789InitList) / sizeof(lilygo::tdeck_display::st7789InitList[0]),
                        lilygo::tdeck_display::rotationConfig),
    LilyGoPowerManageInf(pmic, PMIC_TYPE_BQ25896)
{
    _effects = 1;
    _brightness = 0;    //Default disp is brightness is zero
    _brightness_level = 0;
    _boot_images_addr = nullptr;
    _led_brightness_level = 255;
}

LilyGoDeckV2::~LilyGoDeckV2()
{

}

const char *LilyGoDeckV2::getName()
{
    return "LilyGo T-Deck-V2 (2026)";
}

const LilyGoDeviceCapability &LilyGoDeckV2::getCapability() const
{
    static const LilyGoDeviceCapability capability = {
        /* boardName */       "LilyGo T-Deck-V2 (2026)",
#ifdef USING_RADIO_NAME
        /* radioName */       USING_RADIO_NAME,
#else
        /* radioName */       "None",
#endif
        /* pmicName */        "BQ25896",
        /* gaugeName */       "AXP2602",
        /* hasSd */           true,
        /* hasGps */          true,
        /* gpsRuntimeProbe */ false,
        /* hasTouch */        true,
        /* hasKeyboard */     true,
        /* hasTrackball */    true,
        /* hasRotary */       false,
        /* hasBma423 */       false,
        /* hasBhi260 */       true,
        /* hasNfc */          false,
        /* hasIrTx */         true,
        /* hasIrRx */         true,
        /* hasEnvSensor */    true,
        /* hasCompass */      true,
        /* hasAudioOut */     true,
        /* hasAudioIn */      true,
        /* hasHaptic */       true,
        /* hasExternalI2c */  true,
        /* hasExternalSpi */  false,
        /* hasExternalUart */ false,
        /* hasExternalGpio */ false,
        /* pmicType */        PMIC_TYPE_BQ25896,
        /* hasButton */       true,
        /* hasPmuButton */    false,
    };
    return capability;
}

LilyGoDeviceInitOptions LilyGoDeckV2::getDefaultInitOptions() const
{
    LilyGoDeviceInitOptions options = lilygo_init_options_from_capability(getCapability());
    options.initFatfs = true;
    options.initRtc = true;
    options.initCodec = true;
    options.initSi4735 = true;
    return options;
}

bool LilyGoDeckV2::hasKeyboard()
{
    return _devices_probe & HW_KEYBOARD_ONLINE;
}

void LilyGoDeckV2::setRotation(uint8_t rotation)
{
    LilyGoDispArduinoSPI::setRotation(rotation);
}

uint8_t LilyGoDeckV2::getRotation()
{
    return LilyGoDispArduinoSPI::getRotation();
}

uint16_t  LilyGoDeckV2::width()
{
    return LilyGoDispArduinoSPI::_width;
}

uint16_t  LilyGoDeckV2::height()
{
    return LilyGoDispArduinoSPI::_height;
}

void LilyGoDeckV2::setBootImage(uint8_t *image)
{
    _boot_images_addr = image;
}

void LilyGoDeckV2::initShareSPIPins()
{
    const uint8_t share_spi_bus_devices_cs_pins[] = {
        LORA_CS,
        SD_CS,
        LORA_RST,
    };
    for (auto pin : share_spi_bus_devices_cs_pins) {
        pinMode(pin, OUTPUT);
        digitalWrite(pin, HIGH);
    }
}

void LilyGoDeckV2::setRFFrequencyBand(float freq_band)
{
    // The unified T-Deck V2 variant uses the LR2021 radio profile and has no
    // external RF switch table to update here.
    (void)freq_band;
}

bool LilyGoDeckV2::isDeviceOnline(uint32_t mask)
{
    return _devices_probe & mask;
}

uint32_t LilyGoDeckV2::begin()
{
    return begin(getDefaultInitOptions());
}

uint32_t LilyGoDeckV2::begin(uint32_t disable_hw_init)
{
    return begin(lilygo_init_options_from_disable_mask(getDefaultInitOptions(), disable_hw_init));
}

uint32_t LilyGoDeckV2::begin(const LilyGoDeviceInitOptions &init_options)
{
    gpio_hold_dis((gpio_num_t)MCU_INT);

    bool res = false;
    if (_event) {
        return _devices_probe;
    }



    _event = xEventGroupCreate();

    _devices_probe = 0x00;

    while (!psramFound()) {
        LILYGO_LOG_D("ERROR:PSRAM NOT FOUND!"); delay(1000);
    }

    _devices_probe |= HW_PSRAM_ONLINE;

    if (init_options.initFatfs) {
        setupMSC(_lock_callback, _unlock_callback);
    }

    if (esp_enable_slow_crystal()) {
        LILYGO_LOG_D("✅Slow crystal enabled");
    } else {
        LILYGO_LOG_D("❌Failed to enable slow crystal"); delay(10);
    }

    // Address: 0x49
    res = initExpand();
    if (!res) {
        LILYGO_LOG_E("❌Failed to find Expand.");
    } else {
        LILYGO_LOG_D("✅Initializing Expand succeeded");
        _devices_probe |= HW_EXPAND_ONLINE;
    }

    // DRV2605 Address: 0x5A
    if (init_options.initHaptic) {
        initDrv();
    }

    // Turn on led indicator
    setLedIndicatorBrightness(255);

    initShareSPIPins();

    LilyGoDispArduinoSPI::init(DISP_SCK, DISP_MISO, DISP_MOSI, DISP_CS, DISP_RST, DISP_DC, -1);

    if (_boot_images_addr) {
        uint16_t w = this->width();
        uint16_t h = this->height();
        this->pushColors(0, 0, w, h, (uint16_t *)_boot_images_addr);
        incrementalBrightness(16, 20);
    }



    if (init_options.initTouch) {
        initTouch();
    }

    if (init_options.initGauge) {
        res = gauge.begin(Wire, SDA, SCL);
        if (!res) {
            LILYGO_LOG_E("❌Failed to find GAUGE.");
        } else {
            LILYGO_LOG_D("✅Initializing GAUGE succeeded");
            _devices_probe |= HW_GAUGE_ONLINE;
            gauge.setCurrentSenseResistor(GaugeAXP2602::SENSE_RESISTOR_10_MOHM);
        }
    }

    if (init_options.initPmu) {
        res = initPMU();
        if (!res) {
            LILYGO_LOG_E("❌Failed to find PMU.");
        } else {
            LILYGO_LOG_D("✅Initializing PMU succeeded");
            _devices_probe |= HW_PMU_ONLINE;
        }
    }

    // RTC Address: 0x51
    if (init_options.initRtc) {
        res = rtc.begin(Wire, -1, -1);
        if (!res) {
            LILYGO_LOG_E("❌Failed to initialize RTC.");
        } else {
            LILYGO_LOG_D("✅RTC initialized successfully");
            _devices_probe |= HW_RTC_ONLINE;
            rtc.setClockOutput(SensorPCF8563::ClockHz::CLK_32768HZ);
        }
    }

    if (init_options.scanI2c) {
        LILYGO_LOG_ONLY(SensorWireHelper::dumpDevices(Wire));
    }

    //BHI260AP Address: 0x28
    if (init_options.initSensor) {
        res = initSensor();
        if (!res) {
            LILYGO_LOG_E("❌Failed to initialize sensor!");
        } else {
            LILYGO_LOG_D("✅Initializing sensor succeeded");
        }
    }

    // bme280 Address: 0x77
    if (init_options.initBme280) {
        res = bme.begin(BME280_ADDRESS);
        if (!res) {
            LILYGO_LOG_E("❌Failed to initialize temperature and humidity sensors!");
        } else {
            _devices_probe |= HW_BME280_ONLINE;
            LILYGO_LOG_D("✅Initializing temperature and humidity sensors succeeded");
        }
    }

#ifdef USING_MAG_QMC6309
    if (init_options.initCompass) {
        res = mag.begin(Wire, 0x7c);
        if (!res) {
            LILYGO_LOG_E("❌Failed to initialize magnetometer!");
        } else {
            _devices_probe |= HW_MAGNETOMETER_ONLINE;
            LILYGO_LOG_D("✅Initializing QMC6309 magnetometer succeeded");
        }
    }
#endif

    // Keyboard address: 0x34
    if (init_options.initKeyboard) {
        initKeyboard();
    }

    if (init_options.initGps) {
        initGPS();
    }

    if (init_options.initRadio) {
        initLoRa();
    }

    if (init_options.initSd) {
        res = installSD();
        if (!res) {
            LILYGO_LOG_E("❌Failed to find SD");
        } else {
            LILYGO_LOG_D("✅SD init succeeded.");
        }
    }

    if (init_options.initAudio && init_options.initCodec) {
        res = initCodec();
        if (!res) {
            LILYGO_LOG_E("❌Failed to find Codec");
        } else {
            LILYGO_LOG_I("✅Codec init succeeded");
        }
    }


    if (init_options.initSi4735) {
        res = initSi4735();
        if (!res) {
            LILYGO_LOG_E("❌Failed to find Si4735");
        } else {
            LILYGO_LOG_I("✅Si4735 init succeeded");
        }
    }

    if (init_options.initPawA350) {
        res = initPawA350();
        if (!res) {
            LILYGO_LOG_E("❌Failed to find PawA350");
        } else {
            LILYGO_LOG_I("✅PawA350 init succeeded");
        }
    }

    pinMode(0, INPUT);
    bootButton.setClickHandler(clickHandler);
    bootButton.setLongClickHandler(longClickHandler);
    bootButton.setDoubleClickHandler(doubleClickHandler);

    return _devices_probe;
}

uint8_t LilyGoDeckV2::getSensorAddress(uint8_t address1, uint8_t address2)
{
    uint8_t address = address1;
    Wire.beginTransmission(address1);
    uint8_t error = Wire.endTransmission();
    if (error != 0) {
        Wire.beginTransmission(address2);
        error = Wire.endTransmission();
        if (error == 0) {
            address = address2;
        } else {
            address = 0xFF;
        }
    }
    return address;
}

bool LilyGoDeckV2::lockSPI(TickType_t xTicksToWait)
{
    return  LilyGoDispArduinoSPI::lock(xTicksToWait);
}

void LilyGoDeckV2::unlockSPI()
{
    LilyGoDispArduinoSPI::unlock();
}

int LilyGoDeckV2::getKeyChar(char *c)
{
    if (!_key_buf.empty()) {
        _key_buf.read(c, 1);
        return KB_PRESSED;
    }
    return -1;
}

bool LilyGoDeckV2::initPMU()
{
    bool res = pmic.begin(Wire, BQ25896_SLAVE_ADDRESS, SDA, SCL);
    if (!res) {
        return false;
    }
    // Set the charging target voltage full voltage to 4288mV
    pmic.charger().setChargeVoltage(4288);

    // The charging current should not be greater than half of the battery capacity.
    pmic.charger().setFastChargeCurrent(DEVICE_CHARGE_CURRENT_RECOMMEND);

    return res;
}


bool LilyGoDeckV2::initCodec(bool swap_din_dout)
{
    if (swap_din_dout) {
        LILYGO_LOG_D("Swapping DIN and DOUT");
        codec.setPins(I2S_MCLK, I2S_SCK, I2S_WS, I2S_SDIN, I2S_SDOUT);
    } else {
        LILYGO_LOG_D("Using default I2S pin configuration");
        codec.setPins(I2S_MCLK, I2S_SCK, I2S_WS, I2S_SDOUT, I2S_SDIN);
    }
    if (codec.begin(Wire, 0x10, CODEC_TYPE_ES8389)) {
        _devices_probe |= HW_CODEC_ONLINE;
    } else {
        LILYGO_LOG_E("initCodec failed swap=%d", swap_din_dout);
        return false;
    }
    codec.setVolume(70);
    // 0 ~ 24dB
    codec.setGain(24);

    audioOutput.setMuteCallback([](bool enable) {
        LILYGO_LOG_I("Audio PA Control: %s", enable ? "Enable" : "Disable");
        instance.expander.digitalWrite(EXPANDS_AMP_EN, enable ? AUDIO_AMP_EN_LEVEL : !AUDIO_AMP_EN_LEVEL);
    });

    return true;
}

void LilyGoDeckV2::deinitCodec()
{
    if (_devices_probe & HW_CODEC_ONLINE) {
        codec.end();
        _devices_probe &= (~HW_CODEC_ONLINE);
    }
}

bool LilyGoDeckV2::initExpand()
{
    if (!expander.begin()) {
        LILYGO_LOG_E("[ERROR] Device not found! Check wiring.");
        return false;
    }

    _devices_probe |= HW_LED_INDIC_ONLINE;
    uint8_t major, minor, patch;
    expander.readVersion(major, minor, patch);
    LILYGO_LOG_D("Chip ID: 0x%02X, Firmware: v%d.%d.%d", expander.readChipId(), major, minor, patch);


    struct gpio_ {
        uint8_t pin;
        bool input;
        HC32Expander::PinFunction function;
        bool sleep_hold;
    } expand_gpio[] = {
        {EXPANDS_PERF_EN,      false, HC32Expander::PinFunction::FUNC_GPIO,   false },
        {EXPANDS_PAW_SD,       false, HC32Expander::PinFunction::FUNC_GPIO,   false},
        {EXPANDS_TP_EN,        false, HC32Expander::PinFunction::FUNC_GPIO,   true},
        {EXPANDS_DISP_RST,     false, HC32Expander::PinFunction::FUNC_GPIO,   true },
        {EXPANDS_AMP_EN,       false, HC32Expander::PinFunction::FUNC_GPIO,   true },
        {EXPANDS_KB_BACKLIGHT, false, HC32Expander::PinFunction::FUNC_PWM,    false},
        {EXPANDS_GPS_EN,       false, HC32Expander::PinFunction::FUNC_GPIO,   false},
        {EXPANDS_LORA_EN,      false, HC32Expander::PinFunction::FUNC_GPIO,   false},
        {EXPANDS_DRV_EN,       false, HC32Expander::PinFunction::FUNC_GPIO,   false},
        {EXPANDS_IR_CH_SEL,    false, HC32Expander::PinFunction::FUNC_GPIO,   false},
        {EXPANDS_LED,          false, HC32Expander::PinFunction::FUNC_PWM,    false},
        {EXPANDS_DISP_BL,      false, HC32Expander::PinFunction::FUNC_AW9364, false},

    };
    for (auto pin : expand_gpio) {
        expander.pinMode(pin.pin, false);
        if (pin.function ==  HC32Expander::PinFunction::FUNC_GPIO) {
            expander.digitalWrite(pin.pin, HIGH);
        } else if (pin.function == HC32Expander::PinFunction::FUNC_PWM) {
            expander.setPinFunction(pin.pin, HC32Expander::PinFunction::FUNC_PWM);
            expander.analogWrite(pin.pin, 0);
        } else if (pin.function == HC32Expander::PinFunction::FUNC_AW9364) {
            expander.setPinFunction(pin.pin, HC32Expander::PinFunction::FUNC_AW9364);
            expander.setAw9364Level(pin.pin, 0);
        }
        if (pin.sleep_hold) {
            expander.setSleepHold(pin.pin, true);
        }
    }

#ifdef EXPANDS_DISP_RST
    expander.digitalWrite(EXPANDS_DISP_RST, LOW);
    delay(50);
    expander.digitalWrite(EXPANDS_DISP_RST, HIGH);
#endif /*EXPANDS_DISP_RST*/


#ifdef EXPANDS_TP_EN
    expander.digitalWrite(EXPANDS_TP_EN, LOW);
    delay(50);
    expander.digitalWrite(EXPANDS_TP_EN, HIGH);
#endif

#ifdef EXPANDS_PAW_SD
    expander.digitalWrite(EXPANDS_PAW_SD, LOW);
#endif /*EXPANDS_PAW_SD*/


    pinMode(MCU_INT, INPUT_PULLUP);
    attachInterrupt(MCU_INT, []() {
        setGroupBitsFromISR(_event, HW_IRQ_EXPAND);
    }, FALLING);

    return true;
}

bool LilyGoDeckV2::installSD(uint32_t spi_freq)
{
    if (spi_freq == 0) {
        spi_freq = LILYGO_DECK_V2_SD_SPI_FREQ;
    }
    SD.end();
    // Set mount point to /fs
    if (!SD.begin(SD_CS, SPI, spi_freq, "/sd")) {
        _devices_probe &= (~HW_SD_ONLINE);
        return false;
    }
    if (SD.cardType() != CARD_NONE) {
        _sd_insert_detected = true;
        _sd_pre_insert_detected = true;
        LILYGO_LOG_D("✅ SD Card Size: %llu MB", SD.cardSize() / (1024 * 1024));
        _devices_probe |= HW_SD_ONLINE;
        return true;
    }
    _devices_probe &= (~HW_SD_ONLINE);
    return false;
}

void LilyGoDeckV2::uninstallSD()
{
    _devices_probe &= (~HW_SD_ONLINE);
    lockSPI();
    SD.end();
    unlockSPI();
}

bool LilyGoDeckV2::isCardReady()
{
    return _sd_insert_detected;
}

void LilyGoDeckV2::setBrightness(uint8_t level)
{
    if (level > 16)level = 16;
    _brightness_level = level;
    expander.setAw9364Level(EXPANDS_DISP_BL, level);
}

uint8_t LilyGoDeckV2::getBrightness()
{
    return _brightness_level;
}

void LilyGoDeckV2::setLedIndicatorBrightness(uint8_t level)
{
    if (level > 255) level = 255;
    _led_brightness_level = level;
    expander.analogWrite(EXPANDS_LED, level);
}

uint8_t LilyGoDeckV2::getLedIndicatorBrightness()
{
    return _led_brightness_level;
}

bool LilyGoDeckV2::needSwapColors()
{
    return true;
}

void LilyGoDeckV2::pushColors(uint16_t x1, uint16_t y1, uint16_t x2, uint16_t y2, uint16_t *color)
{
    LilyGoDispArduinoSPI::pushColors( x1,  y1,  x2,  y2, color);
}

bool LilyGoDeckV2::hasTouch()
{
    return  _devices_probe & HW_TOUCH_ONLINE;
}

uint8_t LilyGoDeckV2::getPoint(int16_t *x_array, int16_t *y_array, uint8_t get_point)
{
    EventBits_t bits = xEventGroupGetBits(_event);
    if (bits & HW_IRQ_TOUCHPAD) {
        if (get_point == 0) {
            xEventGroupClearBits(_event, HW_IRQ_TOUCHPAD);
            return 0;
        }
        TouchPoints data = touch.getTouchPoints();
        if (x_array == nullptr || y_array == nullptr) {
            return 0;
        }
        if (data.hasPoints()) {
            uint8_t pointsToCopy = (get_point < data.getPointCount()) ? get_point : data.getPointCount();
            for (int i = 0; i < pointsToCopy; i++) {
                const TouchPoint &pt = data.getPoint(i);
                x_array[i] = pt.x;
                y_array[i] = pt.y;
            }
            return pointsToCopy;
        }
        xEventGroupClearBits(_event, HW_IRQ_TOUCHPAD);
    }
    return 0;
}

void LilyGoDeckV2::powerControl(PowerCtrlChannel_t ch, bool enable)
{
    switch (ch) {
    case POWER_DISPLAY_BACKLIGHT:
        break;
    case POWER_RADIO:
        expander.digitalWrite(EXPANDS_LORA_EN, enable);
        break;
    case POWER_HAPTIC_DRIVER:
        expander.digitalWrite(EXPANDS_DRV_EN, enable);
        break;
    case POWER_GPS:
        expander.digitalWrite(EXPANDS_GPS_EN, enable);
        break;
    case POWER_SPEAK:
        expander.digitalWrite(EXPANDS_AMP_EN, enable ? AUDIO_AMP_EN_LEVEL : !AUDIO_AMP_EN_LEVEL);
        break;
    case POWER_SENSOR:
        break;
    case POWER_SI4735_RADIO:
        _si4735_enabled = enable;
        if (enable) {
            LILYGO_LOG_D("Enabled Si4735");
            /*disable codec*/
            deinitCodec();
            /*swap din and dout*/
            if (!initCodec(true)) {
                LILYGO_LOG_E("Failed to initialize codec for Si4735");
            }
            if (!initSi4735()) {
                LILYGO_LOG_E("Failed to power up Si4735");
                _si4735_enabled = false;
            }
        } else {
            LILYGO_LOG_D("Disable Si4735");
            si4735.powerDown();
            /*disable codec*/
            deinitCodec();
            /*swap din and dout*/
            if (!initCodec(false)) {
                LILYGO_LOG_E("Failed to restore codec after Si4735");
            }
        }
        break;

    case POWER_CODEC:

        break;
    default:
        break;
    }
}

void LilyGoDeckV2::sleepDisplay()
{
    LilyGoDispArduinoSPI::sleep();
}

void LilyGoDeckV2::wakeupDisplay()
{
    LilyGoDispArduinoSPI::wakeup();
}

uint64_t LilyGoDeckV2::checkWakeupPins(WakeupSource_t wakeup_src)
{
    uint64_t wakeup_pin = 0;
    if (wakeup_src & WAKEUP_SRC_TOUCH_PANEL) {
        LILYGO_LOG_I("Enable TOUCH PANEL wakeup");
        wakeup_pin |=  _BV(TP_INT);
    }
    if (wakeup_src &  WAKEUP_SRC_BUTTON_RIGHT) {
        LILYGO_LOG_I("Enable RIGHT button wakeup (MCU_INT) wakeup");
        wakeup_pin |=  _BV(MCU_INT);
    }
    if (wakeup_src & WAKEUP_SRC_BUTTON_LEFT) {
        LILYGO_LOG_I("Enable LEFT button wakeup (KB_INT) wakeup");
        wakeup_pin |=  _BV(KB_INT);
    }
    if (wakeup_src & WAKEUP_SRC_BOOT_BUTTON) {
        LILYGO_LOG_I("Enable BOOT button wakeup");
        wakeup_pin |=  _BV(0);
    }
    if (wakeup_pin == 0) {
        LILYGO_LOG_E("No wake-up method is set. T-Deck-V2 allows setting WAKEUP_SRC_TOUCH_PANEL, WAKEUP_SRC_BOOT_BUTTON and WAKEUP_SRC_BUTTON_LEFT,WAKEUP_SRC_BUTTON_RIGHT as wake-up methods.");
    }
    return wakeup_pin;
}

void LilyGoDeckV2::lightSleep(WakeupSource_t wakeup_src)
{
    bool touch_wakeup = false;
    uint64_t wakeup_pin = checkWakeupPins(wakeup_src);
    if (wakeup_pin == 0) {
        return;
    }
    static uint8_t RTC_DATA_ATTR last_led_brightness = 0;
    last_led_brightness = getLedIndicatorBrightness();
    if (last_led_brightness > 0) {
        setLedIndicatorBrightness(0);
    }

    sleepDisplay();

    if (isDeviceOnline(HW_BME280_ONLINE)) {
        bme.setSampling(Adafruit_BME280::MODE_SLEEP);
    }

    expander.readIrqStatus();

    if (isDeviceOnline(HW_PMU_ONLINE)) {
        // Convert only once, and close automatically after conversion is complete.
        pmic.adc().startConversion();
    }

    if (isDeviceOnline(HW_RADIO_ONLINE)) {
        radio.sleep();
    }

    if (isDeviceOnline(HW_KEYBOARD_ONLINE)) {
        kb.end();
    }

    if (wakeup_src & WAKEUP_SRC_TOUCH_PANEL) {
        LILYGO_LOG_D("Enable power touch panel from wakeup source.");
        touch_wakeup = true;
    } else {
        touch.sleep();
        detachInterrupt(TP_INT);
    }

    powerControl(POWER_HAPTIC_DRIVER, false);
    powerControl(POWER_GPS, false);
    powerControl(POWER_SPEAK, false);

    if (isDeviceOnline(HW_SI473X_ONLINE)) {
        pinMode(SI4735_RST, INPUT);
    }

    // Disable codec
    if (isDeviceOnline(HW_CODEC_ONLINE)) {
        deinitCodec();
    }

    // Disable SD card
    uninstallSD();

#if ARDUINO_USB_MODE == 1 && ARDUINO_USB_CDC_ON_BOOT == 1
    Serial1.end();
#endif

    gpio_reset_pin((gpio_num_t )GPS_RX);
    gpio_reset_pin((gpio_num_t )GPS_TX);
    gpio_reset_pin((gpio_num_t )GPS_PPS);
    pinMode(GPS_RX, OPEN_DRAIN);
    pinMode(GPS_TX, OPEN_DRAIN);
    pinMode(GPS_PPS, OPEN_DRAIN);

    detachInterrupt(MCU_INT);

    bool wakeup_by_expand = false;
    if (wakeup_src & WAKEUP_SRC_BUTTON_RIGHT || wakeup_src & WAKEUP_SRC_BUTTON_LEFT) {
        wakeup_by_expand = true;
    }

    pinMode(MCU_INT, OUTPUT);
    digitalWrite(MCU_INT, HIGH);
    gpio_hold_en((gpio_num_t)MCU_INT);

    delay(10);

    expander.sleep(wakeup_by_expand);


    pinMode(0, INPUT);

    int i = 3;
    while (i--) {
        LILYGO_LOG_I("After %d seconds go to sleep,Wakeup by expand button : %s WakeupMASK:0x%llu", i, wakeup_by_expand ? "YES" : "NO", wakeup_pin);
        delay(1000);
    }

    Serial.flush();
    Serial.end();

#if  ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5,0,0)
    esp_sleep_enable_ext1_wakeup_io((wakeup_pin), ESP_EXT1_WAKEUP_ANY_LOW);
#else
    esp_sleep_enable_ext1_wakeup((wakeup_pin), ESP_EXT1_WAKEUP_ANY_LOW);
#endif


    esp_light_sleep_start();

    Serial.begin(115200);
    LILYGO_LOG_PRINTLN("Serial.begin(115200)");
    delay(10);

    gpio_hold_dis((gpio_num_t)MCU_INT);
    pinMode(MCU_INT, OUTPUT);
    digitalWrite(MCU_INT, LOW);

    delay(100);
    LILYGO_LOG_PRINTLN("Wake up from light sleep");

    pinMode(MCU_INT, INPUT);
    attachInterrupt(MCU_INT, []() {
        setGroupBitsFromISR(_event, HW_IRQ_EXPAND);
    }, FALLING);

    // Clear irq status
    expander.readIrqStatus();

    if (last_led_brightness > 0) {
        setLedIndicatorBrightness(last_led_brightness);
    }

    if (isDeviceOnline(HW_RADIO_ONLINE)) {
        radio.standby();
    }

    powerControl(POWER_HAPTIC_DRIVER, true);
    powerControl(POWER_GPS, true);

#ifdef EXPANDS_PERF_EN
    // Restore the expansion-controller peripheral power rail after wakeup.
    expander.digitalWrite(EXPANDS_PERF_EN, HIGH);
#endif


    // Convert only once, and close automatically after conversion is complete.
    if (isDeviceOnline(HW_PMU_ONLINE)) {
        pmic.adc().startConversion();
    }

    wakeupDisplay();

    if (wakeup_src & WAKEUP_SRC_BUTTON_LEFT) {
    } else {
        initKeyboard();
    }

#if ARDUINO_USB_MODE == 1 && ARDUINO_USB_CDC_ON_BOOT == 1
    Serial1.begin(GPS_BAUDRATE, SERIAL_8N1, GPS_RX, GPS_TX);
#endif

    if (!touch_wakeup) {
        touch.wakeup();
        delay(5);
        pinMode(TP_INT, OPEN_DRAIN);
        attachInterrupt(TP_INT, []() {
            setGroupBitsFromISR(_event, HW_IRQ_TOUCHPAD);
        }, FALLING);
    }

    if (!initCodec()) {
        LILYGO_LOG_E("❌Failed to find Codec");
    } else {
        LILYGO_LOG_I("✅Codec init succeeded");
    }
}

void LilyGoDeckV2::sleep(WakeupSource_t wakeup_src, bool off_rtc_backup_domain, uint32_t sleep_second)
{
    uint64_t wakeup_pin = 0;
    bool keep_touch_power = false;
    if ((wakeup_src & WAKEUP_SRC_TIMER)) {
        if (sleep_second == 0) {
            LILYGO_LOG_E("Too little sleep time.");
            return;
        }
    } else {
        wakeup_pin = checkWakeupPins(wakeup_src);
        if (wakeup_pin == 0) {
            return;
        }
    }


    if (wakeup_src & WAKEUP_SRC_TOUCH_PANEL) {
        LILYGO_LOG_D("Enable power touch panel from wakeup source.");
    } else {
        LILYGO_LOG_D("Disable power touch panel from wakeup source,keep touch reset pin hold high");
        detachInterrupt(TP_INT);
        touch.sleep();
        pinMode(TP_INT, INPUT);
    }


    if (isDeviceOnline(HW_BME280_ONLINE)) {
        bme.setSampling(Adafruit_BME280::MODE_SLEEP);
        LILYGO_LOG_D("BME280 suspended");
    }


    if (isDeviceOnline(HW_PMU_ONLINE)) {
        // Convert only once, and close automatically after conversion is complete.
        pmic.adc().startConversion();
    }

    if (isDeviceOnline(HW_KEYBOARD_ONLINE)) {
        kb.end();
    }

    if (isDeviceOnline(HW_CODEC_ONLINE)) {
        deinitCodec();
    }

    if (isDeviceOnline(HW_RADIO_ONLINE)) {
        radio.sleep();
    }

    if (isDeviceOnline(HW_GAUGE_ONLINE)) {
        gauge.sleep();
    }

    if (isDeviceOnline(HW_BHI260AP_ONLINE)) {
        sensor.reset();
    }

    if (isDeviceOnline(HW_SI473X_ONLINE)) {
        pinMode(SI4735_RST, INPUT);
    }

    sleepDisplay();

    uninstallSD();

    detachInterrupt(MCU_INT);
    pinMode(MCU_INT, INPUT);

    delay(10);

    expander.readIrqStatus();

    expander.sleep(false);

    int i = 3;
    while (i--) {
        LILYGO_LOG_D("%d second sleep ...", i);
        delay(1000);
    }

#if ARDUINO_USB_MODE == 1 && ARDUINO_USB_CDC_ON_BOOT == 1
    Serial1.end();
#endif

    SPI.end();

    Wire.end();

    const uint8_t pins[] = {
        SD_CS,
        // KEYBOARD
        KB_INT,
        // IR
        IR_SEND,
        // EXPAND
        // MCU_INT, //Low level wakeup
        // MCU_RST, // Low level reset
#ifdef RTC_INT
        RTC_INT,
#endif
        // SENSOR
        SENSOR_INT,
        // I2S CODEC
        // I2S_WS,
        // I2S_SCK,
        // I2S_MCLK,
        // I2S_SDIN,
        // I2S_SDOUT,
        // GNSS
        GPS_TX,
        GPS_RX,
        GPS_PPS,
        // SPI
        SCK,
        MISO,
        MOSI,
        // DISPLAY
        DISP_CS,
        DISP_DC,
        // I2C
        SDA,
        SCL,
        // RADIO
        LORA_CS,
        LORA_RST,
        LORA_BUSY,
        LORA_IRQ
    };

    for (auto pin : pins) {
        LILYGO_LOG_D("Set pin %d to open drain", pin);
        gpio_reset_pin((gpio_num_t )pin);
        pinMode(pin, OPEN_DRAIN);
    }
    Serial.flush();

    delay(200);

    Serial.end();

    delay(1000);

    if (wakeup_src & WAKEUP_SRC_TIMER) {
        esp_sleep_enable_timer_wakeup(sleep_second * 1000000UL);
    } else {
#if  ESP_IDF_VERSION >= ESP_IDF_VERSION_VAL(5,0,0)
        esp_sleep_enable_ext1_wakeup_io((wakeup_pin), ESP_EXT1_WAKEUP_ANY_LOW);
#else
        esp_sleep_enable_ext1_wakeup((wakeup_pin), ESP_EXT1_WAKEUP_ANY_LOW);
#endif
    }

    esp_deep_sleep_start();
}

uint32_t LilyGoDeckV2::getDeviceProbe()
{
    if (gps.probeDone() && !gps.probeInProgress() && gps.probeSuccess()) {
        _devices_probe |= HW_GPS_ONLINE;
    }
    return _devices_probe;
}

bool LilyGoDeckV2::isPawFingerDetected() const
{
    return _paw_finger_detected;
}

static void trackballHandler(bool pressed, uint8_t idx)
{
    SDEvent_t event;

    switch (idx) {
    case TCA8418_COL7:
        LILYGO_LOG_D("Finger detected,val:%d", pressed);
        /* The main loop samples the sustained PAW contact level separately. */
        break;
    case TCA8418_COL8:
        LILYGO_LOG_D("Motion detected,val:%d", pressed);
        break;
    case TCA8418_COL6:
        LILYGO_LOG_D("SD Card ");
        _sd_insert_detected = pressed;
        if (!_sd_insert_detected) {
            _devices_probe &= (~HW_SD_ONLINE);
        }
        if (pressed) {
            LILYGO_LOG_D("Insert");
        } else {
            LILYGO_LOG_D("Remove");
        }
        event = pressed ? SDCARD_EVENT_INSERT : SDCARD_EVENT_REMOVE;
        instance.sendEvent(DeviceEvent::sdcard(event));
        break;
    default:
        LILYGO_LOG_I("Trackball event: idx=%d, pressed=%d", idx, pressed);
        break;
    }
}

static void keyboard_brightness_callback(uint8_t level)
{
    instance.expander.analogWrite(EXPANDS_KB_BACKLIGHT, level);
}

bool LilyGoDeckV2::initKeyboard()
{
    Wire.beginTransmission(0x34);
    if (Wire.endTransmission() != 0) {
        LILYGO_LOG_E("❌Failed to find Keyboard");
        return false;
    }
    kb.setBacklightChangeCallback(keyboard_brightness_callback);

    kb.setGpioEventCallback(trackballHandler);

    bool res = kb.begin(keyboardConfig, Wire, KB_INT);
    if (!res) {
        LILYGO_LOG_E("❌Failed to find Keyboard");
    } else {
        LILYGO_LOG_D("✅Initializing Keyboard succeeded");
        _devices_probe |= HW_KEYBOARD_ONLINE;

        // Set keyboard other pin to input mode
        uint8_t keypad_pins[] = {
            TCA8418_COL7,
            TCA8418_COL8,
            TCA8418_COL9,
        };
        for (auto pin : keypad_pins) {
            kb.pinMode(pin, INPUT_PULLUP);
            kb.pinIRQMode(pin, FALLING);
        }
        /* PAW FPD is active low on the unified T-Deck V2 wiring. Keep this
         * PAW-only normalization separate from ordinary keyboard semantics. */
        const int fpd_level = kb.digitalRead(TCA8418_COL7);
        _paw_finger_detected = fpd_level == LOW;
        LILYGO_LOG_D("[TDeckV2][PAW] finger sync:%u level=%d active_level=LOW", _paw_finger_detected ? 1U : 0U, fpd_level);
    }


    return res;
}

bool LilyGoDeckV2::initDrv()
{
    //DRV2605 Address: 0x5A
    bool res = drv.begin(Wire, DRV2605_SLAVE_ADDRESS);
    if (!res) {
        LILYGO_LOG_E("❌Failed to find DRV2605");
    } else {
        LILYGO_LOG_D("✅Initializing DRV2605 succeeded");
        drv.selectLibrary(1);
        drv.setMode(HapticMode::INTERNAL_TRIGGER);
        // set the effect to play
        drv.setWaveform(0, _effects);  // play effect
        drv.setWaveform(1, 0);   // end waveform
        drv.run();
        _devices_probe |= HW_DRV_ONLINE;
    }
    return res;
}

void LilyGoDeckV2::attachKeyboardFeedback(bool enable, uint8_t effects)
{
    _feedback_enable = enable;
    _feedback_effects = effects;
}

void LilyGoDeckV2::setFeedbackCallback(custom_feedback_t fb)
{
    _custom_feedback = fb;
}

void LilyGoDeckV2::feedback(void *args)
{
    if (!_feedback_enable) {
        return;
    }
    if (_custom_feedback) {
        _custom_feedback(args);
        return;
    }
    if (_devices_probe & HW_DRV_ONLINE) {
        drv.setWaveform(0, _feedback_effects);  // play effect
        drv.setWaveform(1, 0);   // end waveform
        drv.run();
    }
}

void LilyGoDeckV2::setHapticEffects(uint8_t effects)
{
    if (effects > 127)effects = 127;
    _effects = effects;
}

uint8_t LilyGoDeckV2::getHapticEffects()
{
    return _effects;
}

void LilyGoDeckV2::vibrator()
{
    if (_devices_probe & HW_DRV_ONLINE) {
        drv.setWaveform(0, _effects);
        drv.setWaveform(1, 0);
        drv.run();
    }
}

static void deckv2_gps_probe_cb(bool success, const char *model, void *user_data)
{
    (void)user_data;
    if (success) {
        LILYGO_LOG_D("✅GPS init succeeded, using %s GPS Module", model ? model : "Unknown");
        _devices_probe |= HW_GPS_ONLINE;
    } else {
        LILYGO_LOG_E("❌Failed to find GPS Module");
        _devices_probe &= ~HW_GPS_ONLINE;
    }
}

bool LilyGoDeckV2::initGPS()
{
#if ARDUINO_USB_MODE == 1 && ARDUINO_USB_CDC_ON_BOOT == 1
    Serial1.begin(GPS_BAUDRATE, SERIAL_8N1, GPS_RX, GPS_TX);
    bool res = gps.beginAsyncProbe(&Serial1, GPS_PROBE_QUECTEL_L76K, deckv2_gps_probe_cb);
    if (res) LILYGO_LOG_D("GPS async probe started");
    return res;
#else
    return false;
#endif
}


bool LilyGoDeckV2::initTouch()
{
    pinMode(TP_INT, OUTPUT);
    digitalWrite(TP_INT, HIGH);
    delay(8);
    pinMode(TP_INT, INPUT);

    touch.setPins(-1, TP_INT);
    bool res = touch.begin(Wire, GT911_SLAVE_ADDRESS_UNKNOWN, SDA, SCL);
    if (!res) {
        LILYGO_LOG_E("❌Failed to find GT911");
    } else {
        LILYGO_LOG_D("✅Initializing GT911 succeeded");
        _devices_probe |= HW_TOUCH_ONLINE;
        lilygo::tdeck_display::configureTouch(touch);

        pinMode(TP_INT, OPEN_DRAIN);
        attachInterrupt(TP_INT, []() {
            setGroupBitsFromISR(_event, HW_IRQ_TOUCHPAD);
        }, FALLING);
    }
    return res;
}

#define BOSCH_BHI260_KLIO
#include <BoschFirmware.h>

bool LilyGoDeckV2::initSensor()
{
    bool res = false;
    Wire.beginTransmission(BHI260AP_SLAVE_ADDRESS_L);
    if (Wire.endTransmission() != 0) {
        LILYGO_LOG_E("❌BHI260AP not found");
        return false;
    }
    Wire.setClock(1000000UL);
    sensor.setPins(-1);
    sensor.setFirmware(bosch_firmware_image, bosch_firmware_size, bosch_firmware_type);
    sensor.setBootFromFlash(false);
    res = sensor.begin(Wire, BHI260AP_SLAVE_ADDRESS_L);
    if (res) {
        _devices_probe |= HW_BHI260AP_ONLINE;
        sensor.setRemapAxes(SensorRemap::BOTTOM_LAYER_TOP_RIGHT_CORNER);
        pinMode(SENSOR_INT, INPUT);
        attachInterrupt(SENSOR_INT, []() {
            setGroupBitsFromISR(_event, HW_IRQ_SENSOR);
        }, RISING);

    }
    Wire.setClock(400000UL);
    return res;
}

bool LilyGoDeckV2::initSi4735()
{
    uint16_t address = instance.si4735.getDeviceI2CAddress(SI4735_RST);
    if (address == 0) {
        LILYGO_LOG_E("❌SI4735 not found");
        _devices_probe &= (~HW_SI473X_ONLINE);
        return false;
    }
    si4735.setup(SI4735_RST, 0, FM_CURRENT_MODE, SI473X_DIGITAL_AUDIO2, XOSCEN_RCLK);    // Digital audio outputs (DCLK, DFS, DIO)
    _devices_probe |= HW_SI473X_ONLINE;
    return true;
}

bool LilyGoDeckV2::si4735Enabled()
{
    return _si4735_enabled;
}

bool LilyGoDeckV2::initPawA350()
{
    static const uint8_t PAWA350_SLAVE_ADDRESS = 0x3B;
    bool res = false;
    Wire.beginTransmission(PAWA350_SLAVE_ADDRESS);
    if (Wire.endTransmission() != 0) {
        LILYGO_LOG_E("❌PAW-A350 not found");
        return false;
    }
    res = pawA350.begin(Wire, PAWA350_SLAVE_ADDRESS);
    if (res) {
        _devices_probe |= HW_PAW_A350_ONLINE;
    }
    return res;
}

void LilyGoDeckV2::IRFunctionSelect(IRFunction f)
{
#ifdef EXPANDS_IR_CH_SEL
    switch (f) {
    case IR_FUNC_SENDER:
        expander.digitalWrite(EXPANDS_IR_CH_SEL, LOW);
        break;
    case IR_FUNC_RECEIVER:
        expander.digitalWrite(EXPANDS_IR_CH_SEL, HIGH);
        break;
    default:
        break;
    }
#endif
}

bool LilyGoDeckV2::initLoRa()
{
#if defined(ARDUINO_LILYGO_LORA_LR2021)
    radio.irqDioNum = 10;
    radio.setTCXO(3.0);
#endif
    int state = radio.begin();
    if (state != RADIOLIB_ERR_NONE) {
        _devices_probe &= ~HW_RADIO_ONLINE;
        LILYGO_LOG_E("❌Radio init failed, code :%d , Use %s", state, USING_RADIO_NAME);
        return true;
    } else {
        _devices_probe |= HW_RADIO_ONLINE;
        LILYGO_LOG_I("✅Radio init succeeded, module: %s", USING_RADIO_NAME);
    }
    return false;
}

void LilyGoDeckV2::loop()
{
    EventBits_t bits = xEventGroupGetBits(_event);

    if (_devices_probe & HW_GAUGE_ONLINE) {
        if (millis() - _gauge_update_timestamp > _gauge_update_interval) {
            _gauge_update_timestamp = millis();
            gauge.refresh();
        }
    }

    /* Contact belongs to the launcher gesture; it must not gate the shared
     * motion stream used by Trackball and other pointer consumers. */
    const bool paw_online = (_devices_probe & HW_PAW_A350_ONLINE) != 0;
    const int fpd_level = (_devices_probe & HW_KEYBOARD_ONLINE) ?
                          kb.digitalRead(TCA8418_COL7) : -1;
    /* The PAW FPD line has a pull-up and asserts LOW when a finger is down. */
    const bool contact = paw_online && fpd_level == LOW;
    static bool previous_contact = false;
    /* A failed read/ACK leaves frame ownership uncertain across consumers,
     * contact changes and offline periods. Only a complete discard closes it. */
    static bool paw_discard_pending = false;
    const bool contact_changed = contact != previous_contact;
#if LILYGO_DEBUG_ENABLED
    static uint32_t paw_poll = 0, paw_samples = 0, paw_events = 0, paw_last_log = 0, paw_last_error = 0;
    static int paw_previous_read = 0, paw_previous_ack = 0;
    ++paw_poll;
    const uint32_t paw_now = millis();
#endif
    LILYGO_LOG_ONLY(static int previous_fpd = -2;
        static uint32_t last_source_log = 0;
        if (contact_changed || paw_now - last_source_log >= 1000 || previous_fpd != fpd_level) {
            previous_fpd = fpd_level;
            last_source_log = paw_now;
            LILYGO_LOG_D("[TDeckV2][PAW] t=%lu contact-source=TCA_COL7 level=%d active_level=LOW high_active=0 low_active=1 contact=%u keyboard=%u",
                         (unsigned long)paw_now, fpd_level, contact,
                         (_devices_probe & HW_KEYBOARD_ONLINE) != 0);
        });
    _paw_finger_detected = contact || previous_contact;
    if (contact && contact_changed) {
        _paw_finger_detected = true;
        LILYGO_LOG_D("[TDeckV2][PAW] t=%lu contact:1 fpd=%d order=before-xy", (unsigned long)millis(), fpd_level);
        sendEvent(DeviceEvent::trackballContact(true));
    }
    if (paw_online) {
        /* Use separate register transactions, as the motion driver does;
         * a generic buffer read does not establish address auto-increment.
         * Read both axes once before ACK, including on a contact edge. */
        const int event_status = pawA350.readReg(0x02);
        const bool motion = event_status >= 0 && (event_status & 0x80) != 0;
        if (motion || paw_discard_pending) {
            const bool recovering = paw_discard_pending;
            const int x_result = pawA350.readReg(0x03);
            const int y_result = pawA350.readReg(0x04);
            const int read_result = x_result < 0 ? x_result : y_result < 0 ? y_result : 0;
            const uint8_t raw[2] = {x_result >= 0 ? (uint8_t)x_result : (uint8_t)0,
                                    y_result >= 0 ? (uint8_t)y_result : (uint8_t)0};
            const int ack_result = pawA350.writeReg(0x02, 0x00);
            const bool complete = read_result >= 0 && ack_result >= 0;
            const bool publish = complete && !recovering;
            /* Recovery runs even without MOTION: an earlier axis read can
             * clear that bit before ACK succeeds. Drop all recovery data,
             * including indistinguishable new motion, until both reads and
             * ACK succeed together. The following fresh frame may publish. */
            paw_discard_pending = !complete;
            LILYGO_LOG_ONLY(++paw_samples);
#if LILYGO_DEBUG_ENABLED
            if (publish || contact_changed || read_result != paw_previous_read ||
                    ack_result != paw_previous_ack || recovering != paw_discard_pending ||
                    paw_now - paw_last_error >= 1000) {
                if (!publish) paw_last_error = paw_now;
                LILYGO_LOG_D("[TDeckV2][PAW] t=%lu poll=%lu sample=%lu reason=%s event=0x%02x fpd=%d contact=%u/%u protocol=separate x_result=%d y_result=%d xy_rc=%d ack_rc=%d motion=%u recovering=%u pending=%u raw=%d,%d action=%s",
                             (unsigned long)millis(), (unsigned long)paw_poll, (unsigned long)paw_samples,
                             contact_changed ? (contact ? "begin" : "final") : (contact ? "contact" : "idle"),
                             event_status, fpd_level, previous_contact, contact, x_result, y_result, read_result, ack_result,
                             motion, recovering, paw_discard_pending, (int)(int8_t)raw[0], (int)(int8_t)raw[1],
                             publish ? "publish" : complete ? "discard-resynced" : "discard-pending");
            }
            paw_previous_read = read_result;
            paw_previous_ack = ack_result;
#endif
            if (publish) {
                const int16_t dx = -(int16_t)(int8_t)raw[1];
                const int16_t dy = -(int16_t)(int8_t)raw[0];
                TrackballXY_t coords;
                coords.status = MotionStatus::MOTION_DETECTED;
                coords.delta_x = dx == 128 ? 127 : dx;
                coords.delta_y = dy == 128 ? 127 : dy;
                LILYGO_LOG_ONLY(++paw_events);
                instance.sendEvent(DeviceEvent::trackball(coords));
                if (dx == 128 || dy == 128) {
                    coords.delta_x = dx == 128 ? 1 : 0;
                    coords.delta_y = dy == 128 ? 1 : 0;
                    LILYGO_LOG_ONLY(++paw_events);
                    instance.sendEvent(DeviceEvent::trackball(coords));
                }
            }
        }
#if LILYGO_DEBUG_ENABLED
        if (contact_changed || paw_now - paw_last_log >= 1000) {
            paw_last_log = paw_now;
            LILYGO_LOG_D("[TDeckV2][PAW] t=%lu poll=%lu event=%d fpd=%d irq_after_xy=%u contact=%u/%u pending=%u samples=%lu events=%lu",
                         (unsigned long)paw_now, (unsigned long)paw_poll, event_status, fpd_level,
                         (_devices_probe & HW_KEYBOARD_ONLINE) ? kb.digitalRead(TCA8418_COL8) : 255,
                         previous_contact, contact, paw_discard_pending, (unsigned long)paw_samples, (unsigned long)paw_events);
        }
#endif
    }
    /* A pending final sample still belongs to the previous contact. Keep the
     * contact getter true through its synchronous delivery, then release. */
    if (!contact && contact_changed) {
        _paw_finger_detected = false;
        LILYGO_LOG_D("[TDeckV2][PAW] t=%lu contact:0 fpd=%d order=after-xy", (unsigned long)millis(), fpd_level);
        sendEvent(DeviceEvent::trackballContact(false));
    }
    _paw_finger_detected = contact;
    previous_contact = contact;

    if (bits & HW_IRQ_RTC) {
        xEventGroupClearBits(_event, HW_IRQ_RTC);
        sendEvent(RTC_EVENT_INTERRUPT);
    }

    if (bits & HW_IRQ_SENSOR) {
        xEventGroupClearBits(_event, HW_IRQ_SENSOR);
        if (!sensor.update()) {
            static uint32_t last_bhi_update_error = 0;
            uint32_t now = millis();
            if (last_bhi_update_error == 0 || now - last_bhi_update_error > 2000) {
                last_bhi_update_error = now;
                LILYGO_LOG_W("BHI260 update failed: %s", sensor.getError());
            }
        }
    }

    if (bits & HW_IRQ_EXPAND) {
        xEventGroupClearBits(_event, HW_IRQ_EXPAND);

        uint8_t irqStatus = expander.readIrqStatus();
        LILYGO_LOG_D("Expand IRQ: 0x%02X", irqStatus);

        if (irqStatus & HC32Expander::IRQ_BUTTON_SINGLE_CLICK) {
            LILYGO_LOG_D(" | Button1 single click");
            instance.sendEvent(DeviceEvent::button(BUTTON_LEFT, BUTTON_EVENT_CLICK));
        }
        if (irqStatus & HC32Expander::IRQ_BUTTON_DOUBLE_CLICK) {
            LILYGO_LOG_D(" | Button1 double click");
        }
        if (irqStatus & HC32Expander::IRQ_BUTTON2_SINGLE_CLICK) {
            LILYGO_LOG_D(" | Button2 single click");
            instance.sendEvent(DeviceEvent::button(BUTTON_RIGHT, BUTTON_EVENT_CLICK));
        }
        if (irqStatus & HC32Expander::IRQ_BUTTON2_DOUBLE_CLICK) {
            LILYGO_LOG_D(" | Button2 double click");
        }
        if (irqStatus & HC32Expander::IRQ_BUTTON2_TRIPLE_CLICK) {
            LILYGO_LOG_D(" | Button2 triple click");
        }
        if (irqStatus & HC32Expander::IRQ_BUTTON2_LONG_PRESS) {
            LILYGO_LOG_D(" | Button2 long press");
            instance.sendEvent(DeviceEvent::button(BUTTON_RIGHT, BUTTON_EVENT_LONG_PRESSED));
            if (lilygo_right_button_long_press) {
                lilygo_right_button_long_press();
            }
        }

        LILYGO_LOG_D("");
    }
    if (isDeviceOnline(HW_KEYBOARD_ONLINE)) {
        static char c;
        if (kb.getKey(&c) > 0) {
            if (_enable_keyboard) {
                if (_key_buf.full()) {
                    _key_buf.read();
                }
                _key_buf.write(c);
            } else {
                LILYGO_LOG_PRINTF("_enable_keyboard not enabled\n");
            }
        }
    }

    if (_auto_mount_sd) {
        if (!_sd_pre_insert_detected && _sd_insert_detected) {
            _sd_pre_insert_detected = true;
            installSD();
        } else if (_sd_pre_insert_detected && !_sd_insert_detected) {
            _sd_pre_insert_detected = false;
            uninstallSD();
        }
    }

    // Keep the GNSS parser fed after the asynchronous probe completes. This
    // also prevents NMEA data from accumulating until the GNSS app opens.
    if (gps.probeDone() && !gps.probeInProgress() && gps.probeSuccess()) {
        while (Serial1.available()) {
            gps.encode((char)Serial1.read());
        }
    }

    bootButton.loop();
}


bool LilyGoDeckV2::hasOTG()
{
    return _devices_probe & HW_PMU_ONLINE;
}

bool LilyGoDeckV2::hasGauge()
{
    return _devices_probe & HW_GAUGE_ONLINE;
}

bool LilyGoDeckV2::readPowerSnapshot(LilyGoPowerSnapshot &snapshot)
{
    LilyGoPowerManageInf::readPowerSnapshot(snapshot);
    if (!snapshot.externalGaugePresent) {
        return snapshot.pmuPresent || snapshot.fuelGaugePresent;
    }

    copyPowerLabel(snapshot.gaugeName, sizeof(snapshot.gaugeName), "AXP2602");
    gauge.refresh();

    setPowerMetric(snapshot.batteryPercent, gauge.getStateOfCharge(), LILYGO_POWER_SRC_EXTERNAL_GAUGE);
    setPowerMetric(snapshot.batteryMv, gauge.getVoltage(), LILYGO_POWER_SRC_EXTERNAL_GAUGE);
    setPowerMetric(snapshot.batteryMa, gauge.getCurrent(), LILYGO_POWER_SRC_EXTERNAL_GAUGE);
    setPowerMetric(snapshot.instantaneousPowerW, gauge.getAbsolutePower(), LILYGO_POWER_SRC_EXTERNAL_GAUGE);
    setPowerMetric(snapshot.temperatureC, gauge.getTemperature(), LILYGO_POWER_SRC_EXTERNAL_GAUGE);
    setPowerMetric(snapshot.timeToFullMin, gauge.getTimeToFull(), LILYGO_POWER_SRC_EXTERNAL_GAUGE);
    setPowerMetric(snapshot.timeToEmptyMin, gauge.getTimeToEmpty(), LILYGO_POWER_SRC_EXTERNAL_GAUGE);

    snapshot.fuelGaugePresent = snapshot.batteryPercent.valid;
    snapshot.batteryPresentValid = true;
    snapshot.batteryPresent = snapshot.batteryMv.valid ? snapshot.batteryMv.value > 2500.0f : true;
    return true;
}

bool LilyGoDeckV2::shutdown()
{
    if (pmic.charger().getStatus().vbusPresent) {
        return false;
    }
    pmic.power().enableShipMode(true);
    // The return value is meaningless; it only returns false when the device cannot be shut down.
    return true;
}

bool LilyGoDeckV2::isOTGEnabled()
{
    return pmic.power().isBoostEnabled();
}

bool LilyGoDeckV2::enableOTG()
{
    return pmic.power().enableBoost(true);
}

bool LilyGoDeckV2::disableOTG()
{
    return pmic.power().enableBoost(false);
}

float LilyGoDeckV2::getBattVoltage()
{
    uint16_t voltage = gauge.getVoltage();
    return voltage;
}

float LilyGoDeckV2::getBatteryPercent()
{
    uint16_t percent = gauge.getStateOfCharge();
    return percent;
}

float LilyGoDeckV2::getTemperature()
{
    float temp = gauge.getTemperature();
    return temp;
}

void LilyGoDeckV2::enableKeyboard()
{
    LILYGO_LOG_D("Enable keyboard");
    _enable_keyboard = true;
    _key_buf.remove(_key_buf.available());
}

void LilyGoDeckV2::disableKeyboard()
{
    LILYGO_LOG_D("Disable keyboard");
    _enable_keyboard = false;
    _key_buf.remove(_key_buf.available());
}

void LilyGoDeckV2::disableTrackBall()
{
    _enable_trackball = false;
}

void LilyGoDeckV2::enableTrackBall()
{
    _enable_trackball = true;
}

namespace
{
LilyGoDeckV2 &getInstanceRef()
{
    return *LilyGoDeckV2::getInstance();
}
}
LilyGoDeckV2 &instance = getInstanceRef();

#endif // ARDUINO_T_DECK_V2
