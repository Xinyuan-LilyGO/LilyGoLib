# LilyGO T-Embed-Plus V2

The ESP32-S3 board has 16 MB QSPI flash and 8 MB OPI PSRAM. The
[LilyGoLib hardware reference](../../docs/hardware/lilygo-t-embed-plus-v2.md)
lists the variant pins and the ESP32-C5 and nRF24 routing.

| Board Manager name | Hardware and configuration |
| --- | --- |
| `spi_cs_idle` | Holds LCD (41), MicroSD (13), CC1101 (12), nRF24 (47) and ST25R3916 (45) chip selects high before powering up the shared SPI devices. |
| `gpio_expander_xl9555` | XL9555 on I2C0, SDA3/SCL2, at 7-bit address 0x22 (BMGR 0x44). The factory clears both polarity registers and uses `esp_io_expander_tca95xx_16bit`. |
| `display_lcd` | ST7789, 320 × 170 landscape at 40 MHz. CS41 and DC16. The factory pulses XL9555 P02 low for 20 ms, waits 120 ms after release and applies the V2 initialization sequence and (0, 35) gap. |
| `lcd_backlight` | AW9364 pulse input on GPIO21, exposed as GPIO on/off with full brightness after LCD init. |
| `fs_sdcard` | MicroSD on the shared SPI2 bus, MOSI9/MISO10/SCK11, with CS13. |
| `i2s_audio_out` | MAX98357A, I2S1 Philips TX at 16 kHz, 16-bit stereo. BCLK46, WS40 and DOUT7. |
| `i2s_audio_in` | SPM1423 PDM mic, I2S0 RX at 16 kHz, 16-bit PCM from the left slot. CLK39 and DIN42. |
| `rotary_knob`, `button_encoder`, `button_user` | Encoder A4/B5, active-low center/BOOT on GPIO0 and user key on GPIO6. |

XL9555 P03 enables LOW_PWR_3V3 and P04 enables the speaker amplifier, both
active high. P06 and P07 start low with P10 high, selecting and powering
the nRF24 path. The board definition leaves ESP32-C5 AT operation to the application.

Applications can obtain `i2c_master`, `i2s_audio_in` and `i2s_audio_out`
with `esp_board_manager_get_periph_handle()` after board initialization.
MicroSD uses `init_skip: true`. With a card inserted, call
`esp_board_manager_init_device_by_name("fs_sdcard")` to mount it at `/sd`.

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
idf.py bmgr -b lilygo_t_embed_plus_v2
idf.py build
```
