#include "fm_xe5_card_bundle.h"
#include "x70_checksum.h"

enum {
    HEADER_SIZE = FM_XE5_HEADER_SIZE,
    ZERO_OFFSET = 64,
    DEFERRED_COUNT = 76,
    WORD_SIZE = FM_XE5_WORD_SIZE,
    INIT_OFFSET = 32,
    SUBSCRIBER_SIZE = 32,
};

_Static_assert(FM_XE5_TABLE_OFFSET >= DEFERRED_COUNT + 4, "retain all header fields");

static uint32_t little32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
           (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint64_t little64(const uint8_t *p)
{
    return little32(p) | (uint64_t)little32(p + 4) << 32;
}

static bool read_exact(FM_Xe5Status *status, const FM_Xe5Ops *ops, void *context,
                       int fd, void *buffer, unsigned size)
{
    uint8_t *bytes = buffer;
    while (size) {
        unsigned done = 0;
        int result = ops->read(context, fd, size, bytes, &done);
        status->detail = (uint32_t)result;
        if (result || !done || done > size)
            return false;
        bytes += done;
        size -= done;
    }
    return true;
}

static FM_Xe5Word decode_word(const uint8_t *record)
{
    uint32_t replacement = little32(record + 12);
    uint32_t immediate = replacement & 0x03ffffffu;
    int32_t offset = (int32_t)immediate;
    if (immediate & 0x02000000u)
        offset -= 0x04000000;
    uintptr_t site = (uintptr_t)little64(record);
    return (FM_Xe5Word){
        .site = site,
        .target = site + (uintptr_t)(offset * 4),
        .old_word = little32(record + 8),
        .new_word = replacement,
        .link = (replacement & 0x80000000u) != 0,
    };
}

static bool valid_word(const uint8_t *table, unsigned i, const FM_Xe5Word *word,
                       uintptr_t load, unsigned image_size)
{
    const uint8_t *record = table + i * WORD_SIZE;
    if (little64(record) > UINTPTR_MAX || (word->site & 3) ||
        word->new_word == word->old_word ||
        (word->new_word & 0x7c000000u) != 0x14000000u ||
        word->target < load || word->target - load >= image_size ||
        image_size - (word->target - load) < 4)
        return false;
    for (unsigned j = 0; j < i; ++j)
        if (little64(table + j * WORD_SIZE) == word->site)
            return false;
    return true;
}

static bool in_image(uint64_t address, uintptr_t base, unsigned size, unsigned width)
{
    return size >= width && address >= base && address - base <= size - width;
}

uint32_t FM_Xe5Bundle_poolPage(const FM_Xe5Window *window, uintptr_t address)
{
    if (!window->pool_pages || !window->pool_page_bytes || address < window->pool ||
        (address - window->pool) / window->pool_page_bytes >= window->pool_pages)
        return UINT32_MAX;
    return (uint32_t)((address - window->pool) / window->pool_page_bytes);
}

bool FM_Xe5Bundle_near(uint32_t count, uint32_t first_page, uint32_t margin)
{
    return count >= first_page || first_page - count <= margin;
}

/* The first pool page an image of `size` bytes at `base` occupies, or
 * UINT32_MAX when it lies wholly outside the pool. */
static uint32_t first_pool_page(const FM_Xe5Window *window, uintptr_t base, unsigned size)
{
    if (!window->pool_pages || !window->pool_page_bytes)
        return UINT32_MAX;
    if (base < window->pool)
        return size > window->pool - base ? 0 : UINT32_MAX;
    return FM_Xe5Bundle_poolPage(window, base);
}

static bool valid_init(const uint8_t *init, const uint8_t *image, uintptr_t base, unsigned size)
{
    unsigned runner = little32(init);
    unsigned code_size = little32(init + 4);
    /* The ready function, when there is one, is code of the image too. */
    unsigned ready = little32(init + FM_XE5_READY_OFFSET - INIT_OFFSET);
    if (!runner || (runner & 3) || code_size > size ||
        !in_image(base + runner, base, code_size, 4) ||
        (ready && ((ready & 3) || !in_image(base + ready, base, code_size, 4))))
        return false;

    for (unsigned phase = 1; phase <= 3; ++phase) {
        unsigned offset = little32(init + 8 * phase);
        unsigned count = little32(init + 8 * phase + 4);
        if (!count && !offset)
            continue;
        if (!count || offset < code_size || (offset & 7) || offset > size ||
            count > (size - offset) / SUBSCRIBER_SIZE)
            return false;
        for (unsigned i = 0; i < count; ++i) {
            const uint8_t *row = image + offset + i * SUBSCRIBER_SIZE;
            uint64_t handler = little64(row);
            uint64_t counter = little64(row + 8);
            if ((handler & 3) || !in_image(handler, base, code_size, 4) ||
                (counter & 3) || counter < base + code_size ||
                !in_image(counter, base, size, 4) ||
                !in_image(little64(row + 16), base, size, 1) ||
                little32(row + 24) != phase)
                return false;
        }
    }
    return true;
}

FM_Xe5FileResult FM_Xe5Bundle_fileCheck(const uint8_t *file, uint32_t length)
{
    if (length < HEADER_SIZE)
        return FM_XE5_FILE_HEADER;
    unsigned size = little32(file + 16);
    unsigned count = little32(file + 24);
    unsigned deferred = little32(file + DEFERRED_COUNT);
    unsigned zero_offset = little32(file + ZERO_OFFSET);
    unsigned zero_size = little32(file + ZERO_OFFSET + 4);
    if (little32(file) != 0x4d354558u || little32(file + 4) != 3 || !size ||
        zero_offset > size || zero_size > size - zero_offset ||
        count > FM_XE5_MAX_WORDS || deferred > FM_XE5_MAX_WORDS - count)
        return FM_XE5_FILE_HEADER;
    /* The header, the image without its zero run, the word table, nothing else. */
    unsigned stored = size - zero_size;
    unsigned table = (count + deferred) * WORD_SIZE;
    if (stored > length - HEADER_SIZE || length - HEADER_SIZE - stored != table)
        return FM_XE5_FILE_LENGTH;
    if (x70_crc32(file + HEADER_SIZE, stored) != little32(file + 20))
        return FM_XE5_FILE_IMAGE_CRC;
    if (x70_crc32_update(x70_crc32(file + INIT_OFFSET, HEADER_SIZE - INIT_OFFSET),
                         file + HEADER_SIZE + stored, table) != little32(file + 28))
        return FM_XE5_FILE_WORDS_CRC;
    return FM_XE5_FILE_OK;
}

static void load(FM_Xe5Status *status, FM_Xe5Workspace *workspace, const FM_Xe5Window *window,
                 const FM_Xe5Ops *ops, void *context, int fd)
{
    /* One sector, so that the image starts on a sector of the file. */
    uint8_t *header = workspace->bytes;
    uint8_t *table = workspace->bytes + FM_XE5_TABLE_OFFSET;

    status->step = FM_XE5_HEADER_READ;
    if (!read_exact(status, ops, context, fd, header, HEADER_SIZE))
        goto close_failed;

    status->step = FM_XE5_HEADER;
    uint64_t address = little64(header + 8);
    unsigned size = little32(header + 16);
    unsigned count = little32(header + 24);
    unsigned deferred = little32(header + DEFERRED_COUNT);
    /* Image bytes [zero_offset, zero_offset + zero_size) are zero and not in the file. */
    unsigned zero_offset = little32(header + ZERO_OFFSET);
    unsigned zero_size = little32(header + ZERO_OFFSET + 4);
    /* The image lies in the window: from its first page, ending at or
     * below its end. */
    if (little32(header) != 0x4d354558u || little32(header + 4) != 3 ||
        address < window->first || address >= window->end ||
        (address & (FM_XE5_PAGE_SIZE - 1)) || !size || size > window->end - address ||
        zero_offset > size || zero_size > size - zero_offset ||
        count > FM_XE5_MAX_WORDS || deferred > FM_XE5_MAX_WORDS - count)
        goto close_failed;
    /* The trailing records are installed by UILIB consumers when mapped.
     * Validate and retain them for rollback, but never touch them at INIT. */
    unsigned total = count + deferred;
    const uint8_t *init = header + INIT_OFFSET;

    uintptr_t base = (uintptr_t)address;
    /* Stock's page-table pool: refused while its count is within the margin
     * of the image's first page. Nothing is read or written yet. */
    status->step = FM_XE5_PAGES;
    uint32_t first_page = first_pool_page(window, base, size);
    if (first_page != UINT32_MAX && ops->pages) {
        status->detail = ops->pages(context);
        if (FM_Xe5Bundle_near(status->detail, first_page, window->margin))
            goto close_failed;
    }
    unsigned page_bytes = (size + FM_XE5_PAGE_SIZE - 1) & ~(FM_XE5_PAGE_SIZE - 1);
    status->step = FM_XE5_DESTINATION;
    uint8_t *image = ops->zero_destination(context, base, page_bytes);
    if (!image)
        goto close_failed;

    /* The destination is all zero, so only the bytes around the zero run are read. */
    uint8_t *tail = image + zero_offset + zero_size;
    unsigned tail_size = size - zero_offset - zero_size;
    status->step = FM_XE5_IMAGE_READ;
    if (!read_exact(status, ops, context, fd, image, zero_offset) ||
        !read_exact(status, ops, context, fd, tail, tail_size))
        goto close_failed;
    /* Include the full sector padding in the CRC before the table reuses it.
     * The fields needed by INIT and rollback remain in the first 128 bytes. */
    uint32_t header_crc = x70_crc32(init, HEADER_SIZE - INIT_OFFSET);
    status->step = FM_XE5_WORDS_READ;
    if (!read_exact(status, ops, context, fd, table, total * WORD_SIZE))
        goto close_failed;
    status->step = FM_XE5_FILE_END;
    uint8_t extra;
    unsigned done = 0;
    status->detail = (uint32_t)ops->read(context, fd, 1, &extra, &done);
    if (status->detail || done)
        goto close_failed;

    status->step = FM_XE5_CLOSE;
    status->detail = (uint32_t)ops->close(context, fd);
    if (status->detail)
        return;

    status->step = FM_XE5_IMAGE_CRC;
    if (x70_crc32_update(x70_crc32(image, zero_offset), tail, tail_size) !=
        little32(header + 20))
        return;
    status->step = FM_XE5_WORDS_CRC;
    if (x70_crc32_update(header_crc, table, total * WORD_SIZE) != little32(header + 28))
        return;

    status->step = FM_XE5_INIT_FORMAT;
    if (!ops->run_init || !valid_init(init, image, base, size))
        return;

    status->step = FM_XE5_WORD_FORMAT;
    for (unsigned i = 0; i < total; ++i) {
        FM_Xe5Word word = decode_word(table + i * WORD_SIZE);
        status->detail = i;
        if (!valid_word(table, i, &word, base, size))
            return;
    }

    ops->sync_code(context, base, size);
    status->step = FM_XE5_STOCK_WORD;
    for (unsigned i = 0; i < count; ++i) {
        FM_Xe5Word word = decode_word(table + i * WORD_SIZE);
        status->detail = i;
        if (!ops->matches(context, &word))
            return;
    }
    status->step = FM_XE5_APPLY;
    for (unsigned i = 0; i < count; ++i) {
        FM_Xe5Word word = decode_word(table + i * WORD_SIZE);
        status->detail = i;
        if (!ops->apply(context, &word)) {
            for (unsigned undo = i + 1; undo > 0; --undo) {
                FM_Xe5Word previous = decode_word(table + (undo - 1) * WORD_SIZE);
                ops->restore(context, &previous);
            }
            return;
        }
    }
    status->detail = ops->run_init(context, base + little32(init));
    status->step = FM_XE5_INSTALLED;
    return;

close_failed:
    ops->close(context, fd);
}

static void put_back(FM_Xe5Status *status, FM_Xe5Guard *guard, const FM_Xe5Workspace *workspace,
                     const FM_Xe5Ops *ops, void *context, uint32_t count, uint32_t now)
{
    unsigned words = little32(workspace->bytes + 24) + little32(workspace->bytes + DEFERRED_COUNT);
    for (unsigned i = words; i > 0; --i) {
        FM_Xe5Word word = decode_word(workspace->bytes + FM_XE5_TABLE_OFFSET + (i - 1) * WORD_SIZE);
        ops->restore(context, &word);
    }
    guard->done_count = count;
    guard->done_tick = now;
    guard->state = FM_XE5_GUARD_RETREATED;
    status->step = FM_XE5_RETREATED;
    status->detail = count;
}

void FM_Xe5Bundle_watch(FM_Xe5Status *status, FM_Xe5Guard *guard, const FM_Xe5Workspace *workspace,
                        const FM_Xe5Window *window, const FM_Xe5Ops *ops, void *context,
                        uint32_t now)
{
    const uint8_t *header = workspace->bytes;
    uintptr_t base = (uintptr_t)little64(header + 8);
    if (guard->state == FM_XE5_GUARD_RETREATED || !ops->pages)
        return;
    if (guard->state == FM_XE5_GUARD_OFF) {
        if (status->step != FM_XE5_INSTALLED)
            return;
        uint32_t first = first_pool_page(window, base, little32(header + 16));
        if (first == UINT32_MAX)
            return;
        guard->first_page = first;
        guard->soft = first > window->margin ? first - window->margin : 0;
        guard->hard = first > window->margin / 2 ? first - window->margin / 2 : 0;
        guard->state = FM_XE5_GUARD_WATCHING;
    }

    uint32_t count = ops->pages(context);
    if (guard->polls && count > guard->last && count - guard->last > guard->max_step)
        guard->max_step = count - guard->last;
    ++guard->polls;
    guard->last = count;
    if (count > guard->peak)
        guard->peak = count;
    if (count < guard->soft)
        return;

    if (guard->state == FM_XE5_GUARD_WATCHING) {
        guard->state = FM_XE5_GUARD_DRAINING;
        guard->start_count = count;
        guard->start_tick = now;
    }
    unsigned ready = little32(header + FM_XE5_READY_OFFSET);
    if (count >= guard->hard) {
        guard->forced = ready && ops->drain ? 1u : 0u;
    } else if (ready && ops->drain) {
        ++guard->drains;
        if (!ops->drain(context, base + ready))
            return;
    }
    put_back(status, guard, workspace, ops, context, count, now);
}

static bool inputs_hold(uint32_t uilib_ready, uint32_t mount_kind, uint32_t media_state)
{
    return uilib_ready == 1 && mount_kind != UINT32_MAX && media_state == 4;
}

bool FM_Xe5Bundle_due(FM_Xe5Times *times, uint32_t uilib_ready, uint32_t mount_kind,
                      uint32_t media_state, uint32_t now, uint32_t delay)
{
    if (!inputs_hold(uilib_ready, mount_kind, media_state))
        return false;
    if (!times->held) {
        times->held = 1;
        times->held_tick = now;
    }
    return now - times->held_tick >= delay;
}

void FM_Xe5Bundle_try(FM_Xe5Status *status, FM_Xe5Workspace *workspace, const FM_Xe5Window *window,
                     uint32_t uilib_ready, uint32_t mount_kind, uint32_t media_state,
                     const FM_Xe5Ops *ops, void *context)
{
    if (status->attempted || !inputs_hold(uilib_ready, mount_kind, media_state))
        return;

    status->attempted = 1;
    status->step = FM_XE5_OPEN;
    int fd;
    status->detail = (uint32_t)ops->open(context, &fd);
    if (!status->detail)
        load(status, workspace, window, ops, context, fd);
}
