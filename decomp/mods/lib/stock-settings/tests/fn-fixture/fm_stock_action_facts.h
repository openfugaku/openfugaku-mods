#include <stdint.h>
extern unsigned char test_fn_buttons[];
extern unsigned char test_fn_selector;
#define FM_STOCK_FN_BUTTON_COUNT 2u
#define FM_STOCK_FN_BUTTONS_ADDRESS ((uintptr_t)test_fn_buttons)
#define FUJIMOD_NATIVE_FN_OPERATION_ADDRESS ((uintptr_t)&test_fn_selector)
#define FM_STOCK_LEVEL_BRIGHTNESS_SETTING 0u
#define FM_STOCK_LEVEL_COLOR_SETTING 0u
#define FM_STOCK_QUALITY_NAME_COUNT 0u
#define FM_STOCK_TELE_SETTING 0u
#define FM_STOCK_WB_COUNT 0u
#define FM_STOCK_POPUP_RECORD_BYTES 32u
#define FM_STOCK_UI_TASK_NUMBER 1u
#define FM_STOCK_UI_CURRENT_TASK_ADDRESS 1u
#define FM_STOCK_UI_CORE_INDEX_ADDRESS 1u
