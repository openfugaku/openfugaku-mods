/* Stands for the header the build generates from the firmware's facts. */
#ifndef FM_STOCK_ACTION_FACTS_H
#define FM_STOCK_ACTION_FACTS_H
#include "native_state_target.h"
#include <stdint.h>
extern unsigned int host_ui_mode;
#define FM_STOCK_SETTING_QUALITY 0x10u
#define FM_STOCK_SETTING_REC_VIEW 0x11u
#define FM_STOCK_SETTING_MF_ASSIST 0x12u
#define FM_STOCK_SETTING_WORLDSELECT 0x13u
#ifndef FM_STOCK_QUALITY_NAME_COUNT
#define FM_STOCK_QUALITY_NAME_COUNT 0u
#endif
#ifndef FM_STOCK_LEVEL_BRIGHTNESS_SETTING
#define FM_STOCK_LEVEL_BRIGHTNESS_SETTING 0u
#endif
#define FM_STOCK_SETTING_LCD_BRIGHTNESS 0x35u
#define FM_STOCK_SETTING_LCD_CHROMA 0x38u
#define FM_STOCK_SETTING_FILM_SIM 0x19au
#define FM_STOCK_SETTING_WB 0x173u
#define FM_STOCK_SETTING_ISO 0x1d9u
#define FM_STOCK_MODE_REC 1u
#define FM_STOCK_UI_TASK_NUMBER 1u
#define FM_STOCK_UI_CURRENT_TASK_ADDRESS 1u
#define FM_STOCK_UI_CORE_INDEX_ADDRESS 1u
#define FM_STOCK_MODE_ADDRESS ((uintptr_t)&host_ui_mode)
/* FILM SIMULATION in the host ui_input_settings (lib/stock-settings/exr2 live_preview.c). */
#define FM_STOCK_FSIM_OFFSET offsetof(struct host_input_settings, fsim)
#endif
