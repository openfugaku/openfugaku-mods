#include "x70_visibility.h"
#include "fm_hidden_set.h"

int x70_visibility_bit(const struct x70_visibility *set, unsigned int key)
{
    return FM_hidden_index(set->keys, set->count, key);
}
int x70_visibility_hidden(const struct x70_visibility *set, unsigned int key)
{
    return FM_hidden_has(set->keys, set->count, set->hidden, key);
}
int x70_visibility_set_hidden(const struct x70_visibility *set, unsigned int key, int hidden)
{
    int bit = x70_visibility_bit(set, key);
    if (bit < 0 || (set->installed && !set->installed(key))) return -22;
    if (FM_hidden_update(set->hidden, bit, hidden,
                         hidden && set->shown && set->shown() <= 1) < 0) return -22;
    set->stored->listed = 1;
    set->publish();
    return 0;
}
int FM_VisibilityDecode(const struct x70_visibility *set, const char *text, int length,
                        FM_JsonReport report)
{
    struct x70_json json;
    unsigned int words = (set->count + 31) / 32;
    unsigned int fresh[X70_VISIBILITY_WORDS] = {0};
    struct x70_visibility_stored stored = {0};
    unsigned int k;
    int array, i, key;
    if (set->count > X70_VISIBILITY_MAX_KEYS) return -22;
    if (FM_JsonParse(&json, text, length, set->tokens, set->token_count, report) < 0 ||
        set->tokens[0].type != JSMN_OBJECT) return -22;
    array = x70_json_find(&json, 0, "hidden");
    if (set->tokens[0].size != (array < 0 ? 0 : 1)) return -22;
    if (array < 0) {
        for (k = 0; k < set->default_count; ++k) {
            int bit = x70_visibility_bit(set, set->defaults[k]);
            /* A profile can name a default that is absent from this build. */
            (void)FM_hidden_update(fresh, bit, 1, 0);
        }
    } else {
        if (set->tokens[array].type != JSMN_ARRAY) return -22;
        stored.listed = 1;
        for (i = array + 1; i < x70_json_next(&json, array); i = x70_json_next(&json, i)) {
            int bit;
            if (x70_json_integer(&json, i, &key) < 0 || key < 0) return -22;
            bit = x70_visibility_bit(set, (unsigned int)key);
            if (bit < 0 || (set->valid && !set->valid((unsigned int)key))) {
                for (k = 0; k < stored.kept_count; ++k) if (stored.kept[k] == key) return -22;
                if (key > 0xffff || stored.kept_count == X70_VISIBILITY_MAX_KEPT) return -22;
                stored.kept[stored.kept_count++] = (unsigned short)key;
                continue;
            }
            /* Each listed key must set a new bit. */
            if (FM_hidden_update(fresh, bit, 1, 0) != 1) return -22;
        }
    }
    /* Check the candidate before any reader can see it. An unloaded
     * item can still count when the owner considers it reachable. */
    if (set->reachable) {
        for (k = 0; k < set->count; ++k)
            if (!FM_hidden_bit(fresh, k) && set->reachable(set->keys[k])) break;
        if (k == set->count) return -22;
    }
    for (k = 0; k < words; ++k) set->hidden[k] = fresh[k];
    *set->stored = stored;
    set->publish();
    return 1;
}
int x70_visibility_encode(const struct x70_visibility *set, struct x70_json_writer *writer)
{
    unsigned int k, first = 1;
    if (!set->stored->listed) {
        x70_json_text(writer, "{}");
        return writer->error;
    }
    x70_json_text(writer, "{\"hidden\":[");
    for (k = 0; k < set->count; ++k) if (FM_hidden_bit(set->hidden, k)) {
        if (!first) x70_json_text(writer, ",");
        x70_json_int(writer, (int)set->keys[k]);
        first = 0;
    }
    for (k = 0; k < set->stored->kept_count; ++k) {
        if (!first) x70_json_text(writer, ",");
        x70_json_int(writer, set->stored->kept[k]);
        first = 0;
    }
    x70_json_text(writer, "]}");
    return writer->error;
}
