#pragma once
#include "../../factory_features.h"
#if FACTORY_HAS_XIAOZHI
#include <lvgl.h>
LV_IMAGE_DECLARE(pager_xiaozhi_icon);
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
