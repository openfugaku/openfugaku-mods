#include "x70_record_plane_pool.h"

struct fixture_entry {
    unsigned int group, address, bytes, slot;
    int enabled, used;
};

static struct fixture_entry entries[93];
unsigned int fixture_reserve_calls, fixture_release_calls, fixture_check_calls;
unsigned int fixture_peak_owned, fixture_external_owned;
unsigned int fixture_release_log[93], fixture_batch_group[4], fixture_batch_count[4];
unsigned int fixture_batch_total, fixture_fail_release_address;
int fixture_check_status;

static unsigned int owned_count(void)
{
    unsigned int i, count = 0;
    for (i = 0; i < 93; ++i) if (entries[i].used) ++count;
    return count;
}

unsigned int plane_pool_fixture_owned_count(void)
{
    return owned_count();
}

void plane_pool_fixture_reset(unsigned int whole_mask, unsigned int jpeg_count)
{
    unsigned int i, index = 0;
    fixture_reserve_calls = fixture_release_calls = fixture_check_calls = 0;
    fixture_peak_owned = fixture_external_owned = fixture_batch_total = 0;
    fixture_fail_release_address = 0;
    fixture_check_status = 0;
    for (i = 0; i < 5; ++i) {
        unsigned int group = i < 2 ? 21 : (i == 2 ? 26 : 27);
        unsigned int slot = i < 2 ? i : (i == 2 ? 0 : i - 3);
        unsigned int maskbit = i;
        unsigned int bytes = group == 21 ? 33007104u :
            (group == 26 ? 32274432u : 31961088u);
        unsigned int address = group == 21 ? (slot ? 0x0a000000u : 0x08000000u) :
            (group == 26 ? 0x0c000000u : (slot ? 0x10000000u : 0x0e000000u));
        entries[index++] = (struct fixture_entry){group, address, bytes, slot,
            (whole_mask & (1u << maskbit)) != 0, 0};
    }
    for (i = 0; i < 88; ++i) {
        entries[index++] = (struct fixture_entry){34, 0x12000000u + i * 2466592u,
            2466592u, i, i < jpeg_count, 0};
    }
}

void plane_pool_fixture_fail_release(unsigned int address)
{
    fixture_fail_release_address = address;
}

void plane_pool_fixture_set_check_status(int status)
{
    fixture_check_status = status;
}

void plane_pool_fixture_claim_external_jpeg(unsigned int slot)
{
    if (slot >= 88) return;
    entries[5 + slot].enabled = 1;
    entries[5 + slot].used = 1;
    fixture_external_owned = 1;
}

int x70_record_memory_reserve(unsigned int group,
    const struct x70_record_memory_limits *limits, struct x70_record_memory *output)
{
    unsigned int i, canonical;
    ++fixture_reserve_calls;
    if (!limits || !output || output->code) return -1;
    for (i = 0; i < 93; ++i) {
        struct fixture_entry *entry = &entries[i];
        if (entry->group != group || !entry->enabled || entry->used) continue;
        canonical = entry->address;
        if (canonical < limits->minimum || canonical + entry->bytes > limits->maximum) continue;
        entry->used = 1;
        output->code = (short)(entry->slot + 1);
        output->group = group;
        output->entry = entry;
        output->selected = 0;
        output->address = canonical | 0x40000000u;
        output->bytes = entry->bytes;
        if (owned_count() > fixture_peak_owned) fixture_peak_owned = owned_count();
        return 0;
    }
    return group == 21 || group == 26 || group == 27 ? 2 : 1;
}

int x70_record_memory_release(struct x70_record_memory *memory)
{
    unsigned int i;
    ++fixture_release_calls;
    if (!memory || !memory->code) return -1;
    if (fixture_fail_release_address &&
        (memory->address & 0x3fffffffu) == fixture_fail_release_address) {
        fixture_fail_release_address = 0;
        return -77;
    }
    for (i = 0; i < 93; ++i) {
        struct fixture_entry *entry = &entries[i];
        if (!entry->used || entry->group != memory->group || entry->slot + 1 != (unsigned short)memory->code ||
            entry->address != (memory->address & 0x3fffffffu)) continue;
        entry->used = 0;
        fixture_release_log[fixture_release_calls - 1] = entry->address;
        return 0;
    }
    return -5;
}

int x70_record_memory_check_many(const struct x70_record_memory *memory, unsigned int count)
{
    unsigned int i, slot = fixture_batch_total;
    ++fixture_check_calls;
    if (!memory || !count || slot >= 4) return -1;
    fixture_batch_group[slot] = memory[0].group;
    fixture_batch_count[slot] = count;
    ++fixture_batch_total;
    for (i = 0; i < count; ++i) {
        unsigned int j;
        int found = 0;
        for (j = 0; j < 93; ++j) {
            if (entries[j].used && entries[j].group == memory[i].group &&
                entries[j].slot + 1 == (unsigned short)memory[i].code &&
                entries[j].address == (memory[i].address & 0x3fffffffu)) found = 1;
        }
        if (!found) return -5;
    }
    return fixture_check_status;
}
