/* Guest-side entry points for tests/test_native.py. */
#include "fm_event.h"
#include <stdint.h>
#include <string.h>
#include <time.h>

#include <nuttx/sched.h>

#include "x70mod.h"
#include "fm_net_platform.h"
#include "fm_net_worker.h"
#include "fm_nuttx_net_platform.h"
#include "fm_tls_platform.h"

extern int fm_tls_entropy(unsigned char *output, size_t length,
                          size_t *estimate_bits);
extern void *fm_nuttx_net_malloc(size_t size);
extern void fm_nuttx_net_free(void *memory);
extern uintptr_t fm_nuttx_net_current_task(void);

static int last_result;
static uint32_t last_argv;

void fixture_reset(void)
{
    last_result = 0;
    last_argv = 0;
}

struct fixture_server {
    uint32_t family;
    uint32_t port;
    uint32_t address;
};

struct fixture_servers {
    uint32_t count;
    struct fixture_server servers[3];
};

struct fixture_servers fixture_servers;

int nuttx_net_dns_set_servers(const struct sockaddr *const servers[],
                              unsigned int count)
{
    unsigned int index;

    memset(&fixture_servers, 0, sizeof(fixture_servers));
    if (count > 3) {
        return -22;
    }
    fixture_servers.count = count;
    for (index = 0; index < count; ++index) {
        const struct sockaddr_in *server =
            (const struct sockaddr_in *)servers[index];

        fixture_servers.servers[index].family = server->sin_family;
        fixture_servers.servers[index].port = server->sin_port;
        fixture_servers.servers[index].address = server->sin_addr.s_addr;
    }
    return 0;
}

uint32_t fixture_tls_alloc(int count, int size)
{
    return (uint32_t)(uintptr_t)fm_tls_calloc((size_t)count, (size_t)size);
}

void fixture_tls_free(uint32_t pointer)
{
    fm_tls_free((void *)(uintptr_t)pointer);
}

uint32_t fixture_platform_alloc(int size)
{
    return (uint32_t)(uintptr_t)fm_net_platform_allocate((unsigned int)size);
}

void fixture_platform_free(uint32_t pointer)
{
    fm_net_platform_release((void *)(uintptr_t)pointer);
}

int fixture_entropy(uint32_t buffer, int length, uint32_t estimate)
{
    return fm_tls_entropy((unsigned char *)(uintptr_t)buffer, (size_t)length,
                          (size_t *)(uintptr_t)estimate);
}

long long fixture_tls_time(uint32_t timer)
{
    return fm_tls_time((long long *)(uintptr_t)timer);
}

int fixture_clock_gettime(int clock, uint32_t output)
{
    return clock_gettime((clockid_t)clock, (struct timespec *)(uintptr_t)output);
}

int fixture_time(uint32_t output)
{
    return (int)time((time_t *)(uintptr_t)output);
}

int fixture_clock_cached(uint32_t output)
{
    return fm_nuttx_net_clock_cached((struct timespec *)(uintptr_t)output);
}

int fixture_clock_settime(int clock, uint32_t low, uint32_t high,
                          long nanoseconds)
{
    struct timespec time;

    time.tv_sec = (int64_t)(((uint64_t)high << 32) | low);
    time.tv_nsec = nanoseconds;
    return fm_nuttx_net_clock_settime((clockid_t)clock, &time);
}

int fixture_dns(uint32_t first, uint32_t second)
{
    struct fm_net_lease_dns lease;

    lease.dns[0] = first;
    lease.dns[1] = second;
    return fm_net_platform_dns_from_lease(&lease);
}

int fixture_worker_start(void)
{
    return fm_net_worker_start();
}

static int fixture_job(void *context)
{
    uint32_t *value = context;

    *value += 1;
    return 7;
}

int fixture_worker_submit(uint32_t context)
{
    return fm_net_worker_submit(fixture_job, (void *)(uintptr_t)context);
}

int fixture_worker_poll(void)
{
    return fm_net_worker_poll();
}

int fixture_worker_busy(void)
{
    return fm_net_worker_busy();
}

int fixture_worker_last_result(void)
{
    return fm_net_worker_last_result();
}

uint32_t fixture_malloc(int size)
{
    return (uint32_t)(uintptr_t)fm_nuttx_net_malloc((size_t)size);
}

void fixture_free(uint32_t memory)
{
    fm_nuttx_net_free((void *)(uintptr_t)memory);
}

uint32_t fixture_current_task(void)
{
    return (uint32_t)fm_nuttx_net_current_task();
}

static int fixture_nuttx_entry(int argc, char **argv)
{
    last_result = argc;
    last_argv = (uint32_t)(uintptr_t)argv;
    if (argc > 1 && argv != 0) {
        last_result = (int)(uintptr_t)argv[1];
    }
    return 0;
}

int fixture_task_create(uint32_t name, int priority, int stack,
                        uint32_t server)
{
    char *argv[2];

    argv[0] = (char *)(uintptr_t)server;
    argv[1] = 0;
    return task_create((const char *)(uintptr_t)name, priority, stack,
                       fixture_nuttx_entry, argv);
}

int fixture_nuttx_last(void)
{
    return last_result;
}

uint32_t fixture_nuttx_argv(void)
{
    return last_argv;
}

/* Keep every entry point through the linker's section garbage collection. */
static void (*const fixture_entries[])(void) = {
    (void (*)(void))fixture_tls_alloc, (void (*)(void))fixture_tls_free,
    (void (*)(void))fixture_platform_alloc, (void (*)(void))fixture_platform_free,
    (void (*)(void))fixture_entropy, (void (*)(void))fixture_tls_time,
    (void (*)(void))fixture_clock_gettime, (void (*)(void))fixture_clock_cached,
    (void (*)(void))fixture_time,
    (void (*)(void))fixture_clock_settime, (void (*)(void))fixture_dns,
    (void (*)(void))fixture_worker_start,
    (void (*)(void))fixture_worker_submit, (void (*)(void))fixture_worker_poll,
    (void (*)(void))fixture_worker_busy,
    (void (*)(void))fixture_worker_last_result,
    (void (*)(void))fixture_malloc, (void (*)(void))fixture_free,
    (void (*)(void))fixture_current_task,
    (void (*)(void))fixture_task_create, (void (*)(void))fixture_nuttx_last,
    (void (*)(void))fixture_nuttx_argv, (void (*)(void))fixture_reset,
};

void fixture_retain(void)
{
    __asm__ __volatile__("" : : "r"(fixture_entries) : "memory");
}

FM_ON(FM_BootSettings, fixture_retain);
