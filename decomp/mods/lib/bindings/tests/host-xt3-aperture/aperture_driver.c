/* Host driver for the X-T3 APERTURE live action (xpp/xt3-511/aperture.c, compiled as is) against a simulated lens
 * that reports its f-number late: stock writes the f-number only once the lens has moved. The click function
 * follows the engine's bindings_action_step for a directional live action. */
#include <assert.h>
#include <stdbool.h>
#include "fm_stock_settings_xp4.h"
#include "../../xpp/bindings_stock.h"

volatile unsigned short lens_fnumber_values[32];
volatile unsigned char lens_fnumber_count;

enum { LIMIT_STEPS = 9 };
static const unsigned short wide_lens[LIMIT_STEPS] = {140, 200, 280, 400, 560, 800, 1100, 1600, 2200};
static const unsigned short short_lens[4] = {280, 400, 560, 800};

/* The lens: the f-number stock reports, and the one it is driving to. */
static unsigned int reported, driving;
static bool refuse, report_at_once, unconfirmed;
static unsigned int refused_value;  /* stock refuses this f-number */
static unsigned int applies, last_step;

unsigned int setp_effective_get(unsigned int property) { (void)property; return reported; }
void ui_exe_record(unsigned int c, unsigned int a, unsigned int b, unsigned int d, unsigned int e)
{ (void)c; (void)a; (void)d; (void)e; last_step = b; }
void setp_apply_row(unsigned int property, unsigned int row)
{
    (void)property;
    driving = lens_fnumber_values[row - 1];
    if (report_at_once) reported = driving;
}

unsigned int lens_fnumber_step(unsigned int fnumber)
{
    unsigned int index, best = 0;
    for (index = 0; index < lens_fnumber_count; ++index) {
        unsigned int d = lens_fnumber_values[index] > fnumber ? lens_fnumber_values[index] - fnumber
                                                              : fnumber - lens_fnumber_values[index];
        unsigned int b = lens_fnumber_values[best] > fnumber ? lens_fnumber_values[best] - fnumber
                                                             : fnumber - lens_fnumber_values[best];
        if (d < b) best = index;
    }
    return best + 1;
}

struct FM_Xp4SettingResult FM_StockSettingsXp4ApplyRows(const struct FM_Xp4SettingRows *rows)
{
    struct FM_Xp4SettingResult result = {.admission = FM_SETTING_ACCEPTED};
    unsigned int args[2] = {rows->property, rows->key};
    if (refuse || lens_fnumber_values[rows->key - 1] == refused_value) {
        result.admission = FM_SETTING_REFUSED;
        result.reason = FM_SETTING_BUSY;
        return result;
    }
    ++applies;
    result.extension_owns_result = rows->apply_extension(args) != 0 && !unconfirmed;
    return result;
}

static void fit_lens(const unsigned short *values, unsigned int count, unsigned int at)
{
    unsigned int i;
    lens_fnumber_count = (unsigned char)count;
    for (i = 0; i < count; ++i) lens_fnumber_values[i] = values[i];
    reported = driving = at;
}

static const struct fujimod_stock_action entry = {.setting = 0x1234};

/* The lens catches up: stock reports the f-number the lens reached. */
static void lens_settles(void) { reported = driving; (void)bindings_stock_live_origin(&entry); }

static int index_of(unsigned int key)
{
    unsigned int i;
    for (i = 0; i < lens_fnumber_count; ++i) if (lens_fnumber_values[i] == key) return (int)i;
    return -1;
}

/* One click of a dial bound to APERTURE: the engine steps from where the action stands, to the next value, and
 * passes over a value stock refused. Returns the value requested, or ACTION_VALUE_NONE when nothing was. */
static unsigned int click(int direction)
{
    int count = lens_fnumber_count, tries;
    int index = index_of(bindings_stock_live_origin(&entry));
    int next = index < 0 ? (direction > 0 ? 0 : count - 1) : index + direction;
    for (tries = 0; tries < count; ++tries, next += direction) {
        if (next < 0 || next >= count) return ACTION_VALUE_NONE;
        if (bindings_stock_live_apply(&entry, bindings_stock_live_key(&entry, (unsigned int)next)))
            return bindings_stock_live_key(&entry, (unsigned int)next);
    }
    return ACTION_VALUE_NONE;
}

int main(void)
{
    /* One click, either direction, is one apply and one step, and stock reports late. */
    fit_lens(wide_lens, LIMIT_STEPS, 560);
    applies = 0;
    assert(click(+1) == 800 && applies == 1 && last_step == 6);
    assert(bindings_stock_live_current(&entry) == 560);  /* the real f-number, not the request */
    lens_settles();
    assert(bindings_stock_live_current(&entry) == 800);
    assert(click(-1) == 560 && applies == 2 && last_step == 5);
    lens_settles();

    /* Two quick clicks before the lens reports are two steps, not one repeated. */
    assert(click(+1) == 800 && click(+1) == 1100 && applies == 4);
    assert(bindings_stock_live_current(&entry) == 560);
    lens_settles();
    assert(bindings_stock_live_current(&entry) == 1100);
    assert(bindings_stock_live_origin(&entry) == 1100);  /* arrived: nothing pending */
    assert(click(-1) == 800);
    assert(click(-1) == 560 && click(-1) == 400);  /* quick reverse run */
    lens_settles();

    /* The lens reports the way there: the request stays until it arrives. */
    fit_lens(wide_lens, LIMIT_STEPS, 560);
    assert(click(+1) == 800 && click(+1) == 1100);
    reported = 800;
    assert(click(+1) == 1600);  /* from the 1100 asked for, not from the 800 reported */
    reported = 1600;
    assert(bindings_stock_live_origin(&entry) == 1600);

    /* The end of the range stays put, with and without a late report. */
    fit_lens(wide_lens, LIMIT_STEPS, 2200);
    applies = 0;
    assert(click(+1) == ACTION_VALUE_NONE && applies == 0);
    fit_lens(wide_lens, LIMIT_STEPS, 1600);
    assert(click(+1) == 2200);
    assert(click(+1) == ACTION_VALUE_NONE && applies == 1);
    lens_settles();
    fit_lens(wide_lens, LIMIT_STEPS, 140);
    assert(click(-1) == ACTION_VALUE_NONE);

    /* The aperture changed another way between clicks: the next click steps from the new value. */
    fit_lens(wide_lens, LIMIT_STEPS, 560);
    assert(click(+1) == 800);
    reported = 280;  /* the user turned the lens' aperture ring, or stock's menu, instead */
    assert(bindings_stock_live_origin(&entry) == 280);
    assert(click(+1) == 400);
    /* ... also to a value past the request. */
    fit_lens(wide_lens, LIMIT_STEPS, 560);
    assert(click(+1) == 800);
    reported = 2200;
    assert(click(+1) == ACTION_VALUE_NONE);
    assert(click(-1) == 1600);

    /* A request the lens never reaches does not stop the dial: the next click in either direction steps. */
    fit_lens(wide_lens, LIMIT_STEPS, 560);
    assert(click(+1) == 800 && click(+1) == 1100);  /* reported stays 560 */
    assert(click(-1) == 800);
    assert(click(-1) == 560);

    /* A different lens or value list drops the request. */
    fit_lens(wide_lens, LIMIT_STEPS, 560);
    assert(click(+1) == 800);
    fit_lens(short_lens, 4, 560);  /* lens swapped; it reports 560 */
    assert(bindings_stock_live_origin(&entry) == 560);
    assert(click(+1) == 800);
    {
        unsigned short changed[4] = {280, 400, 560, 560};
        changed[3] = 700;  /* the list changed under the same count, first and last staying near */
        fit_lens(changed, 4, 400);
        assert(click(+1) == 560);
        lens_fnumber_values[3] = 800;
        assert(bindings_stock_live_origin(&entry) == 400);
    }

    /* Immediate reporting still works and leaves nothing pending. */
    fit_lens(wide_lens, LIMIT_STEPS, 560);
    report_at_once = true;
    assert(click(+1) == 800 && bindings_stock_live_current(&entry) == 800);
    assert(click(+1) == 1100 && click(-1) == 800);
    assert(bindings_stock_live_origin(&entry) == 800);
    report_at_once = false;

    /* A value stock refused is passed over; every value refused leaves the dial where it was. */
    fit_lens(wide_lens, LIMIT_STEPS, 560);
    refuse = true;
    applies = 0;
    assert(click(+1) == ACTION_VALUE_NONE && applies == 0);
    assert(bindings_stock_live_apply(&entry, 800) == 0);
    assert(bindings_stock_live_origin(&entry) == 560);  /* a refused step leaves no request */
    refuse = false;
    assert(click(+1) == 800);
    lens_settles();

    /* One refused value among the rest is passed over, in both directions. */
    fit_lens(wide_lens, LIMIT_STEPS, 560);
    refused_value = 800;
    applies = 0;
    assert(click(+1) == 1100 && applies == 1);
    lens_settles();
    fit_lens(wide_lens, LIMIT_STEPS, 1100);
    assert(click(-1) == 560);

    /* A step stock was given whose publish was not confirmed is not repeated on the next value. */
    refused_value = 0;
    fit_lens(wide_lens, LIMIT_STEPS, 560);
    unconfirmed = true;
    applies = 0;
    assert(click(+1) == 800 && applies == 1);
    unconfirmed = false;
    return 0;
}
