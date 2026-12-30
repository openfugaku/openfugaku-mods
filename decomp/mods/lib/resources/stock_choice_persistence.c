/* One persistence owner for every extension of a stock setting. */
#include "x70mod.h"
#include "fm_event.h"
#include "fm_custom_slots_exr2.h"
#include "fm_custom_slots_platform.h"
#include "fm_menu_events.h"
#include "api.h"
#include <string.h>
#include "stock_choice_internal.h"
#include "x70_stock_choices.h"
#include "x70_settings.h"
#include "x70_json.h"
#include "../settings/generated/stock-choice/stock_choice_storage_profiles.generated.h"

extern unsigned int x70_settings_current_stock(unsigned int);
extern void x70_settings_apply_stock(unsigned int, unsigned int);
static X70_SHARED unsigned int restoring;
/* Changes made while the shared document is not loaded (boot, or a card
 * change): the next decode keeps them over the card's values. */
static X70_SHARED unsigned int changed_settings, changed_slots;
/* The settings file holds C1 to C7 on every body. A body with fewer banks keeps
 * the others as read, so an SD card shared with a seven-bank body loses none. */
#define FILE_SLOTS 7
_Static_assert(FM_CUSTOM_SLOTS_EXR2_BANKS <= FILE_SLOTS, "a bank has no slot in the settings file");
static X70_SHARED x70_stock_choice_snapshot committed, custom_slots[FILE_SLOTS];
X70_SHARED struct x70_settings_file x70_stock_choice_settings;

static int terminated(const char *text,unsigned int size)
{
    unsigned int i;
    for (i=0; i<size; ++i) if (!text[i]) return 1;
    return 0;
}

void x70_stock_choice_restoring(int begin)
{
    if (begin) ++restoring;
    else if (restoring) --restoring;
}

static const struct x70_persistent_stock_choice *named(const char *name)
{
    unsigned int i;
    for (i=0; i<X70_STOCK_CHOICE_CAPACITY; ++i)
        if (x70_stock_choices[i] && !strcmp(name, x70_stock_choices[i]->settings_key))
            return x70_stock_choices[i];
    return 0;
}

static unsigned int value_key(const struct x70_persistent_stock_choice *choice, const char *name)
{
    unsigned int i;
    for (i=0; i<choice->key_count; ++i)
        if (!strcmp(name, choice->value_names[i])) return choice->first_key+i;
    return X70_MOD_VALUE_NONE;
}

unsigned int x70_stock_choice_snapshot_key(const x70_stock_choice_snapshot *snapshot, unsigned int setting)
{
    unsigned int i;
    if (!snapshot) return X70_MOD_VALUE_NONE;
    for (i=0; i<snapshot->values.n && i<X70_STOCK_CHOICE_CAPACITY; ++i) {
        const settings_stock_choices_values_item_t *item=&snapshot->values.items[i];
        const struct x70_persistent_stock_choice *choice=named(item->setting);
        if (choice && choice->setting==setting && item->value[0]) return value_key(choice, item->value);
    }
    return X70_MOD_VALUE_NONE;
}

int x70_stock_choice_entry_forgotten(const settings_stock_choices_values_item_t *item, unsigned int setting, int stock_only)
{
    const struct x70_persistent_stock_choice *choice=named(item->setting);
    return choice && choice->setting==setting && !(stock_only && item->value[0]);
}

/* The index of choice's key whose native profile code is value, or -1. */
static int profile_key(const struct x70_persistent_stock_choice *choice, unsigned int value)
{
    unsigned int k;
    for (k=0; k<choice->key_count; ++k) {
        unsigned int key=choice->first_key+k;
        if ((choice->profile_value ? choice->profile_value(choice->context,key) : key)==value) return (int)k;
    }
    return -1;
}

int x70_stock_choice_snapshot_add_profile_value(x70_stock_choice_snapshot *snapshot,
                                                  unsigned int setting, unsigned int value)
{
    unsigned int i,j;
    int k;
    if (!snapshot || snapshot->values.n>X70_STOCK_CHOICE_CAPACITY) return -22;
    for (i=0; i<X70_STOCK_CHOICE_CAPACITY; ++i) {
        const struct x70_persistent_stock_choice *choice=x70_stock_choices[i];
        settings_stock_choices_values_item_t *item;
        if (!choice || choice->setting!=setting) continue;
        for (j=0; j<snapshot->values.n; ++j)
            if (!strcmp(snapshot->values.items[j].setting,choice->settings_key)) return 0;
        if ((k=profile_key(choice,value))<0) continue;
        if (snapshot->values.n==X70_STOCK_CHOICE_CAPACITY) return -22;
        item=&snapshot->values.items[snapshot->values.n++];
        memset(item,0,sizeof *item);
        strcpy(item->setting,choice->settings_key);
        strcpy(item->value,choice->value_names[k]);
        return 1;
    }
    return 0;
}

int x70_stock_choice_is_profile_value(const settings_stock_choices_values_item_t *item,
                                      unsigned int setting, unsigned int value)
{
    unsigned int i;
    int k;
    for (i=0; item && i<X70_STOCK_CHOICE_CAPACITY; ++i) {
        const struct x70_persistent_stock_choice *choice=x70_stock_choices[i];
        if (!choice || choice->setting!=setting || (k=profile_key(choice,value))<0) continue;
        return !strcmp(item->setting,choice->settings_key) && !strcmp(item->value,choice->value_names[k]);
    }
    return 0;
}

void x70_stock_choice_snapshot_forget(x70_stock_choice_snapshot *snapshot, unsigned int setting, int stock_only)
{
    unsigned int i=0,n;
    if (!snapshot) return;
    n=snapshot->values.n<X70_STOCK_CHOICE_CAPACITY ? (unsigned int)snapshot->values.n : X70_STOCK_CHOICE_CAPACITY;
    while (i<n) {
        settings_stock_choices_values_item_t *item=&snapshot->values.items[i];
        if (!x70_stock_choice_entry_forgotten(item, setting, stock_only)) { ++i; continue; }
        /* Keep the order and clear the vacated entry: snapshots compare by bytes. */
        memmove(item,item+1,(n-i-1)*sizeof *item);
        memset(&snapshot->values.items[--n],0,sizeof *item);
    }
    snapshot->values.n=n;
}

void x70_stock_choice_capture(x70_stock_choice_snapshot *out, int custom)
{
    unsigned int i;
    memset(out, 0, sizeof *out);
    for (i=0; i<X70_STOCK_CHOICE_CAPACITY; ++i) {
        const struct x70_persistent_stock_choice *choice=x70_stock_choices[i];
        settings_stock_choices_values_item_t *item;
        unsigned int key;
        if (!choice || (custom && !x70_stock_choice_is_custom(choice->setting))) continue;
        item=&out->values.items[out->values.n++];
        strcpy(item->setting, choice->settings_key);
        key=x70_stock_choice_remembered(choice);
        if (key-choice->first_key < choice->key_count)
            strcpy(item->value, choice->value_names[key-choice->first_key]);
        else item->stock=x70_settings_current_stock(choice->setting);
    }
}

int x70_stock_choice_validate(const x70_stock_choice_snapshot *snapshot, int custom)
{
    unsigned int i,j;
    if (snapshot->values.n > X70_STOCK_CHOICE_CAPACITY) return -22;
    for (i=0; i<snapshot->values.n; ++i) {
        const settings_stock_choices_values_item_t *item=&snapshot->values.items[i];
        const struct x70_persistent_stock_choice *choice;
        if (!terminated(item->setting,sizeof item->setting) || !item->setting[0] ||
            !terminated(item->value,sizeof item->value) || item->stock<0 || item->stock>65535) return -22;
        for (j=0; j<i; ++j)
            if (!strcmp(item->setting,snapshot->values.items[j].setting)) return -22;
        choice=named(item->setting);
        /* Uninstalled extensions retain portable names in recipe snapshots. */
        if (!choice) continue;
        if (custom && !x70_stock_choice_is_custom(choice->setting)) return -22;
        if (item->value[0]) {
            if (value_key(choice,item->value)==X70_MOD_VALUE_NONE || item->stock) return -22;
        } else if ((unsigned int)item->stock-choice->first_key < choice->key_count) return -22;
    }
    return 0;
}

int x70_stock_choice_restore(const x70_stock_choice_snapshot *snapshot, int custom, int persist)
{
    unsigned int i,j;
    if (x70_stock_choice_validate(snapshot,custom)<0) return -22;
    ++restoring;
    for (i=0; i<X70_STOCK_CHOICE_CAPACITY; ++i) {
        const struct x70_persistent_stock_choice *choice=x70_stock_choices[i];
        const settings_stock_choices_values_item_t *item=0;
        unsigned int key;
        if (!choice || (custom && !x70_stock_choice_is_custom(choice->setting))) continue;
        for (j=0; j<snapshot->values.n; ++j)
            if (!strcmp(snapshot->values.items[j].setting,choice->settings_key)) item=&snapshot->values.items[j];
        key=item && item->value[0] ? value_key(choice,item->value) : X70_MOD_VALUE_NONE;
        if (key!=X70_MOD_VALUE_NONE) choice->apply(choice->context,key);
        else {
            key=item && custom ? (unsigned int)item->stock : x70_settings_current_stock(choice->setting);
            choice->clear(choice->context,key);
            if (item && custom) x70_settings_apply_stock(choice->setting,key);
        }
    }
    --restoring;
    if (persist)
        for (i=0; i<X70_STOCK_CHOICE_CAPACITY; ++i)
            if (x70_stock_choices[i] && (!custom || x70_stock_choice_is_custom(x70_stock_choices[i]->setting)))
                x70_stock_choice_changed(x70_stock_choices[i]->setting);
    return 0;
}

void x70_stock_choice_changed(unsigned int setting)
{
    const struct x70_persistent_stock_choice *choice=0;
    settings_stock_choices_values_item_t *item=0;
    unsigned int i,key;
    if (restoring || x70_stock_choice_previewing(setting)) return;
    for (i=0; i<X70_STOCK_CHOICE_CAPACITY; ++i)
        if (x70_stock_choices[i] && x70_stock_choices[i]->setting==setting) {
            choice=x70_stock_choices[i];
            if (!x70_settings_loaded(&x70_stock_choice_settings)) changed_settings|=1u<<i;
        }
    if (!choice) return;
    for (i=0; i<committed.values.n; ++i)
        if (!strcmp(committed.values.items[i].setting,choice->settings_key)) item=&committed.values.items[i];
    if (!item) {
        if (committed.values.n==X70_STOCK_CHOICE_CAPACITY) return;
        item=&committed.values.items[committed.values.n++];
    }
    memset(item,0,sizeof *item);
    strcpy(item->setting,choice->settings_key);
    key=x70_stock_choice_remembered(choice);
    if (key-choice->first_key < choice->key_count)
        strcpy(item->value,choice->value_names[key-choice->first_key]);
    FM_NativeSettingsRequestSave(&x70_stock_choice_settings, 0);
}

/* The section's decode and encode run in the serialized settings work and
 * are never live together, so they share one storage. */
static settings_stock_choice_storage_t storage;

/* Copies avoid aliasing separately generated schema namespaces. */
static int decode(const char *text,int length)
{
    static x70_stock_choice_snapshot next;
    unsigned int i;
    if (json_parse_settings_stock_choice_storage_with_len(text,length,&storage)) return -22;
#define SLOT(n) memcpy(&next,&storage.c##n,sizeof next); if (x70_stock_choice_validate(&next,1)<0) return -22;
    SLOT(1) SLOT(2) SLOT(3) SLOT(4) SLOT(5) SLOT(6) SLOT(7)
#undef SLOT
    memcpy(&next,&storage.current,sizeof next);
    if (x70_stock_choice_validate(&next,0)<0) return -22;
    /* Keep only installed owners, then merge choices made during the read.
     * A pending change to one setting must not suppress another's restore. */
    for (i=0; i<next.values.n;) {
        if (!named(next.values.items[i].setting)) next.values.items[i]=next.values.items[--next.values.n];
        else ++i;
    }
    for (i=0; i<X70_STOCK_CHOICE_CAPACITY; ++i) if (changed_settings & (1u<<i)) {
        unsigned int j,k;
        const char *key=x70_stock_choices[i]->settings_key;
        for (j=0; j<committed.values.n; ++j) if (!strcmp(committed.values.items[j].setting,key)) break;
        if (j==committed.values.n) continue;
        for (k=0; k<next.values.n; ++k) if (!strcmp(next.values.items[k].setting,key)) break;
        if (k==next.values.n) ++next.values.n;
        next.values.items[k]=committed.values.items[j];
    }
    committed=next;
#define SLOT(n) if (!(changed_slots & (1u<<(n-1)))) memcpy(&custom_slots[n-1],&storage.c##n,sizeof custom_slots[n-1]);
    SLOT(1) SLOT(2) SLOT(3) SLOT(4) SLOT(5) SLOT(6) SLOT(7)
#undef SLOT
    x70_stock_choice_restore(&committed,0,0);
    changed_settings=changed_slots=0;
    return 1;
}

static int encode(struct x70_json_writer *writer)
{
    memset(&storage,0,sizeof storage);
    memcpy(&storage.current,&committed,sizeof committed);
#define SLOT(n) memcpy(&storage.c##n,&custom_slots[n-1],sizeof custom_slots[n-1]);
    SLOT(1) SLOT(2) SLOT(3) SLOT(4) SLOT(5) SLOT(6) SLOT(7)
#undef SLOT
    return json_emit_settings_stock_choice_storage(&storage,0,writer);
}

X70_SHARED struct x70_settings_file x70_stock_choice_settings=
    X70_SETTINGS_SECTION("stock_choices",decode,encode,0,0,0);

/* Owners enroll from their own FM_BootScreenOn handlers, which run after this
 * library's; FM_BootBackground follows every one of them. */
static void boot(void)
{
    unsigned int i;
    for (i=0; i<X70_STOCK_CHOICE_CAPACITY; ++i)
        if (x70_stock_choices[i]) { x70_settings_start(&x70_stock_choice_settings,300); return; }
}
FM_ON(FM_BootBackground, boot);

/* Unqualified EXR II bodies retain their existing snapshot path. */
static void copy_choices(int from,int to,int use_default,x70_stock_choice_snapshot *snapshot)
{
    if (use_default) memset(snapshot,0,sizeof *snapshot);
    else if (from==FM_CUSTOM_SLOTS_EXR2_LIVE) x70_stock_choice_capture(snapshot,1);
    else *snapshot=custom_slots[from];
    if (to==FM_CUSTOM_SLOTS_EXR2_LIVE) x70_stock_choice_restore(snapshot,1,1);
    else {
        custom_slots[to]=*snapshot;
        if (!x70_settings_loaded(&x70_stock_choice_settings)) changed_slots|=1u<<to;
        FM_NativeSettingsRequestSave(&x70_stock_choice_settings, 0);
    }
}
static __attribute__((noinline)) void copy_choices_on_stack(int from,int to,int use_default)
{
    x70_stock_choice_snapshot snapshot;
    copy_choices(from,to,use_default,&snapshot);
}
/* The copied choices, in BSS (800 bytes), not a local: stock runs this copy
 * on the UI task (task 1, 3,072 bytes) inside its C-slot recall and EDIT/SAVE
 * CUSTOM SETTING chains. One copy at a time; a nested or concurrent copy
 * (none known) takes the old on-stack path. */
static X70_SHARED x70_stock_choice_snapshot copy_snapshot;
static X70_SHARED volatile int copy_busy;
X70_SHARED unsigned int x70_stock_choice_copy_reentries;   /* diagnostics */
static void copy_legacy_choices(int from, int to, int use_default)
{
    unsigned int i,scoped=0;
    for (i=0; i<X70_STOCK_CHOICE_CAPACITY; ++i)
        if (x70_stock_choices[i] && x70_stock_choice_is_custom(x70_stock_choices[i]->setting)) scoped=1;
    if (!scoped) return;
    if (from<0 || from>FM_CUSTOM_SLOTS_EXR2_LIVE || to<0 || to>FM_CUSTOM_SLOTS_EXR2_LIVE) return;
    if (__sync_lock_test_and_set(&copy_busy,1)) {
        ++x70_stock_choice_copy_reentries;
        copy_choices_on_stack(from,to,use_default);
        return;
    }
    copy_choices(from,to,use_default,&copy_snapshot);
    __sync_lock_release(&copy_busy);
}

/* Capture before stock restores the opening edit settings. The X70 journal
 * skips unchanged saves, so recall preserves the bank-number association. */
static FM_CustomSlotIdentity captured;
FM_EVENT(FM_CustomSlotMoment, FM_EVENT_TASK, "native bank copy context", 0, 512);
FM_EVENT_DEFINE(FM_CustomSlotMoment);

static void observe_choices(const struct FM_CustomSlotMoment *moment)
{
    const unsigned int bank = moment->destination.bank;
    if (moment->kind == FM_CUSTOM_SLOT_SAVE && bank < FM_CUSTOM_SLOTS_EXR2_BANKS) {
        if (moment->phase == FM_CUSTOM_SLOT_BEFORE) {
            x70_stock_choice_capture(&copy_snapshot, 1);
            captured = moment->identity;
        } else if (moment->phase == FM_CUSTOM_SLOT_COPIED && captured == moment->identity) {
            captured = 0;
            if (moment->native == FM_CUSTOM_SLOT_NATIVE_DONE) {
                custom_slots[bank] = copy_snapshot;
                if (!x70_settings_loaded(&x70_stock_choice_settings)) changed_slots |= 1u << bank;
                FM_NativeSettingsRequestSave(&x70_stock_choice_settings, 0);
            }
        }
    } else if (moment->native == FM_CUSTOM_SLOT_NATIVE_DONE) {
        const unsigned int source = moment->source.bank;
        if (moment->kind == FM_CUSTOM_SLOT_RESET && moment->phase == FM_CUSTOM_SLOT_COPIED)
            copy_legacy_choices(bank, bank, 1);
        if (source < FM_CUSTOM_SLOTS_EXR2_BANKS &&
            ((moment->kind == FM_CUSTOM_SLOT_RECALL && moment->phase == FM_CUSTOM_SLOT_LIVE_READY) ||
             (moment->kind == FM_CUSTOM_SLOT_EDIT_OPEN && moment->phase == FM_CUSTOM_SLOT_COPIED))) {
            copy_legacy_choices(source, FM_CUSTOM_SLOTS_EXR2_LIVE, 0);
            FM_MenuChanged_emit();
        }
    }
    FM_CustomSlotMoment_emit(moment);
}

static void bind_bank_choices(void)
{
    static const struct FM_CustomSlotsExr2Choices choices = {
        .fields = x70_stock_custom_settings,
        .carries = x70_stock_choice_is_custom,
        .legacy_copy = copy_legacy_choices,
        .observe = observe_choices,
        .changed = FM_MenuChanged_emit,
    };
    FM_CustomSlotsExr2BindChoices(&choices);
}
/* Choice capture and notifications use the live settings and overlay handlers. */
FM_ON(FM_BootBackground, bind_bank_choices);
