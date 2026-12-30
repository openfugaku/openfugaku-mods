#include "api.h"
#include "fm_block_write.h"
#include "fm_xp5_aspect_geometry.h"
#include "fm_xp5_aspect_tables.h"
#include "picture_shape_xp5_aspect_tables_target.generated.h"

enum {
    CROP_ROWS = 4,
    CROP_COLUMNS = 12,
    BUFFER_ROWS = 84,
    BUFFER_WORDS = 5, /* size row, format, aspect, two sizes */
    BUFFER_END = 0x14,
    TABLE_ENTRIES = 4 * FM_BLOCK_GROUP,
    SIZE_TABLE_ENTRIES = PICTURE_SHAPE_XP5_ASPECT_TABLES_IMAGE_SIZE_TABLE_COUNT,
    PAGE_BYTES = 4096,
};

_Static_assert(sizeof(struct FM_Xp5AspectSize) ==
               PICTURE_SHAPE_XP5_ASPECT_TABLES_IMAGE_SIZE_TABLE_WORDS * sizeof(uint32_t),
               "Unexpected stock IMAGE SIZE row layout");

volatile struct FM_Xp5AspectTableState FM_Xp5Aspect_tableState;

static struct FM_Xp5AspectSize *size_table(void)
{
    return (void *)(uintptr_t)PICTURE_SHAPE_XP5_ASPECT_TABLES_IMAGE_SIZE_TABLE;
}

static int added_aspect(unsigned int code)
{
    return code == FM_STOCK_ASPECT_65_24 || code == FM_STOCK_ASPECT_7_6;
}

const struct FM_Xp5AspectSize *FM_Xp5Aspect_sizeForKey(uint32_t key)
{
    const struct FM_Xp5AspectSize *table = size_table();
    for (unsigned int i = 0; i < SIZE_TABLE_ENTRIES; ++i)
        if (table[i].key == key && added_aspect(table[i].aspect))
            return &table[i];
    return 0;
}

const struct FM_Xp5AspectSize *FM_Xp5Aspect_baseSize(unsigned int size)
{
    const struct FM_Xp5AspectSize *table = size_table();
    for (unsigned int i = 0; i < SIZE_TABLE_ENTRIES; ++i)
        if (table[i].size == size && table[i].aspect == FM_STOCK_ASPECT_3_2 &&
            table[i].width && table[i].height)
            return &table[i];
    return 0;
}

/* The entries of the window a write opens (one window at a time, on the UI task). */
static struct fm_block_entry entries[TABLE_ENTRIES];

static int open_tables(struct fm_block_entry entries[TABLE_ENTRIES], unsigned int *count)
{
    const struct {
        const void *start;
        unsigned long bytes;
    } tables[] = {
        {still_crop_width, sizeof still_crop_width},
        {still_crop_width_alt, sizeof still_crop_width_alt},
        {still_crop_height, sizeof still_crop_height},
        {still_crop_height_alt, sizeof still_crop_height_alt},
        {still_buffer_sizes, sizeof still_buffer_sizes},
        {live_view_rect_lcd, sizeof live_view_rect_lcd},
        {live_view_rect_evf, sizeof live_view_rect_evf},
        {size_table(), SIZE_TABLE_ENTRIES * sizeof(struct FM_Xp5AspectSize)},
    };
    unsigned int found = 0;
    for (unsigned int i = 0; i < sizeof tables / sizeof tables[0]; ++i) {
        uintptr_t start = (uintptr_t)tables[i].start;
        for (uintptr_t page = start & ~(uintptr_t)(PAGE_BYTES - 1); page < start + tables[i].bytes;
             page += PAGE_BYTES) {
            struct fm_block_entry entry, group[FM_BLOCK_GROUP];
            unsigned int known = 0, members;
            if (fm_block_writable(page, 1))
                continue;
            int walk = fm_block_write_find(page, &entry);
            if (walk) {
                if (!FM_Xp5Aspect_tableState.no_entry++) {
                    FM_Xp5Aspect_tableState.page = (uint32_t)page;
                    FM_Xp5Aspect_tableState.walk = walk;
                }
                return 0;
            }
            members = fm_block_group(&entry, group);
            while (known < found && entries[known].descriptor != entry.descriptor)
                ++known;
            if (known < found)
                continue;
            if (found + members > TABLE_ENTRIES) {
                ++FM_Xp5Aspect_tableState.too_many;
                return 0;
            }
            for (unsigned int i = 0; i < members; ++i)
                entries[found++] = group[i];
        }
    }
    *count = found;
    if (fm_block_write_open(entries, found)) {
        ++FM_Xp5Aspect_tableState.no_write;
        return 0;
    }
    return 1;
}

/* Match the writer's stock base-row rule: only a nonzero width is required. */
static void write_size_table(struct FM_Xp5AspectSize *table)
{
    for (unsigned int i = 0; i < SIZE_TABLE_ENTRIES; ++i) {
        struct FM_Xp5AspectSize *row = &table[i];
        if (row->width || !added_aspect(row->aspect))
            continue;
        for (unsigned int j = 0; j < SIZE_TABLE_ENTRIES; ++j) {
            const struct FM_Xp5AspectSize *base = &table[j];
            if (base->size != row->size || base->aspect != FM_STOCK_ASPECT_3_2 || !base->width)
                continue;
            const uint32_t from[2] = {base->width, base->height};
            uint32_t size[2];
            FM_Xp5Aspect_crop(FM_Xp5Aspect_ratioForCode(row->aspect), from, size);
            row->width = size[0];
            row->height = size[1];
            break;
        }
    }
}

static void write_crop(const unsigned short ratio[2], unsigned int code,
                       uint32_t *widths, uint32_t *heights)
{
    for (unsigned int row = 0; row < CROP_ROWS; ++row) {
        unsigned int first = row * CROP_COLUMNS;
        const uint32_t base[2] = {widths[first + FM_STOCK_ASPECT_3_2],
                                  heights[first + FM_STOCK_ASPECT_3_2]};
        uint32_t size[2];
        if (!base[0] || !base[1])
            continue;
        FM_Xp5Aspect_crop(ratio, base, size);
        widths[first + code] = size[0];
        heights[first + code] = size[1];
    }
}

/* A code without sizes would allocate nothing for its pictures: give it those
 * of the stock aspect whose crop holds the whole of its own. */
static void write_buffers(unsigned int code, unsigned int from)
{
    for (unsigned int i = 0; i < BUFFER_ROWS; ++i) {
        uint32_t *row = still_buffer_sizes + i * BUFFER_WORDS;
        if (row[0] == BUFFER_END)
            return;
        if (row[2] != code)
            continue;
        for (unsigned int j = 0; j < BUFFER_ROWS; ++j) {
            const uint32_t *source = still_buffer_sizes + j * BUFFER_WORDS;
            if (source[0] == row[0] && source[1] == row[1] && source[2] == from) {
                row[3] = source[3];
                row[4] = source[4];
                break;
            }
        }
    }
}

static void write_aspect(const unsigned short ratio[2], unsigned int code)
{
    unsigned int from = FM_Xp5Aspect_enclosing(ratio);
    write_crop(ratio, code, still_crop_width, still_crop_height);
    write_crop(ratio, code, still_crop_width_alt, still_crop_height_alt);
    write_buffers(code, from);
    /* 7:6 has its own display records; the borrowed code takes the ratio's.
     * The offered codes' records have the same numbers as the codes. */
    if (code == FM_STOCK_ASPECT_65_24) {
        enum { RECORD_65_24 = 7 };
        FM_Xp5Aspect_view(ratio, live_view_rect_lcd + from * FM_STOCK_VIEW_WORDS,
                            live_view_rect_lcd + RECORD_65_24 * FM_STOCK_VIEW_WORDS);
        FM_Xp5Aspect_view(ratio, live_view_rect_evf + from * FM_STOCK_VIEW_WORDS,
                            live_view_rect_evf + RECORD_65_24 * FM_STOCK_VIEW_WORDS);
    }
}

/* Puts the tables of `ratio` under `code` before stock reads them; false
 * keeps stock's code (an unprepared code would take an empty picture). */
int FM_Xp5Aspect_prepare(const unsigned short ratio[2], unsigned int code)
{
    unsigned int count = 0;
    if (!open_tables(entries, &count))
        return 0;
    write_aspect(ratio, code);
    fm_block_write_close(entries, count);
    ++FM_Xp5Aspect_tableState.applied;
    return 1;
}

/* The two offered added ratios need sizes in stock's size table before a list
 * shows or steps to them. */
void FM_Xp5Aspect_fillSizes(void)
{
    unsigned int count = 0;
    if (!open_tables(entries, &count))
        return;
    write_size_table(size_table());
    fm_block_write_close(entries, count);
}
