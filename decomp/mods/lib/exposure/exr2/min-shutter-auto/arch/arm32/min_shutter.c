/* X-E2S 1.11 ISO AUTO SETTING > MIN. SHUTTER SPEED: AUTO, after the X-T3 5.11
 * (iso-auto-min-shutter/NOTES.md). AUTO is the stock list's value 15.
 * Conversion stores the newer bodies' AUTO marker for it, and the AE read
 * resolves the marker from the lens's focal length. */
#include "x70mod.h"
#include "fm_event.h"
#include "x70_walkthrough_native.h"
#include "ui/record/ui_input_settings.h"
#include "../../../../include/fm_exposure_min_shutter.h"

#define AUTO_KEY 15
#define STOCK_KEYS 15u
#define MIN_SHUTTER_SETTING 0x1fau /* X-E2S; X70 0x1fc */
/* The newer bodies' AUTO marker in the converted limit (X-T3 0x115b5a8). */
#define MIN_SHUTTER_AUTO (-32768)
/* Stock's menu tables: a node holds its child table at +0x18 and its record
 * table at +0x1c. */
#define NODE_CHILDREN 0x18
#define NODE_RECORDS 0x1c
#define CHILD_END_KEY 0x7ffffffe
struct menu_child { int key; void *node; };
struct menu_record { int word[8]; };
extern unsigned char ui_isoauto_min_shutter_menu_node[], ui_isoauto_min_shutter_fn_node[], ui_isoauto_setting_menu_node[];
extern const struct menu_child ui_isoauto_min_shutter_children[];
extern const struct menu_record ui_isoauto_min_shutter_records[];
struct setting_code_row { unsigned int value, display, input, reserved; };
extern const struct setting_code_row ui_isoauto_min_shutter_conversion[];
extern const unsigned int ui_isoauto_min_shutter_conversion_slot;
struct setting_availability_row { unsigned int value, column[23]; };
extern const struct setting_availability_row ui_isoauto_min_shutter_availability[];
extern const unsigned int ui_isoauto_min_shutter_availability_slot;
extern int conversion_apply_property_snapshot(void);
extern int conversion_map_selected_value(int category, int previous);
extern int profile_get_resource_signed_word32(int handle);
extern int profile_header_get_signed_word32(const void *record);
extern unsigned int ui_read_recorded_value_divided_by_ten(void);

static FM_ExposureMinShutter slowest_query;
static volatile int offered;

/* Stock "AUTO" captions (X-E2S 1.11), drawn and translated natively. Like
 * the stock rows, the row value (word 0) is a right-aligned caption and the
 * list name (word 1) a left-aligned one; a mod text resource is misplaced in
 * the ISO AUTO CONTROL row. */
#define AUTO_VALUE_CAPTION 0x27u
#define AUTO_NAME_CAPTION 0x2a7u
/* Stock rows 0-14 have no child nodes; the walkthrough metadata reads this
 * table from the image, so it is initialized here rather than copied. */
static struct menu_child children[] = {
    {0,0}, {1,0}, {2,0}, {3,0}, {4,0}, {5,0}, {6,0}, {7,0}, {8,0}, {9,0}, {10,0}, {11,0},
    {12,0}, {13,0}, {14,0}, {AUTO_KEY,0}, {CHILD_END_KEY,0}
};
static struct menu_record records[STOCK_KEYS + 2];

/* Stock lists 1/500 first: menu value v is INPUT code 14 - v. AUTO is menu,
 * profile and INPUT value 15, the newer bodies' MODE_SHUTTER_SPEED_AUTO. */
#define SAME 0x7ffffffeu
static const struct setting_code_row conversion[] = {
    {0,SAME,14,SAME}, {1,SAME,13,SAME}, {2,SAME,12,SAME}, {3,SAME,11,SAME}, {4,SAME,10,SAME},
    {5,SAME,9,SAME}, {6,SAME,8,SAME}, {7,SAME,7,SAME}, {8,SAME,6,SAME}, {9,SAME,5,SAME},
    {10,SAME,4,SAME}, {11,SAME,3,SAME}, {12,SAME,2,SAME}, {13,SAME,1,SAME}, {14,SAME,0,SAME},
    {AUTO_KEY,SAME,AUTO_KEY,SAME}, {0xffff,0xffff,0xffff,0xffff}
};
/* Stock availability per record-mode column; AUTO is available wherever the
 * stock speeds are. Row 5 is stock's own. */
#define SPEED(v) {v, {0,1,1,0,1,1,1,1}}
static const struct setting_availability_row availability[] = {
    SPEED(0), SPEED(1), SPEED(2), SPEED(3), SPEED(4),
    {5, {2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2,2}},
    SPEED(6), SPEED(7), SPEED(8), SPEED(9), SPEED(10), SPEED(11), SPEED(12), SPEED(13), SPEED(14),
    SPEED(AUTO_KEY), {SAME, {0}}
};
FM_HOOK_WORD((unsigned int)&ui_isoauto_min_shutter_availability_slot, availability, ui_isoauto_min_shutter_availability, FM_PHASE_STARTUP);
static const unsigned int native_values[] = {14,13,12,11,10,9,8,7,6,5,4,3,2,1,0,AUTO_KEY};
FM_HOOK_WORD((unsigned int)&ui_isoauto_min_shutter_conversion_slot, conversion, ui_isoauto_min_shutter_conversion, FM_PHASE_STARTUP);

static void show_rows(void)
{
    children[AUTO_KEY].key = offered ? AUTO_KEY : CHILD_END_KEY;
}

static void init(void)
{
    unsigned int i;
    for (i = 0; i < STOCK_KEYS; ++i) records[i] = ui_isoauto_min_shutter_records[i];
    /* Stock ends its records with a filler record. */
    records[STOCK_KEYS + 1] = ui_isoauto_min_shutter_records[STOCK_KEYS];
    records[AUTO_KEY] = ui_isoauto_min_shutter_records[0];
    records[AUTO_KEY].word[0] = AUTO_VALUE_CAPTION;
    records[AUTO_KEY].word[1] = AUTO_NAME_CAPTION;
    show_rows();
}
FM_ON(FM_BootScreenOn, init);

void FM_Exposure_minShutterAuto(FM_ExposureMinShutter slowest) { slowest_query = slowest; }

void FM_Exposure_minShutterAutoOffer(bool offer)
{
    offered = offer;
    show_rows();
}

FM_HOOK_WORD((unsigned int)ui_isoauto_min_shutter_menu_node + NODE_CHILDREN, children, ui_isoauto_min_shutter_children, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)ui_isoauto_min_shutter_menu_node + NODE_RECORDS, records, ui_isoauto_min_shutter_records, FM_PHASE_MAIN);
FM_HOOK_WORD((unsigned int)ui_isoauto_min_shutter_fn_node + NODE_CHILDREN, children, ui_isoauto_min_shutter_children, FM_PHASE_STARTUP);
FM_HOOK_WORD((unsigned int)ui_isoauto_min_shutter_fn_node + NODE_RECORDS, records, ui_isoauto_min_shutter_records, FM_PHASE_MAIN);

NATIVE_LAYOUT;
NATIVE_SETTING(min_shutter_menu, min_shutter_menu, (unsigned int)ui_isoauto_min_shutter_menu_node, MIN_SHUTTER_SETTING,
    (const unsigned int *)children, native_values, STOCK_KEYS + 1, 0, 0, 0,
    (unsigned int)&ui_input_settings.slow_shutter_speed_limit, 1, (unsigned int)ui_isoauto_setting_menu_node, 2);
NATIVE_SETTING(min_shutter_function, min_shutter_menu, (unsigned int)ui_isoauto_min_shutter_fn_node, MIN_SHUTTER_SETTING,
    (const unsigned int *)children, native_values, STOCK_KEYS + 1, 0, 0, 0,
    (unsigned int)&ui_input_settings.slow_shutter_speed_limit, 4, 0, 0);

/* X-T3 0x115b4d0: value 15 converts to the AUTO marker. */
static int map_limit(int category, int previous)
{
    if (category == AUTO_KEY && offered) return MIN_SHUTTER_AUTO;
    return conversion_map_selected_value(category, previous);
}
FM_HOOK_CALL(conversion_apply_property_snapshot, conversion_map_selected_value, 1, map_limit);
FM_HOOK_CALL(conversion_apply_property_snapshot, conversion_map_selected_value, 2, map_limit);
FM_HOOK_CALL(conversion_apply_property_snapshot, conversion_map_selected_value, 3, map_limit);
FM_HOOK_CALL(conversion_apply_property_snapshot, conversion_map_selected_value, 4, map_limit);

/* X-T3 0x200add0: every AE read of the limit resolves the marker. Without a
 * focal length the limit is stock's own conversion of value 15. */
static int read_limit(const void *record)
{
    int limit = profile_header_get_signed_word32(record);
    unsigned int focal;
    if (limit != MIN_SHUTTER_AUTO) return limit;
    focal = ui_read_recorded_value_divided_by_ten();
    return focal && slowest_query ? slowest_query(focal) : conversion_map_selected_value(AUTO_KEY, 0);
}
FM_HOOK_CALL(profile_get_resource_signed_word32, profile_header_get_signed_word32, 1, read_limit);
