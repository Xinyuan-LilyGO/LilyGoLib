#pragma once
#if defined(ARDUINO_T_VIBE_PAGER)
#include <lvgl.h>
namespace PagerVoice {
void configureTlsMemory();
void menuVisible();
void pageBackButton(lv_obj_t *button);
void suspendForSleep();
void resumeFromSleep();
void returnFromWifi();
bool ownsWifiPage();
}
#endif
