/* Host check of which release an update replaces: never the last one that works. */
#include "memory_files.h"
#include "x70_ota_running_store.h"

#define STATE "FUJIMOD/SYSTEM/XE2S-111/STATE.JSN"

static struct x70_ota_store store;
static struct x70_ota_manifest a, b;
static struct x70_ota_state_workspace workspace;
static char text[X70_OTA_MANIFEST_SIZE];
static int running;     /* what the boot started, as the runtime reports it */

static void start(void)
{
    memset(files, 0, sizeof files);
    memset(handles, 0, sizeof handles);
    power_left = -1;
    running = -1;
    memset(&store, 0, sizeof store);
    fail_reads = 0;
    store.files = &memory_ops;
    store.base = "";
    store.firmware = "XE2S-111";
}

static void install(int slot, int gen)
{
    char manifest[128];
    snprintf(manifest, sizeof manifest, "{\"gen\":%d,\"version\":\"0.1\",\"fs\":{}}", gen);
    put(slot ? "FUJIMOD/SYSTEM/XE2S-111/B.JSN" : "FUJIMOD/SYSTEM/XE2S-111/A.JSN", manifest);
}

static void update(int expected_gen, int expected_slot)
{
    int gen = -1, slot = -1;
    CHECK(x70_ota_release_commit(&store, &a, &b, 0, 0, 0, 0, 0, running,
                                  text, sizeof text, &gen, &slot) == 1);
    CHECK(gen == expected_gen && slot == expected_slot);
}

static void boot(int expected_gen)
{
    struct x70_ota_boot_plan plan;
    CHECK(x70_ota_boot_plan(&store, &a, &b, &workspace, 0, 0, 0, 0, &plan) == 0);
    CHECK(plan.gen == expected_gen);
    running = plan.gen;
}

static void confirm(int slot, int gen)
{
    CHECK(x70_ota_confirm(&store, slot, gen, 0, 0, 0, &workspace) == 0);
}

static void failed_updates_keep_the_confirmed_release(void)
{
    int gen;
    start();
    install(0, 5);
    boot(5);
    confirm(0, 5);
    for (gen = 6; gen < 9; ++gen) {
        update(gen, 1);
        boot(gen);
        boot(gen);
        boot(5);
    }
    /* Two updates before a restart: the first of them is the unproven one. */
    update(9, 1);
    update(10, 1);
    boot(10);
    /* With both confirmed, the older one goes. */
    confirm(1, 10);
    update(11, 0);
    boot(11);
}

static void a_release_that_failed_goes_before_one_that_can_still_boot(void)
{
    start();
    install(0, 5);
    install(1, 6);
    boot(6);
    boot(6);
    boot(5);
    update(7, 1);
}

/* Without a usable state only the running release is known to boot. */
static void without_a_state_the_running_release_stays(void)
{
    int torn;
    for (torn = 0; torn < 2; ++torn) {
        start();
        install(0, 5);
        install(1, 6);
        if (torn) put(STATE, "{");
        running = 5;
        update(7, 1);

        start();
        install(0, 5);
        install(1, 6);
        if (torn) put(STATE, "{");
        running = 6;
        update(7, 0);

        /* Nothing known at all: the older one goes. */
        start();
        install(0, 5);
        install(1, 6);
        if (torn) put(STATE, "{");
        update(7, 0);
    }
}

/* A newer release that runs but is not confirmed yet does not cost the
 * confirmed one, nor does a failed read of the state. */
static void the_confirmed_release_outranks_the_running_one(void)
{
    char other[X70_OTA_MANIFEST_SIZE];
    int gen, slot;
    start();
    install(0, 5);
    boot(5);
    confirm(0, 5);
    update(6, 1);
    boot(6);
    fail_reads = 1;
    CHECK(x70_ota_release_commit(&store, &a, &b, 0, 0, 0, 0, 0, running,
                                  other, sizeof other, &gen, &slot) == X70_OTA_ERROR_IO);
    fail_reads = 0;
    CHECK(x70_ota_release_commit(&store, &a, &b, 0, 0, 0, 0, 0, running,
                                  other, 16, &gen, &slot) == X70_OTA_ERROR_SPACE);
    update(7, 1);
}

static void current(int running_gen, int expected_gen)
{
    const struct x70_ota_manifest *selected;
    if (x70_ota_manifest_read(&store, 0, &a) < 0) a.parsed = 0;
    if (x70_ota_manifest_read(&store, 1, &b) < 0) b.parsed = 0;
    CHECK(x70_ota_release_current(&store, &a, &b, running_gen, text, sizeof text,
                                  &selected) == (expected_gen >= 0));
    CHECK(selected ? selected->gen == expected_gen : expected_gen < 0);
}

/* What an update reports as installed: not the newer release that failed. */
static void the_current_release_is_the_one_that_runs(void)
{
    start();
    current(-1, -1);
    install(0, 5);
    install(1, 6);
    current(-1, 6);
    boot(6);
    boot(6);
    current(6, 6);
    boot(5);
    current(5, 5);
    current(-1, 5);
    current(4, 5);
}

/* The power goes at each change in turn, through an update, two failed starts,
 * the way back and the next update. A release must start afterwards, and the
 * confirmed one must still be there when no newer one is. */
static void a_power_cut_anywhere_leaves_a_release(void)
{
    struct x70_ota_boot_plan plan;
    int cut, step, gen, slot, starts;
    for (cut = 0; ; ++cut) {
        start();
        install(0, 5);
        boot(5);
        confirm(0, 5);
        power_left = cut;
        running = 5;
        for (step = 0; step < 8 && power_left; ++step) {
            if (step == 0 || step == 4) {
                (void)x70_ota_release_commit(&store, &a, &b, 0, 0, 0, 0, 0, running,
                                              text, sizeof text, &gen, &slot);
            } else if (!x70_ota_boot_plan(&store, &a, &b, &workspace, 0, 0, 0, 0, &plan))
                running = plan.gen;
        }
        if (power_left) break;
        power_left = -1;
        memset(handles, 0, sizeof handles);
        for (starts = 0; starts < 6; ++starts) {
            CHECK(x70_ota_boot_plan(&store, &a, &b, &workspace, 0, 0, 0, 0, &plan) == 0);
            CHECK(plan.gen >= 5);
        }
        CHECK(plan.gen == 5);
    }
    CHECK(cut > 20);
}

int main(void)
{
    failed_updates_keep_the_confirmed_release();
    a_release_that_failed_goes_before_one_that_can_still_boot();
    without_a_state_the_running_release_stays();
    the_confirmed_release_outranks_the_running_one();
    the_current_release_is_the_one_that_runs();
    a_power_cut_anywhere_leaves_a_release();
    if (failures) return 1;
    printf("PASS\n");
    return 0;
}
