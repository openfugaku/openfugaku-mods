/* The published LUT catalog: entries, generation, input overrides applied. */
#include <string.h>
#include "x70mod.h"
#include "internal.h"

X70_SHARED struct lut_entry lut_catalog_entries[LUT_CATALOG_CAPACITY];
X70_SHARED struct lut_catalog_published lut_catalog_published = {0, 0, LUT_CATALOG_LOADING, 0, 0, 0, 0, 0, 0};
X70_SHARED static unsigned int staged_count;
#define entries lut_catalog_entries
#define published lut_catalog_published.count
#define generation lut_catalog_published.generation
#define catalog_state lut_catalog_published.state

void FM_LutCatalog_begin(void)
{
    lut_catalog_published.entries_address = (unsigned int)(unsigned long)lut_catalog_entries;
    staged_count = 0;
    published = 0;
    catalog_state = LUT_CATALOG_LOADING;
    __sync_synchronize();
    generation += 1;
}

struct lut_entry *FM_LutCatalog_stage(void)
{
    if (staged_count >= LUT_CATALOG_CAPACITY)
        return 0;
    return &entries[staged_count++];
}

unsigned int FM_LutCatalog_staged(void)
{
    return staged_count;
}

/* Insertion sort by the catalog order (names.c). */
static void sort_entries(unsigned int count)
{
    unsigned int i, j;
    static struct lut_entry swap;
    for (i = 1; i < count; ++i) {
        for (j = i; j > 0 && FM_Lut_compare(&entries[j], &entries[j - 1]) < 0; --j) {
            swap = entries[j];
            entries[j] = entries[j - 1];
            entries[j - 1] = swap;
        }
    }
}

void FM_LutCatalog_commit(unsigned int count, int card_ready)
{
    if (count > LUT_CATALOG_CAPACITY)
        count = LUT_CATALOG_CAPACITY;
    sort_entries(count);
    for (unsigned int first = 0; first < count;) {
        unsigned int end = first + 1;
        while (end < count && FM_Lut_same_text(entries[first].group, entries[end].group))
            ++end;
        FM_Lut_unique_shorts(entries + first, end - first);
        first = end;
    }
    {
        unsigned int i;
        for (i = 0; i < count; ++i)
            FM_LutCatalog_fingerprint(i);
    }
    staged_count = count;
    __sync_synchronize();
    published = count;
    catalog_state = card_ready ? LUT_CATALOG_READY : LUT_CATALOG_NO_CARD;
    __sync_synchronize();
    generation += 1;
}

void FM_LutCatalog_unavailable(void)
{
    if (catalog_state == LUT_CATALOG_NO_CARD && !published)
        return;
    staged_count = 0;
    published = 0;
    catalog_state = LUT_CATALOG_NO_CARD;
    __sync_synchronize();
    generation += 1;
}

enum lut_catalog_state lut_catalog_state(void)
{
    return (enum lut_catalog_state)catalog_state;
}

unsigned int lut_catalog_generation(void)
{
    return generation;
}

unsigned int lut_catalog_count(void)
{
    return published;
}

const struct lut_entry *lut_catalog_entry(unsigned int index)
{
    return index < published ? &entries[index] : 0;
}

int lut_catalog_find(const char *path)
{
    unsigned int i;
    if (!path || !path[0])
        return -1;
    for (i = 0; i < published; ++i)
        if (FM_Lut_same_text(entries[i].path, path))
            return (int)i;
    return -1;
}

unsigned int FM_LutCatalog_fingerprint(unsigned int index)
{
    unsigned int hash = 2166136261u, b;
    for (b = 0; b < sizeof entries[index]; ++b)
        hash = (hash ^ ((const unsigned char *)&entries[index])[b]) * 16777619u;
    lut_catalog_published.fingerprint[index] = hash;
    return hash;
}

/* Stored overrides decide the effective input of every published entry; a
 * .CUB-only entry becomes selectable-ready when its input is now known. */
void FM_Lut_inputs_changed(void)
{
    unsigned int i;
    int changed = 0;
    for (i = 0; i < published; ++i) {
        int override = FM_Lut_inputs_override(entries[i].path);
        unsigned char input = (unsigned char)(override > 0 ? override : entries[i].input_detected);
        if (entries[i].input == input)
            continue;
        entries[i].input = input;
        if (entries[i].status == LUT_NOT_PREPARED || entries[i].status == LUT_INPUT_NEEDED)
            entries[i].status = input ? LUT_NOT_PREPARED : LUT_INPUT_NEEDED;
        FM_LutCatalog_fingerprint(i);
        changed = 1;
    }
    if (changed) {
        __sync_synchronize();
        generation += 1;
    }
}

int lut_catalog_set_input(unsigned int index, enum lut_input input)
{
    if (index >= published || input > LUT_INPUT_REC709)
        return -1;
    if (FM_Lut_inputs_set(entries[index].path, (unsigned char)input))
        return -1;
    FM_Lut_inputs_changed();
    return 0;
}

void lut_catalog_rescan(void)
{
    FM_LutScan_rescan();
}
