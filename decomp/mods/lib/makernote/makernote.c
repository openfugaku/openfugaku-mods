/* MakerNote readers and added tags. */
#include "x70mod.h"
#include "x70_makernote.h"
#include "target/fm_picture_metadata_port.h"

#if FM_PICTURE_METADATA_NATIVE
#include "target/fm_picture_metadata_provider.h"
#include "fm_picture_metadata_plan.h"

static bool adapter_values(const void *source, FM_PictureValues *values);
static void adapter_read(unsigned char *input, unsigned char *tiff, struct exif_parser *parser, int span);
#endif

#ifdef XPP_MAKERNOTE_NATIVE_ABI
#include "fm_hook.h"
#pragma GCC target("general-regs-only")
#else
#include "api.h"
#endif

#define MAKER_KIND 2
#define TEMPLATE_TAG 0x1401                  /* FilmMode: a SHORT every capture writes */
/* The stock MakerNote rules plus the added tags (FM_makernote_rule_count): 156 stock rows and 9 added tags on
 * X-E2S 1.11, 165 in all, leave 27 spare rows in 192. X-T20 2.11's stock
 * count is unmeasured and keeps 256. A table that does not fit is never
 * built: captures then write stock's table without the added tags. */
#ifdef XPP_MAKERNOTE_NATIVE_ABI
#define RULE_CAPACITY 256
#else
#define RULE_CAPACITY 192
#endif

X70_SHARED static struct x70_makernote_reader *first_reader, *last_reader;
int x70_makernote_read(struct x70_makernote_reader *reader)
{
    struct x70_makernote_reader *entry;
    if (!reader || !reader->parsed) return -22;
    for (entry = first_reader; entry; entry = entry->next) if (entry == reader) return 0;
    reader->next = 0;
    __sync_synchronize();
    if (last_reader) last_reader->next = reader; else first_reader = reader;
    __sync_synchronize();
    last_reader = reader;
#if FM_PICTURE_METADATA_NATIVE
    FM_PictureMetadata_bindLegacy(adapter_values, adapter_read);
#endif
    return 0;
}

#if FM_PICTURE_METADATA_NATIVE
static void adapter_read(unsigned char *input, unsigned char *tiff, struct exif_parser *parser, int span)
{
    struct x70_makernote_reader *entry;
    for (entry = first_reader; entry; entry = entry->next)
        entry->parsed(input, tiff, parser, span);
}
#else
int exif_parse_tiff_directory(int kind, unsigned char *input, unsigned char *tiff, struct exif_parser *parser);
#ifdef XPP_MAKERNOTE_NATIVE_ABI
static int maker_span(const unsigned char *directory, const unsigned char *maker,
                      const struct exif_parser *parser, int result)
{
    const unsigned char *state = *(const unsigned char *const *)((const unsigned char *)parser + 0x14);
    unsigned int base = *(const unsigned int *)(state + 0x54);
    unsigned int bytes = *(const unsigned int *)(state + 0x34);
    unsigned int start = (unsigned int)maker;
    if (state[0x5c] || start < base || start - base > bytes || bytes - (start - base) < 14 ||
        (unsigned int)directory - start != 12 || result < 2 ||
        (unsigned int)result > bytes - (start - base) - 12)
        return 0;
    /* The stock chain already checked the FUJIFILM signature and IFD offset. */
    return result;
}
#endif

int x70_makernote_parse(int kind, unsigned char *input, unsigned char *tiff, struct exif_parser *parser)
{
    struct x70_makernote_reader *entry;
    int result = exif_parse_tiff_directory(kind, input, tiff, parser);
    /* Only the MakerNote call is hooked; readers see only directories stock accepted. */
    if (result && kind == MAKER_KIND) {
        int span = result;
#ifdef XPP_MAKERNOTE_NATIVE_ABI
        span = maker_span(input, tiff, parser, result);
#endif
        if (span)
            for (entry = first_reader; entry; entry = entry->next) entry->parsed(input, tiff, parser, span);
    }
    return result;
}
#ifdef XPP_MAKERNOTE_NATIVE_ABI
extern const char exif_parse_makernote_call[];
FM_HOOK_BL_SITE(exif_parse_makernote_call, x70_makernote_parse);
#else
FM_HOOK_CALL(exif_parse_ifd_chain, exif_parse_tiff_directory, 4, x70_makernote_parse);
#endif
#endif

X70_SHARED static struct x70_makernote_tag *added;
/* The MakerNote rules in use: 0 before the first capture, -1 when the stock
 * table is used, else the rows of rules. Global so the walkthrough runner can
 * record it as the evidence RULE_CAPACITY is sized from. */
X70_SHARED int FM_makernote_rule_count;
#if !FM_PICTURE_METADATA_NATIVE
/* The writer's 32-byte rule (tiff_value_rule) and the entry its callbacks fill. */
struct entry { unsigned short tag, type; unsigned int count, value; };
typedef void (*entry_callback)(void *, void *, void *, void *, struct entry *);
struct rule {
    unsigned short tag, flags, type, limit;
    entry_callback callback;
    unsigned int count, unknown_10[3];
    int offset;
};
const unsigned char *exif_select_ifd_table(int kind);
int exif_ifd_table_count(int kind);
X70_SHARED static struct rule rules[RULE_CAPACITY];
X70_SHARED static unsigned int built_hidden;   /* the hidden tags rules leaves out */
#endif
int fm_feature_hidden(unsigned int key) __attribute__((weak));
static int tag_hidden(const struct x70_makernote_tag *tag)
{
    return tag->feature && fm_feature_hidden && fm_feature_hidden(tag->feature);
}

int x70_makernote_add(struct x70_makernote_tag *tag)
{
    return x70_makernote_add_feature(tag, 0);
}
int x70_makernote_add_feature(struct x70_makernote_tag *tag, unsigned int feature)
{
    struct x70_makernote_tag **link;
    if (!tag || (!tag->value && !tag->capture_value) ||
        (tag->type != X70_MAKERNOTE_SHORT && tag->type != X70_MAKERNOTE_LONG)) return -22;
    if (FM_makernote_rule_count) return -16;
    tag->feature = feature;
    for (link = &added; *link && (*link)->tag < tag->tag; link = &(*link)->next) {}
    if (*link && (*link)->tag == tag->tag) return *link == tag ? 0 : -17;
    tag->next = *link;
    *link = tag;
#if FM_PICTURE_METADATA_NATIVE
    FM_PictureMetadata_bindLegacy(adapter_values, adapter_read);
#endif
    return 0;
}

#if FM_PICTURE_METADATA_NATIVE
static bool adapter_values(const void *source, FM_PictureValues *values)
{
    const struct x70_makernote_tag *tag;
    FM_makernote_rule_count = 1;
    for (tag = added; tag; tag = tag->next) {
        if (!tag->capture_value && tag_hidden(tag))
            continue;
        FM_PictureEntry entry = {tag->tag, tag->type,
            tag->capture_value ? (unsigned int)tag->capture_value(source) : tag->value()};
        if (!FM_PictureMetadata_add(values, &entry))
            return false;
    }
    return true;
}
#else
__attribute__((used)) static void added_value_aligned(void *source, void *cursor, void *values,
                                                     void *layout, struct entry *entry)
{
    struct x70_makernote_tag *tag;
    (void)cursor; (void)values; (void)layout;
    for (tag = added; tag; tag = tag->next)
        if (tag->tag == entry->tag) {
            entry->value = tag->capture_value ? (unsigned int)tag->capture_value(source) : tag->value();
            return;
        }
    entry->value = 0;
}
#ifdef XPP_MAKERNOTE_NATIVE_ABI
/* This stock callback has a fifth argument on the caller's stack. */
FM_ARM32_THUNK static void added_value(void)
{
    __asm__ volatile(
        "push {r4, lr}\n"
        FM_ARM32_ALIGN_SP_
        "ldr ip, [r4, #8]\n"
        "sub sp, sp, #8\n"
        "str ip, [sp]\n"
        "bl added_value_aligned\n"
        FM_ARM32_RESTORE_SP_
        "pop {r4, pc}\n");
}
extern int exif_should_write_tag(unsigned int kind, unsigned short tag, const void *source);
extern const char exif_count_tag_call[], exif_write_tag_call[];
static int FM_MakerNote_shouldWrite(unsigned int kind, unsigned short number, const void *source)
{
    if (kind == MAKER_KIND)
        for (const struct x70_makernote_tag *tag = added; tag; tag = tag->next)
            if (tag->tag == number && tag->capture_value)
                return !tag_hidden(tag) && tag->capture_value(source) >= 0;
    return exif_should_write_tag(kind, number, source);
}
FM_HOOK_BL_SITE(exif_count_tag_call, FM_MakerNote_shouldWrite);
FM_HOOK_BL_SITE(exif_write_tag_call, FM_MakerNote_shouldWrite);
#else
#define added_value added_value_aligned
#endif
/* The stock table with the added tags at their sorted places, or -1 (stock
 * table) when it does not fit, lacks the template or has an added tag. */
static unsigned int hidden_tags(void)
{
    unsigned int mask = 0, bit = 1;
    struct x70_makernote_tag *tag;
    for (tag = added; tag; tag = tag->next, bit <<= 1)
        if (!tag->capture_value && tag_hidden(tag)) mask |= bit;
    return mask;
}
static int build(unsigned int hidden)
{
    const struct rule *stock = (const struct rule *)exif_select_ifd_table(MAKER_KIND), *template = 0;
    int count = exif_ifd_table_count(MAKER_KIND), extra = 0, i, out = 0;
    unsigned int bit;
    struct x70_makernote_tag *tag;
    for (tag = added, bit = 1; tag; tag = tag->next, bit <<= 1) extra += !(hidden & bit);
    if (!stock || count <= 0 || !extra || count + extra > RULE_CAPACITY) return -1;
    for (i = 0; i < count; ++i) {
        if (stock[i].tag == TEMPLATE_TAG) template = &stock[i];
        for (tag = added; tag; tag = tag->next) if (tag->tag == stock[i].tag) return -1;
    }
    if (!template) return -1;
    for (i = 0, tag = added, bit = 1; i <= count; ++i) {
        for (; tag && (i == count || tag->tag < stock[i].tag); tag = tag->next, bit <<= 1) {
            if (hidden & bit) continue;
            rules[out] = *template;
            rules[out].tag = tag->tag;
            rules[out].type = tag->type;
            rules[out].limit = 1;
            rules[out].count = 1;
            rules[out].callback = (entry_callback)added_value;
            rules[out].offset = 0;
            ++out;
        }
        if (i < count) rules[out++] = stock[i];
    }
    return out;
}
/* Rebuilt when a tag's feature is hidden or shown. */
static void refresh(void)
{
    unsigned int hidden = hidden_tags();
    if (!FM_makernote_rule_count || hidden != built_hidden) {
        built_hidden = hidden;
        FM_makernote_rule_count = build(hidden);
    }
}
const unsigned char *x70_makernote_table(int kind)
{
    if (kind == MAKER_KIND) {
        refresh();
        if (FM_makernote_rule_count > 0) return (const unsigned char *)rules;
    }
    return exif_select_ifd_table(kind);
}
int x70_makernote_count(int kind)
{
    if (kind == MAKER_KIND) refresh();
    return kind == MAKER_KIND && FM_makernote_rule_count > 0 ? FM_makernote_rule_count : exif_ifd_table_count(kind);
}
#ifdef XPP_MAKERNOTE_NATIVE_ABI
extern const char exif_select_writer_table_call[], exif_count_writer_rules_call[];
FM_HOOK_BL_SITE(exif_select_writer_table_call, x70_makernote_table);
FM_HOOK_BL_SITE(exif_count_writer_rules_call, x70_makernote_count);
#else
FM_HOOK_CALL(exif_write_filtered_directory, exif_select_ifd_table, 1, x70_makernote_table);
FM_HOOK_CALL(exif_write_filtered_directory, exif_ifd_table_count, 1, x70_makernote_count);
#endif
#endif
