#include "fm_custom_extra_records.h"
#include "fm_json.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static struct FM_CustomExtraDocument document, pending, decoded;
static struct FM_CustomExtraStage stage;

static void write_le(unsigned char *p, uint32_t word)
{
    for (unsigned int i = 0; i < 4; ++i) p[i] = (unsigned char)(word >> (8 * i));
}

static void legacy(void)
{
    const uint32_t unknown = UINT32_C(0xfe001128);
    unsigned char bytes[8 + FM_CUSTOM_EXTRA_BANKS * 2 * 8] = {'C', 'S', 'X', '1'};
    write_le(bytes + 8, 17);
    write_le(bytes + 12, 42);
    write_le(bytes + 16, unknown);
    write_le(bytes + 20, UINT32_MAX);
    uint32_t checksum = UINT32_C(0x811c9dc5);
    for (size_t i = 8; i < sizeof bytes; ++i)
        checksum = ((checksum << 5) | (checksum >> 27)) ^ bytes[i];
    write_le(bytes + 4, checksum);
    assert(!FM_CustomExtraImport(bytes, sizeof bytes - 1, &document));
    assert(FM_CustomExtraImport(bytes, sizeof bytes, &document));
    assert(document.imported);
    assert(document.banks[0].count == 2);
    assert(FM_CustomExtraFind(&document.banks[0], unknown)->value == -1);
    assert(!FM_CustomExtraMatches(FM_CustomExtraFind(&document.banks[0], unknown), 1));
    assert(!FM_CustomExtraMatches(FM_CustomExtraFind(&document.banks[0], unknown), 0));
    assert(FM_CustomExtraPut(&pending.banks[0], (struct FM_CustomExtraRecord){17, 70, 0}));
    assert(FM_CustomExtraOverlay(&document, &pending));
    assert(FM_CustomExtraFind(&document.banks[0], 17)->value == 70);
    assert(FM_CustomExtraFind(&document.banks[0], unknown)->value == -1);
}

static void saves(void)
{
    struct FM_CustomExtraBank live = {0};
    assert(FM_CustomExtraPut(&live, (struct FM_CustomExtraRecord){17, 123, 0}));
    FM_CustomExtraStage(&stage, 1, 0, &live);
    assert(FM_CustomExtraPut(&live, (struct FM_CustomExtraRecord){17, 124, 0}));
    assert(!FM_CustomExtraFinish(&stage, 1, FM_CUSTOM_SLOT_NATIVE_FAILED, 0, &document, &pending));
    assert(FM_CustomExtraFind(&document.banks[0], 17)->value == 70);
    FM_CustomExtraStage(&stage, 2, 0, &live);
    assert(!FM_CustomExtraFinish(&stage, 1, FM_CUSTOM_SLOT_NATIVE_DONE, 8, &document, &pending));
    assert(!FM_CustomExtraFinish(&stage, 2, FM_CUSTOM_SLOT_NATIVE_INDETERMINATE, 8, &document, &pending));
    assert(FM_CustomExtraFind(&document.banks[0], 17)->value == 70);
    FM_CustomExtraStage(&stage, 3, 0, &live);
    assert(FM_CustomExtraPut(&live, (struct FM_CustomExtraRecord){17, 333, 0}));
    assert(FM_CustomExtraFinish(&stage, 3, FM_CUSTOM_SLOT_NATIVE_DONE, 9, &document, &pending));
    const struct FM_CustomExtraRecord *saved = FM_CustomExtraFind(&document.banks[0], 17);
    assert(saved->value == 124 && FM_CustomExtraMatches(saved, 9));
    assert(!FM_CustomExtraMatches(saved, 8) && !FM_CustomExtraMatches(saved, 0));
    const uint32_t unknown = UINT32_C(0xfe001128);
    assert(!FM_CustomExtraMatches(FM_CustomExtraFind(&document.banks[0], unknown), 9));
    assert(!FM_CustomExtraAssociate(&document.banks[0], &pending.banks[0], unknown, 0, 0));
    assert(!FM_CustomExtraAssociate(&document.banks[0], &pending.banks[0], unknown, 9, 8));
    assert(FM_CustomExtraAssociate(&document.banks[0], &pending.banks[0], unknown, 9, 9));
    assert(FM_CustomExtraMatches(FM_CustomExtraFind(&document.banks[0], unknown), 9));
}

static void round_trip(void)
{
    char text[256];
    assert(FM_CustomExtraPut(&document.banks[3], (struct FM_CustomExtraRecord){UINT32_MAX, INT32_MIN, UINT64_MAX}));
    struct x70_json_writer writer = X70_JSON_WRITER(text, sizeof text);
    assert(FM_CustomExtraEncode(&document, &writer) == 0);
    const int length = x70_json_finish(&writer);
    assert(length > 0 && FM_CustomExtraDecode(text, length, &decoded) == 0);
    assert(decoded.imported && decoded.banks[0].count == document.banks[0].count);
    const struct FM_CustomExtraRecord *last = FM_CustomExtraFind(&decoded.banks[3], UINT32_MAX);
    assert(last && last->value == INT32_MIN && last->stamp == UINT64_MAX);
    const char invalid[] = "{\"legacy\":1,\"records\":[[0,5,1,0],[0,5,2,0]]}";
    assert(FM_CustomExtraDecode(invalid, (int)strlen(invalid), &decoded) < 0);
}

/* A bank holds FM_CUSTOM_EXTRA_RECORD_LIMIT records; the next put fails, and a document with one more in a bank is refused. */
static void limit(void)
{
    static struct FM_CustomExtraDocument full;
    static char text[8192];
    memset(&full, 0, sizeof full);
    for (uint32_t hash = 1; hash <= FM_CUSTOM_EXTRA_RECORD_LIMIT; ++hash)
        assert(FM_CustomExtraPut(&full.banks[2], (struct FM_CustomExtraRecord){hash, 1, 0}));
    assert(!FM_CustomExtraPut(&full.banks[2], (struct FM_CustomExtraRecord){FM_CUSTOM_EXTRA_RECORD_LIMIT + 1, 1, 0}));
    assert(FM_CustomExtraPut(&full.banks[2], (struct FM_CustomExtraRecord){3, 9, 0}));   /* an existing key still updates */
    for (unsigned int rows = FM_CUSTOM_EXTRA_RECORD_LIMIT; rows <= FM_CUSTOM_EXTRA_RECORD_LIMIT + 1; ++rows) {
        size_t at = (size_t)snprintf(text, sizeof text, "{\"legacy\":0,\"records\":[");
        for (unsigned int i = 1; i <= rows; ++i)
            at += (size_t)snprintf(text + at, sizeof text - at, "%s[2,%u,1,0]", i > 1 ? "," : "", i);
        at += (size_t)snprintf(text + at, sizeof text - at, "]}");
        const int status = FM_CustomExtraDecode(text, (int)at, &decoded);
        assert(rows == FM_CUSTOM_EXTRA_RECORD_LIMIT ? status == 0 : status == -22);
    }
}

int main(void)
{
    limit();
    legacy();
    saves();
    round_trip();
    return 0;
}
