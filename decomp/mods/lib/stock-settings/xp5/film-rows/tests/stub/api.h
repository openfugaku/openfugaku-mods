#ifndef FM_FILM_ROWS_TEST_API_H
#define FM_FILM_ROWS_TEST_API_H

#include <stdint.h>

/* The stock calls the film row hook and the XP5 runtime make, answered by chain.c. */
int menu_setting_get_raw(int setting, int index);
int menu_setting_value_map(unsigned int setting, int value, int mode, int kind);
int menu_setting_value_get(int setting);
uint32_t menu_choice_availability(uint32_t setting, uint32_t choice_key);

#endif
