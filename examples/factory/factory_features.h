#pragma once

// Arduino IDE and PlatformIO: uncomment to remove the entire Xiaozhi app.
// #define EXCLUDE_XIAOZHI

#if defined(ARDUINO_T_EMBED) || defined(ARDUINO_T_EMBED_PLUS) || defined(ARDUINO_T_EMBED_PLUS_V2)
#define FACTORY_EMBED_ROTARY 1
#else
#define FACTORY_EMBED_ROTARY 0
#endif

#if !defined(EXCLUDE_XIAOZHI) && (FACTORY_EMBED_ROTARY || defined(ARDUINO_T_VIBE_PAGER))
#define FACTORY_HAS_XIAOZHI 1
#else
#define FACTORY_HAS_XIAOZHI 0
#endif

#if FACTORY_EMBED_ROTARY || defined(ARDUINO_T_VIBE_PAGER)
#define FACTORY_HAS_ARCADE 1
#else
#define FACTORY_HAS_ARCADE 0
#endif
