/* Host check of the X-Processor Pro live color library around a still development.
 * record_process_image runs for a REC shot and for PLAY's RAW CONVERSION; its profile build is
 * where the library may restore the stock colors. */
#include <stdio.h>
#include "film_live_override.h"

enum { MODE_REC = 3, MODE_PLAY = 4, LIVE_MASK = 0x1ffdf };

unsigned char colour_unit_shadow[0x320];
volatile unsigned char ui_mode[1];
void *volatile tx_current_threads[2];
volatile unsigned int tx_interrupt_states[2];
volatile unsigned char live_parameters_suspended[1];

int film_live_restore_for_still(unsigned int *), film_live_still_scope(unsigned int *);
int film_live_publish(unsigned int *), film_live_refresh_service(unsigned int *);

static unsigned int live_publications, developments, last_mask, services;
static int policy_active, publish_while_developing;

static int active(void) { return policy_active; }
static unsigned int word(unsigned int address, unsigned int stock) { (void)address; return stock; }
static const struct film_live_override policy = {.priority = 30, .active = active, .word = word};
static struct film_live_override_state registration;

void film_live_publish_stock(unsigned int mask) { ++live_publications; last_mask = mask; }
void film_live_copy_stock(unsigned int a, unsigned int b, unsigned int c) { (void)a; (void)b; (void)c; }
unsigned int film_live_refresh_service_stock(unsigned int a, unsigned int b) { (void)a; (void)b; ++services; return 7; }

unsigned int film_live_still_scope_stock(unsigned int a, unsigned int b, unsigned int c, unsigned int d,
                                         unsigned int e, unsigned int f)
{
    unsigned int args[6] = {0};
    (void)a; (void)b; (void)c; (void)d; (void)e; (void)f;
    ++developments;
    film_live_restore_for_still(args);
    if (publish_while_developing) {
        /* A live publication or service that arrives now is left to stock. */
        args[0] = LIVE_MASK;
        if (film_live_publish(args) || film_live_refresh_service(args)) return 0;
    }
    return 1;
}

static int failed;
#define CHECK(condition) \
    do { if (!(condition)) { fprintf(stderr, "line %d: %s\n", __LINE__, #condition); failed = 1; } } while (0)

static unsigned int develop(unsigned int mode)
{
    unsigned int args[6] = {0};
    ui_mode[0] = (unsigned char)mode;
    live_publications = last_mask = 0;
    CHECK(film_live_still_scope(args) == 1);
    return args[0];
}

int main(void)
{
    unsigned int args[6] = {0};
    CHECK(film_register_live_override(&policy, &registration) == 0);

    /* X-T20 2.11 froze here: with F-Log off or on, RAW CONVERSION makes no live publication. */
    for (policy_active = 0; policy_active < 2; ++policy_active) {
        CHECK(develop(MODE_PLAY) == 1);
        CHECK(live_publications == 0);
    }
    publish_while_developing = 1;
    CHECK(develop(MODE_PLAY) == 1);
    CHECK(live_publications == 0);
    publish_while_developing = 0;
    CHECK(developments == 3 && services == 0);

    /* A shot in REC restores the stock colors once, before its profile is built. */
    for (policy_active = 0; policy_active < 2; ++policy_active) {
        CHECK(develop(MODE_REC) == 1);
        CHECK(live_publications == 1 && last_mask == LIVE_MASK);
    }

    /* The profile build alone, outside a development, restores nothing. */
    live_publications = 0;
    film_live_restore_for_still(args);
    CHECK(live_publications == 0);

    if (!failed) puts("ok");
    return failed;
}
