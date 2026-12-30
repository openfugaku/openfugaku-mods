#ifndef X70_SETTINGS_PREVIEW_H
#define X70_SETTINGS_PREVIEW_H

/* 0: no matching preview, 1: ordinary picker, 2: selected Q tile. */
int x70_settings_preview_context(unsigned int setting_id);
int x70_settings_preview_is_ordinary(unsigned int setting_id);
/* The body's UI_MENU_KIND_QUICK: the Q menu that reports its closing commit. */
extern const unsigned int x70_settings_preview_quick_kind;

#endif
