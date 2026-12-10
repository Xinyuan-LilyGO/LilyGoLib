# LilyGoLib boards for ESP Board Manager

**English** | [中文](./README_CN.md)

The 11 board IDs cover the 12 LilyGoLib hardware guides and two T-Display boards. Each board directory contains its own configuration and board-specific sources.

## Supported boards

| Board ID | Chip | Key hardware | Compatible models |
| --- | --- | --- | --- |
| [`lilygo_t_deck`](./lilygo_t_deck/README.md) | ESP32-S3 | 320 × 240 ST7789 SPI, GT911 touch, ES7210 capture, I2S speaker, MicroSD, trackball | T-Deck, T-Vibe-Dev |
| [`lilygo_t_embed`](./lilygo_t_embed/README.md) | ESP32-S3 | 320 × 170 ST7789 SPI, ES7210 capture, MAX98357A, MicroSD, rotary encoder | T-Embed |
| [`lilygo_t_embed_plus`](./lilygo_t_embed_plus/README.md) | ESP32-S3 | 320 × 170 ST7789 SPI, MAX98357A, SPM1423 PDM mic, MicroSD, rotary encoder | T-Embed-Plus |
| [`lilygo_t_embed_plus_v2`](./lilygo_t_embed_plus_v2/README.md) | ESP32-S3 | 320 × 170 ST7789 SPI, XL9555, MAX98357A, SPM1423 PDM mic, MicroSD, rotary encoder | T-Embed-Plus V2 |
| [`lilygo_t_lora_pager`](./lilygo_t_lora_pager/README.md) | ESP32-S3 | 480 × 222 ST7796 SPI, XL9555, ES8311, MicroSD, rotary encoder | T-LoRa-Pager, T-Vibe-Pager |
| [`lilygo_t_watch_s3`](./lilygo_t_watch_s3/README.md) | ESP32-S3 | 240 × 240 ST7789V3 SPI, FT6336U touch, AXP2101, MAX98357A, SPM1423 PDM mic | T-Watch-S3, T-Watch-S3-Plus |
| [`lilygo_t_watch_ultra`](./lilygo_t_watch_ultra/README.md) | ESP32-S3 | 410 × 502 CO5300 QSPI AMOLED, CST9217 touch, AXP2101, XL9555, MAX98357A, T3902 PDM mic, MicroSD | T-Watch-Ultra |
| [`lilygo_t_watch_2020_v3`](./lilygo_t_watch_2020_v3/README.md) | ESP32 | 240 × 240 ST7789 SPI, FT6336 touch, AXP202, MAX98357A, SPM1423 PDM mic | T-Watch-2020-V3 |
| [`lilygo_t_watch_2019`](./lilygo_t_watch_2019/README.md) | ESP32 | 240 × 240 ST7789 SPI, FT6236/FT6336 touch, AXP202, GPIO36 button, optional MicroSD | T-Watch (2019) |
| [`lilygo_t_display_p4_v1`](./lilygo_t_display_p4_v1/README.md) | ESP32-P4 | HI8561 540 × 1168 TFT or RM69A10 568 × 1232 AMOLED over DSI, touch, ES8311 | T-Display-P4 V1 |
| [`lilygo_t_display_s3`](./lilygo_t_display_s3/README.md) | ESP32-S3 | 320 × 170 ST7789 i80, LEDC backlight, CST816S wiring template for the Touch variant | T-Display-S3 |

Thanks to Espressif's ESP-Claw project for the T-Display-P4 V1 and T-Display-S3 board definitions. [espressif/esp-claw](https://github.com/espressif/esp-claw)

## Use in an ESP-IDF project

Install `esp-bmgr-assist` in the active ESP-IDF Python environment.

```bash
python -m pip install --upgrade esp-bmgr-assist
```

Add the local board pack to the application's `main/idf_component.yml`. The example pins ESP Board Manager to the version used for validation.

```yaml
dependencies:
  espressif/esp_board_manager: "==0.7.6"
  lilygo_boards:
    override_path: /absolute/path/to/LilyGoLib/lilygo_boards
    matches:
      - if: "idf_version <6.1"
```

On ESP-IDF 6.1, Board Manager reads the override for discovery and compiles the selected board's sources through `gen_bmgr_codes`. The condition keeps the data-only pack out of the IDF 6.1 component list.

```bash
idf.py bmgr -l
idf.py bmgr -b lilygo_t_watch_s3
idf.py build
```

Call `esp_board_manager_init()` to initialize the board. The individual board guides describe device handles, power rails and application-controlled peripherals.

## Validation matrix

| Stage 2 check | ESP-IDF 5.5.4 | ESP-IDF 6.1-dev |
| --- | --- | --- |
| `idf.py bmgr -l` with the board pack override | 11 LilyGO IDs discovered | 11 LilyGO IDs discovered |
| T-Watch-S3 and T-Watch-Ultra (`esp32s3`) | Both generated and built | Both generated and built |
| T-Watch-2020-V3 and T-Watch (2019) (`esp32`) | Both generated and built | Both generated and built |

All eight builds used isolated applications and ESP Board Manager 0.7.6. Board Manager generation and C compilation reported zero errors and warnings. Each application's ELF includes the LCD and touch factories from `libgen_bmgr_codes.a`.

## Publishing

Maintainers can publish `lilygo_boards/` directly to the ESP Component Registry using its component manifest and CMake file. [ESP Component Registry](https://components.espressif.com)
