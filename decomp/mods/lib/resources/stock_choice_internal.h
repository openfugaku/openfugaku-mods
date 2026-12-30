#ifndef X70_STOCK_CHOICE_INTERNAL_H
#define X70_STOCK_CHOICE_INTERNAL_H
#include "x70_mod_settings.h"
#include "x70_stock_choices.h"
extern const struct x70_persistent_stock_choice *x70_stock_choices[X70_STOCK_CHOICE_CAPACITY];
unsigned int x70_stock_choice_remembered(const struct x70_persistent_stock_choice *);
#endif
