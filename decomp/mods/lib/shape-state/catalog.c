/* The editable screen catalog and its validation are independent of the
 * camera's menu, storage scheduler and native aspect selection. */
#include "fm_aspect_catalog.h"
#include "fm_aspect_presets.h"
#include "x70_settings.h"

X70_SHARED volatile image_aspect_ratio_t shape_aspect_ratio = {3,2};
X70_SHARED static settings_screen_t stored;
X70_SHARED static int loaded;
/* Optional presets start disabled; enabled_aspect_ratios opts into them. */
static const struct { image_aspect_ratio_t ratio; const char *name; unsigned char optional; } presets[] = {
#define PRESET(w, h, label, key, name, optional) {{w, h}, name, optional},
    FM_ASPECT_CATALOG(PRESET)
#undef PRESET
};
_Static_assert(sizeof presets/sizeof presets[0]==SHAPE_PRESET_ASPECT_RATIO_COUNT, "Count every preset");
static int preset_index_in_table(image_aspect_ratio_t ratio)
{
    unsigned int i;
    for (i=0;i<SHAPE_PRESET_ASPECT_RATIO_COUNT;++i) if (image_aspect_ratio_equal(ratio,presets[i].ratio)) return (int)i;
    return -1;
}
static int preset_in_table(image_aspect_ratio_t ratio) { return preset_index_in_table(ratio)>=0; }
static int optional_in_table(image_aspect_ratio_t ratio)
{ int index=preset_index_in_table(ratio); return index>=0 && presets[index].optional; }
enum {
    CATALOG_OPTIONAL = 1u << 0,
    CATALOG_NATIVE = 1u << 1,
    CATALOG_ENABLED = 1u << 2
};
struct shape_catalog_snapshot {
    uint32_t revision;
    unsigned char valid,count,enabled_count;
    image_aspect_ratio_t ratios[SHAPE_ASPECT_RATIO_CAPACITY];
    int8_t preset[SHAPE_ASPECT_RATIO_CAPACITY];
    unsigned char flags[SHAPE_ASPECT_RATIO_CAPACITY];
    unsigned char enabled_index[SHAPE_ASPECT_RATIO_CAPACITY];
    int8_t full_to_enabled[SHAPE_ASPECT_RATIO_CAPACITY];
    char label[SHAPE_ASPECT_RATIO_CAPACITY][SHAPE_ASPECT_RATIO_LABEL_SIZE];
};
_Static_assert(SHAPE_ASPECT_RATIO_CAPACITY<=128, "Snapshot indices fit int8_t");
X70_SHARED static struct shape_catalog_snapshot catalog_snapshot;
X70_SHARED static unsigned int catalog_revision;
static void build_catalog(void);
static void format_catalog_label(unsigned int index)
{
    char *text=catalog_snapshot.label[index];
    int preset=catalog_snapshot.preset[index];
    const char *name;
    int wrapped=1;
    image_aspect_ratio_format(catalog_snapshot.ratios[index],text);
    if (preset<0 || !presets[preset].name) return;
    while (*text) ++text;
    *text++=' ';
    /* A name that carries its own parentheses, like "TX-1 (XPAN)", is not wrapped again. */
    for (name=presets[preset].name;*name;++name) if (*name=='(') wrapped=0;
    if (wrapped) *text++='(';
    for (name=presets[preset].name;*name;) *text++=*name++;
    if (wrapped) *text++=')';
    *text=0;
}
static int in_list(image_aspect_ratio_t ratio, const image_aspect_ratio_t *items, unsigned int count)
{
    unsigned int i;
    for (i=0;i<count;++i) if (image_aspect_ratio_equal(ratio,items[i])) return (int)i;
    return -1;
}
static int enabled_in(const settings_screen_t *settings, image_aspect_ratio_t ratio)
{
    /* X-Processor 4's fixed list has 21:9 as well; its document stays readable everywhere. */
    if (image_aspect_ratio_equal(ratio,IMAGE_ASPECT_RATIO(7,3))) return 1;
    if (optional_in_table(ratio))
        return in_list(ratio,settings->enabled_aspect_ratios.items,settings->enabled_aspect_ratios.n)>=0;
    return (preset_in_table(ratio) ||
            in_list(ratio,settings->custom_aspect_ratios.items,settings->custom_aspect_ratios.n)>=0) &&
        in_list(ratio,settings->disabled_aspect_ratios.items,settings->disabled_aspect_ratios.n)<0;
}
static void build_catalog(void)
{
    unsigned int count,enabled_count=0,i,j,revision;
    image_aspect_ratio_t value;
    int preset_index;
    if (catalog_snapshot.valid && catalog_snapshot.revision==catalog_revision) return;
    revision=catalog_revision;
    catalog_snapshot.valid=0;
    __sync_synchronize();
    count=SHAPE_PRESET_ASPECT_RATIO_COUNT+stored.custom_aspect_ratios.n;
    catalog_snapshot.count=(unsigned char)count;
    for (i=0;i<count;++i) {
        catalog_snapshot.ratios[i]=i<SHAPE_PRESET_ASPECT_RATIO_COUNT ? presets[i].ratio :
            stored.custom_aspect_ratios.items[i-SHAPE_PRESET_ASPECT_RATIO_COUNT];
        catalog_snapshot.preset[i]=(int8_t)(i<SHAPE_PRESET_ASPECT_RATIO_COUNT ? (int)i : -1);
    }
    for (i=1;i<count;++i) {
        value=catalog_snapshot.ratios[i];preset_index=catalog_snapshot.preset[i];j=i;
        while (j && (unsigned int)value.width*catalog_snapshot.ratios[j-1].height >
                      (unsigned int)catalog_snapshot.ratios[j-1].width*value.height) {
            catalog_snapshot.ratios[j]=catalog_snapshot.ratios[j-1];
            catalog_snapshot.preset[j]=catalog_snapshot.preset[j-1];--j;
        }
        catalog_snapshot.ratios[j]=value;catalog_snapshot.preset[j]=(int8_t)preset_index;
    }
    for (i=0;i<count;++i) {
        value=catalog_snapshot.ratios[i];preset_index=catalog_snapshot.preset[i];
        catalog_snapshot.flags[i]=(unsigned char)(
            (preset_index>=0 && presets[preset_index].optional ? CATALOG_OPTIONAL : 0) |
            (shape_aspect_ratio_native(value) ? CATALOG_NATIVE : 0) |
            (enabled_in(&stored,value) ? CATALOG_ENABLED : 0));
        if (catalog_snapshot.flags[i] & CATALOG_ENABLED) {
            catalog_snapshot.full_to_enabled[i]=(int8_t)enabled_count;
            catalog_snapshot.enabled_index[enabled_count++]=(unsigned char)i;
        } else catalog_snapshot.full_to_enabled[i]=-1;
        format_catalog_label(i);
    }
    catalog_snapshot.enabled_count=(unsigned char)enabled_count;
    catalog_snapshot.revision=revision;
    /* Publish catalog contents before readers can accept the new revision. */
    __sync_synchronize();
    catalog_snapshot.valid=1;
}
static const struct shape_catalog_snapshot *catalog(void)
{
    if (!catalog_snapshot.valid || catalog_snapshot.revision!=catalog_revision) build_catalog();
    return &catalog_snapshot;
}
static void catalog_changed(void)
{
    catalog_snapshot.valid=0;
    __sync_synchronize();
    ++catalog_revision;
    __sync_synchronize();
}
void shape_aspect_ratio_label_at(unsigned int index, int enabled_only, char *text)
{
    const struct shape_catalog_snapshot *snapshot=catalog();
    unsigned int full;
    const char *source;
    if (!text) return;
    if (index>=(enabled_only ? snapshot->enabled_count : snapshot->count)) { *text=0; return; }
    full=enabled_only ? snapshot->enabled_index[index] : index;
    source=snapshot->label[full];
    while ((*text++=*source++)) {}
}
static int catalog_full_index(const struct shape_catalog_snapshot *snapshot,
                              image_aspect_ratio_t ratio)
{
    unsigned int i;
    if (!ratio.width || !ratio.height) return -1;
    for (i=0;i<snapshot->count;++i)
        if (ratio.width==snapshot->ratios[i].width && ratio.height==snapshot->ratios[i].height) return (int)i;
    for (i=0;i<snapshot->count;++i)
        if (image_aspect_ratio_equal(ratio,snapshot->ratios[i])) return (int)i;
    return -1;
}
int shape_aspect_ratio_index(image_aspect_ratio_t ratio, int enabled_only)
{
    const struct shape_catalog_snapshot *snapshot=catalog();
    int full=catalog_full_index(snapshot,ratio);
    return full<0 ? -1 : enabled_only ? snapshot->full_to_enabled[full] : full;
}
int shape_aspect_ratio_enabled(image_aspect_ratio_t ratio)
{
    const struct shape_catalog_snapshot *snapshot=catalog();
    int index=catalog_full_index(snapshot,ratio);
    return index>=0 && (snapshot->flags[index] & CATALOG_ENABLED);
}
int shape_aspect_ratio_custom(image_aspect_ratio_t ratio)
{
    const struct shape_catalog_snapshot *snapshot=catalog();
    int index=catalog_full_index(snapshot,ratio);
    return index>=0 && snapshot->preset[index]<0;
}
int shape_aspect_ratio_enabled_at(unsigned int index, int enabled_only)
{
    const struct shape_catalog_snapshot *snapshot=catalog();
    unsigned int count=enabled_only ? snapshot->enabled_count : snapshot->count,full;
    if (index>=count) return 0;
    full=enabled_only ? snapshot->enabled_index[index] : index;
    return !!(snapshot->flags[full] & CATALOG_ENABLED);
}
int shape_aspect_ratio_preset_at(unsigned int index, int enabled_only)
{
    const struct shape_catalog_snapshot *snapshot=catalog();
    unsigned int full;
    if (index>=(enabled_only ? snapshot->enabled_count : snapshot->count)) return -1;
    full=enabled_only ? snapshot->enabled_index[index] : index;
    return snapshot->preset[full];
}
unsigned int shape_aspect_ratio_count(int enabled_only)
{
    const struct shape_catalog_snapshot *snapshot=catalog();
    return enabled_only ? snapshot->enabled_count : snapshot->count;
}
image_aspect_ratio_t shape_aspect_ratio_at(unsigned int index, int enabled_only)
{
    const struct shape_catalog_snapshot *snapshot=catalog();
    if (index>=(enabled_only ? snapshot->enabled_count : snapshot->count)) return IMAGE_ASPECT_RATIO(0,0);
    if (enabled_only) index=snapshot->enabled_index[index];
    return snapshot->ratios[index];
}
image_aspect_ratio_t shape_aspect_ratio_nearest_enabled(image_aspect_ratio_t previous)
{
    unsigned int i;
    unsigned long long delta,best_delta=0,left,right;
    image_aspect_ratio_t best={0,0},ratio;
    for (i=0;i<shape_aspect_ratio_count(1);++i) {
        ratio=shape_aspect_ratio_at(i,1);
        left=(unsigned int)ratio.width*previous.height;
        right=(unsigned int)previous.width*ratio.height;
        delta=left>right?left-right:right-left;
        if (!best.width || delta*best.height<best_delta*ratio.height) {
            best=ratio;best_delta=delta;
        }
    }
    return best;
}
static void remove_ratio(image_aspect_ratio_t *items, uint64_t *count, unsigned int index)
{
    unsigned int i;
    for (i=index+1;i<*count;++i) items[i-1]=items[i];
    --*count;items[*count]=IMAGE_ASPECT_RATIO(0,0);
}
int shape_aspect_ratio_enable(image_aspect_ratio_t ratio, int enabled)
{
    int index;
    if (!preset_in_table(ratio) && !shape_aspect_ratio_custom(ratio)) return 0;
    if (optional_in_table(ratio)) {
        index=in_list(ratio,stored.enabled_aspect_ratios.items,stored.enabled_aspect_ratios.n);
        if (enabled) {
            if (index<0) {
                stored.enabled_aspect_ratios.items[stored.enabled_aspect_ratios.n++]=ratio;
                catalog_changed();
            }
        } else if (index>=0) {
            if (shape_aspect_ratio_count(1)<=1) return 0;
            remove_ratio(stored.enabled_aspect_ratios.items,&stored.enabled_aspect_ratios.n,index);
            catalog_changed();
            if (image_aspect_ratio_equal(shape_aspect_ratio,ratio)) shape_aspect_ratio=shape_aspect_ratio_nearest_enabled(ratio);
        }
        return 1;
    }
    index=in_list(ratio,stored.disabled_aspect_ratios.items,stored.disabled_aspect_ratios.n);
    if (enabled) {
        if (index>=0) {
            remove_ratio(stored.disabled_aspect_ratios.items,&stored.disabled_aspect_ratios.n,index);
            catalog_changed();
        }
    } else if (index<0) {
        if (shape_aspect_ratio_count(1)<=1) return 0;
        stored.disabled_aspect_ratios.items[stored.disabled_aspect_ratios.n++]=ratio;
        catalog_changed();
        if (image_aspect_ratio_equal(shape_aspect_ratio,ratio)) shape_aspect_ratio=shape_aspect_ratio_nearest_enabled(ratio);
    }
    return 1;
}
int shape_aspect_ratio_can_edit(image_aspect_ratio_t previous, image_aspect_ratio_t ratio)
{
    unsigned int i;
    if (!image_aspect_ratio_valid(ratio) || preset_in_table(ratio)) return 0;
    if (previous.width) {
        if (!shape_aspect_ratio_custom(previous)) return 0;
    } else if (stored.custom_aspect_ratios.n>=SHAPE_CUSTOM_ASPECT_RATIO_CAPACITY) return 0;
    for (i=0;i<stored.custom_aspect_ratios.n;++i)
        if (!image_aspect_ratio_equal(previous,stored.custom_aspect_ratios.items[i]) &&
            image_aspect_ratio_equal(ratio,stored.custom_aspect_ratios.items[i])) return 0;
    return 1;
}
int shape_aspect_ratio_edit(image_aspect_ratio_t previous, image_aspect_ratio_t ratio)
{
    int index,disabled;
    if (!image_aspect_ratio_normalize(&ratio) || !shape_aspect_ratio_can_edit(previous,ratio)) return 0;
    index=in_list(previous,stored.custom_aspect_ratios.items,stored.custom_aspect_ratios.n);
    if (index<0) index=(int)stored.custom_aspect_ratios.n++;
    stored.custom_aspect_ratios.items[index]=ratio;
    disabled=in_list(previous,stored.disabled_aspect_ratios.items,stored.disabled_aspect_ratios.n);
    if (disabled>=0) stored.disabled_aspect_ratios.items[disabled]=ratio;
    /* Selection is a proportion, independent of the edited catalog entry.
     * If the old value no longer exists, choose its nearest enabled neighbor. */
    catalog_changed();
    if (image_aspect_ratio_equal(shape_aspect_ratio,previous)) shape_aspect_ratio=shape_aspect_ratio_nearest_enabled(previous);
    return 1;
}
int shape_aspect_ratio_delete(image_aspect_ratio_t ratio)
{
    int index=in_list(ratio,stored.custom_aspect_ratios.items,stored.custom_aspect_ratios.n),disabled;
    if (index<0 || (shape_aspect_ratio_enabled(ratio) && shape_aspect_ratio_count(1)<=1)) return 0;
    remove_ratio(stored.custom_aspect_ratios.items,&stored.custom_aspect_ratios.n,index);
    disabled=in_list(ratio,stored.disabled_aspect_ratios.items,stored.disabled_aspect_ratios.n);
    if (disabled>=0) remove_ratio(stored.disabled_aspect_ratios.items,&stored.disabled_aspect_ratios.n,disabled);
    catalog_changed();
    if (image_aspect_ratio_equal(shape_aspect_ratio,ratio)) shape_aspect_ratio=shape_aspect_ratio_nearest_enabled(ratio);
    return 1;
}
static int configuration_valid(settings_screen_t *candidate)
{
    unsigned int i,j;
    if (!image_aspect_ratio_normalize(&candidate->aspect_ratio) || !image_aspect_ratio_valid(candidate->aspect_ratio)) return 0;
    for (i=0;i<candidate->custom_aspect_ratios.n;++i) {
        image_aspect_ratio_t *ratio=&candidate->custom_aspect_ratios.items[i];
        if (!image_aspect_ratio_normalize(ratio) || !image_aspect_ratio_valid(*ratio) || preset_in_table(*ratio)) return 0;
        for (j=0;j<i;++j) if (image_aspect_ratio_equal(*ratio,candidate->custom_aspect_ratios.items[j])) return 0;
    }
    for (i=0;i<candidate->disabled_aspect_ratios.n;++i) {
        image_aspect_ratio_t *ratio=&candidate->disabled_aspect_ratios.items[i];
        if (!image_aspect_ratio_normalize(ratio) || optional_in_table(*ratio) ||
            (!preset_in_table(*ratio) && in_list(*ratio,candidate->custom_aspect_ratios.items,candidate->custom_aspect_ratios.n)<0)) return 0;
        for (j=0;j<i;++j) if (image_aspect_ratio_equal(*ratio,candidate->disabled_aspect_ratios.items[j])) return 0;
    }
    for (i=0;i<candidate->enabled_aspect_ratios.n;++i) {
        image_aspect_ratio_t *ratio=&candidate->enabled_aspect_ratios.items[i];
        if (!image_aspect_ratio_normalize(ratio) || !optional_in_table(*ratio)) return 0;
        for (j=0;j<i;++j) if (image_aspect_ratio_equal(*ratio,candidate->enabled_aspect_ratios.items[j])) return 0;
    }
    /* At least one choice stays enabled, and the selection is one of them. */
    return enabled_in(candidate,candidate->aspect_ratio);
}

int FM_Shape_prepareSettings(settings_screen_t *candidate, const char *text, int length)
{
    if (length < 0 || json_parse_settings_screen_with_len(text, length, candidate) ||
        !configuration_valid(candidate))
        return -22;
    return 0;
}

void FM_Shape_loadCatalog(const settings_screen_t *document)
{
    stored = *document;
    loaded = 1;
    catalog_changed();
}

void FM_Shape_screenSnapshot(settings_screen_t *out)
{
    if (loaded) *out = stored;
    else {
        json_defaults_settings_screen(out);
        out->custom_aspect_ratios = stored.custom_aspect_ratios;
        out->disabled_aspect_ratios = stored.disabled_aspect_ratios;
        out->enabled_aspect_ratios = stored.enabled_aspect_ratios;
    }
}

/* A fixed picker can select a preset hidden on another body. Make that
 * choice available on the next load without dropping other preferences. */
void FM_Shape_selectInDocument(settings_screen_t *document, image_aspect_ratio_t ratio)
{
    int index;
    document->aspect_ratio = ratio;
    if (optional_in_table(ratio)) {
        settings_screen_enabled_aspect_ratios_t *enabled = &document->enabled_aspect_ratios;
        if (in_list(ratio, enabled->items, enabled->n) < 0 &&
            enabled->n < SHAPE_OPTIONAL_ASPECT_RATIO_COUNT)
            enabled->items[enabled->n++] = ratio;
    } else {
        settings_screen_disabled_aspect_ratios_t *disabled = &document->disabled_aspect_ratios;
        index = in_list(ratio, disabled->items, disabled->n);
        if (index >= 0) remove_ratio(disabled->items, &disabled->n, (unsigned int)index);
    }
}
