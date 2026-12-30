#ifndef FM_SETTING_BRACKET_H
#define FM_SETTING_BRACKET_H

#include "fm_development.h"

/* The plan of a bracket shot whose frames after the first take a custom
 * setting each: slots[i] is 1..saved for C1..CN, or 0 for a frame that keeps
 * the shot's settings. */
struct FM_BracketSettings FM_SettingBracket_plan(bool on, const unsigned char *slots, unsigned int count,
                                                 unsigned int saved);

#endif
