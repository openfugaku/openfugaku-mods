/* The X-Processor 4 missed-focus hook over stand-ins for stock's records:
 * when it reports, what a subscriber can change, and that stock's own
 * classification always runs, after the change. */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "fm_focus_miss.h"

struct drive { uint32_t item; uint8_t gap_4[2]; int16_t target; uint8_t gap_8[2]; uint8_t aperture, direction; };
struct start { uint8_t gap_0[2]; int16_t position; };

struct drive af_s1_focus_drive;
struct start af_s1_start_record;
uint8_t af_contrast_search_kind;
int16_t af_contrast_default_position, af_contrast_low_limit, af_contrast_high_limit;
uint32_t af_s1_classify_call;
extern void (*const host_hook)(void);

static unsigned int result_class;
static int classified, classified_target, reports, reported_start, reported_target, answer, answers, failures;

unsigned int af_item_result_class(uint32_t item)
{
    return item == 0x33 ? result_class : 0;
}

void af_s1_classify_target(void)
{
    ++classified;
    classified_target = af_s1_focus_drive.target;
}

static void on_missed(const struct FM_FocusMissed *miss)
{
    ++reports;
    reported_start = miss->start;
    reported_target = *miss->position;
    *miss->position = answer;
    *miss->answered = answers;
}
FM_ON(FM_FocusMissed, on_missed);

static void expect(const char *name, long long got, long long want)
{
    if (got == want) return;
    fprintf(stderr, "%s: got %lld, want %lld\n", name, got, want);
    ++failures;
}

/* The emulator's fitted lens: infinity at 200, the press at 1075, a search from 20 to 3500 without a peak. */
static void press(void)
{
    memset(&af_s1_focus_drive, 0, sizeof af_s1_focus_drive);
    af_s1_focus_drive.item = 0x33;
    af_s1_focus_drive.target = 200;
    af_s1_focus_drive.aperture = 28;
    af_s1_focus_drive.direction = 1;
    af_s1_start_record.position = 1075;
    result_class = 2;
    af_contrast_search_kind = 2;
    af_contrast_default_position = 200;
    af_contrast_low_limit = 20;
    af_contrast_high_limit = 3500;
    classified = reports = answers = 0;
}

static void drive(const char *name, int want_reports, int want_target, int want_aperture)
{
    char label[96];
    host_hook();
#define EXPECT(what, got, want) do { snprintf(label, sizeof label, "%s: %s", name, what); expect(label, got, want); } while (0)
    EXPECT("reports", reports, want_reports);
    EXPECT("target", af_s1_focus_drive.target, want_target);
    EXPECT("aperture", af_s1_focus_drive.aperture, want_aperture);
    EXPECT("direction", af_s1_focus_drive.direction, 1);
    EXPECT("stock classified once", classified, 1);
    EXPECT("stock classified the final target", classified_target, want_target);
#undef EXPECT
}

int main(void)
{
    press();
    answer = 1075;
    drive("no answer", 1, 200, 28);
    expect("the event carries the press position", reported_start, 1075);
    expect("the event carries stock's position", reported_target, 200);

    press(); answers = 1; answer = 1075;
    drive("back to the start", 1, 1075, 0x80);
    press(); answers = 1; answer = 200;
    drive("stock's own position", 1, 200, 28);

    /* The user's focus range ends the search at 900. */
    press(); answers = 1; answer = 1075; af_contrast_high_limit = 900;
    drive("beyond the near limit", 1, 900, 0x80);
    press(); answers = 1; answer = 40; af_contrast_default_position = 300; af_s1_focus_drive.target = 300;
    af_contrast_low_limit = 250;
    drive("beyond the far limit", 1, 250, 0x80);

    /* Focused at the default position: at infinity. */
    press(); answers = 1; answer = 1075; result_class = 0;
    drive("focused", 0, 200, 28);
    press(); answers = 1; answer = 1075; result_class = 5;
    drive("phase-only miss", 0, 200, 28);
    press(); answers = 1; answer = 1075; af_s1_focus_drive.target = 962;
    drive("best guess", 0, 962, 28);
    press(); answers = 1; answer = 1075; af_contrast_search_kind = 3;
    drive("subject distance", 0, 200, 28);

    if (!failures) puts("focus/xp4/miss-events: ok");
    return failures != 0;
}
