/* A picture setting with two declared actions over the real router: a saved
 * shooting value, and a value that belongs to one RAW CONVERSION session. */
#include "fm_actions_stock.h"
#include "fm_action_declare.h"
#include "fm_menu_events.h"
#include "../fm_mod_action.h"
#include "stock_settings_host.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

/* lib/settings: a declared write asks for its settings file to be saved. */
struct x70_settings_file { int unused; };
struct FM_NativeSettingsTicket;
static struct x70_settings_file file;
static unsigned int saves;

void FM_NativeSettingsRequestSave(struct x70_settings_file *asked, struct FM_NativeSettingsTicket *ticket)
{
    assert(asked == &file && !ticket);
    ++saves;
}

/* fm_menu_changed.c, without the event's subscribers. */
void (*FM_MenuChanged_actions)(void);

void FM_MenuChanged_emit(void)
{
    if (FM_MenuChanged_actions)
        FM_MenuChanged_actions();
}

static volatile int shooting;
static bool ready;
static unsigned int published;

static int is_ready(uint32_t item) { (void)item; return ready; }
static void shot_changed(uint32_t item, int value) { assert(!item && value == shooting); ++published; }

static struct { uint64_t revision; int value; unsigned int writes; } conversion;

static uint64_t conversion_instance(void) { return conversion.revision; }
static int conversion_read(uint32_t item) { assert(!item); return conversion.value; }
static enum FM_Result conversion_write(uint32_t item, int value)
{
    assert(!item);
    conversion.value = value;
    ++conversion.writes;
    return FM_Result_DONE;
}

/* A long computed list without saved names: its captions are the only text. */
enum { STEPS = 64 };
static volatile int step;
static unsigned int step_reads, step_base;
static int step_count(uint32_t item) { (void)item; return STEPS; }
static void step_option(uint32_t item, int index, struct FM_ActionOption *out)
{
    (void)item;
    ++step_reads;
    out->key = (uint32_t)index;
    out->allowed = true;
    snprintf(out->caption.utf8, sizeof out->caption.utf8, "STEP %u", step_base + (unsigned int)index);
}

/* A computed list whose options change while their count does not. */
static volatile int look = 7;
static const char *look_name = "alpha";
static unsigned int look_previews, look_ends;
static int look_count(uint32_t item) { (void)item; return 2; }
static void look_option(uint32_t item, int index, struct FM_ActionOption *out)
{
    (void)item;
    out->key = 7u + (uint32_t)index;
    out->allowed = index == 0;
    out->name = index ? "locked" : look_name;
    strcpy(out->caption.utf8, index ? "LOCKED" : "LOOK");
}
static enum FM_Result look_preview(uint32_t item, int value)
{ (void)item; assert(value == 7); ++look_previews; return FM_Result_DONE; }
static void look_preview_end(uint32_t item) { (void)item; ++look_ends; }

static const struct FM_ActionChoiceDeclaration strengths[] = {
    {"+5", 5, .name = "plus_5"}, {"0", 0, .name = "off"}, {"-5", -5, .name = "minus_5"},
};
FM_ACTION(shot, .label = "CLARITY", .value = &shooting, FM_CHOICES(strengths), .enabled = is_ready,
          .changed = shot_changed, .settings = &file, .assign = FM_ASSIGN_Q | FM_ASSIGN_FN);
FM_ACTION(raw, .label = "CLARITY", .read = conversion_read, .write = conversion_write,
          FM_CHOICES(strengths), .instance = conversion_instance);
FM_ACTION(look, .label = "LOOK", .value = &look, .count = look_count, .option = look_option,
          .option_limit = 2, .preview = look_preview, .preview_end = look_preview_end,
          .assign = FM_ASSIGN_FN);

FM_ACTION(steps, .label = "STEPS", .value = &step, .count = step_count, .option = step_option,
          .option_limit = STEPS);

const struct FM_ActionDecl *const FM_modActions[] = {
    &FM_actionDecl_shot, &FM_actionDecl_raw, &FM_actionDecl_look, &FM_actionDecl_steps};
const char *const FM_modActionNames[] = {"clarity", "raw_clarity", "look", "steps"};
const uint16_t FM_modActionCount = 4;

static unsigned int notices;
static void on_change(void *context, struct FM_ActionRef ref) { (void)context; (void)ref; ++notices; }

static struct FM_ActionDescription describe(struct FM_ActionRef ref)
{
    struct FM_ActionDescription action;
    assert(FM_ActionsDescribe(ref, &action));
    return action;
}

static struct FM_ActionSelection select(struct FM_ActionRef ref, const char *name)
{
    struct FM_ActionChoice choice;
    const FM_ActionRevision revision = describe(ref).revision;
    assert(FM_ActionsOptionByName(ref, revision, name, &choice) && !strcmp(choice.saved_name, name));
    return (struct FM_ActionSelection){choice.key, revision};
}

static void commit(struct FM_ActionRef ref, const char *name)
{
    enum FM_ActionCompletion result;
    const struct FM_ActionRequest request = FM_ActionsApply(ref, select(ref, name));
    assert(request.admission == FM_ACTION_ACCEPTED);
    assert(FM_ActionsOutcome(request.token, &result) && result == FM_ACTION_COMMITTED);
    FM_ActionsRelease(request.token);
}

static void saved_shooting_value(void)
{
    const struct FM_ActionRef shot = FM_ActionsFind("clarity");
    assert(shot.declaration == FM_ID_MOD_FIRST && !shot.instance);
    const struct FM_ActionSelection minus = select(shot, "minus_5");

    assert(!FM_ActionsEnabled(shot) && !describe(shot).enabled);
    assert(FM_ActionsApply(shot, minus).admission == FM_ACTION_REFUSED);
    assert(!shooting && !saves && !published);

    ready = true;
    commit(shot, "minus_5");
    assert(shooting == -5 && published == 1 && saves == 1 && describe(shot).current == minus.key);
    /* Choosing the standing value again does what a menu does: lib/settings
     * drops the save whose text is unchanged. */
    commit(shot, "minus_5");
    assert(published == 2 && saves == 2);
    assert(FM_ModAction_apply(FM_Id_make(shot.declaration, 0), (uint32_t)minus.key) == FM_Result_DONE);
    assert(published == 3 && saves == 3);
    commit(shot, "off");
    assert(!shooting && published == 4 && saves == 4);

    const struct FM_ActionSelection stale = {minus.key, minus.revision + 1}, missing = {99, minus.revision};
    assert(FM_ActionsApply(shot, stale).admission == FM_ACTION_REJECTED);
    assert(FM_ActionsApply(shot, missing).admission == FM_ACTION_REJECTED);
    assert(FM_ActionsApply((struct FM_ActionRef){shot.declaration, 1ull << 32}, minus).admission == FM_ACTION_REJECTED);
    assert(!shooting && published == 4 && saves == 4);

    /* A custom recall writes the value itself and tells the readers. */
    notices = 0;
    shooting = 5;
    FM_MenuChanged_emit();
    assert(notices == 1 && describe(shot).current == select(shot, "plus_5").key && saves == 4);
}

static void conversion_value(void)
{
    assert(!FM_ActionsFind("raw_clarity").declaration);
    conversion.revision = (1ull << 40) | 3;
    conversion.value = -5;
    const struct FM_ActionRef first = FM_ActionsFind("raw_clarity");
    assert(first.instance == conversion.revision);
    const struct FM_ActionSelection plus = select(first, "plus_5");
    commit(first, "plus_5");
    assert(conversion.value == 5 && conversion.writes == 1 && shooting == 5 && saves == 4);
    commit(first, "off");
    assert(!conversion.value && conversion.writes == 2 && shooting == 5 && saves == 4);

    /* The same photo, opened again: the earlier reference writes nothing. */
    ++conversion.revision;
    conversion.value = -5;
    assert(FM_ActionsApply(first, plus).admission == FM_ACTION_REJECTED);
    assert(!FM_ActionsEnabled(first) && conversion.value == -5 && conversion.writes == 2);
    commit(FM_ActionsFind("raw_clarity"), "off");
    assert(!conversion.value && saves == 4);
}

static void computed_options(void)
{
    const struct FM_ActionRef ref = FM_ActionsFind("look");
    const struct FM_ActionSelection alpha = select(ref, "alpha");
    const struct FM_ActionSelection locked = select(ref, "locked");
    assert(FM_ActionsApply(ref, locked).admission == FM_ACTION_REJECTED);

    FM_ActionSession session;
    assert(FM_ActionsBegin(ref, &session) == FM_ACTION_ACCEPTED);
    assert(FM_ActionsPreview(session, alpha) == FM_ACTION_ACCEPTED && look_previews == 1);
    assert(FM_ActionsCancel(session) == FM_ACTION_RESTORED && look_ends == 1 && FM_ActionsCanTakeOver());
    assert(FM_ActionsBegin(FM_ActionsFind("clarity"), &session) == FM_ACTION_REJECTED);

    look_name = "beta";
    assert(FM_ActionsApply(ref, alpha).admission == FM_ACTION_REJECTED);
    commit(ref, "beta");
}

static void long_list(void)
{
    const struct FM_ActionRef ref = FM_ActionsFind("steps");
    struct FM_ActionDescription action = describe(ref);
    struct FM_ActionChoice choice;
    char caption[16];
    assert(action.option_count == STEPS && !action.withheld_count);

    /* The options were compared by the first describe. Listing them hashes
     * the list once for each option asked for and reads up to it. */
    step_reads = 0;
    for (unsigned int i = 0; i < STEPS; ++i) {
        assert(FM_ActionsOption(ref, action.revision, i, &choice) && choice.key == i && !choice.saved_name);
        snprintf(caption, sizeof caption, "STEP %u", i);
        assert(!strcmp(choice.caption.utf8, caption));
    }
    assert(step_reads < 2 * STEPS * STEPS);
    step_reads = 0;
    (void)describe(ref);
    assert(step_reads < 4 * STEPS);

    step_base = 100;
    assert(!FM_ActionsOption(ref, action.revision, 0, &choice));
    action = describe(ref);
    assert(FM_ActionsOption(ref, action.revision, 3, &choice) && !strcmp(choice.caption.utf8, "STEP 103"));
}

/* An action of the camera's own numbered after the mods' (stock DRIVE,
 * lib/drive-action): found, listed after them, and told of a stock choice. */
static struct FM_ActionRef chosen_natively;
static void on_native_choice(void *context, struct FM_ActionRef ref) { (void)context; chosen_natively = ref; }

static void stock_after_mods(struct FM_ActionRef last_q)
{
    static struct HostStockSettings host;
    static const struct FM_StockActionBinding drive = {
        FM_ID_MOD_LAST + 1u, {FM_SETTING(FilmSimulation), FM_SETTING_LIVE, 0, 0}, "drive", "DRIVE",
        FM_ACTION_DESTINATION_Q | FM_ACTION_DESTINATION_FN, FM_ACTION_CHOICE};
    static const struct FM_ActionObserver observer = {.native_chosen = on_native_choice};
    HostStockSettingsInit(&host);
    assert(FM_ActionsAttachStock(&host.service, &drive, 1) && FM_ActionsObserve(&observer));

    const struct FM_ActionRef ref = FM_ActionsFind("drive");
    assert(ref.declaration == FM_ID_MOD_LAST + 1u && describe(ref).option_count);
    assert(FM_ActionsFind("clarity").declaration == FM_ID_MOD_FIRST);
    assert(FM_ActionsNext(last_q, FM_ACTION_DESTINATION_Q).declaration == ref.declaration);
    assert(!FM_ActionsNext(ref, 0).declaration);

    FM_ActionsNativeChosen(ref);
    assert(chosen_natively.declaration == ref.declaration);
}

int main(void)
{
    static const struct FM_ActionObserver observer = {.changed = on_change};
    assert(!FM_ActionsFind("clarity").declaration);
    assert(FM_ActionsPublishDeclared() && !FM_ActionsPublishDeclared());
    assert(FM_ActionsObserve(&observer));
    saved_shooting_value();
    conversion_value();
    computed_options();
    long_list();

    const struct FM_ActionRef q = FM_ActionsNext((struct FM_ActionRef){0}, FM_ACTION_DESTINATION_Q);
    assert(!strcmp(FM_ActionsName(q), "clarity") && !FM_ActionsNext(q, FM_ACTION_DESTINATION_Q).declaration);
    assert(!strcmp(FM_ActionsName(FM_ActionsNext(q, FM_ACTION_DESTINATION_FN)), "look"));
    stock_after_mods(q);
    return 0;
}
