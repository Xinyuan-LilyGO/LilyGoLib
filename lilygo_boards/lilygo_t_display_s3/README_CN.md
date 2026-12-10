# LilyGO T-Display-S3

[English](README.md)

板载 ESP32-S3、16 MB QSPI Flash 和 8 MB OPI PSRAM。
ST7789 通过 10 MHz、8 位 i80 总线连接，横屏分辨率为 320 × 170。
`display_lcd` 拉高 GPIO15 给屏幕上电，将 RD（GPIO9）保持为高电平，
再发送原版屏幕初始化命令并设置 (0, 35) 偏移。
`lcd_brightness` 在屏幕初始化后通过 GPIO38 的 LEDC PWM 控制背光。

I2C 使用 GPIO18（SDA）和 GPIO17（SCL）。Touch 版本可启用
`board_devices.yaml` 中的 CST816S 模板，由应用提供
`lcd_touch_factory_entry_t` 来创建 CST816S 驱动。

在 ESP-IDF 工程的 `main/idf_component.yml` 中加入板卡包配置。

```yaml
dependencies:
  espressif/esp_board_manager: "==0.7.6"
  lilygo_boards:
    override_path: /absolute/path/to/LilyGoLib/lilygo_boards
    matches:
      - if: "idf_version <6.1"
```

在 ESP-IDF 6.1 中，Board Manager 读取 override 路径来发现板卡，
由 `gen_bmgr_codes` 编译所选板卡的源码。条件项让 IDF 将板卡包
作为板定义来源使用。

```sh
idf.py bmgr -b lilygo_t_display_s3
idf.py build
```
