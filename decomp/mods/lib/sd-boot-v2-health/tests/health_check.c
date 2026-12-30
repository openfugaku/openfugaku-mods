/* Host checks of the boot health decision. */
#include "fm_boot_health.h"

#include <stdio.h>

static int failures;

#define CHECK(condition) do { \
    if (!(condition)) { \
        printf("FAIL %s:%d: %s\n", __func__, __LINE__, #condition); \
        ++failures; \
    } \
} while (0)

static struct FM_BootHealth record(int slot, int gen, int open, int unclean)
{
    struct FM_BootHealth health = {1, slot, gen, open, unclean};
    return health;
}

/* Boots of one confirmed release that never close: three unclean sessions
 * are allowed, the fourth boot abandons it. */
static void crash_loop_abandons_a_confirmed_release(void)
{
    struct FM_BootHealth previous = {0, 0, 0, 0, 0}, next;
    int boot;
    for (boot = 0; boot < FM_BOOT_HEALTH_UNCLEAN_LIMIT; ++boot) {
        CHECK(FM_BootHealth_begin(&previous, 0, 7, 1, &next) == FM_BOOT_HEALTH_BOOT);
        CHECK(next.present && next.open && next.slot == 0 && next.gen == 7);
        CHECK(next.unclean == boot);
        previous = next;
    }
    CHECK(FM_BootHealth_begin(&previous, 0, 7, 1, &next) == FM_BOOT_HEALTH_ABANDON);
    /* The abandoned release's record is closed, so a retry starts at zero. */
    CHECK(next.present && !next.open && next.unclean == 0 && next.gen == 7);
}

static void a_closed_session_resets_the_count(void)
{
    struct FM_BootHealth previous = record(1, 3, 1, 2), next;
    FM_BootHealth_closed(1, 3, &previous);
    CHECK(FM_BootHealth_begin(&previous, 1, 3, 1, &next) == FM_BOOT_HEALTH_BOOT);
    CHECK(next.open && next.unclean == 0 && next.slot == 1);
}

static void another_release_starts_fresh(void)
{
    struct FM_BootHealth previous = record(0, 7, 1, 2), next;
    CHECK(FM_BootHealth_begin(&previous, 0, 8, 1, &next) == FM_BOOT_HEALTH_BOOT);
    CHECK(next.unclean == 0 && next.gen == 8);
    CHECK(FM_BootHealth_begin(&previous, 1, 7, 1, &next) == FM_BOOT_HEALTH_BOOT);
    CHECK(next.unclean == 0 && next.slot == 1);
}

static void missing_or_torn_counts_nothing(void)
{
    struct FM_BootHealth previous = record(0, 7, 1, 2), next;
    previous.present = 0;
    CHECK(FM_BootHealth_begin(&previous, 0, 7, 1, &next) == FM_BOOT_HEALTH_BOOT);
    CHECK(next.unclean == 0);
    CHECK(FM_BootHealth_begin(0, 0, 7, 1, &next) == FM_BOOT_HEALTH_BOOT);
    CHECK(next.unclean == 0);
}

/* An unconfirmed release is limited by its attempt count, not by health;
 * once confirmed, the sessions it already lost still count. */
static void unconfirmed_release_is_not_abandoned(void)
{
    struct FM_BootHealth previous = record(0, 7, 1, 5), next;
    CHECK(FM_BootHealth_begin(&previous, 0, 7, 0, &next) == FM_BOOT_HEALTH_BOOT);
    CHECK(next.open && next.unclean == 6);
    CHECK(FM_BootHealth_begin(&next, 0, 7, 1, &previous) == FM_BOOT_HEALTH_ABANDON);
}

static void count_is_bounded(void)
{
    struct FM_BootHealth previous = record(0, 7, 1, 1000), next;
    CHECK(FM_BootHealth_begin(&previous, 0, 7, 0, &next) == FM_BOOT_HEALTH_BOOT);
    CHECK(next.unclean == 1000);
}

int main(void)
{
    crash_loop_abandons_a_confirmed_release();
    a_closed_session_resets_the_count();
    another_release_starts_fresh();
    missing_or_torn_counts_nothing();
    unconfirmed_release_is_not_abandoned();
    count_is_bounded();
    if (failures) return 1;
    printf("PASS\n");
    return 0;
}
