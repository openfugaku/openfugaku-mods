#include "fm_custom_slots_exr2.h"
/* Recipe resolution, ordinary loads and stock custom-slot persistence. */
#include "fm_work.h"
#include "fm_features.h"
#include <string.h>
#include "api.h"
#include "x70mod.h"
#include "x70_menu.h"
#include "recipes.h"

#include "x70_dialog.h"
#include "x70_settings.h"
#include "fm_cardio_events.h"
#include "fm_setting_applied.h"
#include "recipes_target.h"
#include "fm_films.h"

/* Stock's record-setting commit: writes both the live input block and the
 * active custom profile. Take the menu option code (domain 0). */
void ui_apply_setting(unsigned int,unsigned int);

extern struct x70_settings_file recipes_settings;
void recipes_menu_refresh(void);

static int record_mode(void)
{ return *(volatile int *)RECIPES_RECORD_MODE_ADDRESS; }

void recipes_issue(struct recipes_report *, int, int, const char *);
/* Stock recall helper is declared with its exact recovered interface. */
void ui_caller_0107f668_helper_3(void);
/* Same film vocabulary/installed code table as apply, without reading or
 * writing any profile. Missing/unknown films have no menu icon. */
int recipes_film_code(const struct recipe *r)
{
    int id;
    if (!FM_BITS_TEST(r->present,RECIPE_FILM)) return -1;
    id = FM_Films_lookup(r->film);
    if (id < 0 || !ui_setting_get_code_lookup_status(RECIPES_UI_SETP_FILM_SIM,id,3,1)) return -1;
    return uicom_map_setting_code(RECIPES_UI_SETP_FILM_SIM,id,3,1);
}
static int index_of(const unsigned short *table, int count, int v)
{
    int i; for (i = 0; i < count; i++) if (table[i] == v) return i;
    return -1;
}
static int wb_key(int wb)
{
    static const unsigned short red[] = {
        RECIPES_UI_SETP_WB_TUNING_R_AUTO,
        RECIPES_UI_SETP_WB_TUNING_R_CLEAR,
        RECIPES_UI_SETP_WB_TUNING_R_CLOUDY,
        RECIPES_UI_SETP_WB_TUNING_R_F_LAMP1,
        RECIPES_UI_SETP_WB_TUNING_R_F_LAMP2,
        RECIPES_UI_SETP_WB_TUNING_R_F_LAMP3,
        RECIPES_UI_SETP_WB_TUNING_R_BULB,
        RECIPES_UI_SETP_WB_TUNING_R_UNDERWATER,
        RECIPES_UI_SETP_WB_TUNING_R_CUSTOM,
        0,
        RECIPES_UI_SETP_WB_TUNING_R_KELVIN
    };
    return wb >= 0 && wb <= 10 ? red[wb] : 0;
}
/* Match the stock active record-mode bank rather than assuming PSAM. */
static int setting_id(int k, int mode, int wb)
{
    static const unsigned short ordinary[] = {
        RECIPES_UI_SETP_FILM_SIM,
        RECIPES_UI_SETP_DRANGE,
        RECIPES_UI_SETP_WB,
        RECIPES_UI_SETP_WB_KELVIN,
        0, 0,
        RECIPES_UI_SETP_HIGHLIGHT,
        RECIPES_UI_SETP_SHADOW,
        RECIPES_UI_SETP_STILLCOLOR,
        RECIPES_UI_SETP_SHARPNESS,
        RECIPES_UI_SETP_NR,
        RECIPES_UI_SETP_ISO_PSAM
    };
    if (k == RECIPE_RED || k == RECIPE_BLUE) {
        /* Keep X70's original expression/code generation unchanged. */
#if RECIPES_UI_SETP_WB_TUNING_B_AUTO-RECIPES_UI_SETP_WB_TUNING_R_AUTO == 11
        int id = wb_key(wb); return id ? id + (k == RECIPE_BLUE ? 11 : 0) : 0;
#else
        int id = wb_key(wb); return id ? id + (k == RECIPE_BLUE ? (RECIPES_UI_SETP_WB_TUNING_B_AUTO-RECIPES_UI_SETP_WB_TUNING_R_AUTO) : 0) : 0;
#endif
    }
    if (k == RECIPE_DR && mode == 31) return RECIPES_UI_SETP_DRANGE_MULTI_EXPO;
    if (k == RECIPE_ISO) return mode == 29 ? RECIPES_UI_SETP_ISO_PANORAMA : mode == 31 ? RECIPES_UI_SETP_ISO_MULTI_EXPO : RECIPES_UI_SETP_ISO_PSAM;
    if (k < RECIPE_AUTO1_BASE) return ordinary[k];
    if (k <= RECIPE_AUTO3_SHUTTER) {
        int preset = (k-RECIPE_AUTO1_BASE)/3, part = (k-RECIPE_AUTO1_BASE)%3;
        int base = part == 0 ? RECIPES_UI_SETP_ISOAUTO_SET_BASE_PSAM : part == 1 ? RECIPES_UI_SETP_ISOAUTO_SET_MAX_PSAM : RECIPES_UI_SETP_ISOAUTO_SET_LOWSPD_SHUT_PSAM;
        return base + preset + (mode == 29 ? 3 : mode == 31 ? -3 : 0);
    }
    return 0;
}
static int vocabulary_input(int k, int v)
{
    if (k == RECIPE_KELVIN) return index_of(recipes_kelvins, 31, v);
    if (k == RECIPE_HIGHLIGHT || k == RECIPE_SHADOW) return 2-v;
    if (k == RECIPE_SHARPNESS || k == RECIPE_NR) { v = recipes_applied_value(k,v); return v >= -2 && v <= 2 ? v+2 : -1; }
    if (k == RECIPE_COLOR) { static const int colors[] = {4,5,0,3,2}; return v >= -2 && v <= 2 ? colors[v+2] : -1; }
    if (k == RECIPE_ISO || (k >= RECIPE_AUTO1_BASE && (k-RECIPE_AUTO1_BASE)%3 == 0)) {
        int i = index_of(recipes_isos, 24, v); return i < 0 ? -1 : i+6;
    }
    if (k >= RECIPE_AUTO1_BASE && (k-RECIPE_AUTO1_BASE)%3 == 1) {
        int i = index_of(recipes_isos, 24, v);
        return i == 7 ? 1 : i == 10 ? 2 : i == 13 ? 3 : i == 16 ? 4 : i == 19 ? 5 : -1;
    }
    if (k >= RECIPE_AUTO1_BASE && (k-RECIPE_AUTO1_BASE)%3 == 2) return index_of(recipes_shutters, 15, v);
    return v;
}
/* Constant EXR II vocabulary checks happen before applying any recipe field.
 * Availability in the current shooting mode remains stock policy. */
int recipes_value_valid(int key,int value)
{
    if(key==RECIPE_FILM || key==RECIPE_EV)return 1;
    if(key==RECIPE_RED || key==RECIPE_BLUE)return value>=-9 && value<=9;
    if(key==RECIPE_ISO && value<0)return value>=-3;
    return vocabulary_input(key,value)>=0;
}
static int vocabulary_value(int k, int input)
{
    if (k == RECIPE_KELVIN) return input >= 0 && input < 31 ? recipes_kelvins[input] : -999;
    if (k == RECIPE_HIGHLIGHT || k == RECIPE_SHADOW) return 2-input;
    if (k == RECIPE_SHARPNESS || k == RECIPE_NR) return input-2;
    if (k == RECIPE_COLOR) { switch (input) { case 4:return -2;case 5:return -1;case 0:return 0;case 3:return 1;case 2:return 2;default:return -999; } }
    if (k == RECIPE_ISO || (k >= RECIPE_AUTO1_BASE && (k-RECIPE_AUTO1_BASE)%3 == 0)) return input >= 6 && input < 30 ? recipes_isos[input-6] : -999;
    if (k >= RECIPE_AUTO1_BASE && (k-RECIPE_AUTO1_BASE)%3 == 1) {
        static const unsigned short max[] = {400,800,1600,3200,6400}; return input >= 1 && input <= 5 ? max[input-1] : -999;
    }
    if (k >= RECIPE_AUTO1_BASE && (k-RECIPE_AUTO1_BASE)%3 == 2) return input >= 0 && input < 15 ? recipes_shutters[input] : -999;
    return input;
}
/* Same vocabulary and stock option-code mapping as apply, without reading
 * any current/stock-slot setting. Page rows use the custom-setting tree's
 * choices (RECIPES_CUSTOM_TREE: X70 0x29). */
static int availability_id(int k, int id);
int recipes_value_stock_key(const struct recipe *r, int k)
{
    int id, input;
    if (!r || k<0 || k>=RECIPE_KEYS || !FM_BITS_TEST(r->present,k)) return -1;
    id=k==RECIPE_ISO ? RECIPES_UI_SETP_ISO : setting_id(k,33,r->values[RECIPE_WB]);
    if (!id) return -1;
    /* AUTO ISO keys name their PSAM storage bank, which has no code table on
     * targets whose native reader maps through the family parent
     * (RECIPES_AUTO_CODE_FROM_PARENT). Read the same parent table the apply
     * path does, or every candidate is rejected and the popup opens empty. */
#ifdef RECIPES_AUTO_CODE_FROM_PARENT
    if (k >= RECIPE_AUTO1_BASE) id = availability_id(k, id);
#endif
    if (k==RECIPE_FILM) {
        input=recipes_film_code(r);
        return input<0 ? -1 : uicom_map_setting_code(id,input,1,0);
    }
    if (k==RECIPE_ISO && r->values[k]<0)
        return uicom_map_setting_code(id,-r->values[k],1,0);
    input=vocabulary_input(k,r->values[k]);
    if (input<0 || !ui_setting_get_code_lookup_status(id,input,3,0)) return -1;
    return uicom_map_setting_code(id,input,3,0);
}
static int availability_id(int k, int id)
{
    if (k == RECIPE_RED || k == RECIPE_BLUE) return RECIPES_UI_SETP_WB_TUNING;
    if (k == RECIPE_ISO) return RECIPES_UI_SETP_ISO_EX; /* stock ISO picker incl. Auto1..3 */
    if (k >= RECIPE_AUTO1_BASE) return (k-RECIPE_AUTO1_BASE)%3 == 0 ? RECIPES_UI_SETP_ISOAUTO_SET_BASE : (k-RECIPE_AUTO1_BASE)%3 == 1 ? RECIPES_UI_SETP_ISOAUTO_SET_MAX : RECIPES_UI_SETP_ISOAUTO_SET_LOWSPD_SHUT;
    return k == RECIPE_DR ? RECIPES_UI_SETP_DRANGE : id;
}
#if defined(RECIPES_ISO_CODE_FROM_PICKER) || defined(RECIPES_AUTO_CODE_FROM_PARENT)
/* Code-table id for a key's storage bank. Targets without bank code tables
 * name the ISO picker or the Auto family parent, whose tables the native
 * reader uses; capture and apply must both map through this id. */
static int code_table_id(int k, int id)
{
    int map_id = k == RECIPE_RED ? RECIPES_UI_SETP_WB_TUNING_R : k == RECIPE_BLUE ? RECIPES_UI_SETP_WB_TUNING_B : id;
#ifdef RECIPES_ISO_CODE_FROM_PICKER
    /* No code table exists for the ISO storage banks on this target; the native ISO reader and apply path map through the picker table. */
    if (k == RECIPE_ISO) map_id = RECIPES_UI_SETP_ISO;
#endif
#ifdef RECIPES_AUTO_CODE_FROM_PARENT
    /* No code table exists for the Auto storage banks on this target; availability_id() names the family parent, whose table the native reader uses. */
    if (k >= RECIPE_AUTO1_BASE) map_id = availability_id(k,id);
#endif
    return map_id;
}
#endif
static const char *key_name(int k)
{
    return recipes_keys[k];
}
static void set_ordinary(int id, int code, int propagate)
{
    if (propagate) ui_setting_set_current_profile_value(id,code,0);
    else ui_profile_setting_write(id,code,0,7);
}
static struct recipe_keys resolve(const struct recipe *r, struct recipes_report *report,
                                  int *codes, int *ids, int mode, int check_available)
{
    int k, input, wb, rejected_wb = 0;
    struct recipe_keys accepted = {{0}};
    wb = uicom_map_setting_code(RECIPES_UI_SETP_WB, ui_profile_setting_read(RECIPES_UI_SETP_WB,0,0,7),1,3);
    if (FM_BITS_TEST(r->present,RECIPE_WB)) wb = r->values[RECIPE_WB];
    /* Validate everything before writing, so file order cannot affect validation. */
    for (k = 0; k < RECIPE_EV; k++) {
        int id;
        if (!FM_BITS_TEST(r->present,k)) continue;
        ids[k] = id = setting_id(k, mode, wb);
        input = k == RECIPE_FILM ? FM_Films_lookup(r->film) : vocabulary_input(k, r->values[k]);
        if (k == RECIPE_FILM && input < 0) { recipes_issue(report,0,RECIPE_MISSING_FILM,key_name(k)); continue; }
        if (k == RECIPE_ISO && r->values[k] < 0) {
            codes[k] = -r->values[k];
            if (codes[k] < 1 || codes[k] > 3) goto unavailable;
            input = uicom_map_setting_code(RECIPES_UI_SETP_ISO,codes[k],1,0);
        } else {
#if defined(RECIPES_ISO_CODE_FROM_PICKER) || defined(RECIPES_AUTO_CODE_FROM_PARENT)
            int map_id = code_table_id(k,id);
#else
            int map_id = k == RECIPE_RED ? RECIPES_UI_SETP_WB_TUNING_R : k == RECIPE_BLUE ? RECIPES_UI_SETP_WB_TUNING_B : id;
#endif
            if (!id || !ui_setting_get_code_lookup_status(map_id,input,3,1)) goto unavailable;
            codes[k] = uicom_map_setting_code(map_id,input,3,1);
            if (k == RECIPE_ISO) input = uicom_map_setting_code(RECIPES_UI_SETP_ISO,codes[k],1,0);
        }
        if (!id || (check_available && !setting_value_is_available(mode,availability_id(k,id),input))) goto unavailable;
        FM_BITS_SET(accepted,k);
        continue;
unavailable:
        if (k == RECIPE_WB) rejected_wb = 1;
        recipes_issue(report,0,RECIPE_UNAVAILABLE,key_name(k));
    }
    if (rejected_wb) {
        for (k = RECIPE_RED; k <= RECIPE_BLUE; k++) if (FM_BITS_TEST(accepted,k)) {
            FM_BITS_CLEAR(accepted,k); recipes_issue(report,0,RECIPE_UNAVAILABLE,"wb_shift");
        }
    }
    return accepted;
}
/* Recompute from the same resolved codes used to load every recipe field.
 * EV is a physical-dial hint, not an applied setting. Unavailable fields and
 * absent extension owners retain stock behavior and cannot mark a recipe. */
int recipes_edited_fields(const struct recipe *r, struct recipe_fields *changed)
{
    int codes[RECIPE_KEYS], ids[RECIPE_KEYS], k, any=0;
    unsigned int id;
    struct recipe_keys accepted, shown;
    struct FM_CustomSet differing;
    if (changed) FM_BITS_ZERO(*changed);
    if (!r || x70_stock_choice_validate(&r->stock_choices,1)<0) return 0;
    accepted=resolve(r,0,codes,ids,record_mode(),1);
    recipes_field_keys(&shown);
    FM_BITS_AND(accepted,shown);
    /* KELVIN is the white balance only in its Kelvin mode (as edit.c compares
     * it); some bodies (X100T 1.11) do not keep it under another mode. AUTO
     * ISO presets past the body's own count are not held by its firmware. */
    if (!FM_BITS_TEST(accepted,RECIPE_WB) || r->values[RECIPE_WB]!=10) FM_BITS_CLEAR(accepted,RECIPE_KELVIN);
    for (k=RECIPE_AUTO1_BASE+3*RECIPES_AUTO_PRESETS; k<=RECIPE_AUTO3_SHUTTER; ++k) FM_BITS_CLEAR(accepted,k);
    for (k=0; k<RECIPE_EV; ++k)
        if (FM_BITS_TEST(accepted,k) && ui_profile_setting_read(ids[k],0,0,7)!=codes[k]) {
            any=1;
            if (changed) FM_BITS_SET(*changed,k);
        }
    if (FM_CustomSettings_differences(&r->custom,&differing)) {
        any=1;
        for (id=0; changed && id<FM_CUSTOM_SETTINGS; ++id)
            if (FM_BITS_TEST(differing,id)) FM_BITS_SET(*changed,RECIPE_CUSTOM_FIELD(id));
    }
    return any;
}
/* "-5".."+5" as the menus show a signed number: "0", else a sign. */
static void signed_text(char *out, int value)
{
    int i=0;
    if(value<0){out[i++]='-';value=-value;}else if(value>0)out[i++]='+';
    if(value>=10)out[i++]=(char)('0'+value/10);
    out[i++]=(char)('0'+value%10);
    out[i]=0;
}
/* The differing values of the custom settings in `mask`, labeled by their owners. */
int recipes_custom_rows(const struct recipe *before, const struct recipe *after, const struct recipe_fields *fields,
                        struct x70_dialog_review_row *rows)
{
#if FM_CUSTOM_INTEGER_VALUES
    static char numbers[2*FM_CUSTOM_INTEGER_VALUES][5];
    unsigned int numeric=0;
#endif
#if FM_CUSTOM_WIDE_VALUES
    static char ratios[2*FM_CUSTOM_WIDE_VALUES][FM_CUSTOM_RATIO_TEXT];
#endif
    unsigned int id, i;
    int count=0;
    for (id=0; id<FM_CUSTOM_SETTINGS; ++id) {
        const struct FM_CustomSetting *owner=FM_CustomSetting_owner(id);
        const struct fm_custom_setting_format *format=&fm_custom_setting_formats[id];
        if (!FM_CustomSetting_controlled(id) || !FM_BITS_TEST(*fields,RECIPE_CUSTOM_FIELD(id))) continue;
        int had=FM_CustomValues_has(&before->custom,id), has=FM_CustomValues_has(&after->custom,id);
        for (i=0; i<format->count; ++i) {
            unsigned int value=format->first+i;
            const struct FM_CustomValue *text=&owner->values[i];
            int from=FM_CustomValues_get(&before->custom,value), to=FM_CustomValues_get(&after->custom,value);
            if (had==has&&(!has||from==to)) continue;
            char *first=0, *second=0;
#if FM_CUSTOM_WIDE_VALUES
            unsigned int storage=fm_custom_value_formats[value].storage;
            if (storage>=FM_CUSTOM_WIDE_STORAGE) {
                first=ratios[2*(storage-FM_CUSTOM_WIDE_STORAGE)];
                second=ratios[2*(storage-FM_CUSTOM_WIDE_STORAGE)+1];
            }
#endif
#if FM_CUSTOM_INTEGER_VALUES
            if (!first && !text->texts && numeric<FM_CUSTOM_INTEGER_VALUES) {
                first=numbers[2*numeric];
                second=numbers[2*numeric+1];
                ++numeric;
            }
#endif
            const char *from_text=had?recipes_custom_text(value,from,first):"--";
            const char *to_text=has?recipes_custom_text(value,to,second):"--";
            rows[count++]=(struct x70_dialog_review_row){.label=text->label,.short_label=text->short_label,
                .before={0,from_text},.after={0,to_text}};
        }
    }
    return count;
}
const char *recipes_custom_text(unsigned int value, int stored, char *number)
{
    const struct FM_CustomValue *description=FM_CustomValue_description(value);
    const struct FM_CustomChoices *choices=FM_CustomValue_choices(value);
    if (!FM_CustomValue_valid(value,stored)) return "--";
    if (choices && number) {
        choices->text(stored,number);
        return number;
    }
    if (description&&description->texts) return description->texts[stored-fm_custom_value_formats[value].minimum];
    if (!number) return "--";
    signed_text(number,stored);
    return number;
}
/* The named choices a recipe restores. A setting the recipe applies as an
 * ordinary value keeps that value: its stock fallback in the snapshot was
 * captured with it, or is stale after an edit of that value. A named
 * extension choice (NR OFF) still takes precedence over the ordinary value. */
static void applied_choices(const struct recipe *r, const struct recipe_keys *applied, const int *ids,
                            x70_stock_choice_snapshot *out)
{
    int k;
    *out=r->stock_choices;
    for (k=0; k<RECIPE_EV; ++k) if (FM_BITS_TEST(*applied,k)) x70_stock_choice_snapshot_forget(out,(unsigned int)ids[k],1);
}
/* Whether applied_choices drops this saved entry. */
static int applied_forgets(const settings_stock_choices_values_item_t *item, const struct recipe_keys *applied,
                           const int *ids)
{
    int k;
    for (k=0; k<RECIPE_EV; ++k)
        if (FM_BITS_TEST(*applied,k) && x70_stock_choice_entry_forgotten(item,(unsigned int)ids[k],1)) return 1;
    return 0;
}
/* The live snapshot recipes_edited compares against a recipe, in BSS (800
 * bytes): recipes_edited runs in menu row callbacks on the stock UI task
 * (UPDATE/REVERT visibility) and in text callbacks on UILIB, which draws the
 * loaded row's " *" and Q's title, and both tasks' stacks are small (NOTES.md,
 * "UI task stack"; the card 20261106 freeze). One task at a time uses it; a
 * caller on the other task meanwhile gets the previous answer, so the
 * asterisk is at worst one redraw late. */
X70_SHARED static x70_stock_choice_snapshot edited_live;
X70_SHARED static volatile int edited_busy;
X70_SHARED static int edited_last;
X70_SHARED unsigned int recipes_edited_reentries;   /* diagnostics */
static int edited_choices(const struct recipe *r, const struct recipe_keys *accepted, const int *codes, const int *ids)
{
    unsigned int i,j,n=(unsigned int)r->stock_choices.values.n;
    const x70_stock_choice_snapshot *saved_choices=&r->stock_choices;
    x70_stock_choice_capture(&edited_live,1);
    for (i=0; i<edited_live.values.n; ++i) {
        const settings_stock_choices_values_item_t *live=&edited_live.values.items[i];
        for (j=0; j<n; ++j) {
            const settings_stock_choices_values_item_t *saved=&saved_choices->values.items[j];
            if (applied_forgets(saved,accepted,ids)) continue;
            if (!strcmp(live->setting,saved->setting) &&
                (strcmp(live->value,saved->value) || (!live->value[0] && live->stock!=saved->stock))) return 1;
            if (!strcmp(live->setting,saved->setting)) break;
        }
        /* apply() restores a film without a saved choice through the
         * extension that owns its profile value. */
        if (j==n && live->value[0] && !(FM_BITS_TEST(*accepted,RECIPE_FILM) &&
                x70_stock_choice_is_profile_value(live,ids[RECIPE_FILM],codes[RECIPE_FILM]))) return 1;
    }
    return 0;
}
/* Not inlined: its code and id arrays are on the stack only here, never under
 * recipes_edited_fields, which has its own (NOTES.md, "UI task stack"). */
static __attribute__((noinline)) int edited_saved_choices(const struct recipe *r)
{
    struct recipe_keys accepted;
    int codes[RECIPE_KEYS], ids[RECIPE_KEYS], result;
    accepted=resolve(r,0,codes,ids,record_mode(),1);
    if (edited_busy) { ++recipes_edited_reentries; return edited_last; }
    edited_busy=1;
    result=edited_choices(r,&accepted,codes,ids);
    edited_last=result;
    edited_busy=0;
    return result;
}
int recipes_edited(const struct recipe *r)
{
    if (!r || x70_stock_choice_validate(&r->stock_choices,1)<0) return 0;
    return recipes_edited_fields(r,0) || edited_saved_choices(r);
}
/* Tests call it by symbol. */
X70_TOOL_ENTRY(recipes_edited);
/* The named choices apply() restores, in BSS (800 bytes), not a local: apply
 * runs on the stock UI task (task 1, 3,072 bytes) under the Q/Fn controller,
 * list LOAD/REVERT, posted edit applies and DISPOSABLE start, where it was the
 * deepest recipes frame (NOTES.md, "UI task stack: apply"). Every caller is
 * on task 1, one apply at a time; a nested or concurrent apply (none known)
 * takes the old on-stack path, so behavior never depends on the guard. */
X70_SHARED static x70_stock_choice_snapshot apply_snapshot;
X70_SHARED static volatile int apply_busy;
int recipes_applying(void) { return apply_busy; }
X70_SHARED unsigned int recipes_apply_reentries;   /* diagnostics */
static int apply_with(const struct recipe *r, struct recipes_report *report, int propagate, int mirror_banks,
                      x70_stock_choice_snapshot *choices);
static __attribute__((noinline)) int apply_on_stack(const struct recipe *r, struct recipes_report *report,
                                                    int propagate, int mirror_banks)
{
    x70_stock_choice_snapshot choices;
    return apply_with(r,report,propagate,mirror_banks,&choices);
}
static int apply(const struct recipe *r, struct recipes_report *report, int propagate, int mirror_banks)
{
    int result;
    if (__sync_lock_test_and_set(&apply_busy,1)) {
        ++recipes_apply_reentries;
        return apply_on_stack(r,report,propagate,mirror_banks);
    }
    result=apply_with(r,report,propagate,mirror_banks,&apply_snapshot);
    __sync_lock_release(&apply_busy);
    return result;
}
/* ui_apply_setting takes the stock popup's key: the row of the setting's
 * code table (domain 0), not the recipe's input value (domain 3). The rows
 * are not in input order on EXR II (AUTO, CUSTOM 1, CUSTOM 2, K, DAYLIGHT,
 * ...), so the table maps one to the other on every body. */
static unsigned int wb_apply_key(unsigned int id, int input)
{
    return (unsigned int)uicom_map_setting_code(id,input,3,0);
}
static int apply_with(const struct recipe *r, struct recipes_report *report, int propagate, int mirror_banks,
                      x70_stock_choice_snapshot *choices)
{
    int codes[RECIPE_KEYS], ids[RECIPE_KEYS], k, mode=record_mode();
    int wb;
    struct recipe_keys accepted;
    if (!r || x70_stock_choice_validate(&r->stock_choices,1)<0) return -2;
    wb=uicom_map_setting_code(RECIPES_UI_SETP_WB,ui_profile_setting_read(RECIPES_UI_SETP_WB,0,0,7),1,3);
    if (FM_BITS_TEST(r->present,RECIPE_WB)) wb=r->values[RECIPE_WB];
    accepted=resolve(r,report,codes,ids,mode,1);
    applied_choices(r,&accepted,ids,choices);
    /* A film value that belongs to an extension of FILM SIMULATION is
     * restored through that extension's named choice. */
    if (FM_BITS_TEST(accepted,RECIPE_FILM))
        if (x70_stock_choice_snapshot_add_profile_value(choices,ids[RECIPE_FILM],codes[RECIPE_FILM])<0)
            return -2;
    /* A custom setting that holds stock settings (D RANGE PRIORITY) lets go
     * of them, so the values below become its starting point. */
    FM_CustomSettings_release();
    /* An active extension of a setting (NR OFF) owns its stock writes:
     * release the ones the recipe does not name before its ordinary values,
     * then restore the named ones over them. */
    x70_stock_choice_restore(choices,1,0);
    for (k = 0; k < RECIPE_EV; k++) if (FM_BITS_TEST(accepted,k)) {
        int other;
        /* Stock's setting commit is the only path that writes the white
         * balance mode into the live input block; profile recall applies the
         * other record fields from profile 7 through the helper below. */
        if (k == RECIPE_WB && propagate) {
            ui_apply_setting((unsigned int)ids[k], wb_apply_key((unsigned int)ids[k],vocabulary_input(k,r->values[k])));
            set_ordinary(ids[k],codes[k],0);
        } else {
            set_ordinary(ids[k],codes[k],propagate);
        }
        /* One named recipe has one value per key. Mirror it into the ordinary
         * multi-exposure/panorama/PSAM banks that stock custom recall copies.
         * Verified code tables are identical within each family (NOTES.md). */
        if (mirror_banks && k == RECIPE_DR) {
            other = ids[k] == RECIPES_UI_SETP_DRANGE ? RECIPES_UI_SETP_DRANGE_MULTI_EXPO : RECIPES_UI_SETP_DRANGE;
            set_ordinary(other,codes[k],propagate);
        } else if (mirror_banks && (k == RECIPE_ISO || k >= RECIPE_AUTO1_BASE)) {
            int bank;
            static const int modes[] = {33,31,29};
            for (bank = 0; bank < 3; bank++) {
                other = setting_id(k,modes[bank],wb);
                if (other != ids[k]) set_ordinary(other,codes[k],propagate);
            }
        }
        if (report) report->applied++;
    }
    if (FM_BITS_ANY(accepted) && propagate) ui_caller_0107f668_helper_3();
    x70_stock_choice_restore(choices,1,propagate && mirror_banks);
    FM_CustomSettings_apply(&r->custom,propagate && mirror_banks,FM_CUSTOM_RECALL);
    /* Own active slot separately; stock UI selection is none, no slot recall. */
    *(volatile unsigned char *)RECIPES_SELECTED_CUSTOM_ADDRESS = 7;
    return report ? report->total : 0;
}
int recipes_apply(const struct recipe *r, struct recipes_report *report)
{ return apply(r,report,1,1); }
/* A preview affects only the active mode covered by stock's Q snapshot.
 * Accepted recall mirrors the recipe across mode banks. BASE restoration
 * belongs to stock's snapshot APIs, not direct backup-image writes. */
int recipes_apply_preview(const struct recipe *r)
{ return apply(r,0,1,0); }
/* Profile 7 is the current settings, with their named extensions and the
 * extension owners' values; 0..6 are stock C1..C7, which hold only stock's
 * custom-slot fields in their PSAM bank (as recipes_write_stock stores them). */
static int capture(struct recipe *r, const char *name, struct recipes_report *report, int profile)
{
    int k, input, v, wb, current = profile == 7, mode = current ? record_mode() : 33;
    const char *s;
    if (!r || !name) return -2;
    memset(r,0,sizeof *r);
    FM_CustomValues_defaults(&r->custom);
    if (report) memset(report,0,sizeof *report);
    if (!FM_RecipeName_copy(r->name,name,RECIPES_NAME_MAX+1)) return -2;
    if (current) {
        x70_stock_choice_capture(&r->stock_choices,1);
        /* A live state with no carried form (GRAIN EFFECT AUTO) is reported, not rounded. */
        {
            unsigned int id;
            struct FM_CustomSet unavailable;
            (void)FM_CustomSettings_capture(&r->custom, &unavailable);
            for (id=0; id<FM_CUSTOM_SETTINGS; ++id)
                if (FM_BITS_TEST(unavailable,id)) recipes_issue(report,0,RECIPE_UNAVAILABLE,fm_custom_setting_formats[id].id);
        }
    }
    wb = uicom_map_setting_code(RECIPES_UI_SETP_WB,FM_CustomSlotsExr2ReadCode(RECIPES_UI_SETP_WB, profile, false),1,3);
    for (k = 0; k < RECIPE_EV; k++) {
        int id = setting_id(k,mode,wb), map_id;
        if (!id) { recipes_issue(report,0,RECIPE_UNAVAILABLE,key_name(k)); continue; }
        /* A field the C slot does not hold stays out of its recipe. */
        if (!current && !FM_CustomSlotsExr2Carries(id)) continue;
        v = FM_CustomSlotsExr2ReadCode(id, profile, false);
#if defined(RECIPES_ISO_CODE_FROM_PICKER) || defined(RECIPES_AUTO_CODE_FROM_PARENT)
        map_id = code_table_id(k,id);
#else
        map_id = k == RECIPE_RED ? RECIPES_UI_SETP_WB_TUNING_R : k == RECIPE_BLUE ? RECIPES_UI_SETP_WB_TUNING_B : id;
#endif
        if (!ui_setting_get_code_lookup_status(map_id,v,1,3)) { recipes_issue(report,0,RECIPE_BAD_VALUE,key_name(k)); continue; }
        input = uicom_map_setting_code(map_id,v,1,3);
        if (k == RECIPE_FILM) {
            s = recipes_film_name(input);
            if (!s || !FM_RecipeName_copy(r->film,s,RECIPES_NAME_MAX+1)) { recipes_issue(report,0,RECIPE_MISSING_FILM,"film"); continue; }
        } else if (k == RECIPE_ISO && v >= 1 && v <= 3) r->values[k] = -v;
        else {
            v = vocabulary_value(k,input);
            if (v == -999) { recipes_issue(report,0,RECIPE_BAD_VALUE,key_name(k)); continue; }
            r->values[k] = v;
        }
        FM_BITS_SET(r->present,k);
    }
    return report ? report->total : 0;
}
int recipes_capture(struct recipe *r, const char *name, struct recipes_report *report)
{ return capture(r,name,report,7); }
int recipes_capture_stock(struct recipe *r, const char *name, int slot)
{ return slot >= 1 && slot <= 7 ? capture(r,name,0,slot-1) : -2; }

int recipes_stock_default(int slot)
{
    return slot >= 1 && slot <= FM_CUSTOM_SLOTS_EXR2_BANKS &&
        !FM_CustomSlotsExr2Differs(slot - 1, slot - 1, true);
}

/* The card timer serializes pin writes and has a shallow stock stack. */
static struct FM_CustomSlotsExr2Code stock_writes[RECIPE_EV * 3];
int recipes_write_stock(const struct recipe *r, int slot)
{
    int codes[RECIPE_KEYS], ids[RECIPE_KEYS];
    static const int modes[] = {33, 31, 29};
    if (!r || slot < 1 || slot > FM_CUSTOM_SLOTS_EXR2_BANKS ||
        x70_stock_choice_validate(&r->stock_choices, 1) < 0) return -2;
    /* A pin stores values hidden by the current shooting mode as long as
     * they pass the native code-table validation. */
    const struct recipe_keys accepted = resolve(r, 0, codes, ids, 33, 0);
    const int wb = r->values[RECIPE_WB];
    size_t count = 0;
    for (int key = 0; key < RECIPE_EV; ++key) {
        if (FM_BITS_TEST(r->present, key) && FM_CustomSlotsExr2Carries(setting_id(key, 33, wb)) &&
            !FM_BITS_TEST(accepted, key)) return -4;
        if (!FM_BITS_TEST(accepted, key)) continue;
        const int banks = key == RECIPE_DR || key == RECIPE_ISO || key >= RECIPE_AUTO1_BASE ? 3 : 1;
        for (int bank = 0; bank < banks; ++bank) {
            const int id = setting_id(key, modes[bank], wb);
            if (FM_CustomSlotsExr2Carries(id))
                stock_writes[count++] = (struct FM_CustomSlotsExr2Code){id, codes[key]};
        }
    }
    return FM_CustomSlotsExr2Write(slot - 1, RECIPES_UI_SETP_REC_LCDDISP, stock_writes, count) ==
        FM_CUSTOM_SLOT_NATIVE_DONE ? 0 : -7;
}
/* A camera-resident C slot has no named extensions: restoring this empty
 * snapshot clears them. Constant, not an 800-byte local: Q and Fn previews
 * run this on the UI task (NOTES.md, "UI task stack"). */
static const x70_stock_choice_snapshot recipes_no_choices;
/* Setting 49 (named UI_SETP_FILM_SIM_SET) is SCREEN SET-UP > PREVIEW PIC.
 * EFFECT on the X70: 0 ON, 1 OFF. A slot's film is UI_SETP_FILM_SIM (410),
 * written with the other pinned fields. Earlier pins also stored the film
 * code in setting 49, so recalling the slot turned PREVIEW PIC. EFFECT off
 * and every color film looked alike in live view. A value above 1 is none of
 * the setting's choices: it means ON. */
static int preview_effect_invalid(int profile)
{
    return (unsigned int)FM_CustomSlotsExr2ReadCode(RECIPES_UI_SETP_FILM_SIM_SET, profile, false)>1u;
}
/* UI task, once per boot. Slots are repaired in RAM only (no flash write):
 * stock recall copies the RAM slot, and the next pin saves a clean one. */
void recipes_repair_preview_effect(void)
{
    int profile;
    if(!FM_CustomSlotsExr2Carries(RECIPES_UI_SETP_FILM_SIM_SET))return;
    for(profile=0;profile<7;++profile)
        if(preview_effect_invalid(profile))FM_CustomSlotsExr2WriteCode(RECIPES_UI_SETP_FILM_SIM_SET, profile, 0);
    if(preview_effect_invalid(7)){
        FM_CustomSlotsExr2WriteCode(RECIPES_UI_SETP_FILM_SIM_SET, FM_CUSTOM_SLOTS_EXR2_LIVE, 0);
        ui_caller_0107f668_helper_3();
    }
}
/* Stock's setting commit is the only path that writes the white balance mode
 * into the live input block (apply_with). It takes the popup's key. */
unsigned int recipes_white_balance(void)
{
    return (unsigned int)uicom_map_setting_code(RECIPES_UI_SETP_WB,ui_profile_setting_read(RECIPES_UI_SETP_WB,0,0,7),1,0);
}
void recipes_commit_white_balance(unsigned int key) { ui_apply_setting(RECIPES_UI_SETP_WB,key); }
static int apply_stock(int slot,int persist)
{
    struct FM_CustomValues none;
    /* As for a recipe: a custom setting that holds stock settings lets go of
     * them, so the slot's values become its starting point. */
    FM_CustomSettings_release();
    const FM_CustomSlotIdentity recall = FM_CustomSlotsExr2Recall(slot - 1, FM_CUSTOM_SLOT_ORIGIN_COMMAND);
    if (!recall) return -4;
    if(preview_effect_invalid(7))FM_CustomSlotsExr2WriteCode(RECIPES_UI_SETP_FILM_SIM_SET, FM_CUSTOM_SLOTS_EXR2_LIVE, 0);
    x70_stock_choice_restore(&recipes_no_choices,1,0);
    recipes_commit_white_balance(recipes_white_balance());
    ui_caller_0107f668_helper_3();
    /* The slot's named choices. The observer keeps them, except in a preview. */
    if(!persist)x70_stock_choice_restoring(1);
    FM_CustomSlotsExr2RecallReady(recall);
    if(!persist)x70_stock_choice_restoring(0);
    /* No C slot holds the custom settings: they get what a file that names
     * none of them gives, so nothing of the previous recipe stays. */
    FM_CustomValues_defaults(&none);
    FM_CustomSettings_apply(&none,persist,FM_CUSTOM_RECALL);
    *(volatile unsigned char *)RECIPES_SELECTED_CUSTOM_ADDRESS = 7;
    return 0;
}
int recipes_apply_stock(int slot,int persist)
{
    int result,nested;
    if (slot < 1 || slot > FM_CUSTOM_SLOTS_EXR2_BANKS) return -2;
    nested=__sync_lock_test_and_set(&apply_busy,1);
    result=apply_stock(slot,persist);
    if(!nested)__sync_lock_release(&apply_busy);
    return result;
}
void recipes_persist_live_choices(void)
{
    struct FM_CustomValues live;
    x70_stock_choice_capture(&apply_snapshot,1);
    x70_stock_choice_restore(&apply_snapshot,1,1);
    FM_CustomValues_defaults(&live);
    (void)FM_CustomSettings_capture(&live,0);
    FM_CustomSettings_apply(&live,1,FM_CUSTOM_RECALL);
}
int recipes_stock_edited(int slot)
{
    return slot >= 1 && slot <= FM_CUSTOM_SLOTS_EXR2_BANKS &&
        FM_CustomSlotsExr2Differs(slot - 1, FM_CUSTOM_SLOTS_EXR2_LIVE, false);
}

/* ---- CURRENT ----------------------------------------------------------
 *
 * CURRENT is a catalog file plus its place. recipes_slots.current persists
 * the filename, so a library file survives a restart; recipes_status.current
 * is the resolved catalog index. The live settings are never changed by an
 * edit of a file; only recipes_select() and recipes_reset_changes() apply. */

/* The keys the stock UI applied since the last auto-update (UI task and
 * the recipes timer). */
X70_SHARED static struct recipe_keys auto_fields;

static void persist_current_state(void)
{
    recipes_slots.auto_update = recipes_auto_update ? 1 : 0;
    FM_NativeSettingsRequestSave(&recipes_settings, 0);
}

int recipes_current(void)
{
    int index = recipes_status.current;
    if (index >= 0 && index < recipes_status.count && recipes_catalog_file(index) &&
        (!recipes_slots.current[0] || FM_RecipeName_equal(recipes_slots.current, recipes_files[index].file)))
        return index;
    if (recipes_slots.current[0]) {
        index = recipes_find_file(recipes_slots.current);
        if (index >= 0) {
            recipes_status.current = index;
            return index;
        }
    }
    return -1;
}

int recipes_differences(int index, struct recipe_fields *fields)
{
    const struct recipe *r = recipes_recipe(index);
    if (!r) {
        if (fields) FM_BITS_ZERO(*fields);
        return 0;
    }
    return recipes_edited_fields(r, fields);
}

void recipes_unselect(void)
{
    recipes_cache_current(-1);
    recipes_status.active = 0;
    recipes_slots.active = 0;
    recipes_status.ev_present = 0;
    recipes_status.ev_thirds = 0;
    recipes_status.result = 0;
    recipes_recall_publish(7);
    recipes_status.generation++;
    persist_current_state();
    recipes_menu_refresh();
}

int recipes_reset_changes(void)
{
    int index = recipes_current();
    const struct recipe *r = recipes_recipe(index);
    if (!r) return -4;
    recipes_apply(r, &recipes_status.report);
    recipes_status.ev_present = !!FM_BITS_TEST(r->present,RECIPE_EV);
    recipes_status.ev_thirds = r->values[RECIPE_EV];
    recipes_status.generation++;
    return 0;
}

static void merge_live(struct recipe *out, const struct recipe *live, const struct recipe_fields *fields)
{
    int k;
    unsigned int id;
    struct FM_CustomSet custom = {{0}};
    for (k = 0; k < RECIPE_EV; ++k) {
        if (!FM_BITS_TEST(*fields,k) || !FM_BITS_TEST(live->present,k)) continue;
        FM_BITS_SET(out->present,k);
        out->values[k] = live->values[k];
        if (k == RECIPE_FILM) strcpy(out->film, live->film);
    }
    for (id = 0; id < FM_CUSTOM_SETTINGS; ++id)
        if (FM_BITS_TEST(*fields, RECIPE_CUSTOM_FIELD(id))) FM_BITS_SET(custom, id);
    FM_CustomValues_copy(&out->custom, &live->custom, &custom);
}

/* The captured and merged recipes of a save or an auto-update, in BSS, not
 * two ~1 KB locals: auto-update runs inside stock's setting commit on the UI
 * task (task 1, 3,072 bytes) and its retry on the timer task, and the saves
 * run in menu callbacks on the UI task (NOTES.md, "UI task stack"). One user
 * at a time; recipes_write copies the result before the buffers are free. */
X70_SHARED static struct recipe scratch_live, scratch_updated;
X70_SHARED static volatile int scratch_busy;
static int scratch_take(void) { return !__sync_lock_test_and_set(&scratch_busy,1); }
static void scratch_release(void) { __sync_lock_release(&scratch_busy); }

int recipes_save_changes(void)
{
    int index = recipes_current(), rc;
    const struct recipe *file = recipes_recipe(index);
    struct recipe *live = &scratch_live;
    if (index < 0 || !file) return -4;
    if (file->protected) return -13;
    if (!scratch_take()) return -4;
    if (recipes_capture(live, file->name, &recipes_status.report) < 0) { scratch_release(); return -2; }
    if (FM_BITS_TEST(file->present,RECIPE_EV)) {
        FM_BITS_SET(live->present,RECIPE_EV);
        live->values[RECIPE_EV] = file->values[RECIPE_EV];
    }
    rc = recipes_write(index, live);
    scratch_release();
    return rc;
}

int recipes_save_from_current(int index, const struct recipe_fields *fields)
{
    const struct recipe *file = recipes_recipe(index);
    int rc;
    if (index < 0 || index >= recipes_status.count) return -4;
    if (!file) {
        int rc = recipes_load(index);
        return rc < 0 ? rc : 0;
    }
    if (file->protected) return -13;
    if (!fields || !FM_BITS_ANY(*fields)) return 0;
    if (!scratch_take()) return -4;
    if (recipes_capture(&scratch_live, file->name, &recipes_status.report) < 0) { scratch_release(); return -2; }
    scratch_updated = *file;
    merge_live(&scratch_updated, &scratch_live, fields);
    rc = recipes_write(index, &scratch_updated);
    scratch_release();
    return rc;
}

int recipes_set_auto_update(int on)
{
    on = on ? 1 : 0;
    /* The menu's toggle action has already stored recipes_auto_update; the
     * saved map field still tells whether this is a change. */
    if (recipes_auto_update == on && recipes_slots.auto_update == on) return 0;
    recipes_auto_update = on;
    recipes_slots.auto_update = on;
    FM_NativeSettingsRequestSave(&recipes_settings, 0);
    return 0;
}
/* Tests call it by symbol; the menu reaches it through its AUTO-UPDATE row. */
X70_TOOL_ENTRY(recipes_set_auto_update);

static void settings_published(const struct FM_SettingsChanged *event)
{
    if (event->file == &recipes_settings)
        recipes_auto_update = recipes_slots.auto_update ? 1 : 0;
}
FM_ON(FM_SettingsChanged, settings_published);

/* Stock setting -> recipe key, in the active mode and WB bank. */
static int applied_key(unsigned int setting)
{
    int k, mode = record_mode();
    int wb = uicom_map_setting_code(RECIPES_UI_SETP_WB,
        ui_profile_setting_read(RECIPES_UI_SETP_WB, 0, 0, 7), 1, 3);
    for (k = 0; k < RECIPE_EV; ++k)
        if (setting_id(k, mode, wb) == (int)setting) return k;
    return -1;
}

static void auto_update_apply(void);
static void auto_update_run(void) { auto_update_apply(); }
FM_WORK_DEFINE(auto_update, auto_update_run, FM_PHASE_MAIN);
/* Stock has already applied the setting, so the live value is the one to
 * keep. This runs on the UI task; a busy writer retries on the timer. */
static void setting_applied(const struct FM_SettingApplied *event)
{
    int key;
    if (!recipes_auto_update || FM_FEATURE_HIDDEN() || recipes_current() < 0 || !recipes_live_is_current()) return;
    key = applied_key(event->setting);
    if (key < 0) return;
    FM_BITS_SET(auto_fields,key);
    if (key == RECIPE_WB) FM_BITS_SET(auto_fields,RECIPE_KELVIN);
    auto_update_apply();
}
FM_ON(FM_SettingApplied, setting_applied);

static void auto_update_apply(void)
{
    struct recipe_keys fields = auto_fields;
    int index = recipes_current(), k;
    const struct recipe *file;
    struct recipe *live = &scratch_live, *updated = &scratch_updated;
    if (!FM_BITS_ANY(fields)) return;
    if (!recipes_auto_update || index < 0) { FM_BITS_ZERO(auto_fields); return; }
    file = recipes_recipe(index);
    if (!file) {
        if (recipes_load(index) >= 0) (void)FM_Work_scheduleAfter(&auto_update, 20);
        else FM_BITS_ZERO(auto_fields);
        return;
    }
    if (file->protected || recipes_status.busy) {
        if (recipes_status.busy) (void)FM_Work_scheduleAfter(&auto_update, 20);
        else FM_BITS_ZERO(auto_fields);
        return;
    }
    if (!scratch_take()) { (void)FM_Work_scheduleAfter(&auto_update, 20); return; }
    if (recipes_capture(live, file->name, 0) < 0) { scratch_release(); FM_BITS_ZERO(auto_fields); return; }
    *updated = *file;
    for (k = 0; k < RECIPE_EV; ++k) {
        if (!FM_BITS_TEST(fields,k) || !FM_BITS_TEST(live->present,k)) continue;
        FM_BITS_SET(updated->present,k);
        updated->values[k] = live->values[k];
        if (k == RECIPE_FILM) strcpy(updated->film, live->film);
    }
    FM_BITS_ZERO(auto_fields);
    if (recipes_write(index, updated) < 0) auto_fields = fields;
    scratch_release();
}
