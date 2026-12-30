#include "sdb2.h"
#include "x70_checksum.h"

#define A64_NOP 0xd503201fu

static int overlaps(uint64_t a, uint64_t a_size, uint64_t b, uint64_t b_size)
{
    return a < b + b_size && b < a + a_size;
}

/* The stub's literals are 64-bit loads with the MMU off, so it starts on 8 bytes. */
static uint64_t stub_offset(const struct sdb2_binding *b)
{
    return (b->padding_offset + 7) & ~(uint64_t)7;
}

/* The packager's extents must not touch each other: a wrong binding installs nothing. */
static int binding_valid(const struct sdb2_binding *b)
{
    uint64_t stub = (uint64_t)(sdb2_stub_end - sdb2_stub);
    return b->abi == SDB2_BINDING_ABI
        && b->reset_size && !(b->reset_size & 3) && !(b->reset_base & 3)
        && b->padding_offset + b->padding_size <= b->reset_size
        && stub_offset(b) + stub <= b->padding_offset + b->padding_size
        && b->call_site + 4 <= b->reset_size && !(b->call_site & 3) && b->decode < b->reset_size
        && !overlaps(b->call_site, 4, b->padding_offset, b->padding_size)
        && b->section4_size >= 4 && !(b->section4_address & 3)
        && b->section4_address + b->section4_size <= UINT32_MAX
        && b->window_size >= sizeof(struct sdb2_list) && !(b->window_address & 15)
        && !(b->window_size & 15) && !(b->padding_offset & 3)
        && !overlaps(b->window_address, b->window_size, b->reset_base, b->reset_size)
        && !overlaps(b->window_address, b->window_size, b->section4_address, b->section4_size)
        && b->staging_size >= sizeof(struct sdb2_file) && !(b->staging_address & 7)
        && !overlaps(b->staging_address, b->staging_size, b->reset_base, b->reset_size)
        && !overlaps(b->staging_address, b->staging_size, b->window_address, b->window_size);
}

#ifdef SDB2_STAGE_FILES
/* Bytes of the file before a stage table. */
static uint64_t fixed_bytes(const struct sdb2_file *h)
{
    return (uint64_t)sizeof(*h) + h->region_bytes
        + (uint64_t)h->word_count * sizeof(struct sdb2_word);
}

const struct sdb2_stage_table *sdb2_stage_table(const uint8_t *file)
{
    const struct sdb2_file *h = (const struct sdb2_file *)file;
    return h->flags & SDB2_FLAG_STAGE
        ? (const struct sdb2_stage_table *)(file + fixed_bytes(h)) : 0;
}

/* True when the table fills `left` bytes and every request lies in DRAM that the loader's
 * staging buffer, the reset stage, section 4, the resident window and the other requests do
 * not use. */
static int stage_valid(const struct sdb2_binding *b, const struct sdb2_stage_table *t,
                       uint64_t left)
{
    if (left < sizeof(*t) || t->count > SDB2_STAGE_REQUESTS
            || left != sizeof(*t) + (uint64_t)t->count * sizeof(t->requests[0]))
        return 0;
    for (uint32_t n = 0; n < t->count; ++n) {
        const struct sdb2_stage_request *r = &t->requests[n];
        if (r->address & 63 || r->capacity & 63 || r->capacity <= sizeof(struct FM_Xp5StagedFile)
                || (uint64_t)r->address + r->capacity > UINT32_MAX || !r->path[0]
                || r->path[sizeof(r->path) - 1]
                || overlaps(r->address, r->capacity, b->reset_base, b->reset_size)
                || overlaps(r->address, r->capacity, b->section4_address, b->section4_size)
                || overlaps(r->address, r->capacity, b->window_address, b->window_size)
                || overlaps(r->address, r->capacity, b->staging_address, b->staging_size))
            return 0;
        for (uint32_t other = 0; other < n; ++other)
            if (overlaps(r->address, r->capacity, t->requests[other].address,
                         t->requests[other].capacity))
                return 0;
    }
    return 1;
}
#endif

static uint32_t file_crc32(const uint8_t *file, uint64_t length)
{
    static const uint8_t zero[4];
    uint32_t crc = x70_crc32_update(0, file, offsetof(struct sdb2_file, crc32));
    crc = x70_crc32_update(crc, zero, sizeof(zero));
    size_t after = offsetof(struct sdb2_file, crc32) + sizeof(zero);
    return x70_crc32_update(crc, file + after, (unsigned)(length - after));
}

static int same(const char *a, const volatile char *b, size_t n)
{
    while (n--) if (*a++ != *b++) return 0;
    return 1;
}

int sdb2_install(const struct sdb2_binding *b, const uint8_t *file, uint64_t length)
{
    if (!binding_valid(b)) return SDB2_BINDING;
    if (length < sizeof(struct sdb2_file) || length > b->staging_size || length & 3)
        return SDB2_FORMAT;
    const struct sdb2_file *h = (const struct sdb2_file *)file;
#ifdef SDB2_STAGE_FILES
    if (!same(h->magic, "FMSDB2\0", 8) || h->version != SDB2_FILE_VERSION
            || h->flags & ~(SDB2_FLAG_LAMP | SDB2_FLAG_STAGE)
            || h->file_bytes != length || h->region_bytes & 3 || fixed_bytes(h) > length
            || (!(h->flags & SDB2_FLAG_STAGE) && fixed_bytes(h) != length)
            || file_crc32(file, length) != h->crc32)
        return SDB2_FORMAT;
    if (!same(h->firmware_id, b->firmware_id, sizeof(h->firmware_id))) return SDB2_FIRMWARE;
    if (h->flags & SDB2_FLAG_STAGE
            && !stage_valid(b, sdb2_stage_table(file), length - fixed_bytes(h)))
        return SDB2_STAGE;
#else
    if (!same(h->magic, "FMSDB2\0", 8) || h->version != SDB2_FILE_VERSION
            || h->flags & ~SDB2_FLAG_LAMP
            || h->file_bytes != length || h->region_bytes & 3
            || (uint64_t)sizeof(*h) + h->region_bytes
                + (uint64_t)h->word_count * sizeof(struct sdb2_word) != length
            || file_crc32(file, length) != h->crc32)
        return SDB2_FORMAT;
    if (!same(h->firmware_id, b->firmware_id, sizeof(h->firmware_id))) return SDB2_FIRMWARE;
#endif

    /* The patch list takes the top of the window; the image must end below it. */
    uint64_t list_bytes = sizeof(struct sdb2_list)
        + (uint64_t)h->word_count * sizeof(struct sdb2_word);
    uint64_t window_end = b->window_address + b->window_size;
    if (list_bytes > b->window_size) return SDB2_REGION;
    uint64_t list_at = (window_end - list_bytes) & ~(uint64_t)15;
    if (h->region_address < b->window_address || h->region_address & 3
            || h->region_address > list_at || h->region_bytes > list_at - h->region_address)
        return SDB2_REGION;

    const uint8_t *image = file + sizeof(*h);
    const struct sdb2_word *words = (const struct sdb2_word *)(image + h->region_bytes);
    uint64_t first = b->section4_address, last = first + b->section4_size - 4;
    for (uint32_t n = 0; n < h->word_count; ++n)
        if (words[n].address & 3 || words[n].address < first || words[n].address > last
                || (n && words[n].address <= words[n - 1].address))
            return SDB2_WORDS;

    uint32_t chunk[64], crc = 0;
    for (uint64_t done = 0; done < b->reset_size;) {
        uint64_t n = b->reset_size - done < sizeof(chunk) ? b->reset_size - done : sizeof(chunk);
        for (uint64_t i = 0; i < n / 4; ++i)
            chunk[i] = sdb2_load32(b->reset_base + done + 4 * i);
        crc = x70_crc32_update(crc, chunk, (unsigned)n);
        done += n;
    }
    uintptr_t site = b->reset_base + b->call_site, decode = b->reset_base + b->decode;
    if (crc != b->reset_crc32 || sdb2_load32(site) != b->call_word
            || b->call_word != (0x94000000u | (uint32_t)(((decode - site) >> 2) & 0x03ffffffu)))
        return SDB2_RESET;
    for (uint64_t at = 0; at < b->padding_size; at += 4)
        if (sdb2_load32(b->reset_base + b->padding_offset + at) != A64_NOP) return SDB2_RESET;

    /* Every check has passed: the image, the list, the stub and, last, the call. */
    for (uint64_t at = 0; at < h->region_bytes; at += 4)
        sdb2_store32(h->region_address + at, *(const uint32_t *)(image + at));
    sdb2_publish(h->region_address, h->region_bytes);
    sdb2_store32(list_at, SDB2_LIST_MAGIC);
    sdb2_store32(list_at + 4, h->word_count);
    sdb2_store32(list_at + 8,
                 x70_crc32_update(0, words, h->word_count * (unsigned)sizeof(*words)));
    sdb2_store32(list_at + 12, SDB2_LIST_PENDING);
    for (uint64_t at = 0; at < list_bytes - sizeof(struct sdb2_list); at += 4)
        sdb2_store32(list_at + sizeof(struct sdb2_list) + at,
                     *(const uint32_t *)((const uint8_t *)words + at));
    sdb2_publish(list_at, list_bytes);

    uintptr_t stub = b->reset_base + stub_offset(b);
    uint64_t stub_bytes = (uint64_t)(sdb2_stub_end - sdb2_stub);
    for (uint64_t at = 0; at < stub_bytes; at += 4)
        sdb2_store32(stub + at, *(const uint32_t *)(sdb2_stub + at));
    struct sdb2_stub_literals literals = {
        .decode = decode, .call_site = site, .list = list_at,
        .section_first = first, .section_last = last,
        .call_word = (uint32_t)b->call_word, .max_count = h->word_count,
        .lamp_pio = b->lamp_pio, .delay = b->delay, .flags = h->flags,
        .lamp_green = (uint32_t)b->lamp_green, .lamp_red = (uint32_t)b->lamp_red,
        .lamp_pin = (uint32_t)b->lamp_pin,
    };
    if (h->flags & SDB2_FLAG_LAMP)
        for (unsigned n = 0; n < SDB2_DELAY_CHECK_WORDS; ++n)
            literals.delay_sum += sdb2_load32(b->delay + 4 * n);
    uintptr_t literal_at = stub + (uint64_t)(sdb2_stub_literals - sdb2_stub);
    for (size_t at = 0; at < sizeof(literals); at += 4)
        sdb2_store32(literal_at + at, ((const uint32_t *)&literals)[at / 4]);
    sdb2_publish(stub, stub_bytes);
    sdb2_store32(site, 0x94000000u | (uint32_t)(((stub - site) >> 2) & 0x03ffffffu));
    sdb2_publish(site, 4);
    return SDB2_OK;
}
