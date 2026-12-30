#include "fm_custom_extra_records.h"
#include "fm_json.h"

#include <string.h>

/* The token workspace is parse scratch, 22.5 KB: on an SD card target it is a block of the
 * stock graphics pool's reservation (lib/memory), taken by the first decode, instead of static
 * storage. The settings start that decodes runs once the reservation exists; a decode that cannot
 * take it answers -16 like a busy workspace. */
#define TOKENS (8 + FM_CUSTOM_EXTRA_BANKS * FM_CUSTOM_EXTRA_RECORD_LIMIT * 5)
#ifdef A7_CARD_TARGET
#include "fm_graphics_pool.h"
static jsmntok_t *scratch_tokens;
static int tokens_ready(void)
{
    if (!scratch_tokens) scratch_tokens = FM_graphics_pool_data(TOKENS * sizeof *scratch_tokens);
    return scratch_tokens != NULL;
}
#else
static jsmntok_t scratch_tokens[TOKENS];
static int tokens_ready(void) { return 1; }
#endif

static bool unsigned_number(const struct x70_json *doc, int token, uint64_t *out)
{
    if (token >= doc->count || doc->tokens[token].type != JSMN_PRIMITIVE) return false;
    const jsmntok_t *t = &doc->tokens[token];
    const char *value = doc->text + t->start;
    return FM_JsonIntegerMagnitude(value, t->end - t->start, 0, out) == 0;
}

int FM_CustomExtraDecode(const char *text, int length, struct FM_CustomExtraDocument *out)
{
    memset(out, 0, sizeof *out);
    if (!text || !length) return 0;
    if (!tokens_ready()) return -16;
    struct x70_json doc;
    if (FM_JsonParse(&doc, text, length, scratch_tokens, TOKENS, NULL) < 0 || scratch_tokens[0].type != JSMN_OBJECT ||
        scratch_tokens[0].size != 2) return -22;
    const int legacy = x70_json_find(&doc, 0, "legacy");
    const int rows = x70_json_find(&doc, 0, "records");
    int imported;
    if (legacy < 0 || x70_json_integer(&doc, legacy, &imported) || (unsigned int)imported > 1 ||
        rows < 0 || scratch_tokens[rows].type != JSMN_ARRAY) return -22;
    const int end = x70_json_next(&doc, rows);
    for (int row = rows + 1; row < end; row = x70_json_next(&doc, row)) {
        uint64_t bank, hash, stamp;
        int value;
        if (scratch_tokens[row].type != JSMN_ARRAY || scratch_tokens[row].size != 4 ||
            !unsigned_number(&doc, row + 1, &bank) || bank >= FM_CUSTOM_EXTRA_BANKS ||
            !unsigned_number(&doc, row + 2, &hash) || !hash || hash > UINT32_MAX ||
            x70_json_integer(&doc, row + 3, &value) || !unsigned_number(&doc, row + 4, &stamp) ||
            FM_CustomExtraFind(&out->banks[bank], (uint32_t)hash) ||
            !FM_CustomExtraPut(&out->banks[bank], (struct FM_CustomExtraRecord){(uint32_t)hash, value, stamp})) return -22;
    }
    out->imported = imported;
    return 0;
}

int FM_CustomExtraEncode(const struct FM_CustomExtraDocument *state, struct x70_json_writer *writer)
{
    x70_json_text(writer, "{\"legacy\":");
    x70_json_int(writer, state->imported);
    x70_json_text(writer, ",\"records\":[");
    bool comma = false;
    for (unsigned int bank = 0; bank < FM_CUSTOM_EXTRA_BANKS; ++bank) {
        const struct FM_CustomExtraBank *values = &state->banks[bank];
        for (unsigned int i = 0; i < values->count; ++i) {
            const struct FM_CustomExtraRecord *record = &values->records[i];
            x70_json_text(writer, comma ? ",[" : "[");
            x70_json_int(writer, bank);
            x70_json_text(writer, ",");
            x70_json_uint64(writer, record->hash);
            x70_json_text(writer, ",");
            x70_json_int(writer, record->value);
            x70_json_text(writer, ",");
            x70_json_uint64(writer, record->stamp);
            x70_json_text(writer, "]");
            comma = true;
        }
    }
    x70_json_text(writer, "]}");
    return writer->error;
}
