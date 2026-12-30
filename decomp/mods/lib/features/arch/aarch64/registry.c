/* The X-E5 hidden-feature set: the registered features, hidden by default or by the saved set
 * (`mods.hidden` in SETTINGS.JSN, the same section and codec as the other bodies; lib/visibility).
 *
 * Nothing here calls stock code until a feature row is read or changed: the menu page does that on the
 * camera's UI task, where the settings library may start. Gates (`fm_feature_hidden`) only read the bits and
 * may run on any core. The saved set is applied when SETTINGS.JSN has been read, a few seconds after the
 * first row is read (a card read waits for REC idle); a row changed before that keeps its new value and is
 * saved into the loaded document. */
#include "fm_event.h"
#include "fm_feature_events.h"
#include "fm_features.h"
#include "x70_json.h"
#include "x70_settings.h"
#include "x70_visibility.h"

extern const struct fm_feature_registration __fm_feature_registry_start[];
extern const struct fm_feature_registration __fm_feature_registry_end[];

/* Keys strictly ascending, unused entries above every key; bit n belongs to keys[n]. */
static unsigned int keys[FM_FEATURES_CAPACITY];
static unsigned int defaults[FM_FEATURES_CAPACITY];
static unsigned int bits[(FM_FEATURES_CAPACITY + 31) / 32];
/* Keys changed on the page before SETTINGS.JSN was read: the first read must not undo them. */
static unsigned int touched[(FM_FEATURES_CAPACITY + 31) / 32];
static unsigned int count, default_count;
static volatile int built, started;
static jsmntok_t tokens[FM_FEATURES_CAPACITY + X70_VISIBILITY_MAX_KEPT + 3];
static char settings_buffer[512];

static int installed(unsigned int key) { (void)key; return 1; }
FM_NOTICE_EVENT_DEFINE(FM_FeaturesChanged);

/* The decoder still has to merge pending edits before listeners can
 * observe the final set. Emit at the two call sites below. */
static void publish(void) {}

static struct x70_visibility_stored stored;

static const struct x70_visibility set = {
    .keys = keys, .count = FM_FEATURES_CAPACITY, .hidden = bits, .stored = &stored, .defaults = defaults,
    .default_count = FM_FEATURES_CAPACITY, .tokens = tokens,
    .token_count = FM_FEATURES_CAPACITY + X70_VISIBILITY_MAX_KEPT + 3, .installed = installed, .publish = publish
};

/* The settings library applies a document's section over the owner's state on the first read, unsaved
 * changes included (an owner merges its own pending edits here). The rows the page changed before that
 * keep their new value; the library then saves the merged set. */
static int fm_features_decode(const char *text, int length)
{
    unsigned int local[sizeof bits / sizeof bits[0]], mine[sizeof touched / sizeof touched[0]], i;
    int status;
    for (i = 0; i < sizeof bits / sizeof bits[0]; ++i) {
        local[i] = bits[i];
        mine[i] = touched[i];
    }
    status = FM_VisibilityDecode(&set, text, length, x70_json_report);
    if (status >= 0)
        for (i = 0; i < sizeof bits / sizeof bits[0]; ++i)
            bits[i] = (bits[i] & ~mine[i]) | (local[i] & mine[i]);
    for (i = 0; i < sizeof touched / sizeof touched[0]; ++i) touched[i] = 0;
    if (status >= 0) FM_FeaturesChanged_emit();
    return status;
}
static int fm_features_encode(struct x70_json_writer *writer) { return x70_visibility_encode(&set, writer); }
static struct x70_settings_file settings =
    X70_SETTINGS_SECTION("mods", fm_features_decode, fm_features_encode, settings_buffer, sizeof settings_buffer, 0);

static unsigned int registered(void)
{
    size_t n = __fm_feature_registry_end - __fm_feature_registry_start;
    return n <= FM_FEATURES_CAPACITY ? (unsigned int)n : 0;
}

static unsigned int key_of(unsigned int index)
{
    return __fm_feature_registry_start[index].key & ~FM_FEATURE_HIDDEN_BY_DEFAULT;
}

/* The sorted key table and the build's defaults, from the registry; reads no stock state. */
static void build(void)
{
    unsigned int i, k, d, n = registered();
    if (built) return;
    for (k = 0; k < FM_FEATURES_CAPACITY; ++k) keys[k] = ~0u;
    count = default_count = 0;
    for (i = 0; i < n; ++i) {
        unsigned int key = key_of(i);
        for (k = 0; k < count; ++k) if (keys[k] == key) break;
        if (k < count) continue;
        for (k = count; k && keys[k - 1] > key; --k) keys[k] = keys[k - 1];
        keys[k] = key;
        ++count;
        if (__fm_feature_registry_start[i].key & FM_FEATURE_HIDDEN_BY_DEFAULT) defaults[default_count++] = key;
    }
    for (k = 0; k < count; ++k)
        for (d = 0; d < default_count; ++d)
            if (keys[k] == defaults[d]) bits[k / 32] |= 1u << (k % 32);
    built = 1;
}

/* Runs at FM_BootBackground on the UI task (and stays idempotent from the menu page): start reading SETTINGS.JSN once. */
void fm_features_start(void)
{
    build();
    if (started) return;
    started = 1;
    (void)x70_settings_start(&settings, 300);
}

FM_ON(FM_BootBackground, fm_features_start);

unsigned int fm_features_count(void)
{
    return registered();
}

const char *fm_feature_label_at(unsigned int index)
{
    return index < registered() ? __fm_feature_registry_start[index].label : "";
}

int fm_feature_hidden(unsigned int key)
{
    int bit;
    build();
    bit = x70_visibility_bit(&set, key);
    return bit >= 0 && !!(__atomic_load_n(&bits[bit / 32], __ATOMIC_RELAXED) & (1u << (bit % 32)));
}

int fm_feature_hidden_at(unsigned int index)
{
    if (index >= registered())
        return 0;
    fm_features_start();
    return fm_feature_hidden(key_of(index));
}

int fm_feature_set_hidden_at(unsigned int index, int value)
{
    int was;
    if (index >= registered())
        return 0;
    fm_features_start();
    was = fm_feature_hidden(key_of(index));
    if (!!value == was || x70_visibility_set_hidden(&set, key_of(index), !!value))
        return 0;
    {
        int bit = x70_visibility_bit(&set, key_of(index));
        if (bit >= 0) __atomic_fetch_or(&touched[bit / 32], 1u << (bit % 32), __ATOMIC_RELAXED);
    }
    FM_FeaturesChanged_emit();
    FM_NativeSettingsRequestSave(&settings, 0);
    return 1;
}
