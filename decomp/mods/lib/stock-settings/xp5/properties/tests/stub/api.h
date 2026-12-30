#ifndef XP5_PROPERTIES_TEST_API_H
#define XP5_PROPERTIES_TEST_API_H

/* The stock value tables and the stored-value reader, answered by check.c. */
int menu_setting_get_raw(int setting, int index);
extern const int *fixture_value_maps[0xdf4];
#define setting_value_maps fixture_value_maps

#endif
