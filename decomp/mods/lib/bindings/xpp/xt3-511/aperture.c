/* The X-T3 5.11 APERTURE live stock action of the XPP binding engine
 * (bindings_stock.h): the attached lens' f-numbers, read and set the way
 * stock's own aperture setters do. */
#include "fm_stock_settings_xp4.h"
#include "../bindings_stock.h"

extern unsigned int setp_effective_get(unsigned int property);
extern void ui_exe_record(unsigned int command, unsigned int a, unsigned int b, unsigned int c,
                          unsigned int d);
extern void setp_apply_row(unsigned int property, unsigned int row);
extern volatile unsigned short lens_fnumber_values[];
extern volatile unsigned char lens_fnumber_count;
extern unsigned int lens_fnumber_step(unsigned int fnumber);

/* UI_EXE_SETPARAM, and its arguments 1, 1 that make setp_apply_row's
 * FNUMBER_STEP case (0x1d5248c) set the step rather than move by it (0: the
 * command dial's relative turn, 0x1cbb0a0). */
enum { UI_EXE_SETPARAM = 0x2f, FNUMBER_STEP_SET = 1, FNUMBER_LIMIT = 0x10000 };

unsigned int bindings_stock_live_count(const struct fujimod_stock_action *entry)
{ (void)entry; return lens_fnumber_count; }

unsigned int bindings_stock_live_key(const struct fujimod_stock_action *entry, unsigned int index)
{ return index < bindings_stock_live_count(entry) ? lens_fnumber_values[index] : ACTION_VALUE_NONE; }

unsigned int bindings_stock_live_current(const struct fujimod_stock_action *entry)
{
    /* setp_effective_get(UI_SETP_FNUMBER_STEP) answers the f-number itself,
     * which names the lens value nearest to it. */
    unsigned int fnumber = setp_effective_get(entry->setting);
    if (!bindings_stock_live_count(entry) || fnumber >= FNUMBER_LIMIT) return ACTION_VALUE_NONE;
    return bindings_stock_live_key(entry, lens_fnumber_step(fnumber) - 1);
}

/* Stock's own absolute aperture set (the PTP handler 0x1cf3904 and the aperture
 * picker 0x1d3a6d0): UI_EXE_SETPARAM on UI_SETP_FNUMBER_STEP with the step and
 * the arguments 1, 1, which setp_apply_row then applies. */
static int fnumber_step_set(unsigned int *args)
{
    ui_exe_record(UI_EXE_SETPARAM, args[0], args[1], FNUMBER_STEP_SET, FNUMBER_STEP_SET);
    setp_apply_row(args[0], args[1]);
    return 1;
}

/* The aperture step last given to stock, until the lens reports it. Stock writes the f-number only
 * once the lens has moved (0x1d43b4c), so the current value lags a step that was taken: the next
 * click steps from the request, not from the stale reading. A request holds while the f-number
 * is still where it was or has moved along the way to it; it is dropped when the f-number reaches
 * it, is changed to a value off that way (the user set the aperture another way), or the lens or
 * its value list changes. A request the lens never reaches stays only until the next step
 * replaces it or one of those drops it; it never stops a step. */
static struct {
    unsigned int requested, base, lens;
    int open;
} aperture_request;

/* Identifies the list the lens offers: its count and every value. */
static unsigned int lens_signature(void)
{
    unsigned int index, hash = 2166136261u ^ lens_fnumber_count;
    for (index = 0; index < lens_fnumber_count; ++index)
        hash = (hash ^ lens_fnumber_values[index]) * 16777619u;
    return hash;
}

static int lens_index(unsigned int key)
{
    unsigned int index;
    for (index = 0; index < lens_fnumber_count; ++index)
        if (lens_fnumber_values[index] == key) return (int)index;
    return -1;
}

static int aperture_request_holds(const struct fujimod_stock_action *entry)
{
    unsigned int current;
    int from, to, at;
    if (!aperture_request.open) return 0;
    current = bindings_stock_live_current(entry);
    if (aperture_request.lens != lens_signature() || current == aperture_request.requested) {
        aperture_request.open = 0;
        return 0;
    }
    if (current == aperture_request.base) return 1;
    from = lens_index(aperture_request.base);
    to = lens_index(aperture_request.requested);
    at = lens_index(current);
    if (from < 0 || to < 0 || at < 0 || (at < from) == (at < to) || at == from) {
        aperture_request.open = 0;
        return 0;
    }
    aperture_request.base = current;
    return 1;
}

unsigned int bindings_stock_live_origin(const struct fujimod_stock_action *entry)
{
    return aperture_request_holds(entry) ? aperture_request.requested : bindings_stock_live_current(entry);
}

int bindings_stock_live_apply(const struct fujimod_stock_action *entry, unsigned int key)
{
    unsigned int step, requested, base = bindings_stock_live_current(entry);
    struct FM_Xp4SettingResult result;
    if (!bindings_stock_live_count(entry) || key >= FNUMBER_LIMIT) return 0;
    step = lens_fnumber_step(key);
    requested = bindings_stock_live_key(entry, step - 1);
    {
        const struct FM_Xp4SettingRows rows = {
            .property = entry->setting, .key = step, .native_key = step,
            .apply_extension = fnumber_step_set,
        };
        result = FM_StockSettingsXp4ApplyRows(&rows);
    }
    /* An accepted admission means stock was given the step, whether or not its
     * publish was confirmed; repeating it on the next value would step twice.
     * Only a refusal leaves it untaken. The f-number is not read back; see above. */
    if (result.admission != FM_SETTING_ACCEPTED) return 0;
    aperture_request.open = requested != ACTION_VALUE_NONE && requested != base;
    aperture_request.requested = requested;
    aperture_request.base = base;
    aperture_request.lens = lens_signature();
    return 1;
}

void bindings_stock_live_caption(const struct fujimod_stock_action *entry, unsigned int key,
                                 char *out, unsigned int capacity)
{
    /* F x 100 as Fujifilm prints it: F5.6, F11. */
    char text[12];
    unsigned int length = 0, whole, tenths, digits = 1, scale;
    (void)entry;
    if (key == ACTION_VALUE_NONE || key >= FNUMBER_LIMIT) return;
    whole = key / 100;
    tenths = (key % 100 + 5) / 10;
    if (tenths == 10) {
        ++whole;
        tenths = 0;
    }
    text[length++] = 'F';
    for (scale = whole; scale >= 10; scale /= 10) digits *= 10;
    for (; digits; digits /= 10) text[length++] = (char)('0' + whole / digits % 10);
    if (tenths) {
        text[length++] = '.';
        text[length++] = (char)('0' + tenths);
    }
    text[length] = 0;
    for (length = 0; length + 1 < capacity && text[length]; ++length) out[length] = text[length];
    out[length] = 0;
}

