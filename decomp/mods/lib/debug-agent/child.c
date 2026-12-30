#include "child.h"

#include <string.h>

#include "fm_debug_platform.h"
#include "fm_psk_tls.h"
#include "switch.h"
#include "x70_checksum.h"
#include "xh2_payload_wifi_debug.h"

#define PAGE 0x1000ul
#define READ_PIECE 0x10000u

FM_DebugChild FM_DebugChild_current;

static struct {
    const struct xh2_payload_services *loader;
    /* What the payload gets: the loader's, with show and observer noted, and the switch. */
    struct xh2_payload_wifi_debug_services child;
    int overlay, observer;
} services;

static int show(uint64_t rle, uint64_t lengths)
{
    services.overlay = 1;
    return services.loader->show(rle, lengths);
}

static void release(void)
{
    services.overlay = 0;
    services.loader->release();
}

static void set_ui_observer(xh2_payload_ui_observer observer)
{
    services.observer = observer != 0;
    services.loader->set_ui_observer(observer);
}

static volatile unsigned int *no_message(void)
{
    return 0;
}

void FM_DebugChild_setServices(const struct xh2_payload_services *loader, int offer_switch)
{
    struct xh2_payload_services *base = &services.child.base;

    services.loader = loader;
    memset(&services.child, 0, sizeof(services.child));
    memcpy(base, loader, loader->size < sizeof(*base) ? loader->size : sizeof(*base));
    base->size = sizeof(services.child);
    base->show = show;
    base->release = release;
    base->set_ui_observer = set_ui_observer;
    if (!base->current_message)
        base->current_message = no_message; /* an older loader has none */
    services.child.wifi_debug_version = XH2_PAYLOAD_WIFI_DEBUG_VERSION;
    if (offer_switch) {
        services.child.wifi_debug_on = FM_DebugSwitch_shown;
        services.child.set_wifi_debug = FM_DebugSwitch_set;
    }
}

static uint64_t page_up(uint64_t address)
{
    return (address + PAGE - 1u) & ~(PAGE - 1u);
}

static int overlaps(const FM_DebugExtent *a, uint64_t start, uint64_t end)
{
    return start < a->end && end > a->start;
}

typedef uint32_t __attribute__((may_alias)) StatusWord;

/* Word by word, since the other task may read while this one writes. */
static void copy_status(FM_DebugChildStatus *to, const FM_DebugChildStatus *from)
{
    StatusWord *out = (StatusWord *)to;
    const StatusWord *in = (const StatusWord *)from;
    for (uint32_t i = 0; i < sizeof(*to) / sizeof(*out); ++i)
        __atomic_store_n(&out[i], __atomic_load_n(&in[i], __ATOMIC_RELAXED), __ATOMIC_RELAXED);
}

static void publish(const FM_DebugChildStatus *status)
{
    FM_DebugChild *child = &FM_DebugChild_current;
    __atomic_fetch_add(&child->changes, 1u, __ATOMIC_SEQ_CST);
    __atomic_thread_fence(__ATOMIC_SEQ_CST);
    copy_status(&child->now, status);
    __atomic_fetch_add(&child->changes, 1u, __ATOMIC_SEQ_CST);
}

static void count(uint32_t *counter, uint32_t value)
{
    __atomic_store_n(counter, value, __ATOMIC_RELAXED);
}

static void set_state(FM_DebugChildState state)
{
    FM_DebugChildStatus status = FM_DebugChild_current.now;
    status.state = state;
    publish(&status);
}

int FM_DebugChild_read(FM_DebugChildStatus *status)
{
    const FM_DebugChild *child = &FM_DebugChild_current;
    for (int attempt = 0; attempt < 10; ++attempt) {
        const uint32_t before = __atomic_load_n(&child->changes, __ATOMIC_SEQ_CST);
        if (!(before & 1u)) {
            copy_status(status, &child->now);
            __atomic_thread_fence(__ATOMIC_SEQ_CST);
            if (__atomic_load_n(&child->changes, __ATOMIC_SEQ_CST) == before)
                return 0;
        }
        FM_DebugPlatform_sleep(10);
    }
    return -1;
}

/* The loader's own rule: a whole, aligned instruction inside the image. */
static int is_entry(uint64_t start, uint64_t end, uint64_t address)
{
    return address >= start && address < end && end - address >= 4u && !(address & 3u);
}

FM_DebugLoad FM_DebugChild_checkHeader(const struct xh2_payload_header *h, uint32_t file_bytes)
{
    const FM_DebugRange *range = FM_DebugPlatform_layout()->payloads;
    const FM_DebugRange *const last = range + FM_DEBUG_PAYLOAD_RANGES;
    const uint64_t start = h->load_address, end = start + h->image_size;

    if (file_bytes <= sizeof(*h) || h->magic != XH2_PAYLOAD_MAGIC || h->version != XH2_PAYLOAD_VERSION ||
        h->header_size != sizeof(*h) || h->image_size != file_bytes - sizeof(*h) || (start & (PAGE - 1u)))
        return FM_DebugLoad_HEADER;
    while (range < last && (start < range->start || start >= range->end || h->image_size > range->end - start))
        ++range;
    if (range == last)
        return FM_DebugLoad_ADDRESS;
    if (!is_entry(start, end, h->start) || !is_entry(start, end, h->event) ||
        (h->idle && !is_entry(start, end, h->idle)))
        return FM_DebugLoad_HEADER;
    return FM_DebugLoad_OK;
}

FM_DebugLoad FM_DebugChild_check(const struct xh2_payload_header *h, uint32_t file_bytes)
{
    const FM_DebugChild *child = &FM_DebugChild_current;
    const uint64_t start = h->load_address, end = page_up(start + h->image_size);
    const FM_DebugLoad status = FM_DebugChild_checkHeader(h, file_bytes);

    if (status != FM_DebugLoad_OK)
        return status;
    if (child->retired_count == FM_DEBUG_RETIRED)
        return FM_DebugLoad_ADDRESS;
    for (uint32_t i = 0; i < child->retired_count; ++i)
        if (overlaps(&child->retired[i], start, end))
            return FM_DebugLoad_ADDRESS;
    for (uint64_t page = start; page < end; page += PAGE)
        if (!FM_DebugPlatform_free(page))
            return FM_DebugLoad_MEMORY;
    return FM_DebugLoad_OK;
}

/* The extent is the payload's from here on; whatever happens next, nothing
 * else may load over it. */
static FM_DebugLoad admit(const struct xh2_payload_header *h, const FM_DebugChildFile *expected)
{
    FM_DebugChild *child = &FM_DebugChild_current;
    FM_DebugLoad status;

    if (child->now.state == FM_DebugChildState_RUNNING)
        return FM_DebugLoad_RUNNING;
    status = FM_DebugChild_check(h, expected->bytes);
    if (status != FM_DebugLoad_OK)
        return status;
    child->extent.start = h->load_address;
    child->extent.end = page_up(h->load_address + h->image_size);
    child->retired[child->retired_count] = child->extent;
    __atomic_store_n(&child->retired_count, child->retired_count + 1u, __ATOMIC_RELEASE); /* the entry first */
    child->header = *h;
    return FM_DebugLoad_OK;
}

static void hand_back(void)
{
    if (services.observer)
        set_ui_observer(0);
    if (services.overlay)
        release();
}

/* Payload code is only ever entered this way. */
static int32_t call(uint64_t entry, uint64_t first, uint64_t second, uint64_t third)
{
    const uint64_t arguments[8] = {first, second, third};
    return (int32_t)FM_DebugPlatform_call(entry, arguments);
}

static FM_DebugLoad enter(const FM_DebugChildFile *expected, uint32_t ticks)
{
    FM_DebugChild *child = &FM_DebugChild_current;
    const struct xh2_payload_header *h = &child->header;
    const uint64_t pages = child->extent.end - h->load_address;
    FM_DebugChildStatus status = {FM_DebugChildState_STARTING, expected->source, expected->slot, 0,
                                  expected->bytes, h->image_crc32, {0}, ticks};

    if (x70_crc32((const void *)h->load_address, h->image_size) != h->image_crc32)
        return FM_DebugLoad_CRC;
    FM_DebugPlatform_syncCode(h->load_address, pages);
    memcpy(status.sha256, expected->sha256, sizeof(status.sha256));
    count(&child->events, 0);
    count(&child->idles, 0);
    child->idle_wait = 1;
    child->idle_due = ticks;
    publish(&status);
    status.start_result = call(h->start, ticks, (uint64_t)&services.child, 0);
    status.started = FM_DebugPlatform_ticks();
    status.state = status.start_result ? FM_DebugChildState_FAILED : FM_DebugChildState_RUNNING;
    publish(&status);
    if (status.start_result)
        hand_back();
    return FM_DebugLoad_OK;
}

FM_DebugLoad FM_DebugChild_startFile(const char *path, const FM_DebugChildFile *expected, uint32_t ticks)
{
    struct xh2_payload_header header;
    FM_PskTlsSha256 hash;
    uint8_t digest[32];
    uint32_t count = 0, extra = 0;
    FM_DebugLoad status;

    if (FM_DebugPlatform_fileRead(path, 0, &header, sizeof(header), &count) != FM_DEBUG_FILE_OK)
        return FM_DebugLoad_FILE;
    if (count != sizeof(header))
        return FM_DebugLoad_IDENTITY;
    status = admit(&header, expected);
    if (status != FM_DebugLoad_OK)
        return status;
    if (FM_DebugPlatform_fileRead(path, sizeof(header), (void *)header.load_address, header.image_size, &count) !=
        FM_DEBUG_FILE_OK)
        return FM_DebugLoad_FILE;
    /* Nothing may follow the image either. */
    if (count != header.image_size ||
        FM_DebugPlatform_fileRead(path, expected->bytes, digest, 1, &extra) != FM_DEBUG_FILE_OK || extra)
        return FM_DebugLoad_IDENTITY;
    FM_PskTlsSha256_start(&hash);
    FM_PskTlsSha256_add(&hash, &header, sizeof(header));
    FM_PskTlsSha256_add(&hash, (const void *)header.load_address, header.image_size);
    FM_PskTlsSha256_finish(&hash, digest);
    if (memcmp(digest, expected->sha256, sizeof(digest)) != 0)
        return FM_DebugLoad_IDENTITY;
    return enter(expected, ticks);
}

FM_DebugLoad FM_DebugChild_startMemory(const uint8_t *file, const FM_DebugChildFile *expected, uint32_t ticks)
{
    struct xh2_payload_header header;
    FM_DebugLoad status;

    memcpy(&header, file, sizeof(header));
    status = admit(&header, expected);
    if (status != FM_DebugLoad_OK)
        return status;
    memcpy((void *)header.load_address, file + sizeof(header), header.image_size);
    return enter(expected, ticks);
}

int FM_DebugChild_event(uint32_t id, uint32_t parameter, uint32_t ticks)
{
    FM_DebugChild *child = &FM_DebugChild_current;
    if (child->now.state != FM_DebugChildState_RUNNING)
        return 0;
    count(&child->events, child->events + 1u);
    return call(child->header.event, id, parameter, ticks);
}

void FM_DebugChild_idle(uint32_t ticks)
{
    FM_DebugChild *child = &FM_DebugChild_current;
    if (child->now.state != FM_DebugChildState_RUNNING || !child->header.idle || child->idle_wait <= 0 ||
        (int32_t)(ticks - child->idle_due) < 0)
        return;
    count(&child->idles, child->idles + 1u);
    child->idle_wait = call(child->header.idle, ticks, 0, 0);
    if (child->idle_wait == XH2_PAYLOAD_FINISHED) {
        hand_back();
        set_state(FM_DebugChildState_FINISHED);
        return;
    }
    if (child->idle_wait > 0)
        child->idle_due = ticks + ((uint32_t)child->idle_wait + 9u) / 10u;
}

void FM_DebugChild_stop(void)
{
    if (FM_DebugChild_current.now.state != FM_DebugChildState_RUNNING)
        return;
    set_state(FM_DebugChildState_STOPPED);
    hand_back();
}
