# LilyGO T-Watch (2019)

This board uses the classic ESP32 with 16 MB flash and 8 MB quad-SPI PSRAM.
The board defaults select DIO flash and ESPPSRAM64 at 40 MHz.
[LilyGoLib hardware reference](../../docs/hardware/lilygo-t-watch.md)

| Board Manager name | Hardware and configuration |
| --- | --- |
| `display_lcd` | ST7789, 240 × 240, SPI3 at 20 MHz. SCK18, MOSI19, CS5 and DC27. The board factory applies the LilyGoLib command table and rotation 2 (gap 0, 0). |
| `lcd_brightness` | LEDC backlight on GPIO12, 1 kHz, 8-bit PWM. Starts at 0%. |
| `lcd_touch` | FT6236/FT6336 on `i2c_touch` (I2C1, SDA23, SCL32), 7-bit address `0x38`, IRQ38. Uses `espressif/esp_lcd_touch_ft5x06`. |
| `button_user` | Active-low GPIO36 with the ESP32 internal pull disabled. |
| `fs_sdcard` | Optional standard backplane MicroSD on SPI2, SCK14, MOSI15, MISO2 and CS13. Uses 4 MHz and mounts at `/sd` on request. |
| `i2c_system` | I2C0, SDA21 and SCL22. AXP202 `0x35` (IRQ35), BMA423/BMA456 `0x19` (IRQ39), PCF8563 `0x51` (IRQ37) and PN532 `0x24` (IRQ34) on the NFC backplane. Addresses are 7-bit. |

## Power and touch variants

`board_power` checks the AXP202 ID, sets LDO2 to 3.3 V for the backlight,
and sets LDO3 to 3.3 V for the backplane. The initializer releases its
temporary PMIC device handle. After `esp_board_manager_init()`, draw a frame
and obtain the `lcd_brightness` device handle with
`esp_board_manager_get_device_handle()`. Pass its LEDC speed mode and channel
to `ledc_set_duty()` and `ledc_update_duty()`.
An application PMIC driver can reuse the I2C bus returned by
`esp_board_manager_get_periph_handle("i2c_system", ...)` for charging,
interrupts or further rail control. Keep DCDC3 enabled for the CPU.

The touch defaults follow `LilyGoWatch.cpp` with `_touchType` set to 0. The
touch controller coordinates use both mirrors and raw maxima of 320 × 320.
For the alternate 240 × 240 touch assembly handled by `setTouchType()`,
override the touch maxima and mirror flags for that assembly before board
initialization. The panel itself has 240 × 240 pixels with either assembly.

## Optional MicroSD

The SPI bus and card device use `init_skip: true`. For the standard backplane
with a card inserted, call `esp_board_manager_init_device_by_name("fs_sdcard")`
after board initialization and keep LDO3 on while the card is in use. Leave
`fs_sdcard` skipped when using the NFC backplane, where GPIO13 drives the
buzzer.

## Build

Add the local board pack to the application as shown in the
[board pack guide](../README.md#use-in-an-esp-idf-project).

```sh
idf.py bmgr -b lilygo_t_watch_2019
idf.py build
```
