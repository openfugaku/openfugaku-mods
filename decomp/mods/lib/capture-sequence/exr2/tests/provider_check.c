/* The EXR II part on a stock camera of variables: what it tells of as a
 * picture, when it calls the camera at rest, and the keys it sends. */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "../arch/arm32/sequence.c"
#include "../single-frame/single_frame.c"

volatile unsigned short record_transition_state[128] = {[REC_MACHINE] = REC_LIVE};
__typeof__(ui_input_settings) ui_input_settings;
static struct storage_context directory;
__typeof__(storage_file_context_slot) storage_file_context_slot = {&directory};
static unsigned int requests;           /* bit n: stock holds record request n */
static int rec_idle = 1, manual = 1, eligible = 1;

unsigned int ui_category_code_bit_is_set(unsigned int code)
{
    assert(code >> 24 == 2 && !(code & 0xffff));
    return requests >> (code >> 16 & 0xff) & 1;
}
int ui_update_record_release_eligibility(int policy) { assert(!policy); return eligible; }
bool FM_Focus_isManual(void) { return manual; }
FM_CameraStateSample FM_CameraState_sample(unsigned int required)
{
    FM_CameraStateSample now = {.valid = required};
    now.values.recIdle = rec_idle;
    return now;
}

static unsigned int exposed, saved, forwarded;
void FM_CaptureSequence_exposed(void) { ++exposed; }
void FM_CaptureSequence_saved(void) { ++saved; }
int record_post_notification(int notification, int argument) { ++forwarded; return notification + argument; }
static unsigned int new_files;          /* what stock's numbering step adds */
void storage_file_update_numbering_after_step(unsigned int index) { (void)index; directory.directory_state.file_count += new_files; }

static void exposures(void)
{
    /* 0x83c and 0x83d end the exposure, 0x839 accepts the request, 0x816 completes it. */
    static const int others[] = {0x839, 0x83c, 0x83d, 0x83f, 0x816};
    assert(exposure_begins(0x83b, 5) == 0x83b + 5 && exposed == 1 && forwarded == 1);
    for (unsigned int i = 0; i < sizeof others / sizeof *others; ++i) assert(exposure_begins(others[i], 5) == others[i] + 5);
    assert(exposed == 1 && forwarded == 6 && !saved);
}

static void files(void)
{
    new_files = 1;
    numbered(0);                        /* written over USB, or by a mod (kit 168) */
    requests = 1u << 7;                 /* also while the lens moves */
    numbered(0);
    assert(!saved && directory.directory_state.file_count == 2);
    requests = 1u << REQUEST_SINGLE;
    new_files = 0;                      /* FINE+RAW: a file number has two files */
    numbered(0);
    assert(!saved);
    new_files = 1;
    numbered(0);
    assert(saved == 1);
    requests = 1u << REQUEST_BURST;
    numbered(0);
    numbered(0);
    assert(saved == 3 && !exposed);
}

static void rest(void)
{
    static const unsigned char held_ones[] = {1, 3, 4, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
    unsigned int all = 0;
    for (unsigned int state = 0; state < 64; ++state) {
        record_transition_state[REC_MACHINE] = (unsigned short)state;
        assert(FM_CaptureSequenceProvider_atRest() == (state == 4 || state == 5));
    }
    record_transition_state[REC_MACHINE] = 4;
    for (unsigned int i = 0; i < sizeof held_ones; ++i) {
        requests = 1u << held_ones[i];
        assert(!FM_CaptureSequenceProvider_atRest());
        all |= requests;
    }
    requests = ~all;                    /* the rest never keeps stock from a picture */
    assert(FM_CaptureSequenceProvider_atRest());
    rec_idle = 0;
    assert(!FM_CaptureSequenceProvider_atRest());
    rec_idle = 1;
    eligible = 0;
    assert(!FM_CaptureSequenceProvider_atRest());
    manual = 0;                         /* the gate answers for the focus ring only */
    assert(FM_CaptureSequenceProvider_atRest());
}

static unsigned int keys[8], key_count, refused;
int ui_send_event(unsigned int code, unsigned int argument)
{
    assert(!argument);
    if (code == refused) return -1;
    keys[key_count++] = code;
    return 0;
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
    assert(key_count == 4 && keys[2] == 0x88 && keys[3] == 0x87);
    refused = 8;
    assert(!FM_CaptureSequenceProvider_press());
    assert(FM_CaptureSequence_isSingleFrame());
    ui_input_settings.cont_mode = 1;
    assert(!FM_CaptureSequence_isSingleFrame());
}
static void display(void)
{
    assert(FM_CaptureSequenceProvider_shootingDisplay());
    x70_menu_presenter_open = presenter_shown;
    assert(FM_CaptureSequenceProvider_shootingDisplay());
    presenter = 1;
    assert(!FM_CaptureSequenceProvider_shootingDisplay());
    presenter = 0;
    requests = 1u << 9;                 /* a movie being recorded */
    assert(!FM_CaptureSequenceProvider_shootingDisplay());
    requests = ~requests;               /* any other request only keeps the camera busy */
    assert(FM_CaptureSequenceProvider_shootingDisplay());
    rec = 0;
    assert(!FM_CaptureSequenceProvider_shootingDisplay());
}

int main(int argc, char **argv)
{
    static const struct { const char *name; void (*run)(void); } checks[] = {
        {"exposures", exposures}, {"files", files}, {"rest", rest}, {"shutter", shutter}, {"display", display}};
    for (unsigned int i = 0; argc > 1 && i < sizeof checks / sizeof *checks; ++i)
        if (!strcmp(argv[1], checks[i].name)) return checks[i].run(), 0;
    printf("unknown check\n");
    return 2;
}
