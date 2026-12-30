/* Host check for the XP4 FILM EFFECTS page provider (../page.c, built with
 * XPP_FILM_EFFECTS_PAGES so the XP4 form lists the page).
 *
 * The page's TEXT callback, FilmEffects_pageText, writes "ON" while any
 * effect on the page would change the next JPEG and "OFF" otherwise. This
 * binary defines all six weak effect state variables, so each one can be
 * exercised individually. The absent case is a separate binary
 * (xp4_page_absent_check.c) because weak definitions cannot be withdrawn
 * within one link. The declaration-to-row generation (the build's tables)
 * is not checked here; neither test checks rendering. */
#include "fm_action.h"

#include <stdio.h>
#include <string.h>

/* The effects' state, defined here so the weak references resolve to it. */
volatile int halation_strength;
volatile int light_leaks_level;
volatile int light_leaks_expired;
volatile int borders_enabled;
volatile int negative_enabled;
volatile int date_stamp_on;

void FilmEffects_pageText(struct FM_Text *out);

static int failures;

#define CHECK(condition)                                                                                     \
    do {                                                                                                     \
        if (!(condition)) {                                                                                  \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);                              \
            ++failures;                                                                                      \
        }                                                                                                    \
    } while (0)

static void clear_all(void)
{
    halation_strength = 0;
    light_leaks_level = 0;
    light_leaks_expired = 0;
    borders_enabled = 0;
    negative_enabled = 0;
    date_stamp_on = 0;
}

static int page_text_is(const char *expected)
{
    struct FM_Text out;
    memset(&out, 0x5a, sizeof out);
    FilmEffects_pageText(&out);
    return out.resource == 0 && strcmp(out.utf8, expected) == 0;
}

int main(void)
{
    clear_all();
    CHECK(page_text_is("OFF"));

    /* Each effect state on its own turns the page ON. A positive value of
     * any magnitude is ON; returning to zero is OFF. */
    volatile int *states[] = {&halation_strength, &light_leaks_level, &light_leaks_expired,
                              &borders_enabled, &negative_enabled, &date_stamp_on};
    for (unsigned int i = 0; i < sizeof states / sizeof states[0]; ++i) {
        clear_all();
        *states[i] = 1;
        CHECK(page_text_is("ON"));
        *states[i] = 7;
        CHECK(page_text_is("ON"));
        *states[i] = 0;
        CHECK(page_text_is("OFF"));
    }

    /* Negative state is not ON for any effect, and any one positive state
     * among negatives is ON. */
    halation_strength = -1;
    light_leaks_level = -2;
    light_leaks_expired = -1;
    borders_enabled = -1;
    negative_enabled = -1;
    date_stamp_on = -1;
    CHECK(page_text_is("OFF"));
    negative_enabled = 1;
    CHECK(page_text_is("ON"));
    negative_enabled = 0;
    CHECK(page_text_is("OFF"));

    if (failures != 0) {
        fprintf(stderr, "xp4_page_check: %d failure(s)\n", failures);
        return 1;
    }
    printf("xp4_page_check: PASS\n");
    return 0;
}
