/* The remaining Yotta-shaped services the pinned NuttX sources call: the
 * TCP/IP heap, the current task, NuttX task creation over stock dispatch
 * tasks, semaphores, scheduler locking, sleeps, DNS result construction and
 * the small integer and string helpers the resolver expects. */
#include <arpa/inet.h>
#include <errno.h>
#include <limits.h>
#include <netdb.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#include <nuttx/config.h>
#include <nuttx/sched.h>

#include "fm_net_platform.h"
#include "fm_nuttx_net_platform.h"
#include "nuttx_net.h"
#include "x70_lifetime.h"

extern void *netx_allocate_heap_bytes(unsigned int bytes);
extern void netx_free_heap_bytes(void *payload);
#ifdef XPP_TARGET
#include "fm_net_platform.h"
#include "fm_tasks.h"
extern unsigned int dispatch_current_task(void);
extern int dispatch_delay_request(int milliseconds);
#else
extern int dispatch_current_task(void);
extern int dispatch_delay_ticks(int ticks);
#endif

/* The slots' stock task channels come from lib/net-worker: channels stock
 * never creates on this body (tools/bringup/mod_target.py). */
#include "fm_net_worker.h"
#include "fm_stack_budget.h"

#define NUTTX_TASK_SLOTS 2
#define NUTTX_TASK_STACK 0x2000
/* The smallest stack a NuttX task is started on: the NTP daemon asks for 2048
 * bytes (CONFIG_NETUTILS_NTPCLIENT_STACKSIZE). A smaller request gets this. The
 * task's NuttX entry is called through a pointer, so the build's stack check
 * covers nuttx_task_body's own frames only. */
#define NUTTX_TASK_STACK_LEAST 2048

/* The dispatch kernel keeps sixteen ready lists and a 32-bit ready bitmap.
 * A task priority above 15 shifts the bitmap by more than its width, so the
 * task is created and started but never marked ready. NuttX priorities run
 * from 1 (highest) to 255 (lowest), the same order as the dispatch lists, so
 * map the whole NuttX range onto the dispatch range 1..15. */
#define NUTTX_PRIORITY_HIGHEST 1
#define NUTTX_PRIORITY_LOWEST 255
#define DISPATCH_PRIORITY_HIGHEST 1
#define DISPATCH_PRIORITY_LOWEST 15

/* A slot's stock task runs one NuttX task at a time. When the entry returns
 * the task stays alive and idle (entry cleared), and the next task_create
 * hands it a new entry: the daemons here (NTP) start and finish once per
 * update, and stock tasks are not deleted while the camera runs. */
struct nuttx_task {
#ifdef XPP_TARGET
    FM_TaskId task;
    unsigned char stack[NUTTX_TASK_STACK] __attribute__((aligned(8)));
#else
    struct x70_task task;
#endif
    volatile main_t entry;
    int argc;
    char **argv;
    pid_t pid;
    int used;
};

static struct nuttx_task nuttx_tasks[NUTTX_TASK_SLOTS];

/* NuttX's sched_lock only disables preemption; a task that blocks still
 * yields. The dispatch tasks here are cooperative, and the stock
 * dispatcher's nested critical section also stops the Wi-Fi service task
 * that moves the frames a blocking DNS or NTP call waits for, so there is
 * no scheduler state to change. */
void sched_lock(void)
{
}

void sched_unlock(void)
{
}

void *fm_nuttx_net_malloc(size_t size)
{
    if (size == 0 || size > UINT_MAX) {
        return NULL;
    }
    return netx_allocate_heap_bytes((unsigned int)size);
}

void fm_nuttx_net_free(void *memory)
{
    if (memory != NULL) {
        netx_free_heap_bytes(memory);
    }
}

uintptr_t fm_nuttx_net_current_task(void)
{
    return (uintptr_t)dispatch_current_task();
}

int netlib_check_ipconnectivity(const char *ifname, int retries, int delay_sec)
{
    (void)ifname;
    (void)retries;
    (void)delay_sec;
    return 1;
}

uint16_t htons(uint16_t value)
{
    return (uint16_t)((value << 8) | (value >> 8));
}

uint32_t htonl(uint32_t value)
{
    return ((value & 0x000000ffu) << 24) | ((value & 0x0000ff00u) << 8) |
           ((value & 0x00ff0000u) >> 8) | ((value & 0xff000000u) >> 24);
}

uint16_t ntohs(uint16_t value)
{
    return htons(value);
}

uint32_t ntohl(uint32_t value)
{
    return htonl(value);
}

int inet_pton(int family, const char *text, void *address)
{
    unsigned char bytes[4];
    unsigned int index = 0;
    const char *cursor;

    if (family != AF_INET || text == NULL || address == NULL) {
        errno = EAFNOSUPPORT;
        return -1;
    }
    cursor = text;
    for (index = 0; index < 4; ++index) {
        unsigned int value = 0;
        int digits = 0;

        while (*cursor >= '0' && *cursor <= '9') {
            value = value * 10u + (unsigned int)(*cursor - '0');
            if (value > 255) {
                return 0;
            }
            cursor++;
            digits++;
        }
        if (digits == 0) {
            return 0;
        }
        bytes[index] = (unsigned char)value;
        if (index != 3) {
            if (*cursor != '.') {
                return 0;
            }
            cursor++;
        }
    }
    if (*cursor != '\0') {
        return 0;
    }
    memcpy(address, bytes, 4);
    return 1;
}

static char *write_decimal(char *output, unsigned int value)
{
    char digits[3];
    unsigned int count = 0;

    do {
        digits[count++] = (char)('0' + value % 10u);
        value /= 10u;
    } while (value != 0);
    while (count != 0) {
        *output++ = digits[--count];
    }
    return output;
}

const char *inet_ntop(int family, const void *address, char *text,
                      socklen_t length)
{
    const unsigned char *bytes = address;
    char buffer[16];
    char *cursor = buffer;
    unsigned int index;

    if (family != AF_INET || address == NULL || text == NULL || length < 16) {
        errno = EAFNOSUPPORT;
        return NULL;
    }
    for (index = 0; index < 4; ++index) {
        cursor = write_decimal(cursor, bytes[index]);
        if (index != 3) {
            *cursor++ = '.';
        }
    }
    *cursor = '\0';
    memcpy(text, buffer, (size_t)(cursor - buffer) + 1);
    return text;
}

char *strtok_r(char *text, const char *delimiters, char **save)
{
    char *start;
    char *end;

    if (delimiters == NULL || save == NULL) {
        return NULL;
    }
    start = text != NULL ? text : *save;
    if (start == NULL) {
        return NULL;
    }
    while (*start != '\0' && strchr(delimiters, *start) != NULL) {
        start++;
    }
    if (*start == '\0') {
        *save = NULL;
        return NULL;
    }
    end = start;
    while (*end != '\0' && strchr(delimiters, *end) == NULL) {
        end++;
    }
    if (*end == '\0') {
        *save = NULL;
    } else {
        *end = '\0';
        *save = end + 1;
    }
    return start;
}

static int parse_service(const char *service, uint16_t *port)
{
    unsigned int value = 0;

    if (service == NULL || port == NULL) {
        return -1;
    }
    if (*service == '\0') {
        *port = 0;
        return 0;
    }
    while (*service != '\0') {
        if (*service < '0' || *service > '9') {
            return -1;
        }
        value = value * 10u + (unsigned int)(*service - '0');
        if (value > 65535u) {
            return -1;
        }
        service++;
    }
    *port = htons((uint16_t)value);
    return 0;
}

int getaddrinfo(const char *node, const char *service,
                const struct addrinfo *hints, struct addrinfo **result)
{
    struct in_addr addresses[8];
    unsigned int count = 0;
    unsigned int index;
    uint16_t port;
    int family = AF_UNSPEC;
    int socktype = 0;
    int protocol = 0;
    struct addrinfo *head = NULL;
    struct addrinfo *tail = NULL;

    if (node == NULL || result == NULL) {
        return -EINVAL;
    }
    *result = NULL;
    if (parse_service(service, &port) != 0) {
        return -EINVAL;
    }
    if (hints != NULL) {
        family = hints->ai_family;
        socktype = hints->ai_socktype;
        protocol = hints->ai_protocol;
    }
    if (family != AF_UNSPEC && family != AF_INET) {
        return -EAFNOSUPPORT;
    }

    if (inet_pton(AF_INET, node, &addresses[0]) == 1) {
        count = 1;
    } else if (nuttx_net_dns_lookup(node, addresses, 8, &count) != 0) {
        return -ENOENT;
    }

    for (index = 0; index < count; ++index) {
        struct addrinfo *info = fm_nuttx_net_malloc(sizeof(*info));
        struct sockaddr_in *server =
            fm_nuttx_net_malloc(sizeof(*server));

        if (info == NULL || server == NULL) {
            fm_nuttx_net_free(info);
            fm_nuttx_net_free(server);
            freeaddrinfo(head);
            return -ENOMEM;
        }
        memset(info, 0, sizeof(*info));
        memset(server, 0, sizeof(*server));
        server->sin_family = AF_INET;
        server->sin_port = port;
        server->sin_addr = addresses[index];
        info->ai_family = AF_INET;
        info->ai_socktype = socktype;
        info->ai_protocol = protocol;
        info->ai_addrlen = sizeof(*server);
        info->ai_addr = (struct sockaddr *)server;
        if (tail != NULL) {
            tail->ai_next = info;
        } else {
            head = info;
        }
        tail = info;
    }
    *result = head;
    return head != NULL ? 0 : -ENOENT;
}

void freeaddrinfo(struct addrinfo *result)
{
    while (result != NULL) {
        struct addrinfo *next = result->ai_next;

        fm_nuttx_net_free(result->ai_addr);
        fm_nuttx_net_free(result);
        result = next;
    }
}

const char *gai_strerror(int error)
{
    (void)error;
    return "network lookup failed";
}

static struct nuttx_task *find_task(pid_t pid);

static int dispatch_priority(int priority)
{
    if (priority < NUTTX_PRIORITY_HIGHEST) {
        priority = NUTTX_PRIORITY_HIGHEST;
    } else if (priority > NUTTX_PRIORITY_LOWEST) {
        priority = NUTTX_PRIORITY_LOWEST;
    }
    return DISPATCH_PRIORITY_HIGHEST +
           (priority - NUTTX_PRIORITY_HIGHEST) *
           (DISPATCH_PRIORITY_LOWEST - DISPATCH_PRIORITY_HIGHEST) /
           (NUTTX_PRIORITY_LOWEST - NUTTX_PRIORITY_HIGHEST);
}

FM_STACK_TASK(nuttx_task_body, NUTTX_TASK_STACK_LEAST);
static void nuttx_task_body(void *argument)
{
    struct nuttx_task *task = argument;
    int index;

    if (task == NULL) {
        return;
    }
    for (;;) {
        main_t entry = task->entry;

        if (entry != NULL) {
            entry(task->argc, task->argv);
            for (index = 0; index < task->argc + 1; ++index) {
                fm_nuttx_net_free(task->argv[index]);
            }
            fm_nuttx_net_free(task->argv);
            task->argv = NULL;
            __sync_synchronize();
            task->entry = NULL;
        }
#ifdef XPP_TARGET
        (void)FM_Tasks_park(task->task, 0);
#else
        x70_task_wait(&task->task);
#endif
    }
}

int fm_nuttx_net_stop_tasks(void)
{
    int busy = 0;
    int slot;

    for (slot = 0; slot < NUTTX_TASK_SLOTS; ++slot) {
        struct nuttx_task *task = &nuttx_tasks[slot];
        if (!task->used) {
            continue;
        }
        /* An entry still running, or a task not yet parked in its wait:
         * lib/lifetime deletes only parked tasks. On XPP the network
         * worker stops first, so an NTP daemon may still be winding down. */
#ifdef XPP_TARGET
        if (task->entry != NULL || !FM_Tasks_stop(task->task)) {
#else
        if (task->entry != NULL || x70_task_stop(&task->task) != 0) {
#endif
            busy = 1;
            continue;
        }
        task->used = 0;
        task->pid = 0;
    }
    return busy;
}

/* argv[0] is the task name, then the caller's arguments, then NULL. */
static char **task_arguments(const char *name, char *const argv[], int argc)
{
    char **copy = fm_nuttx_net_malloc(sizeof(char *) * (size_t)(argc + 2));
    int index;

    if (copy == NULL) {
        return NULL;
    }
    for (index = 0; index < argc + 1; ++index) {
        const char *source = index == 0 ? (name != NULL ? name : "task")
                                        : argv[index - 1];
        size_t length = strlen(source) + 1;

        copy[index] = fm_nuttx_net_malloc(length);
        if (copy[index] == NULL) {
            while (index-- > 0) {
                fm_nuttx_net_free(copy[index]);
            }
            fm_nuttx_net_free(copy);
            return NULL;
        }
        memcpy(copy[index], source, length);
    }
    copy[argc + 1] = NULL;
    return copy;
}

pid_t task_create(const char *name, int priority, int stack_size,
                  main_t entry, char *const argv[])
{
#ifndef XPP_TARGET
    struct loadtest_task_configuration configuration;
#endif
    struct nuttx_task *task = NULL;
    char **arguments;
    int argc = 0;
    int slot;

    if (entry == NULL
#ifdef XPP_TARGET
        || stack_size > NUTTX_TASK_STACK
#endif
    ) {
        errno = EINVAL;
        return -1;
    }
    while (argv != NULL && argv[argc] != NULL) {
        argc++;
    }
    arguments = task_arguments(name, argv, argc);
    if (arguments == NULL) {
        errno = ENOMEM;
        return -1;
    }

    /* An idle started task first, then an unused slot. */
    for (slot = 0; slot < NUTTX_TASK_SLOTS; ++slot) {
        if (nuttx_tasks[slot].used && nuttx_tasks[slot].pid > 0 && nuttx_tasks[slot].entry == NULL) {
            task = &nuttx_tasks[slot];
            task->argc = argc;
            task->argv = arguments;
            __sync_synchronize();
            task->entry = entry;
#ifdef XPP_TARGET
            (void)FM_Tasks_wake(task->task);
#else
            x70_task_signal(&task->task);
#endif
            return task->pid;
        }
    }
    for (slot = 0; slot < NUTTX_TASK_SLOTS; ++slot) {
        if (!nuttx_tasks[slot].used) {
            task = &nuttx_tasks[slot];
            break;
        }
    }
    if (task == NULL) {
        int index;
        for (index = 0; index < argc + 1; ++index) {
            fm_nuttx_net_free(arguments[index]);
        }
        fm_nuttx_net_free(arguments);
        errno = EAGAIN;
        return -1;
    }
    memset(task, 0, sizeof(*task));
    task->entry = entry;
    task->argc = argc;
    task->argv = arguments;

#ifndef XPP_TARGET
    configuration.channel = fm_net_worker_nuttx_task_channels[slot];
    configuration.name = name != NULL ? name : "nuttx";
    configuration.priority = dispatch_priority(priority);
    configuration.stack_size = stack_size <= 0 ? NUTTX_TASK_STACK
        : stack_size < NUTTX_TASK_STACK_LEAST ? NUTTX_TASK_STACK_LEAST : stack_size;
    configuration.entry = (void (*)(void))nuttx_task_body;
    configuration.argument = task;
    configuration.reserved18 = 0;
#endif

    task->used = 1;
    {
#ifdef XPP_TARGET
        const struct FM_TaskConfig configuration = {
            .channel = 0, .priority = dispatch_priority(priority),
            .stack_bytes = sizeof task->stack, .entry = nuttx_task_body,
            .context = task, .stack = task->stack, .name = "FM_NUTTX", .cores = 1
        };
        int result = FM_Tasks_start(&configuration, &task->task) ? 0 : -5;
#else
        int result = x70_task_create(&task->task, &configuration);
#endif
        if (result != 0) {
            int index;
            for (index = 0; index < argc + 1; ++index) {
                fm_nuttx_net_free(arguments[index]);
            }
            fm_nuttx_net_free(arguments);
            task->argv = NULL;
            task->entry = NULL;
#ifdef XPP_TARGET
            task->used = task->task != 0;
#else
            task->used = 0;
#endif
            errno = result < 0 ? -result : EAGAIN;
            return -1;
        }
    }
#ifdef XPP_TARGET
    task->pid = (pid_t)task->task;
#else
    task->pid = configuration.channel;
#endif
    return task->pid;
}

static struct nuttx_task *find_task(pid_t pid)
{
    int slot;

    for (slot = 0; slot < NUTTX_TASK_SLOTS; ++slot) {
        if (nuttx_tasks[slot].used && nuttx_tasks[slot].pid == pid) {
            return &nuttx_tasks[slot];
        }
    }
    return NULL;
}

int task_delete(pid_t pid)
{
    struct nuttx_task *task = find_task(pid);

    if (task == NULL) {
        errno = ESRCH;
        return -1;
    }
    /* The task parks in its safe point; lifetime teardown deletes it. */
    return 0;
}

int kill(pid_t pid, int signal_number)
{
    (void)signal_number;
    if (find_task(pid) == NULL) {
        errno = ESRCH;
        return -1;
    }
    return 0;
}

static void delay_ticks(unsigned int ticks)
{
#ifdef XPP_TARGET
    const unsigned int max_ticks = (INT_MAX - 9) / 10u;
    (void)dispatch_delay_request((int)((ticks > max_ticks ? max_ticks : ticks) * 10u));
#else
    (void)dispatch_delay_ticks((int)ticks);
#endif
}

int sem_wait(sem_t *semaphore)
{
    if (semaphore == NULL) {
        errno = EINVAL;
        return -1;
    }
    while (__sync_fetch_and_sub(&semaphore->count, 1) <= 0) {
        __sync_fetch_and_add(&semaphore->count, 1);
        delay_ticks(1);
    }
    return 0;
}

int sem_post(sem_t *semaphore)
{
    if (semaphore == NULL) {
        errno = EINVAL;
        return -1;
    }
    __sync_fetch_and_add(&semaphore->count, 1);
    return 0;
}

static unsigned int milliseconds_to_ticks(long milliseconds)
{
    if (milliseconds <= 0) {
        return 0;
    }
    return (unsigned int)((milliseconds + 9) / 10);
}

int nanosleep(const struct timespec *request, struct timespec *remaining)
{
    unsigned int ticks;

    if (request == NULL || request->tv_sec < 0 || request->tv_nsec < 0 ||
        request->tv_nsec >= 1000000000L) {
        errno = EINVAL;
        return -1;
    }
    ticks = milliseconds_to_ticks((long)(request->tv_sec * 1000) +
                                  (long)(request->tv_nsec / 1000000L));
    if (ticks != 0) {
        delay_ticks(ticks);
    }
    if (remaining != NULL) {
        remaining->tv_sec = 0;
        remaining->tv_nsec = 0;
    }
    return 0;
}

unsigned int sleep(unsigned int seconds)
{
    unsigned int ticks = seconds * 100u;

    if (ticks != 0) {
        delay_ticks(ticks);
    }
    return 0;
}

int usleep(unsigned int microseconds)
{
    unsigned int ticks = milliseconds_to_ticks((long)(microseconds / 1000u));

    if (ticks != 0) {
        delay_ticks(ticks);
    }
    return 0;
}
