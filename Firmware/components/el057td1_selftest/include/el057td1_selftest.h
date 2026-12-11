#pragma once
#include "el057td1.h"
#ifdef __cplusplus
extern "C" {
#endif
// 可选自测组件，两个接口均借用句柄。依次显示棋盘、中心反色、四灰和十六灰照片。
el057_result_t el057_screen_test(el057_panel_t *);
// 单独显示同一张木纹照片：true 使用局刷四灰，false 使用全刷十六灰。
el057_result_t el057_wood_photo(el057_panel_t *, bool four_gray);
#ifdef __cplusplus
}
#endif
