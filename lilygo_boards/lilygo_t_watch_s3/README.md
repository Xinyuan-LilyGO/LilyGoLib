# LilyGO T-Watch-S3 / T-Watch-S3-Plus

Use `lilygo_t_watch_s3` for either model. Both use the same pins for the
display, touch, audio and system I2C covered by this definition. The Plus adds
GNSS. Early T-Watch-S3 units may have a BOOT pad in place of a button.
[T-Watch-S3 hardware](../../docs/hardware/lilygo-t-watch-s3.md) ·
[T-Watch-S3-Plus hardware](../../docs/hardware/lilygo-t-watch-s3-plus.md)

| Board Manager name | Hardware and configuration |
| --- | --- |
| Board defaults | ESP32-S3, 16 MB QSPI flash and 8 MB OPI PSRAM. USB Serial/JTAG console leaves GPIO44 available for the microphone clock. |
| `display_lcd` | ST7789V3, 240 × 240, SPI3 at 80 MHz. SCK18, MOSI13, CS12, DC38. The board factory applies the LilyGoLib command table and rotation 0 (both axes mirrored, gap 0, 80). |
| `lcd_brightness` | LEDC backlight on GPIO45, 1 kHz, 8-bit PWM. Starts at 0%. |
| `lcd_touch` | FT6336U on `i2c_touch` (I2C1, SDA39, SCL40), 7-bit address `0x38`, IRQ16. Uses `espressif/esp_lcd_touch_ft5x06`. |
| `i2s_audio_in` | SPM1423 PDM on I2S0, CLK44 and DIN47. 16 kHz, 16-bit mono from the left slot. |
| `i2s_audio_out` | MAX98357A on I2S1, BCLK48, WS15 and DOUT46. 16 kHz, 16-bit Philips I2S. |
| `button_user` | Active-low BOOT on GPIO0 where a button is fitted. |
| `i2c_system` | I2C0, SDA10 and SCL11. AXP2101 `0x34` (IRQ21), BMA423/BMA456 `0x19` (IRQ14), PCF8563 `0x51` (IRQ17) and DRV2605 `0x5A`. Addresses are 7-bit. |

## Power and application use

Before the display and touch initialize, `board_power` checks the AXP2101 ID
and enables ALDO2 for the backlight and ALDO3 for LCD and touch at 3.3 V.
After `esp_board_manager_init()`, draw a frame and obtain the `lcd_brightness`
device handle with `esp_board_manager_get_device_handle()`. Pass its LEDC
speed mode and channel to `ledc_set_duty()` and `ledc_update_duty()`.

An application PMIC driver can use the existing I2C bus from
`esp_board_manager_get_periph_handle("i2c_system", ...)`. The board initializer
releases its temporary PMIC device handle after setting the two rails. Keep
DC1 and the display rails enabled while the CPU and display are in use. The
application owns charging, PMIC interrupts and the remaining rails. Enable
DLDO1 for playback, BLDO2 at 3.3 V for the DRV2605, and ALDO4 at 3.3 V when
using the radio. Consult the Plus schematic for its GNSS power and pins.

## Build

Add the local board pack to the application as shown in the
[board pack guide](../README.md#use-in-an-esp-idf-project).

```sh
idf.py bmgr -b lilygo_t_watch_s3
idf.py build
```
