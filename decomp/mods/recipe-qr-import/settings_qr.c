#include "settings_qr.h"
#include "fm_settings_patch.h"
#include "shape_aspect.h"
#include "x70_json.h"
#include "x70mod.h"
#include "screen.h"
#include "api.h"
#include <string.h>

/* Stock hostap's SHA-256. Its header (hostap/src/crypto/crypto.h) needs
 * hostap's own platform types. */
int sha256_vector(size_t count, const unsigned char *parts[], const size_t sizes[],
                  unsigned char *hash);

#define APPROVAL_COUNT 8
#define DIGEST_TEXT 65

static X70_SHARED struct FM_SettingsPatch patch;
static X70_SHARED struct FM_NativeSettingsStamp approval_stamp;
static X70_SHARED settings_screen_t candidate;
static X70_SHARED char scratch[FM_SETTINGS_PATCH_CAPACITY];
static X70_SHARED char digest[DIGEST_TEXT];
static X70_SHARED char approvals[APPROVAL_COUNT][DIGEST_TEXT];
static X70_SHARED char approval_buffer[600];
static X70_SHARED unsigned int change_count;
static X70_SHARED char name[64];

static int approvals_decode(const char *text, int length)
{
    jsmntok_t tokens[12];
    struct x70_json json;
    char candidate[APPROVAL_COUNT][DIGEST_TEXT] = {{0}};
    if (x70_json_parse(&json, text, length, tokens, 12) || tokens[0].type != JSMN_OBJECT)
        return -22;
    int array = x70_json_find(&json, 0, "approved");
    if (tokens[0].size != (array >= 0))
        return -22;
    if (array >= 0) {
        if (tokens[array].type != JSMN_ARRAY || tokens[array].size > APPROVAL_COUNT)
            return -22;
        for (int i = 0; i < tokens[array].size; ++i) {
            if (x70_json_string(&json, array + 1 + i, candidate[i], DIGEST_TEXT) != 64)
                return -22;
            for (unsigned int k = 0; k < 64; ++k) {
                char c = candidate[i][k];
                if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
                    return -22;
            }
        }
    }
    memcpy(approvals, candidate, sizeof approvals);
    return 1;
}

static int approvals_encode(struct x70_json_writer *writer)
{
    x70_json_text(writer, "{\"approved\":[");
    for (unsigned int i = 0; i < APPROVAL_COUNT && approvals[i][0]; ++i) {
        if (i) x70_json_text(writer, ",");
        x70_json_quote(writer, approvals[i], DIGEST_TEXT);
    }
    x70_json_text(writer, "]}");
    return 0;
}

static X70_SHARED struct x70_settings_file approval_store =
    X70_SETTINGS_SECTION("settings_qr", approvals_decode, approvals_encode,
                         approval_buffer, sizeof approval_buffer, 0);

static void register_approvals(void)
{
    (void)x70_settings_register(&approval_store, 0);
}
FM_ON(FM_BootSettings, register_approvals);

static const char *const guidelines[] = {
    "", "OFF", "GRID 9", "HD", "GOLDEN RATIO", "GOLDEN SPIRAL BOTTOM LEFT",
    "GOLDEN SPIRAL BOTTOM RIGHT", "GOLDEN SPIRAL TOP LEFT", "GOLDEN SPIRAL TOP RIGHT",
    "DYNAMIC SYMMETRY",
};
static const char *const surrounds[] = {"", "BLACK", "SEMI-TRANSPARENT", "LINE"};
static const char *const desqueezes[] = {"", "OFF", "1.25X", "1.33X", "1.5X", "1.6X", "1.8X", "2X"};
static const char *const switches[] = {"OFF", "ON"};

static const struct {
    const char *key, *caption;
    unsigned int owner;
    const char *const *values;
} fields[] = {
    {"framing_guideline", "GUIDE", SHAPE_GUIDELINE, guidelines},
    {"surround", "SURROUND VIEW", SHAPE_SURROUND, surrounds},
    {"desqueeze", "DESQUEEZE", SHAPE_DESQUEEZE, desqueezes},
    {"desqueeze_jpeg", "DESQUEEZE JPEG", SHAPE_JPEG, switches},
};

static X70_SHARED struct {
    unsigned char field, before, after;
} changes[sizeof fields / sizeof fields[0]];

static int field_value(const settings_screen_t *screen, unsigned int field)
{
    switch (field) {
    case 0: return screen->framing_guideline;
    case 1: return screen->surround;
    case 2: return screen->desqueeze;
    default: return screen->desqueeze_jpeg != 0;
    }
}

static int fingerprint(const char *id, const char *json, int length)
{
    static const char hex[] = "0123456789abcdef";
    const unsigned char *parts[] = {(const unsigned char *)id, (const unsigned char *)json};
    const size_t sizes[] = {strlen(id) + 1, (size_t)length};
    unsigned char hash[32];
    int status = sha256_vector(2, parts, sizes, hash);
    if (status) return status;
    for (unsigned int i = 0; i < sizeof hash; ++i) {
        digest[i * 2] = hex[hash[i] >> 4];
        digest[i * 2 + 1] = hex[hash[i] & 15];
    }
    digest[64] = 0;
    return 0;
}

static int prepare_screen(const char *text, int length)
{
    return FM_Shape_prepareSettings(&candidate,text,length);
}

int FM_SettingsQr_prepare(const char *id, const char *text, int length)
{
    jsmntok_t tokens[24];
    struct x70_json json;
    change_count = 0;
    patch.owner = 0;
    approval_stamp = (struct FM_NativeSettingsStamp){0};
    name[0] = 0;
    if (!id || !id[0] || x70_json_parse(&json, text, length, tokens, 24) ||
        tokens[0].type != JSMN_OBJECT)
        return -22;
    int screen = x70_json_find(&json, 0, "screen");
    if (screen < 0 || tokens[screen].type != JSMN_OBJECT || !tokens[screen].size)
        return -22;

    int metadata = x70_json_find(&json, 0, "metadata");
    if (tokens[0].size != 1 + (metadata >= 0))
        return -22;
    if (metadata >= 0) {
        if (tokens[metadata].type != JSMN_OBJECT)
            return -22;
        if (x70_json_string(&json, x70_json_find(&json, metadata, "name"), name, sizeof name) < 0)
            name[0] = 0;
        for (const unsigned char *ch = (const unsigned char *)name; *ch; ++ch) {
            if (*ch < ' ' || *ch == 0x7f) {
                name[0] = 0;
                break;
            }
        }
    }

    unsigned int mask = 0;
    unsigned int owned = FM_Shape_ownedSettings();
    int count = 0;
    for (unsigned int i = 0; i < sizeof fields / sizeof fields[0]; ++i) {
        if (x70_json_find(&json, screen, fields[i].key) < 0)
            continue;
        if (!(owned & (1u << fields[i].owner)))
            return -22;
        mask |= 1u << i;
        ++count;
    }
    if (count != tokens[screen].size)
        return -22;

    int result = FM_SettingsPatch_prepare(&patch, &shape_settings, prepare_screen,
        text + tokens[screen].start, tokens[screen].end - tokens[screen].start);
    if (result < 0)
        return result;
    settings_screen_t before;
    if (json_parse_settings_screen_with_len(patch.before, patch.before_size, &before)) {
        patch.owner = 0;
        return -22;
    }

    for (unsigned int i = 0; i < sizeof fields / sizeof fields[0]; ++i) {
        if (!(mask & (1u << i))) continue;
        int from = field_value(&before, i), to = field_value(&candidate, i);
        if (from == to) continue;
        changes[change_count].field = i;
        changes[change_count].before = from;
        changes[change_count].after = to;
        ++change_count;
    }
    struct FM_NativeSettingsStamp approvals_now;
    if (FM_NativeSettingsReadStamp(&approval_store, &approvals_now) &&
        approvals_now.medium == patch.stamp.medium)
        approval_stamp = approvals_now;
    result = fingerprint(id, text, length);
    if (result) patch.owner = 0;
    return result;
}

const char *FM_SettingsQr_name(void)
{
    return name;
}

unsigned int FM_SettingsQr_changes(void)
{
    return change_count;
}

void FM_SettingsQr_change(const void *context, unsigned int index,
                          struct Focal_SettingsSummaryEntry *entry)
{
    (void)context;
    unsigned int field = changes[index].field;
    Focal_textSet(&entry->label, fields[field].caption);
    Focal_textSet(&entry->previous, fields[field].values[changes[index].before]);
    Focal_textSet(&entry->value, fields[field].values[changes[index].after]);
}

static int already_approved(void)
{
    for (unsigned int i = 0; i < APPROVAL_COUNT && approvals[i][0]; ++i)
        if (!strcmp(approvals[i], digest)) return 1;
    return 0;
}

int FM_SettingsQr_approved(void)
{
    return patch.owner && FM_NativeSettingsCheckStamp(patch.owner,patch.stamp) &&
        FM_NativeSettingsCheckStamp(&approval_store,approval_stamp) && already_approved();
}

int FM_SettingsQr_apply(int remember)
{
    if (FM_SettingsPatch_check(&patch, scratch) < 0 ||
        ((remember || approval_stamp.medium) &&
         !FM_NativeSettingsCheckStamp(&approval_store, approval_stamp)))
        return -16;
    const FM_SettingsMedium medium = patch.stamp.medium;
    const int remember_change = remember && !already_approved();
    patch.owner = 0;
    if (remember_change) {
        memmove(approvals[1], approvals[0], sizeof approvals - sizeof approvals[0]);
        memcpy(approvals[0], digest, sizeof digest);
    }
    if (change_count) {
        FM_Shape_applyPreparedSettings(&candidate);
        if (shape_settings.applied) shape_settings.applied(1);
        if (!FM_NativeSettingsSaveOn(&shape_settings,medium)) return -16;
    }
    if (remember_change && !FM_NativeSettingsSaveOn(&approval_store,medium)) return -16;
    return 0;
}
