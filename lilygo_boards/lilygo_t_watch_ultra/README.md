# LilyGO T-Watch-Ultra

The ESP32-S3 has 16 MB QSPI flash and **8 MB QSPI PSRAM**. The default
USB Serial/JTAG console leaves GPIO43 and GPIO44 available for GNSS.
[LilyGoLib hardware reference](../../docs/hardware/lilygo-t-watch-ultra.md)

| Board Manager name | Hardware and configuration |
| --- | --- |
| `display_lcd` | CO5300 AMOLED, 410 × 502, SPI3 in quad mode at 80 MHz. SCK40, CS41 and D0–D3 on GPIO38, GPIO39, GPIO42 and GPIO45. RGB565 high byte first, column gap 22 and row gap 0. |
| `gpio_display_te` | AMOLED tearing-effect signal on GPIO6. |
| `i2c_system` | I2C0, SDA3 and SCL2. AXP2101 `0x34` (IRQ7), XL9555 `0x20`, BHI260AP `0x28` (IRQ8), PCF85063A `0x51` (IRQ1), DRV2605 `0x5A` and CST9217 `0x1A`. Addresses are 7-bit. |
| `gpio_expander_xl9555` | P06 enables haptics, P07 enables the AMOLED, P10 resets touch and P12 is active-low card detect. Uses the register-compatible Espressif TCA95xx 16-bit driver. |
| `lcd_touch` | CST9217 on `i2c_system`, IRQ12, 410 × 502, up to two touch points. `touch_reset` pulses XL9555 P10 before the driver probes. |
| `i2s_audio_in` | TDK T3902 PDM on I2S0, CLK17 and DIN18. 16 kHz, 16-bit mono from the left slot. |
| `i2s_audio_out` | MAX98357A on I2S1, BCLK9, WS10 and DOUT11. 16 kHz, 16-bit Philips I2S. |
| `fs_sdcard` | MicroSD on shared SPI2, SCK35, MOSI34, MISO33 and CS21. Uses 4 MHz and mounts at `/sd` on request. |
| `button_user` | Active-low BOOT on GPIO0. |

## Power, display and touch

`board_power` checks the AXP2101 ID and enables ALDO1 for MicroSD, ALDO2
for the AMOLED and BLDO2 for the amplifier at 3.3 V. The XL9555 then enables
the panel. `espressif/esp_lcd_co5300` uses the LilyGoLib command table and
power-on reset, matching the original BSP's reset configuration. The driver
sends the table twice and starts at zero brightness. Get the `display_lcd`
device handle with `esp_board_manager_get_device_handle()` and use its
`panel_handle` to draw the first frame. Then call
`esp_lcd_panel_co5300_set_brightness(panel_handle, percent)` with a value from 0 to 100.

The board uses `78/esp_lcd_touch_cst92xx` 0.1.0 from the Component Registry.
It validates the controller ID and acknowledges touch reports. The definition
uses the hardware guide's address `0x1A`. The original BSP also probes `0x5A`,
which is used by the DRV2605 on this board. Confirm a different board revision's
address before changing the configuration.
[CST92xx driver](https://components.espressif.com/components/78/esp_lcd_touch_cst92xx/versions/0.1.0/readme)

An application PMIC driver can reuse the I2C bus from
`esp_board_manager_get_periph_handle("i2c_system", ...)`. It owns charging,
interrupts and any additional rails. Enable ALDO4 at 1.8 V before initializing
the BHI260AP, and keep ALDO2 on while using the display. The board initializer
releases its temporary PMIC device handle.

## Optional MicroSD

The card device uses `init_skip: true`. With a card inserted, call
`esp_board_manager_init_device_by_name("fs_sdcard")`. Read XL9555 P12 when
the application needs card detection. NFC, LoRa and MicroSD share SPI2.
Board pre-initialization holds their chip selects high before any transfers.

## Build

Add the local board pack to the application as shown in the
[board pack guide](../README.md#use-in-an-esp-idf-project).

```sh
idf.py bmgr -b lilygo_t_watch_ultra
idf.py build
```
