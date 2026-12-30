#ifndef FM_CUSTOM_SLOTS_XP4_H
#define FM_CUSTOM_SLOTS_XP4_H

#include "fm_custom_slots_platform.h"

#include <stdbool.h>

struct FM_CustomSlots *FM_CustomSlotsXp4(void);
/* keep_base(leaving) runs before stock's recall changes the live settings: leaving says SELECT CUSTOM
 * SETTING held BASE, else C1..C7 was held and only what was changed since its recall belongs to
 * BASE. stock_chosen(property) runs when the user applies a stock setting, not for what a recall
 * applies. selected_none() runs after stock brought BASE back. edit_page(step) follows stock's custom
 * setting page, which holds its slot in the live settings. A provider that cannot tell which
 * setting is held never calls keep_base, stock_chosen or edit_page. */
enum FM_CustomSlotsXp4EditPage {
    FM_CUSTOM_SLOTS_XP4_EDIT_OPENING,  /* the live settings are still the camera's */
    FM_CUSTOM_SLOTS_XP4_EDIT_CURRENT,  /* stock put the camera's settings into the open page */
    FM_CUSTOM_SLOTS_XP4_EDIT_CLOSED,   /* stock has the camera's settings back, saved or not */
};
void FM_CustomSlotsXp4Bind(void (*observed)(const struct FM_CustomSlotMoment *),
    enum FM_CustomSlotBeside (*beside)(FM_CustomSlotIdentity), void (*keep_base)(bool leaving),
    void (*stock_chosen)(unsigned int property), void (*selected_none)(void),
    void (*edit_page)(enum FM_CustomSlotsXp4EditPage step), void (*changed)(void));
/* Runs the rest of the last recall. While C1..C7 is held, the stock settings work applies are that
 * setting's: neither BASE's nor the user's. UI task. */
void FM_CustomSlotsXp4WithinRecall(void (*work)(void));

#endif
