/* SETTINGS_BORROWED_MEMORY: a runtime build that goes away with a change pending gives the memory
 * back to stock's heap first. The real settings, settings timer and lifetime code; the timer fires and
 * the SD card answers when a case says so. Each case is a process of its own. */
#undef NDEBUG
#include <sys/wait.h>
#include <unistd.h>
#define main persistence
#include "persistence.c"
#undef main

/* x70_lifetime.h; stock.h has its struct x70_timer already. */
unsigned int x70_lifetime_teardown(unsigned int hooks_stock);
unsigned int x70_lifetime_live(void);
void x70_callback_issued(void);
void x70_callback_returned(void);

static int blocks;
static void (*timer)(void);

void *FM_lifetime_heap_allocate(unsigned int bytes)
{
    ++blocks;
    return malloc(bytes);
}

void FM_lifetime_heap_free(void *block)
{
    --blocks;
    free(block);
}

int x70_timer_start(struct x70_timer *t, unsigned int id, unsigned int ms, void (*callback)(void))
{
    (void)t; (void)id; (void)ms;
    if (timer) abort();
    timer = callback;
    return 0;
}

int x70_timer_stop(struct x70_timer *t)
{
    (void)t;
    timer = 0;
    return 0;
}

/* persistence.c's pump: one timer period. */
void x70_settings_host_run(void)
{
    void (*callback)(void) = timer;
    timer = 0;
    if (callback) callback();
}
int x70_settings_host_pending(void) { return timer != 0; }
unsigned int x70_settings_host_schedules(void) { return 0; }
void x70_settings_host_reset_schedules(void) {}

enum { IDLE = 3, NOT_IDLE = 5, SAVE_BLOCKS = 2, HOOKS_MODDED = 0, HOOKS_STOCK = 1 };

static int change(int policy)
{
    x70_settings_runtime.booted = 1;
    exists[0] = 1;
    strcpy(disk[0], "{\"menu\":{\"style\":\"cupertino\"}}");
    REQUIRE(!boot());
    REQUIRE(!blocks && !x70_lifetime_live());
    frame_policy.field_ce08 = policy;
    style = 3;
    (void)test_request_save(&menu);
    pump(1);
    REQUIRE(blocks == SAVE_BLOCKS);
    return 0;
}

static int gone(void)
{
    REQUIRE(!x70_lifetime_teardown(HOOKS_STOCK));
    REQUIRE(!blocks && !timer && !x70_lifetime_live());
    return 0;
}

/* The change waits for the camera to be idle: rollback is not held up, the save is dropped. */
static int change_waiting(void)
{
    REQUIRE(!change(NOT_IDLE));
    REQUIRE(timer && !FM_cardioActive);
    REQUIRE(!x70_lifetime_teardown(HOOKS_MODDED));      /* before ROLLBACK: nothing but memory left */
    REQUIRE(blocks == SAVE_BLOCKS && !timer);
    REQUIRE(!gone());
    REQUIRE(!writes && strstr(disk[0], "cupertino"));
    return 0;
}

/* The write in flight ends first; a change made meanwhile is dropped. */
static int write_in_flight(void)
{
    REQUIRE(!change(IDLE));
    REQUIRE(FM_cardioActive);
    style = 4;
    (void)test_request_save(&menu);
    REQUIRE(x70_lifetime_teardown(HOOKS_STOCK) && blocks == SAVE_BLOCKS);
    pump(1);
    REQUIRE(writes == 1 && blocks == SAVE_BLOCKS && !FM_cardioActive);
    REQUIRE(!gone());
    REQUIRE(writes == 1 && strstr(disk[0], "teenage"));
    return 0;
}

/* Stock still has the request of a write that timed out: the image and the buffer stay. */
static int transfer_not_returned(void)
{
    REQUIRE(!change(NOT_IDLE));
    x70_callback_issued();
    REQUIRE(x70_lifetime_teardown(HOOKS_STOCK) == 1 && blocks == SAVE_BLOCKS);
    x70_callback_returned();
    return gone();
}

static int run(const char *name, int (*check)(void))
{
    int status;
    pid_t child;
    fflush(0);
    child = fork();
    if (!child) _exit(check());
    if (child < 0 || waitpid(child, &status, 0) != child) return 1;
    if (!status) return 0;
    fprintf(stderr, "%s: status %#x\n", name, (unsigned int)status);
    return 1;
}

int main(void)
{
    return run("a change waiting", change_waiting) + run("a write in flight", write_in_flight) +
           run("a transfer not returned", transfer_not_returned) != 0;
}
