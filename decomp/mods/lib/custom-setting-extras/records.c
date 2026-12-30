#include "fm_custom_extra_records.h"

#include <string.h>

static int position(const struct FM_CustomExtraBank *bank, uint32_t hash)
{
    for (unsigned int i = 0; i < bank->count; ++i)
        if (bank->records[i].hash == hash) return (int)i;
    return -1;
}

const struct FM_CustomExtraRecord *FM_CustomExtraFind(const struct FM_CustomExtraBank *bank, uint32_t hash)
{
    const int index = position(bank, hash);
    return index < 0 ? NULL : &bank->records[index];
}

bool FM_CustomExtraPut(struct FM_CustomExtraBank *bank, struct FM_CustomExtraRecord record)
{
    if (!record.hash) return false;
    int index = position(bank, record.hash);
    if (index < 0) {
        if (bank->count == FM_CUSTOM_EXTRA_RECORD_LIMIT) return false;
        index = bank->count++;
    }
    bank->records[index] = record;
    return true;
}

static bool fits(const struct FM_CustomExtraBank *bank, const struct FM_CustomExtraBank *edits)
{
    unsigned int count = bank->count;
    for (unsigned int i = 0; i < edits->count; ++i)
        count += position(bank, edits->records[i].hash) < 0;
    return count <= FM_CUSTOM_EXTRA_RECORD_LIMIT;
}

static void overlay(struct FM_CustomExtraBank *bank, const struct FM_CustomExtraBank *edits)
{
    for (unsigned int i = 0; i < edits->count; ++i)
        (void)FM_CustomExtraPut(bank, edits->records[i]);
}

bool FM_CustomExtraOverlay(struct FM_CustomExtraDocument *destination, const struct FM_CustomExtraDocument *edits)
{
    for (unsigned int i = 0; i < FM_CUSTOM_EXTRA_BANKS; ++i)
        if (!fits(&destination->banks[i], &edits->banks[i])) return false;
    for (unsigned int i = 0; i < FM_CUSTOM_EXTRA_BANKS; ++i)
        overlay(&destination->banks[i], &edits->banks[i]);
    destination->imported |= edits->imported;
    return true;
}

void FM_CustomExtraStage(struct FM_CustomExtraStage *stage, FM_CustomSlotIdentity identity, FM_CustomSlotBank bank,
    const struct FM_CustomExtraBank *source)
{
    stage->identity = bank < FM_CUSTOM_EXTRA_BANKS ? identity : 0;
    stage->bank = bank;
    stage->snapshot = *source;
}

bool FM_CustomExtraFinish(struct FM_CustomExtraStage *stage, FM_CustomSlotIdentity identity, enum FM_CustomSlotNative native,
    FM_CustomSlotStamp stamp, struct FM_CustomExtraDocument *document, struct FM_CustomExtraDocument *edits)
{
    if (!identity || stage->identity != identity) return false;
    stage->identity = 0;
    if (native != FM_CUSTOM_SLOT_NATIVE_DONE) return false;
    struct FM_CustomExtraBank *bank = &document->banks[stage->bank];
    struct FM_CustomExtraBank *pending = &edits->banks[stage->bank];
    if (!fits(bank, &stage->snapshot) || !fits(pending, &stage->snapshot)) return false;
    for (unsigned int i = 0; i < stage->snapshot.count; ++i)
        stage->snapshot.records[i].stamp = stamp;
    overlay(bank, &stage->snapshot);
    overlay(pending, &stage->snapshot);
    return true;
}

bool FM_CustomExtraMatches(const struct FM_CustomExtraRecord *record, FM_CustomSlotStamp stamp)
{
    return stamp && record && record->stamp == stamp;
}

bool FM_CustomExtraAssociate(struct FM_CustomExtraBank *bank, struct FM_CustomExtraBank *edits,
    uint32_t hash, FM_CustomSlotStamp native, FM_CustomSlotStamp verified)
{
    const struct FM_CustomExtraRecord *record = FM_CustomExtraFind(bank, hash);
    if (!record || !native || native != verified) return false;
    struct FM_CustomExtraRecord associated = *record;
    associated.stamp = native;
    return FM_CustomExtraPut(edits, associated) && FM_CustomExtraPut(bank, associated);
}

static uint32_t little_word(const unsigned char *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

bool FM_CustomExtraImport(const void *bytes, size_t length, struct FM_CustomExtraDocument *out)
{
    const unsigned char *p = bytes;
    if (!p || length <= 8 || length > FM_CUSTOM_EXTRA_LEGACY_BYTES ||
        (length - 8) % (FM_CUSTOM_EXTRA_BANKS * 8) || memcmp(p, "CSX1", 4)) return false;
    uint32_t check = UINT32_C(2166136261);
    for (size_t i = 8; i < length; ++i)
        check = ((check << 5) | (check >> 27)) ^ p[i];
    if (check != little_word(p + 4)) return false;
    memset(out, 0, sizeof *out);
    const size_t count = (length - 8) / (FM_CUSTOM_EXTRA_BANKS * 8);
    p += 8;
    for (unsigned int bank = 0; bank < FM_CUSTOM_EXTRA_BANKS; ++bank) {
        for (size_t i = 0; i < count; ++i, p += 8) {
            const uint32_t hash = little_word(p);
            if (!hash) continue;
            if (FM_CustomExtraFind(&out->banks[bank], hash)) return false;
            (void)FM_CustomExtraPut(&out->banks[bank], (struct FM_CustomExtraRecord){
                .hash = hash, .value = (int32_t)little_word(p + 4),
            });
        }
    }
    out->imported = true;
    return true;
}
