# LilyGoLib 的 ESP Board Manager 板级配置包

[English](./README.md) | **中文**

11 个板卡 ID 覆盖 LilyGoLib 的 12 份硬件文档，以及两款 T-Display。每块板的配置和板级源码都在自己的目录中。

## 支持的开发板

| 板卡 ID | 芯片 | 关键硬件 | 兼容型号 |
| --- | --- | --- | --- |
| [`lilygo_t_deck`](./lilygo_t_deck/README.md) | ESP32-S3 | 320 × 240 ST7789 SPI、GT911 触摸、ES7210 录音、I2S 扬声器、MicroSD、轨迹球 | T-Deck、T-Vibe-Dev |
| [`lilygo_t_embed`](./lilygo_t_embed/README.md) | ESP32-S3 | 320 × 170 ST7789 SPI、ES7210 录音、MAX98357A、MicroSD、旋钮编码器 | T-Embed |
| [`lilygo_t_embed_plus`](./lilygo_t_embed_plus/README.md) | ESP32-S3 | 320 × 170 ST7789 SPI、MAX98357A、SPM1423 PDM 麦克风、MicroSD、旋钮编码器 | T-Embed-Plus |
| [`lilygo_t_embed_plus_v2`](./lilygo_t_embed_plus_v2/README.md) | ESP32-S3 | 320 × 170 ST7789 SPI、XL9555、MAX98357A、SPM1423 PDM 麦克风、MicroSD、旋钮编码器 | T-Embed-Plus V2 |
| [`lilygo_t_lora_pager`](./lilygo_t_lora_pager/README.md) | ESP32-S3 | 480 × 222 ST7796 SPI、XL9555、ES8311、MicroSD、旋钮编码器 | T-LoRa-Pager、T-Vibe-Pager |
| [`lilygo_t_watch_s3`](./lilygo_t_watch_s3/README.md) | ESP32-S3 | 240 × 240 ST7789V3 SPI、FT6336U 触摸、AXP2101、MAX98357A、SPM1423 PDM 麦克风 | T-Watch-S3、T-Watch-S3-Plus |
| [`lilygo_t_watch_ultra`](./lilygo_t_watch_ultra/README.md) | ESP32-S3 | 410 × 502 CO5300 QSPI AMOLED、CST9217 触摸、AXP2101、XL9555、MAX98357A、T3902 PDM 麦克风、MicroSD | T-Watch-Ultra |
| [`lilygo_t_watch_2020_v3`](./lilygo_t_watch_2020_v3/README.md) | ESP32 | 240 × 240 ST7789 SPI、FT6336 触摸、AXP202、MAX98357A、SPM1423 PDM 麦克风 | T-Watch-2020-V3 |
| [`lilygo_t_watch_2019`](./lilygo_t_watch_2019/README.md) | ESP32 | 240 × 240 ST7789 SPI、FT6236/FT6336 触摸、AXP202、GPIO36 按键、可选 MicroSD | T-Watch（2019） |
| [`lilygo_t_display_p4_v1`](./lilygo_t_display_p4_v1/README_CN.md) | ESP32-P4 | DSI HI8561 540 × 1168 TFT 或 RM69A10 568 × 1232 AMOLED、触摸、ES8311 | T-Display-P4 V1 |
| [`lilygo_t_display_s3`](./lilygo_t_display_s3/README_CN.md) | ESP32-S3 | 320 × 170 ST7789 i80、LEDC 背光、Touch 版 CST816S 接线模板 | T-Display-S3 |

感谢乐鑫 ESP-Claw 项目提供 T-Display-P4 V1 和 T-Display-S3 的板级配置。 [espressif/esp-claw](https://github.com/espressif/esp-claw)

## 在 ESP-IDF 工程中使用

在已激活的 ESP-IDF Python 环境中安装 `esp-bmgr-assist`。

```bash
python -m pip install --upgrade esp-bmgr-assist
```

在应用的 `main/idf_component.yml` 中添加本地板包。示例固定使用本次验证的 ESP Board Manager 版本。

```yaml
dependencies:
  espressif/esp_board_manager: "==0.7.6"
  lilygo_boards:
    override_path: /absolute/path/to/LilyGoLib/lilygo_boards
    matches:
      - if: "idf_version <6.1"
```

在 ESP-IDF 6.1 中，Board Manager 仍会读取该路径以发现板卡，并由 `gen_bmgr_codes` 编译选中的板级源码。版本条件让 IDF 6.1 跳过注册这个只提供板定义的组件。

```bash
idf.py bmgr -l
idf.py bmgr -b lilygo_t_watch_s3
idf.py build
```

应用调用 `esp_board_manager_init()` 初始化板卡。设备句柄、上电要求和由应用控制的外设见各板说明。

## 验证矩阵

| 阶段 2 检查项 | ESP-IDF 5.5.4 | ESP-IDF 6.1-dev |
| --- | --- | --- |
| 使用板包 `override_path` 运行 `idf.py bmgr -l` | 自动发现 11 个 LilyGO 板卡 ID | 自动发现 11 个 LilyGO 板卡 ID |
| T-Watch-S3、T-Watch-Ultra（`esp32s3`） | 两块均生成并构建通过 | 两块均生成并构建通过 |
| T-Watch-2020-V3、T-Watch（2019）（`esp32`） | 两块均生成并构建通过 | 两块均生成并构建通过 |

8 组构建均使用隔离应用和 ESP Board Manager 0.7.6。板级配置生成和 C 编译均为零错误、零告警。每组应用的 ELF 均链接了 `libgen_bmgr_codes.a` 中的 LCD 和触摸工厂函数。

## 发布

维护者可以用 `lilygo_boards/` 中的组件清单与 CMake 文件，将该子目录直接发布到 ESP 组件注册库。 [ESP Component Registry](https://components.espressif.com)
