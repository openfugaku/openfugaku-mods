/* RAW HIGHLIGHT's effective input: the enums and saved profile it reads, and
 * the fallback while IMAGE QUALITY records JPEG alone. Stock's getters and
 * reapply routines are faked. */
#include <assert.h>
#include <stdbool.h>

/* The check writes stock's input bytes, which raw_input.c only reads. */
#define const
#define long_call unused
static void set_quality(unsigned int value);
#include "../raw_input.c"
#undef long_call
#undef const

volatile unsigned char ui_mode[1] = {3}, input_record_mode[1] = {0x1d}, input_ccd_raw[1];

static int raw_selected, refreshes, iso_applies, drange_applies;
static unsigned int base = 17;
int highlight_xpp_raw_selected(void) { return raw_selected; }
int raw_highlight_xpp_available(void) { return raw_highlight_xpp_quality(); }
void highlight_xpp_refresh(void) { ++refreshes; }
void highlight_xpp_offer_raw(int offered) { (void)offered; }
void input_apply_iso(unsigned int record) { assert(record == 0x1d); ++iso_applies; }
void input_apply_drange(unsigned int record) { assert(record == 0x1d); ++drange_applies; }
unsigned int iso_profile_current_row(unsigned int record) { assert(record == 0x1d); return 0x20; }
unsigned int input_iso_profile_index(unsigned int row) { assert(row == 0x20); return 0; }
unsigned int input_auto_iso_base(unsigned int record, unsigned int profile)
{ assert(record == 0x1d && profile == 0); return base; }
/* Stock's own setter, which the handler calls for its store. */
static void set_quality(unsigned int value) { input_ccd_raw[0] = (unsigned char)value; }

int main(void)
{
    unsigned int selected, raw, value, args[1];
    for (selected = 0; selected < 2; ++selected) for (raw = 0; raw < 3; ++raw) {
        int active = selected && raw;
        raw_selected = (int)selected;
        input_ccd_raw[0] = (unsigned char)raw;
        for (value = 0; value < 32; ++value) {
            args[0] = value;
            assert(!raw_highlight_xpp_iso(args) && args[0] == (active && value <= 6 ? 17 : value));
        }
        for (value = 0; value < 6; ++value) {
            args[0] = value;
            assert(!raw_highlight_xpp_drange(args) && args[0] == (active ? 1 : value));
        }
    }
    /* A profile without a base reads as ISO 100, below the table: ISO 200. */
    input_ccd_raw[0] = 2; base = 9; args[0] = 0;
    raw_highlight_xpp_iso(args);
    assert(args[0] == 11);
    /* Only a change between RAW and JPEG reapplies the saved values. */
    args[0] = 1; raw_highlight_xpp_set_quality(args);
    assert(input_ccd_raw[0] == 1 && !refreshes && !iso_applies);
    args[0] = 0; assert(raw_highlight_xpp_set_quality(args) == 1);
    assert(input_ccd_raw[0] == 0 && refreshes == 1 && iso_applies == 1 && drange_applies == 1);
    /* With another choice in effect only the row list changes. */
    raw_selected = 0; args[0] = 2; raw_highlight_xpp_set_quality(args);
    assert(refreshes == 2 && iso_applies == 1 && drange_applies == 1);
    /* Outside the shooting screen nothing is reapplied. */
    ui_mode[0] = 4; raw_highlight_xpp_changed();
    assert(refreshes == 2 && iso_applies == 1);
    return 0;
}
