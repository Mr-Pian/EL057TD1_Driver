#pragma once
#include "el057td1_selftest.h"
typedef enum { TOUCH_INKPAD, TOUCH_CURSOR } touch_demo_mode_t;
el057_result_t touch_demo(el057_panel_t *p, touch_demo_mode_t mode);
