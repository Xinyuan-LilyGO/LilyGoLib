# LilyGO T-Watch-2020-V3

This board uses the classic ESP32 with 16 MB flash and 8 MB quad-SPI PSRAM.
The board defaults select DIO flash and ESPPSRAM64 at 40 MHz.
[LilyGoLib hardware reference](../../docs/hardware/lilygo-t-watch-2020-v3.md)

| Board Manager name | Hardware and configuration |
| --- | --- |
| `display_lcd` | ST7789, 240 × 240, SPI3 at 40 MHz. SCK18, MOSI19, CS5 and DC27. The board factory applies the LilyGoLib command table and rotation 0 (both axes mirrored, gap 0, 80). |
| `lcd_brightness` | LEDC backlight on GPIO15, 1 kHz, 8-bit PWM. Starts at 0%. |
| `lcd_touch` | FT6336 on `i2c_touch` (I2C1, SDA23, SCL32), 7-bit address `0x38`, IRQ38 and active-low reset GPIO14. Uses `espressif/esp_lcd_touch_ft5x06`. |
| `i2s_audio_in` | SPM1423 PDM on I2S0, CLK0 and DIN2. 16 kHz, 16-bit mono from the left slot. |
| `i2s_audio_out` | MAX98357A on I2S1, BCLK26, WS25 and DOUT33. 16 kHz, 16-bit Philips I2S. |
| `i2c_system` | I2C0, SDA21 and SCL22. AXP202 `0x35` (IRQ35), BMA423/BMA456 `0x19` (IRQ39) and PCF8563 `0x51` (IRQ37). Addresses are 7-bit. |

## Power and application use

`board_power` checks the AXP202 ID and enables LDO2 at 3.3 V for the LCD
backlight. After `esp_board_manager_init()`, draw a frame and obtain the
`lcd_brightness` device handle with `esp_board_manager_get_device_handle()`.
Pass its LEDC speed mode and channel to `ledc_set_duty()` and `ledc_update_duty()`.

The application can reuse the I2C bus from
`esp_board_manager_get_periph_handle("i2c_system", ...)` for its PMIC, sensor
and RTC drivers. The board initializer releases its temporary PMIC device
handle. Keep DCDC3 enabled for the CPU and LDO2 on while using the backlight.
Program LDO4 for 3.3 V and enable it while playing audio through the MAX98357A,
following the original BSP. The application owns charging, PMIC interrupts,
the IR output (GPIO13) and the vibration motor (GPIO4).

## Build

Add the local board pack to the application as shown in the
[board pack guide](../README.md#use-in-an-esp-idf-project).

```sh
idf.py bmgr -b lilygo_t_watch_2020_v3
idf.py build
```
