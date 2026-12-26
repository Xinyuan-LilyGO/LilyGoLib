![LilyGoLib Factory UI on seven LilyGO devices, each with a different home screen theme](./.github/assets/factory-ui/lilygolib-factory.webp)

<p align="center">
  <a href="https://xinyuan-lilygo.github.io/LilyGoLib/web-flasher/"><img src="https://img.shields.io/badge/Flash_Firmware_Online-0969DA?style=for-the-badge&amp;logo=github&amp;logoColor=white" alt="Flash firmware online with LilyGo Flash Lab" width="268"/></a>
</p>

<p align="center">
  <strong>LilyGoLib</strong> provides a common API for displays, audio, radios and sensors on LilyGO ESP32 boards.
</p>

<p align="center">
  <a href="https://github.com/Xinyuan-LilyGO/LilyGoLib/releases"><img alt="Latest version" src="https://img.shields.io/github/v/tag/Xinyuan-LilyGO/LilyGoLib?sort=semver&amp;label=version"/></a>
  <a href="https://www.arduinolibraries.info/libraries/lily-go-lib"><img alt="Arduino Library Manager" src="https://img.shields.io/badge/Arduino-Library%20Manager-00878F?logo=arduino&amp;logoColor=white"/></a>
  <a href="https://github.com/espressif/arduino-esp32"><img alt="ESP32 platform" src="https://img.shields.io/badge/platform-ESP32-E7352C?logo=espressif&amp;logoColor=white"/></a>
  <a href="./LICENSE"><img alt="MIT license" src="https://img.shields.io/github/license/Xinyuan-LilyGO/LilyGoLib"/></a>
  <br>
  <a href="https://github.com/Xinyuan-LilyGO/LilyGoLib/actions/workflows/factory_examples_ci.yml"><img alt="Factory examples build" src="https://github.com/Xinyuan-LilyGO/LilyGoLib/actions/workflows/factory_examples_ci.yml/badge.svg"/></a>
  <a href="https://github.com/Xinyuan-LilyGO/LilyGoLib/actions/workflows/base_examples_ci.yml"><img alt="Base examples build" src="https://github.com/Xinyuan-LilyGO/LilyGoLib/actions/workflows/base_examples_ci.yml/badge.svg"/></a>
  <a href="https://github.com/Xinyuan-LilyGO/LilyGoLib/actions/workflows/lvgl_examples_ci.yml"><img alt="LVGL examples build" src="https://github.com/Xinyuan-LilyGO/LilyGoLib/actions/workflows/lvgl_examples_ci.yml/badge.svg"/></a>
  <a href="https://github.com/Xinyuan-LilyGO/LilyGoLib/actions/workflows/radio_examples_ci.yml"><img alt="Radio examples build" src="https://github.com/Xinyuan-LilyGO/LilyGoLib/actions/workflows/radio_examples_ci.yml/badge.svg"/></a>
</p>

## Get started

- [**Arduino IDE**](#board-guides) — Find your board, install the required libraries and upload `helloworld`.
- [**PlatformIO**](./docs/platformio.md) — Open the project and select your board’s build environment.
- [**Factory firmware**](#firmware-and-recovery) — Flash your board directly from a browser.

## Board guides

Select a board for setup instructions or open its pinout for wiring and hardware specifications.

<table>
  <thead>
    <tr><th align="left" width="540">Board guide</th><th width="180">Display</th><th width="180">Specs</th></tr>
  </thead>
  <tbody>
    <tr>
      <td><a href="./docs/lilygo-t-deck.md"><strong>T-Deck</strong></a></td>
      <td align="center">320×240</td>
      <td align="center"><a href="./docs/hardware/lilygo-t-deck.md">Pinout</a></td>
    </tr>
    <tr>
      <td><a href="./docs/lilygo-t-lora-pager.md"><strong>T-LoRa Pager</strong></a></td>
      <td align="center">480×222</td>
      <td align="center"><a href="./docs/hardware/lilygo-t-lora-pager.md">Pinout</a></td>
    </tr>
    <tr>
      <td><a href="./docs/lilygo-t-embed.md"><strong>T-Embed</strong></a></td>
      <td align="center">320×170</td>
      <td align="center"><a href="./docs/hardware/lilygo-t-embed.md">Pinout</a></td>
    </tr>
    <tr>
      <td><a href="./docs/lilygo-t-embed-plus.md"><strong>T-Embed Plus</strong></a></td>
      <td align="center">320×170</td>
      <td align="center"><a href="./docs/hardware/lilygo-t-embed-plus.md">Pinout</a></td>
    </tr>
    <tr>
      <td><a href="./docs/lilygo-t-embed-plus-v2.md"><strong>T-Embed Plus V2</strong></a></td>
      <td align="center">320×170</td>
      <td align="center"><a href="./docs/hardware/lilygo-t-embed-plus-v2.md">Pinout</a></td>
    </tr>
    <tr>
      <td><a href="./docs/lilygo-t-watch-s3.md"><strong>T-Watch S3</strong></a></td>
      <td align="center">240×240</td>
      <td align="center"><a href="./docs/hardware/lilygo-t-watch-s3.md">Pinout</a></td>
    </tr>
    <tr>
      <td><a href="./docs/lilygo-t-watch-s3-plus.md"><strong>T-Watch S3 Plus</strong></a></td>
      <td align="center">240×240</td>
      <td align="center"><a href="./docs/hardware/lilygo-t-watch-s3-plus.md">Pinout</a></td>
    </tr>
    <tr>
      <td><a href="./docs/lilygo-t-watch-ultra.md"><strong>T-Watch Ultra</strong></a></td>
      <td align="center">410×502</td>
      <td align="center"><a href="./docs/hardware/lilygo-t-watch-ultra.md">Pinout</a></td>
    </tr>
    <tr>
      <td><a href="./docs/lilygo-t-watch-2020-v3.md"><strong>T-Watch 2020 V3</strong></a></td>
      <td align="center">240×240</td>
      <td align="center"><a href="./docs/hardware/lilygo-t-watch-2020-v3.md">Pinout</a></td>
    </tr>
    <tr>
      <td><a href="./docs/lilygo-t-watch.md"><strong>T-Watch (2019)</strong></a></td>
      <td align="center">240×240</td>
      <td align="center"><a href="./docs/hardware/lilygo-t-watch.md">Pinout</a></td>
    </tr>
    <tr>
      <td><a href="./docs/lilygo-t-vibe-dev.md"><strong>T-Vibe Dev</strong></a></td>
      <td align="center">320×240</td>
      <td align="center"><a href="./docs/hardware/lilygo-t-vibe-dev.md">Pinout</a></td>
    </tr>
    <tr>
      <td><a href="./docs/lilygo-t-vibe-pager.md"><strong>T-Vibe Pager</strong></a></td>
      <td align="center">480×222</td>
      <td align="center"><a href="./docs/hardware/lilygo-t-vibe-pager.md">Pinout</a></td>
    </tr>
  </tbody>
</table>

## Firmware and recovery

1. Connect the board with a USB data cable. Open [LilyGo Flash Lab](https://xinyuan-lilygo.github.io/LilyGoLib/web-flasher/) in Chrome or Edge on your computer.
2. Select your board and radio variant, then follow the instructions to enter download mode and flash the firmware.

If uploads fail, follow the [recovery guide](./firmware/README.md). For step-by-step Flash Lab instructions, see [English](./firmware/README.md#lilygo-flash-lab) or [中文](./firmware/README_CN.MD#lilygo-flash-lab).

## More resources

- [Tested third-party libraries](./docs/third_party.md)
- [GPS AssistNow guide](./docs/assistNow/assistNow.md)
- [ESP-IDF and ESP Board Manager](./lilygo_boards/README.md) · [中文](./lilygo_boards/README_CN.md)
