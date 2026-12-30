/* Host check for the XP4 FILM EFFECTS page provider (../page.c) when
 * no effect mod is built: all six effect state variables stay undefined
 * weak symbols, so the page TEXT callback must write "OFF".
 * This is a separate binary from xp4_page_check.c, which defines the
 * variables to exercise the ON path. See that file for the host flags. */
#include "fm_action.h"

#include <stdio.h>
#include <string.h>

/* Deliberately no definitions of halation_strength, light_leaks_level,
 * light_leaks_expired, borders_enabled, negative_enabled or date_stamp_on:
 * the provider's weak references must resolve to null here. */

void FilmEffects_pageText(struct FM_Text *out);

static int failures;

#define CHECK(condition)                                                                                     \
    do {                                                                                                     \
        if (!(condition)) {                                                                                  \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition);                              \
            ++failures;                                                                                      \
        }                                                                                                    \
    } while (0)

int main(void)
{
    struct FM_Text out;
    memset(&out, 0x5a, sizeof out);
    FilmEffects_pageText(&out);
    CHECK(out.resource == 0);
    CHECK(strcmp(out.utf8, "OFF") == 0);

    /* Stably OFF on a repeated call. */
    memset(&out, 0x5a, sizeof out);
    FilmEffects_pageText(&out);
    CHECK(out.resource == 0);
    CHECK(strcmp(out.utf8, "OFF") == 0);

    if (failures != 0) {
        fprintf(stderr, "xp4_page_absent_check: %d failure(s)\n", failures);
        return 1;
    }
    printf("xp4_page_absent_check: PASS\n");
    return 0;
}
