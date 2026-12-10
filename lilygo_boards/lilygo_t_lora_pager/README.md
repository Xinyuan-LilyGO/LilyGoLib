# LilyGO T-LoRa-Pager

The ESP32-S3 board uses **16 MB QSPI flash and 8 MB QSPI PSRAM**. Use this same
board ID for T-Vibe-Pager, which shares the listed hardware and omits the
LoRa module. See the assembled hardware and pin maps for
[T-LoRa-Pager](../../docs/hardware/lilygo-t-lora-pager.md) and
[T-Vibe-Pager](../../docs/hardware/lilygo-t-vibe-pager.md).

| Board Manager name | Hardware and configuration |
| --- | --- |
| `spi_cs_idle` | Holds LCD (38), NFC (39), LoRa (36) and MicroSD (21) chip selects high. GPIO47 also holds the LoRa reset line high as in LilyGoLib. |
| `gpio_expander_xl9555` | XL9555 on I2C0, SDA3/SCL2, at 7-bit 0x20 (BMGR 0x40). P12 is active-low card detect, P13 stays an input and P14 enables SD power high. |
| `display_lcd` | ST7796 SPI, 480 × 222 landscape, CS38 and DC37. The Espressif driver uses the LilyGoLib vendor commands, landscape MADCTL 0xE8 and gap (0, 49). |
| `lcd_backlight` | AW9364 16-level pulse driver on GPIO42. Board Manager uses GPIO on/off with full brightness after LCD init. |
| `audio_dac`, `audio_adc` | ES8311 at I2C 0x18 (BMGR 0x30). I2S0 uses MCLK10, BCLK11, WS18, DOUT45 and DIN17. The DAC drives the active-high PA on XL9555 P01 via virtual GPIO50. |
| `fs_sdcard` | MicroSD on the same SPI2 bus as the LCD, MOSI34/MISO33/SCK35, with CS21. |
| `rotary_knob`, `button_encoder`, `button_boot` | Encoder A40/B41, active-low center on GPIO7 and BOOT/user button on GPIO0. |

The XL9555 numbers its second port P10–P17, corresponding to bit indices
8–15. The listed power and reset outputs default high. The PA enable starts
low and follows DAC playback. P06 is unconnected, so the ST7796 uses software
reset. The device entries cover the display, audio, MicroSD and rotary/keys.
Applications can use the same I2C and SPI buses to add the other peripherals.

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
idf.py bmgr -b lilygo_t_lora_pager
idf.py build
```
