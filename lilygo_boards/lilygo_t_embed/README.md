# LilyGO T-Embed (ESP Board Manager)

Board definition for the original **LilyGO T-Embed** (ESP32-S3, 16 MB QIO flash, 8 MB OPI PSRAM). See the [LilyGoLib hardware reference](../../docs/hardware/lilygo-t-embed.md).

To select this board in an ESP-IDF project, follow the [`lilygo_boards` setup instructions](../README.md#use-in-an-esp-idf-project).

## Configured Devices & Peripherals

| Name | Type | Description |
| --- | --- | --- |
| `board_power` | `gpio_ctrl` | Shared peripheral power rail on GPIO46 (initialized HIGH for ES7210, MAX98357A, APA102, MicroSD). |
| `lcd_backlight` | `gpio_ctrl` | GPIO15 goes high after LCD initialization. The AW9364 uses pulses to set 16 brightness levels. |
| `display_lcd` | `display_lcd` (`spi`, `st7789`) | 1.9-inch LCD, 320×170 landscape (170×320 native), on SPI2 at 40 MHz (`CS=10`, `DC=13`, active-low `RST=9`, `MOSI=11`, `SCK=12`). |
| `audio_adc` | `audio_codec` (`es7210`) | ES7210 on I2C0 (`SDA=18`, `SCL=8`, 7-bit address `0x40` or `0x80` in YAML). I2S1 receives four TDM slots at 16 kHz, 16 bits (`MCLK=48`, `BCLK=47`, `WS=21`, `DIN=14`). MIC1 and MIC2 are active. |
| `fs_sdcard` | `fs_fat` (`spi`) | MicroSD on dedicated SPI3 (`CS=39`, `MOSI=41`, `MISO=38`, `SCK=40`), up to 40 MHz, mounted at `/sd` on request. |
| `rotary_knob` | `knob` (`gpio`) | Rotary encoder (`Phase A=GPIO2`, `Phase B=GPIO1`). |
| `button_encoder` | `button` (`gpio`) | Active-low rotary encoder center switch / BOOT button on GPIO0. |
| `i2s_audio_out` | `i2s` (`std-out`) | I2S0 sends 16 kHz, 16-bit stereo to the MAX98357A amplifier (`BCLK=7`, `WS=5`, `DOUT=6`). |

## Notes

- The ST7789 starts in RGB565 big-endian with color inversion, swapped axes, and a Y mirror (MADCTL `0xA0`). The panel factory sets the landscape offset to `(0, 35)`. An application that changes to portrait should set the offset to `(35, 0)`.
- Call `esp_board_manager_init_device_by_name("fs_sdcard")` when a MicroSD card is present. The application can drive the APA102 pixels (GPIO42 data, GPIO45 clock) and the optional SI473x radio on I2C0 (7-bit address `0x11` or `0x63`).
- Automatic discovery, configuration generation, and app build were checked with ESP Board Manager `0.7.6` on ESP-IDF `5.5.4` and `6.1-dev`.
