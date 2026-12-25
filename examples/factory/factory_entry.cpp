// Arduino IDE compiles the sketch directly. PlatformIO selects this entry
// only when it also excludes its temporary factory.ino.cpp.
#ifdef FACTORY_PLATFORMIO_ENTRY
#include <Arduino.h>
#include "factory.ino"
#endif
