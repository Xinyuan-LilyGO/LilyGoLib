# LilyGO T-Display-S3

[中文](README_CN.md)

The ESP32-S3 board has 16 MB QSPI flash and 8 MB OPI PSRAM. The ST7789
display uses an 8-bit i80 bus at 10 MHz and exposes a 320 × 170 landscape view.
The custom `display_lcd` device powers the LCD on GPIO15, holds RD on GPIO9
high and applies the panel initialization sequence and (0, 35) gap.
`lcd_brightness` drives the GPIO38 backlight using LEDC after LCD initialization.

The I2C bus uses GPIO18 (SDA) and GPIO17 (SCL). For the Touch variant,
`board_devices.yaml` contains a CST816S wiring template. Enable it together
with an application `lcd_touch_factory_entry_t` that creates the CST816S driver.

Add the board pack to the application's `main/idf_component.yml`.

```yaml
dependencies:
  espressif/esp_board_manager: "==0.7.6"
  lilygo_boards:
    override_path: /absolute/path/to/LilyGoLib/lilygo_boards
    matches:
      - if: "idf_version <6.1"
```

On ESP-IDF 6.1, Board Manager reads the override for board discovery and
`gen_bmgr_codes` compiles the selected board's sources. The condition keeps
the data-only board pack out of the ESP-IDF component list on that version.

```sh
idf.py bmgr -b lilygo_t_display_s3
idf.py build
```
