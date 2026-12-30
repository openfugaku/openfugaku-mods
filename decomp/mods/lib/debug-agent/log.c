#include "log.h"

#include "fm_debug_platform.h"

static struct {
    uint32_t lock;
    uint32_t head; /* bytes ever written */
    uint8_t ring[FM_DEBUG_LOG_BYTES];
} journal;

/* Two tasks write short lines; the holder never blocks while it has it. */
static int take(void)
{
    for (int attempt = 0; attempt < 100; ++attempt) {
        uint32_t expected = 0;
        if (__atomic_compare_exchange_n(&journal.lock, &expected, 1u, 0, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
            return 1;
        FM_DebugPlatform_sleep(1);
    }
    return 0;
}

static void give(void)
{
    __atomic_store_n(&journal.lock, 0u, __ATOMIC_RELEASE);
}

static void put(const char *text)
{
    for (; *text; ++text)
        journal.ring[journal.head++ % FM_DEBUG_LOG_BYTES] = (uint8_t)*text;
}

static void put_number(uint64_t value, uint32_t base)
{
    char digits[24];
    int at = (int)sizeof(digits) - 1;
    digits[at] = 0;
    do {
        digits[--at] = "0123456789abcdef"[value % base];
        value /= base;
    } while (value);
    put(digits + at);
}

static int begin(const char *text)
{
    if (!take())
        return 0;
    put_number(FM_DebugPlatform_ticks(), 10u);
    put(" ");
    put(text);
    return 1;
}

static void end(void)
{
    put("\n");
    give();
}

void FM_DebugLog_text(const char *text)
{
    if (begin(text))
        end();
}

void FM_DebugLog_value(const char *text, int32_t value)
{
    if (!begin(text))
        return;
    put(value < 0 ? " -" : " ");
    put_number(value < 0 ? 0ul - (uint64_t)(int64_t)value : (uint64_t)value, 10u);
    end();
}

void FM_DebugLog_address(const char *text, uint64_t value)
{
    if (!begin(text))
        return;
    put(" 0x");
    put_number(value, 16u);
    end();
}

uint32_t FM_DebugLog_read(uint32_t *from, uint8_t *out, uint32_t bytes)
{
    uint32_t count = 0;
    if (!take())
        return 0;
    if (journal.head - *from > FM_DEBUG_LOG_BYTES)
        *from = journal.head > FM_DEBUG_LOG_BYTES ? journal.head - FM_DEBUG_LOG_BYTES : 0;
    for (uint32_t at = *from; at != journal.head && count < bytes; ++at)
        out[count++] = journal.ring[at % FM_DEBUG_LOG_BYTES];
    give();
    return count;
}
