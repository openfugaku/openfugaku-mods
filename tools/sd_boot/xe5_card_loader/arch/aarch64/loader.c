#include "fm_xp5_load_window.h"
#include "fm_late_hooks.h"
#include "fm_code_cache.h"
#include "fm_xe5_card_bundle.h"
#include "x70mod.h"
/* The build for an SD boot v2 card (../../../xe5_card_loader_staged) takes
 * the bundle from the copy the v2 loader staged in DRAM, at the first receive
 * that sees the inputs hold, and the SD card after the wait only when that
 * copy does not check. Its wrapper includes fm_xe5_staged_bundle.h and
 * fm_xp5_staged_place.h before this file. They are not named here: the build
 * takes a mod's libraries from the includes of its files, whatever the
 * preprocessor keeps, and this plain build would link the staged libraries
 * and ask the SD card start for a stage table. */

extern int rtos_queue_receive(uint64_t queue, void *descriptor, int timeout);
extern void ui_receive_event(void);
extern int fs_file_open(const char *path, int mode, int *fd);
extern int fs_file_read(int fd, unsigned size, void *buffer, unsigned *done);
extern int fs_file_close(int fd);
extern const volatile uint32_t fs_drive_mount_kind[4];
extern const volatile uint32_t xe5_sd_media_state;
extern const volatile uint32_t xe5_uilib_ready;
extern unsigned tx_time_get(void);

/* The first attempt waits this long after the SD card is mounted (ticks of
 * 10 ms): stock's own start-up work on the SD card comes first. */
enum { DEFER_TICKS = 1000 };

FM_Xe5Status FM_Xe5CardLoader_status;
FM_Xe5Times FM_Xe5CardLoader_times;
FM_Xe5Guard FM_Xe5CardLoader_guard;
static FM_Xe5Workspace workspace;

static int open_bundle(void *context, int *fd)
{
    (void)context;
    FM_Xe5CardLoader_times.open_tick = tx_time_get();
    return fs_file_open("A:\\FFDB\\XE5MOD.BIN", 0, fd);
}

static int read_bundle(void *context, int fd, unsigned size, void *buffer, unsigned *done)
{
    (void)context;
    int result = fs_file_read(fd, size, buffer, done);
    FM_Xe5CardLoader_times.read_tick = tx_time_get();
    return result;
}

static int close_bundle(void *context, int fd)
{
    (void)context;
    return fs_file_close(fd);
}

static bool writable(uintptr_t page)
{
    unsigned long par = FM_LateHook_translate(page);
    return !(par & 1) && (par & 0x0000fffffffff000ul) == page;
}

static void *zero_destination(void *context, uintptr_t address, unsigned page_bytes)
{
    (void)context;
    for (uintptr_t page = address; page < address + page_bytes; page += FM_XE5_PAGE_SIZE) {
        if (!writable(page))
            return 0;
        const volatile uint32_t *words = (const volatile uint32_t *)page;
        for (unsigned i = 0; i < FM_XE5_PAGE_SIZE / sizeof *words; ++i)
            if (words[i])
                return 0;
    }
    return (void *)address;
}

static void sync_code(void *context, uintptr_t address, unsigned size)
{
    (void)context;
    FM_Caches_syncCode(address, size);
}

static bool matches(void *context, const FM_Xe5Word *word)
{
    (void)context;
    return writable(word->site & ~(uintptr_t)(FM_XE5_PAGE_SIZE - 1)) &&
           *(const volatile uint32_t *)word->site == word->old_word;
}

static bool apply(void *context, const FM_Xe5Word *word)
{
    (void)context;
    const FM_LateHook hook = {word->site, word->target, word->old_word, word->link};
    FM_LateHookResult result;
    FM_LateHook_apply(&hook, &result);
    return result.result == FM_LateHookStatus_WRITTEN;
}

static void restore(void *context, const FM_Xe5Word *word)
{
    (void)context;
    if (!writable(word->site & ~(uintptr_t)(FM_XE5_PAGE_SIZE - 1)))
        return;
    volatile uint32_t *site = (volatile uint32_t *)word->site;
    if (*site == word->new_word) {
        *site = word->old_word;
        FM_Caches_syncCode(word->site, sizeof *site);
    }
}

static unsigned run_init(void *context, uintptr_t entry)
{
    (void)context;
    return ((unsigned (*)(void))entry)();
}

static uint32_t pages(void *context)
{
    (void)context;
    return FM_Xp5Load_pageCount();
}

static int drain(void *context, uintptr_t entry)
{
    (void)context;
    return ((int (*)(void))entry)();
}

static const FM_Xe5Ops ops = {
    open_bundle, read_bundle, close_bundle, zero_destination, sync_code, matches, apply, restore,
    run_init, pages, drain,
};

#ifdef FM_XE5_CARD_LOADER_STAGED
FM_Xe5StagedState FM_Xe5CardLoader_staged;
static FM_Xe5StagedBundle staged;

static bool readable(void *context, uintptr_t page)
{
    (void)context;
    return writable(page);
}

static int open_staged(void *context, int *fd)
{
    (void)context;
    FM_Xe5CardLoader_times.open_tick = tx_time_get();
    *fd = 0;
    return 0;
}

static int read_staged(void *context, int fd, unsigned size, void *buffer, unsigned *done)
{
    (void)context;
    (void)fd;
    *done = FM_Xe5StagedBundle_read(&staged, buffer, size);
    FM_Xe5CardLoader_times.read_tick = tx_time_get();
    return 0;
}

static int close_staged(void *context, int fd)
{
    (void)context;
    (void)fd;
    return 0;
}

static const FM_Xe5Ops staged_ops = {
    open_staged, read_staged, close_staged, zero_destination, sync_code, matches, apply, restore,
    run_init, pages, drain,
};

/* The pages the attempt wrote, from the header it left in the workspace. */
static void clear_image(void)
{
    volatile uint64_t *at = (volatile uint64_t *)(uintptr_t)(*(const uint64_t *)(workspace.bytes + 8));
    uint32_t size = *(const uint32_t *)(workspace.bytes + 16);
    volatile uint64_t *end = at + ((size + FM_XE5_PAGE_SIZE - 1) & ~(FM_XE5_PAGE_SIZE - 1)) / 8;
    while (at < end)
        *at++ = 0;
}

/* Bundles that report the loader read its words where the SD boot v1
 * loader keeps them (lib/stock-diagnostics, the target's
 * card_loader_status): the same words in the same order there, and this
 * build's own record behind them. */
static void publish(void)
{
    volatile uint32_t *out = (volatile uint32_t *)FM_Xp5Staged_place.report;
    const uint32_t *parts[] = {
        (const uint32_t *)&FM_Xe5CardLoader_status, (const uint32_t *)&FM_Xe5CardLoader_times,
        (const uint32_t *)&FM_Xe5CardLoader_guard, (const uint32_t *)&FM_Xe5CardLoader_staged,
    };
    static const uint8_t words[] = {
        sizeof(FM_Xe5Status) / 4, sizeof(FM_Xe5Times) / 4, sizeof(FM_Xe5Guard) / 4,
        sizeof(FM_Xe5StagedState) / 4,
    };
    if (!out || !writable((uintptr_t)out & ~(uintptr_t)(FM_XE5_PAGE_SIZE - 1)))
        return;
    for (unsigned part = 0; part < 4; ++part)
        for (unsigned i = 0; i < words[part]; ++i)
            *out++ = parts[part][i];
}
#endif

/* At every UI receive: the one attempt once it is due, and after it the
 * guard over stock's page-table count (FM_Xe5Bundle_watch), which takes an
 * installed image back before stock's tables can reach it. */
int FM_Xe5CardLoader_receive(uint64_t queue, void *descriptor, int timeout)
{
    int result = rtos_queue_receive(queue, descriptor, timeout);
    if (FM_Xe5CardLoader_status.attempted) {
        FM_Xe5Bundle_watch(&FM_Xe5CardLoader_status, &FM_Xe5CardLoader_guard, &workspace, &FM_Xp5Load_window,
                           &ops, 0, tx_time_get());
#ifdef FM_XE5_CARD_LOADER_STAGED
        publish();
#endif
        return result;
    }
#ifdef FM_XE5_CARD_LOADER_STAGED
    /* Once, at the first receive that sees the inputs hold: the staged copy
     * if it checks, with no wait and no SD card access. */
    if (!FM_Xe5CardLoader_staged.path &&
        FM_Xe5Bundle_due(&FM_Xe5CardLoader_times, xe5_uilib_ready, fs_drive_mount_kind[0],
                         xe5_sd_media_state, tx_time_get(), 0)) {
        FM_Xe5StagedBundle_lookAt(&FM_Xe5CardLoader_staged, &staged, (void *)FM_Xp5Staged_place.bundle,
                                  FM_Xp5Staged_place.bundle_bytes, readable, 0, tx_time_get());
        if (FM_Xe5CardLoader_staged.path == FM_XE5_PATH_STAGED) {
            FM_Xe5Bundle_try(&FM_Xe5CardLoader_status, &workspace, &FM_Xp5Load_window, xe5_uilib_ready,
                            fs_drive_mount_kind[0], xe5_sd_media_state, &staged_ops, 0);
            /* An install that did not complete this early must not cost the
             * start its SD card attempt: the image's pages are zero again. */
            if (FM_Xe5StagedBundle_settle(&FM_Xe5CardLoader_staged, &FM_Xe5CardLoader_status))
                clear_image();
        }
        publish();
        return result;
    }
#endif
    if (FM_Xe5Bundle_due(&FM_Xe5CardLoader_times, xe5_uilib_ready, fs_drive_mount_kind[0],
                         xe5_sd_media_state, tx_time_get(), DEFER_TICKS)) {
        FM_Xe5Bundle_try(&FM_Xe5CardLoader_status, &workspace, &FM_Xp5Load_window, xe5_uilib_ready,
                        fs_drive_mount_kind[0], xe5_sd_media_state, &ops, 0);
#ifdef FM_XE5_CARD_LOADER_STAGED
        publish();
#endif
    }
    return result;
}

FM_HOOK_CALL(ui_receive_event, rtos_queue_receive, 1, FM_Xe5CardLoader_receive);
