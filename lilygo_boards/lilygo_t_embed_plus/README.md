# LilyGO T-Embed-Plus

This ESP32-S3 board has 16 MB QSPI flash and 8 MB OPI PSRAM. For the board
schematic, variant pin assignments and peripheral details, see the
[LilyGoLib hardware reference](../../docs/hardware/lilygo-t-embed-plus.md).

| Board Manager name | Hardware and configuration |
| --- | --- |
| `board_power` | GPIO15 high enables the shared CC1101, WS2812 and MAX98357A rail. |
| `spi_cs_idle` | Holds LCD (41), MicroSD (13), CC1101 (12) and optional nRF24 (44) chip selects high before enabling the rail or starting SPI transfers. |
| `display_lcd` | ST7789, 320 × 170 landscape, 40 MHz SPI, CS41 and DC16. The board factory applies the LilyGoLib initialization sequence and gap (0, 35). |
| `lcd_backlight` | AW9364 pulse input on GPIO21. Board Manager turns on full brightness after LCD init and exposes GPIO on/off control. |
| `fs_sdcard` | MicroSD on the same SPI2 bus as the LCD, MOSI9, MISO10 and SCK11, with CS13. |
| `i2c_master` | I2C0, SDA8 and SCL18. |
| `i2s_audio_out` | MAX98357A, I2S1 Philips TX at 16 kHz, 16-bit stereo. BCLK46, WS40 and DOUT7. |
| `i2s_audio_in` | SPM1423 PDM mic, I2S0 RX at 16 kHz, 16-bit PCM from the left slot. CLK39 and DIN42. |
| `rotary_knob`, `button_encoder`, `button_user` | Encoder phases A4/B5, active-low center/BOOT on GPIO0 and user button on GPIO6. |

The application can get the I2S and I2C handles by name with
`esp_board_manager_get_periph_handle()` after board initialization.
MicroSD uses `init_skip: true`. With a card inserted, call
`esp_board_manager_init_device_by_name("fs_sdcard")` to mount it at `/sd`.
The LCD and card share the SPI bus with the radios. Their chip selects idle high.

## Build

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
idf.py bmgr -b lilygo_t_embed_plus
idf.py build
```
