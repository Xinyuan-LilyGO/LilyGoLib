# T-Vibe Pager voice assets

The Pager Factory embeds these files in its application image. The reference project is `T-Display-S3-Pro-MVSRBoard`.

- `nihaoxiaozhi.bin` contains Espressif's `wn9_nihaoxiaozhi` model from ESP-SR v1.2.0, as used in the reference project's `libraries/FactoryWake`. It packs `_MODEL_INFO_`, `wn9_index` and `wn9_data` into the SDK's `srmodel_load` format. Each file starts on a 16-byte boundary. See `WakeNet.LICENSE`.
- `noto16.bin` contains the advances followed by the 16×16, two-bit glyphs from `examples/Factory/FactoryMusicFontData.h`. The reference project's `tools/generate_factory_music_font.py` generates those arrays from Noto Sans SC. See `Noto.LICENSE`.
- `esp_websocket_client.c` and its header use Espressif's `esp_websocket_client` v1.5.0. The source is compiled only for the Pager. See `websocket.LICENSE`.
- `libpager_opus.a` comes from the reference project's `libraries/FactoryOpus` (fixed-point Opus 1.3.1 for Xtensa ESP32-S3). Build its `Factory` PlatformIO environment to obtain `libFactoryOpus.a`. List the archive's global definitions with Xtensa `nm -g --defined-only --format=posix`, then create a two-column file mapping each symbol to the same name prefixed with `pager_`. Use Xtensa `objcopy --strip-debug --redefine-syms=names.txt libFactoryOpus.a libpager_opus.a`. The prefix keeps the private scratch allocator and codec separate from ESP8266Audio. See `Opus.LICENSE`.
