/* The X-Processor Pro part on a stock camera of variables: what it tells of as
 * a picture, when it calls the camera at rest, and the keys it sends. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../arch/arm32/sequence.c"
#include "../single-frame/single_frame.c"

volatile unsigned char input_settings[CONT_MODE + 1];
volatile unsigned short ui_c_rec_state = REC_LIVE;
static unsigned int requests;           /* bit n: stock holds record request n */
static int rec_idle = 1, manual = 1, eligible = 1, moving;

unsigned int ui_category_code_bit_is_set(unsigned int code)
{
    assert(code >> 24 == 2 && !(code & 0xffff));
    return requests >> (code >> 16 & 0xff) & 1;
}
int ui_update_record_release_eligibility(int policy) { assert(!policy); return eligible; }
bool FM_Focus_isManual(void) { return manual; }
bool FM_Focus_isMoving(void) { return moving; }
FM_CameraStateSample FM_CameraState_sample(unsigned int required)
{
    FM_CameraStateSample now = {.valid = required};
    now.values.recIdle = rec_idle;
    return now;
}

static unsigned int exposed, saved, finished;
void FM_CaptureSequence_exposed(void) { ++exposed; }
void FM_CaptureSequence_saved(void) { assert(finished > saved && exposed > saved); ++saved; }
static unsigned char record[XPP_RECORD_CANCEL_OFFSET + 1];
const volatile unsigned char *record_of_slot(unsigned int slot) { return slot ? 0 : record; }
int still_record_finish(unsigned int slot, unsigned int mode) { (void)slot; ++finished; return (int)mode; }

static void pictures(void)
{
    still_frame(0);
    assert(exposed == 1 && !saved);
    assert(finish(0, 7) == 7 && finished == 1);
    assert(exposed == 1 && saved == 1);
    (void)finish(0, 0);                 /* RAW only: no JPEG chain told it */
    assert(exposed == 2 && saved == 2);
    still_frame(0);
    record[XPP_RECORD_CANCEL_OFFSET] = 1;
    (void)finish(0, 0);
    assert(exposed == 3 && saved == 2);
    record[XPP_RECORD_CANCEL_OFFSET] = 0;
    (void)finish(1, 0);                 /* no record, so no picture */
    assert(exposed == 3 && saved == 2 && finished == 4);
    (void)finish(0, 0);                 /* the canceled one's notice does not stand for this one */
    assert(exposed == 4 && saved == 3);
}

static void rest(void)
{
    static const unsigned char held_ones[] = {1, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 22, 23};
    unsigned int all = 0;
    for (unsigned int state = 0; state < 64; ++state) {
        ui_c_rec_state = (unsigned short)state;
        assert(FM_CaptureSequenceProvider_atRest() == (state == 4 || state == 5));
    }
    ui_c_rec_state = 4;
    for (unsigned int i = 0; i < sizeof held_ones; ++i) {
        requests = 1u << held_ones[i];
        assert(!FM_CaptureSequenceProvider_atRest());
        all |= requests;
    }
    requests = ~all;                    /* the rest never keeps stock from a picture */
    assert(FM_CaptureSequenceProvider_atRest());
    rec_idle = 0;
    assert(!FM_CaptureSequenceProvider_atRest());
    rec_idle = moving = 1;
    assert(!FM_CaptureSequenceProvider_atRest());
    moving = eligible = 0;
    assert(!FM_CaptureSequenceProvider_atRest());
    manual = 0;                         /* the gate answers for the focus ring only */
    assert(FM_CaptureSequenceProvider_atRest());
}

static unsigned int keys[8], key_count;
void ui_queue_priority_event(unsigned int code, unsigned int argument, unsigned short flags)
{
    assert(!argument);
    keys[key_count++] = code | (unsigned int)flags << 16;
}
int x70_menu_post(void (*work)(void)) { (void)work; return 0; }
static int rec = 1, presenter;
int x70_menu_rec_without_active_menu(void) { return rec; }
static int presenter_shown(void) { return presenter; }
int (*x70_menu_presenter_open)(void);
static void shutter(void)
{
    assert(FM_CaptureSequenceProvider_press() && key_count == 2 && keys[0] == 7 && keys[1] == 8);
    FM_CaptureSequenceProvider_release();
    assert(key_count == 4 && keys[2] == 0x8000008 && keys[3] == 0x8000007);
    assert(FM_CaptureSequence_isSingleFrame());
    input_settings[CONT_MODE] = 1;
    assert(!FM_CaptureSequence_isSingleFrame());
}
static void display(void)
{
    assert(FM_CaptureSequenceProvider_shootingDisplay());
    x70_menu_presenter_open = presenter_shown;
    assert(FM_CaptureSequenceProvider_shootingDisplay());
    presenter = 1;
    assert(!FM_CaptureSequenceProvider_shootingDisplay());
    presenter = rec = 0;
    assert(!FM_CaptureSequenceProvider_shootingDisplay());
}

int main(int argc, char **argv)
{
    static const struct { const char *name; void (*run)(void); } checks[] = {
        {"pictures", pictures}, {"rest", rest}, {"shutter", shutter}, {"display", display}};
    for (unsigned int i = 0; argc > 1 && i < sizeof checks / sizeof *checks; ++i)
        if (!strcmp(argv[1], checks[i].name)) return checks[i].run(), 0;
    printf("unknown check\n");
    return 2;
}
