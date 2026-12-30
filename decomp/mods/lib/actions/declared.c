/* The mods' declared actions behind FM_ActionSource. fm_mod_action.c checks and
 * writes the values and reads the revision of the options; this file adds what a
 * reference needs: a live instance and a result for each request. Every declared
 * write settles before it returns. */
#include "declared_source.h"
#include "fm_action_declare.h"
#include "fm_menu_events.h"
#include "fm_mod_action.h"

#include <string.h>

/* The text of the last action described and the last option read. */
static struct FM_Action described;
static struct FM_ActionOption listed;

static const struct FM_ActionDecl *declaration(struct FM_ActionRef ref)
{
    const unsigned int index = ref.declaration - FM_ID_MOD_FIRST;
    return ref.declaration >= FM_ID_MOD_FIRST && index < FM_modActionCount ? FM_modActions[index] : NULL;
}

/* The action's id for the value functions; false when the instance is gone. */
static bool resolve(struct FM_ActionRef ref, FM_ActionId *id)
{
    const struct FM_ActionDecl *action = declaration(ref);
    if (!action)
        return false;
    if (action->instance) {
        if (!ref.instance || action->instance() != ref.instance)
            return false;
        *id = FM_Id_make(ref.declaration, 0);
        return true;
    }
    if (ref.instance > UINT16_MAX)
        return false;
    *id = FM_Id_make(ref.declaration, (uint16_t)ref.instance);
    return true;
}

static const char *text(const char *value)
{
    return value && *value ? value : NULL;
}

/* Artwork is named here and numbered in a declaration, so only glyphs cross. */
static struct FM_ActionArtwork artwork(struct FM_Icon icon)
{
    if (icon.kind != FM_IconKind_GLYPH)
        return (struct FM_ActionArtwork){.kind = FM_ACTION_ART_NONE};
    return (struct FM_ActionArtwork){.kind = FM_ACTION_ART_GLYPH, .glyph = icon.value};
}

static enum FM_ActionType type_of(enum FM_ActionKind kind)
{
    switch (kind) {
    case FM_ActionKind_TOGGLE: return FM_ACTION_TOGGLE;
    case FM_ActionKind_RANGE: return FM_ACTION_RANGE;
    case FM_ActionKind_COMMAND: return FM_ACTION_COMMAND;
    default: return FM_ACTION_CHOICE;
    }
}

bool FM_DeclaredActions_valid(struct FM_ActionRef ref)
{
    FM_ActionId id;
    return resolve(ref, &id);
}

const char *FM_DeclaredActions_name(struct FM_ActionRef ref)
{
    return FM_ModAction_savedName(FM_Id_make(ref.declaration, 0));
}

bool FM_DeclaredActions_enabled(struct FM_ActionRef ref)
{
    FM_ActionId id;
    const struct FM_ActionDecl *action = declaration(ref);
    return resolve(ref, &id) && (!action->enabled || action->enabled(FM_Id_item(id)));
}

struct FM_ActionRef FM_DeclaredActions_next(struct FM_ActionRef after, unsigned int destinations)
{
    unsigned int index = 0;
    if (after.declaration >= FM_ID_MOD_FIRST)
        index = after.declaration - FM_ID_MOD_FIRST + 1u;
    for (; index < FM_modActionCount; ++index) {
        const struct FM_ActionDecl *action = FM_modActions[index];
        struct FM_ActionRef ref = {(uint16_t)(FM_ID_MOD_FIRST + index), 0};
        if (destinations && !(action->assign & destinations))
            continue;
        if (action->instance && !(ref.instance = action->instance()))
            continue;
        return ref;
    }
    return (struct FM_ActionRef){0};
}

bool FM_DeclaredActions_describe(struct FM_ActionRef ref, struct FM_ActionDescription *out)
{
    FM_ActionId id;
    const struct FM_ActionDecl *action = declaration(ref);
    if (!resolve(ref, &id) || FM_ModAction_get(id, &described) != FM_Result_DONE)
        return false;
    *out = (struct FM_ActionDescription){
        .type = type_of(described.kind),
        .label.utf8 = described.label.utf8,
        .short_label.utf8 = described.short_label,
        .description.utf8 = described.description.utf8,
        .icon = artwork(described.icon),
        .q_icon = artwork(described.q_icon),
        .destinations = described.assign,
        .revision = FM_ModAction_reading(id).revision,
        .current = described.current == FM_ACTION_NONE ? FM_ACTION_NO_KEY : described.current,
        .option_count = (size_t)described.count,
        .enabled = described.enabled,
        .busy = described.busy,
        .previews = action->preview != NULL,
    };
    return true;
}

bool FM_DeclaredActions_option(struct FM_ActionRef ref, FM_ActionRevision revision, size_t index,
    struct FM_ActionChoice *out)
{
    FM_ActionId id;
    (void)revision; /* The router read it from describe in this pass; reading it hashes every option. */
    if (index > INT32_MAX || !resolve(ref, &id) ||
        FM_ModAction_getOption(id, (int)index, &listed) != FM_Result_DONE)
        return false;
    *out = (struct FM_ActionChoice){
        .key = listed.key,
        .caption.utf8 = listed.caption.utf8,
        .description.utf8 = listed.description.utf8,
        .menu_artwork = artwork(listed.artwork),
        .q_value_artwork = artwork(listed.q_artwork),
        /* A translated caption is not a saved name, and a computed one is only this read's text. */
        .saved_name = text(listed.name) ? listed.name :
            declaration(ref)->count ? NULL : declaration(ref)->choices[listed.key].caption,
        .native_key = listed.key,
        .allowed = listed.allowed,
    };
    return true;
}

/* Menus write through FM_ModAction_apply too, so a choice does the same either way: the mod is told
 * and its settings file is asked for, also when the value already stands. The mod may be holding a
 * nearby value, or one that was never saved; lib/settings leaves a file whose text would not change. */
static enum FM_ActionAdmission write(struct FM_ActionRef ref, struct FM_ActionRoute route,
    FM_ActionToken token)
{
    FM_ActionId id;
    const struct FM_ActionDecl *action = declaration(ref);
    if (!resolve(ref, &id) || route.revision != FM_ModAction_reading(id).revision)
        return FM_ACTION_REJECTED;
    if (FM_ModAction_apply(id, action->run ? FM_ACTION_NONE : route.native_key) != FM_Result_DONE)
        return FM_ACTION_REFUSED;
    if (route.extender)
        return route.extender->apply(route.extender->context, ref, route.key, token);
    (void)FM_ActionsComplete(token, FM_ACTION_COMMITTED);
    return FM_ACTION_ACCEPTED;
}

enum FM_ActionAdmission FM_DeclaredActions_apply(struct FM_ActionRef ref,
    struct FM_ActionRoute route, FM_ActionToken token)
{
    return write(ref, route, token);
}

enum FM_ActionAdmission FM_DeclaredActions_begin(struct FM_ActionRef ref, FM_ActionSession owner)
{
    FM_ActionId id;
    (void)owner;
    return resolve(ref, &id) && declaration(ref)->preview ? FM_ACTION_ACCEPTED : FM_ACTION_REJECTED;
}

enum FM_ActionAdmission FM_DeclaredActions_preview(struct FM_ActionRef ref, FM_ActionSession owner,
    struct FM_ActionRoute route)
{
    FM_ActionId id;
    if (!resolve(ref, &id) || route.revision != FM_ModAction_reading(id).revision)
        return FM_ACTION_REJECTED;
    if (FM_ModAction_preview(id, route.native_key) != FM_Result_DONE)
        return FM_ACTION_REFUSED;
    if (!route.extender || !route.extender->preview)
        return FM_ACTION_ACCEPTED;
    return route.extender->preview(route.extender->context, ref, owner, route.key);
}

enum FM_ActionAdmission FM_DeclaredActions_commit(struct FM_ActionRef ref, FM_ActionSession owner,
    struct FM_ActionRoute route, FM_ActionToken token)
{
    (void)owner;
    return write(ref, route, token);
}

enum FM_ActionRestore FM_DeclaredActions_cancel(struct FM_ActionRef ref, FM_ActionSession owner)
{
    (void)owner;
    /* A preview is taken back even when its instance has already ended. */
    return FM_ModAction_preview(FM_Id_make(ref.declaration, 0), FM_ACTION_NONE) == FM_Result_DONE ?
        FM_ACTION_RESTORED : FM_ACTION_RESTORE_FAILED;
}

enum FM_ActionAdmission FM_DeclaredActions_hold(struct FM_ActionRef ref, enum FM_ActionHold phase)
{
    (void)ref;
    (void)phase;
    return FM_ACTION_REJECTED;
}

bool FM_DeclaredActions_shown(struct FM_ActionRef ref, const struct FM_ActionChoice *choice)
{
    (void)ref;
    (void)choice;
    return true;
}

void FM_DeclaredActions_save(struct FM_ActionRef ref)
{
    /* The write asked for the action's settings file to be saved. */
    (void)ref;
}

static void changed(void)
{
    FM_ActionsChanged((struct FM_ActionRef){0});
}

bool FM_ActionsPublishDeclared(void)
{
    if (!FM_ActionsRegisterRange(FM_ID_MOD_FIRST, FM_ID_MOD_LAST))
        return false;
    FM_MenuChanged_actions = changed;
    return true;
}
