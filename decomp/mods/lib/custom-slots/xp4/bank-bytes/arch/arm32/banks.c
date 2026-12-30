/* Custom setting banks for an XP4 body whose custom setting service loads and stores one profile at a
 * time (the X-E4 2.01 and the X-S10 3.11). It serves the interface of the enclosing xp4 part
 * (fm_custom_slots_xp4.h) and these moments:
 *   - Save is one entry, or two where a body has a second save route (FM_CUSTOM_SLOTS_SAVE_ALT). Each
 *     copies the live settings into the selected bank, so the moment opens at that entry with the live
 *     settings as its source: a before subscriber still sees the values stock is about to store.
 *   - The edit page is one entry. It copies the selected bank into the settings the page's editor
 *     works on, so the moment opens at the entry and closes when stock has loaded the bank.
 *   - No recall moment: no located copy takes a bank into the live settings, so a recall has no stock
 *     copy to open on.
 * The selected bank is a settings byte. In the mode stock compares with 0x2d (movie) the X-E4 reads a
 * second byte; a body that has not located that byte (FM_CUSTOM_SLOTS_MOVIE_UNKNOWN) answers no
 * selection there. The editor's target names a profile, not a bank, so the edited answer stays
 * unqualified. No bank journal is located, so a copy that ran is done and no stamp is carried, and the
 * commands are not offered: no stock route above them is located.
 *
 * Body facts come from the target's defines; each default is the X-E4 2.01's:
 *   FM_CUSTOM_SLOTS_BANKS          bank count (X-E4 7, X-S10 4);
 *   FM_CUSTOM_SLOTS_SAVE_ALT       defined: a second save entry, custom_setting_save_alt;
 *   FM_CUSTOM_SLOTS_MOVIE_UNKNOWN  defined: no movie-mode selection byte (custom_setting_selected_alt);
 *   FM_CUSTOM_SLOTS_EDIT_ENTRY     the edit page entry's first word, hooks.S.
 *
 * The recall and reset phases are declared for the shared subscriber contract only. A subscriber set
 * written for a body that has those moments names their phases, and FM_CustomSlotsInit refuses the
 * whole set when a platform answers none; this part never opens either moment. */
#include "fm_stock_settings.h"
#include "../../../../include/fm_custom_slots_xp4.h"

#include <string.h>   /* the compiler lowers the zero-filled moments to memset */

#ifndef FM_CUSTOM_SLOTS_BANKS
#define FM_CUSTOM_SLOTS_BANKS 7
#endif
#define BANKS FM_CUSTOM_SLOTS_BANKS
#define MODE 0x2d

#define COPY_PHASES (FM_CUSTOM_SLOT_BIT(FM_CUSTOM_SLOT_BEFORE) | FM_CUSTOM_SLOT_BIT(FM_CUSTOM_SLOT_COPIED))

extern volatile unsigned char custom_setting_mode;   /* the byte stock compares with 0x2d */
extern volatile unsigned char custom_setting_selected;
#ifndef FM_CUSTOM_SLOTS_MOVIE_UNKNOWN
extern volatile unsigned char custom_setting_selected_alt;
#endif
extern unsigned int FM_CustomSlotsXp4SaveStock(void);
#ifdef FM_CUSTOM_SLOTS_SAVE_ALT
extern unsigned int FM_CustomSlotsXp4SaveAltStock(void);
#endif
#ifdef XPP_BANK_SELECT_RECALL
extern unsigned int FM_CustomSlotsXp4RecallStock(unsigned int bank);
#endif
extern unsigned int FM_CustomSlotsXp4EditStock(void);

static struct FM_CustomSlots slots;
static bool bound;
static void (*emit_observed)(const struct FM_CustomSlotMoment *);
static enum FM_CustomSlotBeside (*read_beside)(FM_CustomSlotIdentity);
static void (*emit_none)(void);
static void (*emit_changed)(void);
static struct FM_CustomSlotResult last;

struct FM_CustomSlotCount FM_CustomSlots_providerCount(const void *context)
{
    (void)context;
    return (struct FM_CustomSlotCount){true, BANKS};
}

/* The body's own pick: one byte in the still settings, the other in the mode stock compares. */
FM_CustomSlotBank FM_CustomSlots_providerSelected(const void *context)
{
    (void)context;
#ifdef FM_CUSTOM_SLOTS_MOVIE_UNKNOWN
    if (custom_setting_mode == MODE) return FM_CUSTOM_SLOT_UNKNOWN;
    const unsigned int bank = custom_setting_selected;
#else
    const unsigned int bank = custom_setting_mode == MODE ?
        custom_setting_selected_alt : custom_setting_selected;
#endif
    return bank < BANKS ? bank : FM_CUSTOM_SLOT_UNKNOWN;
}

/* The editor's byte names a profile, not a bank. */
FM_CustomSlotBank FM_CustomSlots_providerEdited(const void *context)
{
    (void)context;
    return FM_CUSTOM_SLOT_UNKNOWN;
}

static struct FM_CustomSlotLocation at(enum FM_CustomSlotEndpoint kind, unsigned int bank)
{
    return (struct FM_CustomSlotLocation){kind, bank};
}

void FM_CustomSlots_providerObserved(void *context, const struct FM_CustomSlotMoment *moment)
{
    (void)context;
    if (emit_observed) emit_observed(moment);
}

void FM_CustomSlots_providerChanged(void *context, const enum FM_SettingId *ids, size_t count)
{
    (void)context;
    (void)ids;
    (void)count;
    if (emit_changed) emit_changed();
}

static struct FM_CustomSlotResult result(FM_CustomSlotIdentity identity, enum FM_CustomSlotNative native)
{
    last = (struct FM_CustomSlotResult){FM_CUSTOM_SLOT_ACCEPTED, native,
        read_beside ? read_beside(identity) : FM_CUSTOM_SLOT_BESIDE_NONE, identity};
    return last;
}

bool FM_CustomSlots_providerOutcome(const void *context, FM_CustomSlotIdentity identity, struct FM_CustomSlotResult *out)
{
    (void)context;
    if (last.identity != identity) return false;
    *out = last;
    if (out->beside == FM_CUSTOM_SLOT_BESIDE_PENDING && read_beside && FM_CustomSlotsCurrent(&slots, identity))
        out->beside = read_beside(identity);
    return true;
}

const unsigned int FM_CustomSlots_providerPhases[FM_CUSTOM_SLOT_KIND_COUNT] = {
    [FM_CUSTOM_SLOT_SAVE] = COPY_PHASES,
    [FM_CUSTOM_SLOT_RECALL] = COPY_PHASES | FM_CUSTOM_SLOT_BIT(FM_CUSTOM_SLOT_LIVE_READY),
    [FM_CUSTOM_SLOT_RESET] = COPY_PHASES, [FM_CUSTOM_SLOT_EDIT_OPEN] = COPY_PHASES,
};

/* No stock route above the commands is located, so none is offered. */
struct FM_CustomSlotResult FM_CustomSlots_providerCommand(struct FM_CustomSlots *service, void *context,
    const struct FM_CustomSlotCommand *request)
{
    (void)service, (void)context, (void)request;
    return (struct FM_CustomSlotResult){.admission = FM_CUSTOM_SLOT_UNAVAILABLE};
}

/* Labels, bank values and stamps are not read here. */
enum FM_CustomSlotRead FM_CustomSlots_providerLabel(const void *context, FM_CustomSlotBank bank, bool personal,
    char *text, size_t capacity)
{
    (void)context, (void)bank, (void)personal, (void)text, (void)capacity;
    return FM_CUSTOM_SLOT_READ_UNKNOWN;
}

enum FM_CustomSlotRead FM_CustomSlots_providerCarried(const void *context, enum FM_SettingId *out, size_t capacity,
    size_t *count)
{
    (void)context, (void)out, (void)capacity, (void)count;
    return FM_CUSTOM_SLOT_READ_UNKNOWN;
}

enum FM_CustomSlotRead FM_CustomSlots_providerRead(const void *context, FM_CustomSlotBank bank,
    struct FM_CustomSlotValue *out, size_t capacity, size_t *count)
{
    (void)context, (void)bank, (void)out, (void)capacity, (void)count;
    return FM_CUSTOM_SLOT_READ_UNKNOWN;
}

FM_CustomSlotStamp FM_CustomSlots_providerStamp(const void *context, FM_CustomSlotBank bank)
{
    (void)context, (void)bank;
    return FM_CUSTOM_SLOT_NO_STAMP;
}

struct FM_CustomSlots *FM_CustomSlotsXp4(void)
{
    return &slots;
}

void FM_CustomSlotsXp4Bind(void (*notify)(const struct FM_CustomSlotMoment *),
    enum FM_CustomSlotBeside (*beside)(FM_CustomSlotIdentity),
    void (*before_recall)(bool leaving), void (*chosen)(unsigned int property), void (*selected_none)(void),
    void (*edited)(enum FM_CustomSlotsXp4EditPage step), void (*invalidate)(void))
{
    (void)before_recall;    /* no recall reaches the live settings on this body */
    (void)chosen;
    (void)edited;
    emit_observed = notify;
    read_beside = beside;
    emit_none = selected_none;
    emit_changed = invalidate;
    bound = true;
}

void FM_CustomSlotsXp4WithinRecall(void (*work)(void))
{
    work();
}

static unsigned int save(unsigned int (*stock)(void))
{
    const FM_CustomSlotBank bank = FM_CustomSlots_providerSelected(NULL);
#ifdef XPP_BANK_SELECT_RECALL
    if (custom_setting_mode == MODE) return FM_CustomSlotsXp4SaveStock();
#endif
    if (!bound || bank >= BANKS) return stock();
    const FM_CustomSlotIdentity id = FM_CustomSlotsEnter(&slots, (struct FM_CustomSlotMoment){
        .kind = FM_CUSTOM_SLOT_SAVE, .origin = FM_CUSTOM_SLOT_ORIGIN_EDIT,
        .source = at(FM_CUSTOM_SLOT_LIVE, FM_CUSTOM_SLOT_NONE), .destination = at(FM_CUSTOM_SLOT_BANK, bank),
    });
    const unsigned int status = stock();
    FM_CustomSlotsLeave(&slots, id, FM_CUSTOM_SLOT_NATIVE_DONE, 0);
    (void)result(id, FM_CUSTOM_SLOT_NATIVE_DONE);
    return status;
}

unsigned int FM_CustomSlotsXp4SaveHook(void)
{
    return save(FM_CustomSlotsXp4SaveStock);
}

#ifdef FM_CUSTOM_SLOTS_SAVE_ALT
unsigned int FM_CustomSlotsXp4SaveAltHook(void)
{
    return save(FM_CustomSlotsXp4SaveAltStock);
}
#endif

#ifdef XPP_BANK_SELECT_RECALL
unsigned int FM_CustomSlotsXp4RecallHook(unsigned int bank)
{
    static const enum FM_SettingId invalidated[] = {
        FM_Setting_FilmSimulation, FM_Setting_WhiteBalance, FM_Setting_Iso,
    };
    if (!bound || custom_setting_mode == MODE) return FM_CustomSlotsXp4RecallStock(bank);
    if (bank >= BANKS) {
        const unsigned int status = FM_CustomSlotsXp4RecallStock(bank);
        if (bank == BANKS && emit_none) emit_none();
        return status;
    }
    const FM_CustomSlotIdentity id = FM_CustomSlotsEnter(&slots, (struct FM_CustomSlotMoment){
        .kind = FM_CUSTOM_SLOT_RECALL, .origin = FM_CUSTOM_SLOT_ORIGIN_SELECTION,
        .source = at(FM_CUSTOM_SLOT_BANK, bank), .destination = at(FM_CUSTOM_SLOT_LIVE, FM_CUSTOM_SLOT_NONE),
    });
    const unsigned int status = FM_CustomSlotsXp4RecallStock(bank);
    FM_CustomSlotsLeave(&slots, id, FM_CUSTOM_SLOT_NATIVE_DONE, 0);
    (void)FM_CustomSlotsLiveReady(&slots, id, invalidated, sizeof invalidated / sizeof invalidated[0]);
    (void)result(id, FM_CUSTOM_SLOT_NATIVE_DONE);
    return status;
}
#else
unsigned int FM_CustomSlotsXp4EditHook(void)
{
    const FM_CustomSlotBank bank = FM_CustomSlots_providerSelected(NULL);
    if (!bound || bank >= BANKS) return FM_CustomSlotsXp4EditStock();
    const FM_CustomSlotIdentity id = FM_CustomSlotsEnter(&slots, (struct FM_CustomSlotMoment){
        .kind = FM_CUSTOM_SLOT_EDIT_OPEN, .origin = FM_CUSTOM_SLOT_ORIGIN_EDIT,
        .source = at(FM_CUSTOM_SLOT_BANK, bank), .destination = at(FM_CUSTOM_SLOT_EDIT, bank),
    });
    const unsigned int status = FM_CustomSlotsXp4EditStock();
    FM_CustomSlotsLeave(&slots, id, FM_CUSTOM_SLOT_NATIVE_DONE, 0);
    (void)result(id, FM_CUSTOM_SLOT_NATIVE_DONE);
    return status;
}
#endif
