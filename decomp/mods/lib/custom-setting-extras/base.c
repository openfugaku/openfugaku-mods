#include "fm_custom_extra_base.h"
#include "fm_custom_slots_xp4.h"

static int base_value[FM_CUSTOM_EXTRAS_MAX], recalled_value[FM_CUSTOM_EXTRAS_MAX];
static int opening_value[FM_CUSTOM_EXTRAS_MAX];
static bool chosen[FM_CUSTOM_EXTRAS_MAX];
static bool base_kept, opening_kept;
static int selected = FM_CUSTOM_SLOTS;

int FM_CustomExtraRead(const struct FM_CustomExtra *extra)
{
    return extra->read ? extra->read(extra) : extra->get();
}

void FM_CustomExtraWrite(const struct FM_CustomExtra *extra, int value)
{
    if (extra->write) extra->write(extra, value);
    else extra->set(value);
}

void FM_CustomExtraBaseKeep(const struct FM_CustomExtra *const *extras, unsigned int count, bool leaving)
{
    for (unsigned int i = 0; i < count; ++i) {
        const int value = FM_CustomExtraRead(extras[i]);
        if (leaving || chosen[i] || value != recalled_value[i]) base_value[i] = value;
    }
    if (leaving) base_kept = true;
}

void FM_CustomExtraBaseRecalled(const struct FM_CustomExtra *const *extras, unsigned int count, int slot)
{
    for (unsigned int i = 0; i < count; ++i) {
        recalled_value[i] = FM_CustomExtraRead(extras[i]);
        chosen[i] = false;
    }
    selected = slot;
}

void FM_CustomExtraBaseChosen(const struct FM_CustomExtra *const *extras, unsigned int count, unsigned int property)
{
    for (unsigned int i = 0; i < count; ++i)
        if (extras[i]->stock && extras[i]->stock == property) chosen[i] = true;
}

bool FM_CustomExtraBaseReturn(const struct FM_CustomExtra *const *extras, unsigned int count)
{
    selected = FM_CUSTOM_SLOTS;
    if (!base_kept) return false;
    for (unsigned int i = 0; i < count; ++i) FM_CustomExtraWrite(extras[i], base_value[i]);
    return true;
}

void FM_CustomExtraEditOpening(const struct FM_CustomExtra *const *extras, unsigned int count)
{
    for (unsigned int i = 0; i < count; ++i) opening_value[i] = FM_CustomExtraRead(extras[i]);
    opening_kept = true;
}

void FM_CustomExtraEditReturn(const struct FM_CustomExtra *const *extras, unsigned int count)
{
    for (unsigned int i = 0; opening_kept && i < count; ++i) FM_CustomExtraWrite(extras[i], opening_value[i]);
}

bool FM_CustomExtraBaseFinish(const struct FM_CustomExtra *const *extras, unsigned int count, int slot,
    void (*work)(void))
{
    if (slot != selected) return false;
    FM_CustomExtraBaseKeep(extras, count, false);
    FM_CustomSlotsXp4WithinRecall(work);
    FM_CustomExtraBaseRecalled(extras, count, slot);
    return true;
}
