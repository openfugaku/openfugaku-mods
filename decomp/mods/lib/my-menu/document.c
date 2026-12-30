#include "fm_my_menu_document.h"
#include "internal.h"
#include <string.h>

_Static_assert(FM_MY_MENU_PROFILES > 0 && FM_MY_MENU_ENTRIES > 1 &&
               FM_MY_MENU_ENTRIES <= 255 && FM_MY_MENU_PROFILES * FM_MY_MENU_ENTRIES < 65535,
               "entry counts and unique row handles must fit");

static bool known_key(const struct x70_json *doc, int key, const char *const *known)
{
    const jsmntok_t *token = &doc->tokens[key];
    for (; *known; ++known)
        if (FM_JsonStringEquals(doc->text + token->start, token->end - token->start, *known))
            return true;
    return false;
}

/* Assemble unknown members into one raw string. If the unused pool tail
 * cannot hold it, compare in place so interning still works at capacity. */
static bool raw_members(const struct x70_json *doc, int object, const char *const *known,
                        char *out, const char *match, unsigned int capacity,
                        unsigned int *bytes, unsigned int *tokens)
{
    unsigned int length = 0, count = 0;
    int end = x70_json_next(doc, object);
    for (int key = object + 1; key < end;) {
        int value = key + 1;
        int next = x70_json_next(doc, value);
        if (!known_key(doc, key, known)) {
            const jsmntok_t *k = &doc->tokens[key], *v = &doc->tokens[value];
            const char *member = doc->text + k->start - 1;
            unsigned int size = v->end - k->start + 1 + (v->type == JSMN_STRING);
            if (size + (length != 0) >= capacity - length) return false;
            if (length) {
                if (match && match[length] != ',') return false;
                if (out) out[length] = ',';
                ++length;
            }
            if (match && memcmp(match + length, member, size)) return false;
            if (out) memcpy(out + length, member, size);
            length += size;
            count += next - key;
        }
        key = next;
    }
    if (match && match[length]) return false;
    if (out) out[length] = 0;
    *bytes = length;
    *tokens = count;
    return true;
}

static int extensions(struct FM_MyMenu *menu, const struct x70_json *doc,
                      int object, const char *const *known, uint16_t *offset,
                      unsigned int *remaining)
{
    unsigned int start = menu->header.pool_used, bytes, tokens;
    if (raw_members(doc, object, known, NULL, NULL, UINT16_MAX, &bytes, &tokens)) {
        if (!bytes) return 0;
        if (tokens > *remaining) return -27;
        *remaining -= tokens;
        if (bytes < sizeof(menu->pool) - start) {
            (void)raw_members(doc, object, known, menu->pool + start, NULL,
                              sizeof(menu->pool) - start, &bytes, &tokens);
            *offset = FM_MyMenu_internTail(menu, start + bytes + 1);
            return 0;
        }
        for (unsigned int i = 1; i < start;) {
            const char *stored = menu->pool + i;
            unsigned int size = strlen(stored);
            if (size == bytes && raw_members(doc, object, known, NULL, stored,
                                             size + 1, &bytes, &tokens)) {
                *offset = i;
                return 0;
            }
            i += size + 1;
        }
    }
    return -27;
}

static int read_text(const struct x70_json *doc, int object, const char *key,
                     char *out, int capacity)
{
    int token = x70_json_find(doc, object, key);
    if (token < 0 || doc->tokens[token].type != JSMN_STRING) return -22;
    int length = x70_json_string(doc, token, out, capacity);
    if (length < 0) return -27;
    if (!length || strlen(out) != (size_t)length) return -27;
    for (int i = 0; i < length; ++i)
        if ((unsigned char)out[i] < 32) return -27;
    return 0;
}

static int read_offset(struct FM_MyMenu *menu, const struct x70_json *doc,
                       int object, const char *key, uint16_t *offset, int capacity)
{
    char text[FM_MY_MENU_TEXT_SIZE];
    int result = read_text(doc, object, key, text, capacity);
    if (result < 0) return result;
    *offset = FM_MyMenu_intern(menu, text);
    return *offset ? 0 : -27;
}

static bool use_uid(const struct FM_MyMenu *menu, uint16_t uid)
{
    for (unsigned int i = 0; i < menu->header.count; ++i)
        if (FM_MyMenu_entryIndex(&menu->profiles[i], uid) >= 0) return false;
    return true;
}

static int read_entries(struct FM_MyMenu *menu, struct FM_MyMenuProfile *profile,
                        const struct x70_json *doc, int array, unsigned int *remaining)
{
    static const char *const known[] = {"uid", "ref", NULL};
    if (array < 0 || doc->tokens[array].type != JSMN_ARRAY) return -22;
    for (int i = array + 1; i < x70_json_next(doc, array); i = x70_json_next(doc, i)) {
        if (profile->count == FM_MY_MENU_ENTRIES) return -27;
        if (doc->tokens[i].type != JSMN_OBJECT) return -22;
        int uid;
        int token = x70_json_find(doc, i, "uid");
        if (token < 0 || x70_json_integer(doc, token, &uid) || uid < 1 || uid > 65535)
            return -22;
        if (!use_uid(menu, (uint16_t)uid)) return -22;

        struct FM_MyMenuEntry *entry = &profile->entries[profile->count];
        int result = read_offset(menu, doc, i, "ref", &entry->reference, FM_MY_MENU_TEXT_SIZE);
        if (result < 0) return result;
        result = extensions(menu, doc, i, known, &entry->extra, remaining);
        if (result < 0) return result;
        entry->uid = (uint16_t)uid;
        ++profile->count;
    }
    return 0;
}

static int read_profiles(struct FM_MyMenu *menu, const struct x70_json *doc, int array, unsigned int *remaining)
{
    static const char *const known[] = {"id", "name", "icon", "entries", NULL};
    if (array < 0 || doc->tokens[array].type != JSMN_ARRAY) return -22;
    for (int i = array + 1; i < x70_json_next(doc, array); i = x70_json_next(doc, i)) {
        if (menu->header.count == FM_MY_MENU_PROFILES) return -27;
        if (doc->tokens[i].type != JSMN_OBJECT) return -22;
        struct FM_MyMenuProfile *profile = &menu->profiles[menu->header.count];
        int result = read_offset(menu, doc, i, "id", &profile->id, FM_MY_MENU_KEY_SIZE);
        if (result < 0) return result;
        for (unsigned int j = 0; j < menu->header.count; ++j)
            if (profile->id == menu->profiles[j].id) return -22;
        result = read_offset(menu, doc, i, "name", &profile->name, FM_MY_MENU_KEY_SIZE);
        if (result < 0) return result;
        result = read_offset(menu, doc, i, "icon", &profile->icon, FM_MY_MENU_KEY_SIZE);
        if (result < 0) return result;
        result = extensions(menu, doc, i, known, &profile->extra, remaining);
        if (result < 0) return result;
        ++menu->header.count;
        result = read_entries(menu, profile, doc, x70_json_find(doc, i, "entries"), remaining);
        if (result < 0) return result;
    }
    return menu->header.count ? 0 : -22;
}

int FM_MyMenu_decode(struct FM_MyMenu *menu, jsmntok_t *tokens, const char *text, int length)
{
    static const char *const root_known[] = {"my_menu", NULL};
    static const char *const menu_known[] = {"version", "active", "pin_dots", "pin_shortcut", "open_to", "profiles",
                                              NULL};
    if (length < 0 || length >= FM_MY_MENU_DOCUMENT_SIZE - 1) return -27;
    struct x70_json doc;
    int parsed = FM_JsonParse(&doc, text, length, tokens, FM_MY_MENU_TOKENS, NULL);
    if (parsed < 0) return doc.count == JSMN_ERROR_NOMEM ? -27 : -22;
    if (!doc.count || doc.tokens[0].type != JSMN_OBJECT) return -22;

    int body = x70_json_find(&doc, 0, "my_menu");
    if (body < 0) FM_MyMenu_defaults(menu);
    else {
        memset(menu, 0, sizeof(*menu));
        menu->header.pool_used = 1;
        menu->header.next_uid = 1;
    }
    unsigned int remaining = FM_MY_MENU_EXTRA_TOKENS;
    int result = extensions(menu, &doc, 0, root_known, &menu->header.root_extra, &remaining);
    if (result < 0) return result;
    if (body < 0) return FM_MyMenu_documentFits(menu) ? 0 : -27;
    if (doc.tokens[body].type != JSMN_OBJECT) return -22;

    int version;
    int token = x70_json_find(&doc, body, "version");
    if (token < 0 || x70_json_integer(&doc, token, &version)) return -22;
    if (version != FM_MY_MENU_VERSION) return -27;
    char active[FM_MY_MENU_KEY_SIZE];
    result = read_text(&doc, body, "active", active, sizeof(active));
    if (result < 0) return result;
    result = read_offset(menu, &doc, body, "pin_shortcut", &menu->header.pin_shortcut, FM_MY_MENU_KEY_SIZE);
    if (result < 0) return result;
    /* Documents written before the setting existed open at the last position. */
    if (x70_json_find(&doc, body, "open_to") < 0)
        menu->header.open_to = FM_MyMenu_intern(menu, FM_MY_MENU_OPEN_LAST);
    else
        result = read_offset(menu, &doc, body, "open_to", &menu->header.open_to, FM_MY_MENU_KEY_SIZE);
    if (result < 0 || !menu->header.open_to) return result < 0 ? result : -27;
    token = x70_json_find(&doc, body, "pin_dots");
    if (token < 0 || doc.tokens[token].type != JSMN_PRIMITIVE) return -22;
    const char *literal = text + doc.tokens[token].start;
    int size = doc.tokens[token].end - doc.tokens[token].start;
    if (FM_JsonIsLiteral(literal, size, "true")) menu->header.pin_dots = true;
    else if (FM_JsonIsLiteral(literal, size, "false")) menu->header.pin_dots = false;
    else return -22;

    result = extensions(menu, &doc, body, menu_known, &menu->header.extra, &remaining);
    if (result < 0) return result;
    result = read_profiles(menu, &doc, x70_json_find(&doc, body, "profiles"), &remaining);
    if (result < 0) return result;
    if (FM_MyMenu_setActive(menu, active) == FM_MY_MENU_INVALID) return -22;
    return FM_MyMenu_documentFits(menu) ? 0 : -27;
}

static void emit_extensions(const struct FM_MyMenu *menu, struct x70_json_writer *w, uint16_t offset)
{
    if (!offset) return;
    x70_json_text(w, ",");
    x70_json_text(w, FM_MyMenu_string(menu, offset));
}

int FM_MyMenu_encode(const struct FM_MyMenu *menu, struct x70_json_writer *w)
{
    x70_json_text(w, "{\"my_menu\":{\"version\":");
    x70_json_int(w, FM_MY_MENU_VERSION);
    x70_json_text(w, ",\"active\":");
    x70_json_quote(w, FM_MyMenu_string(menu, menu->profiles[menu->header.active].id), FM_MY_MENU_KEY_SIZE);
    x70_json_text(w, menu->header.pin_dots ? ",\"pin_dots\":true" : ",\"pin_dots\":false");
    x70_json_text(w, ",\"pin_shortcut\":");
    x70_json_quote(w, FM_MyMenu_string(menu, menu->header.pin_shortcut), FM_MY_MENU_KEY_SIZE);
    x70_json_text(w, ",\"open_to\":");
    x70_json_quote(w, FM_MyMenu_string(menu, menu->header.open_to), FM_MY_MENU_KEY_SIZE);
    x70_json_text(w, ",\"profiles\":[");
    for (unsigned int i = 0; i < menu->header.count; ++i) {
        const struct FM_MyMenuProfile *profile = &menu->profiles[i];
        if (i) x70_json_text(w, ",");
        x70_json_text(w, "{\"id\":");
        x70_json_quote(w, FM_MyMenu_string(menu, profile->id), FM_MY_MENU_KEY_SIZE);
        x70_json_text(w, ",\"name\":");
        x70_json_quote(w, FM_MyMenu_string(menu, profile->name), FM_MY_MENU_KEY_SIZE);
        x70_json_text(w, ",\"icon\":");
        x70_json_quote(w, FM_MyMenu_string(menu, profile->icon), FM_MY_MENU_KEY_SIZE);
        x70_json_text(w, ",\"entries\":[");
        for (unsigned int j = 0; j < profile->count; ++j) {
            const struct FM_MyMenuEntry *entry = &profile->entries[j];
            if (j) x70_json_text(w, ",");
            x70_json_text(w, "{\"uid\":");
            x70_json_int(w, entry->uid);
            x70_json_text(w, ",\"ref\":");
            x70_json_quote(w, FM_MyMenu_string(menu, entry->reference), FM_MY_MENU_TEXT_SIZE);
            emit_extensions(menu, w, entry->extra);
            x70_json_text(w, "}");
        }
        x70_json_text(w, "]");
        emit_extensions(menu, w, profile->extra);
        x70_json_text(w, "}");
    }
    x70_json_text(w, "]");
    emit_extensions(menu, w, menu->header.extra);
    x70_json_text(w, "}");
    emit_extensions(menu, w, menu->header.root_extra);
    x70_json_text(w, "}");
    return w->error ? -28 : 0;
}

bool FM_MyMenu_documentFits(const struct FM_MyMenu *menu)
{
    struct x70_json_writer writer = X70_JSON_WRITER(NULL, FM_MY_MENU_DOCUMENT_SIZE - 1);
    return FM_MyMenu_encode(menu, &writer) == 0;
}
