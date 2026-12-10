# LilyGO T-Deck (ESP Board Manager)

Board definition for the original **LilyGO T-Deck** (ESP32-S3, 16 MB QIO flash, 8 MB OPI PSRAM). See the [LilyGoLib hardware reference](../../docs/hardware/lilygo-t-deck.md).

To select this board in an ESP-IDF project, follow the [`lilygo_boards` setup instructions](../README.md#use-in-an-esp-idf-project).

## Configured Devices & Peripherals

| Name | Type | Description |
| --- | --- | --- |
| `board_power` | `gpio_ctrl` | `BOARD_POWERON` on GPIO10 (initialized HIGH to power onboard peripherals). |
| `lcd_backlight` | `gpio_ctrl` | GPIO42 goes high after LCD initialization. The backlight driver uses pulses to set 16 brightness levels. |
| `display_lcd` | `display_lcd` (`spi`, `st7789`) | 2.8-inch LCD, 320×240 landscape (240×320 native), on shared SPI2 at 80 MHz (`CS=12`, `DC=11`, `MOSI=41`, `MISO=38`, `SCK=40`). |
| `lcd_touch` | `lcd_touch` (`i2c`, `gt911`) | GT911 on I2C0 (`SDA=18`, `SCL=8`, `INT=16`, no reset GPIO). The 7-bit addresses `0x5D` and `0x14` are written as `0xBA` and `0x28` in BMGR YAML. |
| `audio_adc` | `audio_codec` (`es7210`) | ES7210 at 7-bit address `0x40` (`0x80` in YAML). I2S1 receives four TDM slots at 16 kHz, 16 bits (`MCLK=48`, `BCLK=47`, `WS=21`, `DIN=14`). MIC1 and MIC3 are active. |
| `fs_sdcard` | `fs_fat` (`spi`) | MicroSD on shared SPI2 (`CS=39`), up to 800 kHz, mounted at `/sd` on request. |
| `button_trackball_*` | `button` (`gpio`) | Five active-low trackball switches (`CLICK/BOOT=0`, `LEFT=1`, `RIGHT=2`, `UP=3`, `DOWN=15`). |
| `i2s_audio_out` | `i2s` (`std-out`) | I2S0 sends 16 kHz, 16-bit stereo to the onboard amplifier (`BCLK=7`, `WS=5`, `DOUT=6`). |

## Notes

- The ST7789 starts in RGB565 big-endian with color inversion, swapped axes, and an X mirror (MADCTL `0x60`). The GT911 transform maps raw coordinates `(x, y)` to landscape coordinates `(y, 240 - x)`. Board Manager pulses GT911 INT high before probing.
- Board Manager drives the LCD, MicroSD, and optional SX1262 chip selects high before starting the shared SPI bus. The application can add the SX1262 to that bus and access the ESP32-C3 keyboard (I2C0 address `0x55`, IRQ GPIO46).
- Call `esp_board_manager_init_device_by_name("fs_sdcard")` when a MicroSD card is present. The board's pre-init hook sets the 800 kHz limit used by LilyGoLib.
- Automatic discovery, configuration generation, and app build were checked with ESP Board Manager `0.7.6` on ESP-IDF `5.5.4` and `6.1-dev`.
