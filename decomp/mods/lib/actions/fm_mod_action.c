/* The provider of the mods' declared actions: it reads the mod's variable,
 * lists the declared choices, writes the variable and tells the mod. */
#include "fm_mod_action.h"
#include "fm_action_declare.h"
#include "fm_action_artwork.h"
#include "fm_menu_events.h"
#include <stddef.h>
#include <string.h>

/* The linker keeps only the selected mods' artwork declarations. A host
 * provider without artwork has no section boundaries. */
extern const struct FM_ActionArtworkDeclaration __fm_action_artwork_start[] __attribute__((weak));
extern const struct FM_ActionArtworkDeclaration __fm_action_artwork_end[] __attribute__((weak));

static struct FM_Icon FM_ModAction_artwork(const struct FM_ActionDecl *action,
                                          const char *option, unsigned int role)
{
    const struct FM_ActionArtworkDeclaration *entry;
    struct FM_Icon icon = {FM_IconKind_NONE, 0};
    if (!__fm_action_artwork_start || !__fm_action_artwork_end) return icon;
    for (entry = __fm_action_artwork_start; entry < __fm_action_artwork_end; ++entry) {
        if (entry->action != action || entry->role != role) continue;
        if (option ? !entry->option || strcmp(option, entry->option) : entry->option != 0)
            continue;
        if (entry->resource) {
            icon.kind = FM_IconKind_ARTWORK;
            icon.value = entry->resource;
        }
        return icon;
    }
    return icon;
}

/* lib/settings, when the image has it. */
struct FM_NativeSettingsTicket;
void FM_NativeSettingsRequestSave(struct x70_settings_file *file, struct FM_NativeSettingsTicket *ticket) __attribute__((weak));

static const struct FM_ActionDecl *FM_ModAction_declared(FM_ActionId id)
{
    unsigned int number = FM_Id_number(id);
    if (number < FM_ID_MOD_FIRST || number - FM_ID_MOD_FIRST >= FM_modActionCount) return 0;
    return FM_modActions[number - FM_ID_MOD_FIRST];
}

/* What saved settings and bindings know a declared action by. */
static const char *FM_ModAction_name(unsigned int index)
{
    const struct FM_ActionDecl *action = FM_modActions[index];
    return action->name ? action->name : FM_modActionNames[index];
}

/* A build without a language pack (decomp/mods/locales), and a host test,
 * show every text in the declared English. */
__attribute__((weak))
const char *FM_Text_translated(enum FM_TextField field, unsigned int index)
{
    (void)field;
    (void)index;
    return 0;
}

__attribute__((weak))
const char *FM_Text_choice(unsigned int action, unsigned int choice)
{
    (void)action;
    (void)choice;
    return 0;
}

__attribute__((weak))
const char *FM_Text_runtime(const char *english)
{
    return english;
}

static void FM_ModAction_copyText(struct FM_Text *out, const char *text)
{
    unsigned int length = 0;
    if (!text) return;
    while (text[length] && length + 1 < sizeof out->utf8) ++length;
    if (text[length])
        while (length && ((unsigned char)text[length] & 0xc0u) == 0x80u) --length;
    memcpy(out->utf8, text, length);
    out->utf8[length] = 0;
}

void FM_Text_translateRuntime(struct FM_Text *text)
{
    const char *translated;
    if (!text || !text->utf8[0]) return;
    translated = FM_Text_runtime(text->utf8);
    if (translated != text->utf8)
        FM_ModAction_copyText(text, translated);
}

static int FM_ModAction_optionCount(const struct FM_ActionDecl *action, uint32_t item)
{
    int count = action->count ? action->count(item) : action->choice_count;
    /* Stock's menus reserved room for the declared limit: an action that
     * lists more is not listed past it. */
    if (action->count && action->option_limit > 0 && count > action->option_limit)
        count = action->option_limit;
    return count > 0 ? count : 0;
}

/* Negative option indices count from the end of the bounded list. */
static int FM_ModAction_option(const struct FM_ActionDecl *action, uint32_t item, int index,
                               struct FM_ActionOption *out)
{
    const int count = FM_ModAction_optionCount(action, item);
    if (index < 0) index += count;
    if (index < 0 || index >= count) return 0;
    memset(out, 0, sizeof *out);
    if (action->count) {
        action->option(item, index, out);
        if (action->option_names && index < action->option_limit)
            out->name = action->option_names[index];
    } else {
        out->key = (uint32_t)index;
        out->allowed = true;
        FM_ModAction_copyText(&out->caption, action->choices[index].caption);
        out->description.utf8 = action->choices[index].description;
        out->name = action->choices[index].name;
    }
    {
        const char *name = action->count ? out->name :
            (out->name ? out->name : action->choices[index].caption);
        if (name) {
            if (out->artwork.kind == FM_IconKind_NONE)
                out->artwork = FM_ModAction_artwork(action, name, FM_ARTWORK_MENU);
            if (out->q_artwork.kind == FM_IconKind_NONE)
                out->q_artwork = FM_ModAction_artwork(action, name, FM_ARTWORK_Q);
        }
    }
    return 1;
}

/* What the mod's variable holds for an option. */
static int FM_ModAction_optionValue(const struct FM_ActionDecl *action,
                                    const struct FM_ActionOption *found)
{
    return action->count ? (int)found->key : action->choices[found->key].value;
}

/* Whether the action keeps a value, in the mod's variable or by its own
 * functions, and what it holds for `item`. */
static int FM_ModAction_holdsValue(const struct FM_ActionDecl *action)
{
    return action->value || (action->read && action->write);
}

static int FM_ModAction_value(const struct FM_ActionDecl *action, uint32_t item)
{
    return action->value ? *action->value : action->read(item);
}

/* Option `key` in `out`, when it is one of the options and can be chosen
 * now. */
static int FM_ModAction_chosen(const struct FM_ActionDecl *action, uint32_t item,
                               uint32_t key, struct FM_ActionOption *out)
{
    int index;
    for (index = 0; FM_ModAction_option(action, item, index, out); ++index)
        if (out->key == key) return out->allowed;
    return 0;
}

/* The one running preview: the action and item that started it, so ending it
 * asks that action, and the row it is for, to take it back. */
static const struct FM_ActionDecl *previewing;
static uint32_t previewing_item;

/* End the running preview, if any: the mod shows its committed value again. */
static void FM_ModAction_endPreview(void)
{
    const struct FM_ActionDecl *action = previewing;
    const uint32_t item = previewing_item;
    if (!action) return;
    previewing = 0;
    if (action->preview_end) action->preview_end(item);
}

enum FM_Result FM_ModAction_describe(FM_ActionId id, struct FM_Action *out)
{
    const struct FM_ActionDecl *action = FM_ModAction_declared(id);
    const unsigned int place = FM_Id_number(id) - FM_ID_MOD_FIRST;
    const char *translated;
    if (!action || !out) return FM_Result_REJECTED;
    memset(out, 0, sizeof *out);
    out->kind = action->run ? FM_ActionKind_COMMAND : action->kind;
    out->current = FM_ACTION_NONE;
    translated = FM_Text_translated(FM_TEXT_LABEL, place);
    FM_ModAction_copyText(&out->label, translated ? translated : action->label);
    out->description.utf8 = action->description;
    out->name = FM_ModAction_name(place);
    translated = FM_Text_translated(FM_TEXT_SHORT_LABEL, place);
    out->short_label = translated ? translated : action->short_label;
    out->assign = action->assign;
    out->requires_confirmation = action->requires_confirmation;
    out->icon = FM_ModAction_artwork(action, 0, FM_ARTWORK_MENU);
    out->q_icon = FM_ModAction_artwork(action, 0, FM_ARTWORK_Q);
    if (out->q_icon.kind == FM_IconKind_NONE) out->q_icon = out->icon;
    out->q_badge = FM_ModAction_artwork(action, 0, FM_ARTWORK_Q_BADGE);
    if (!action->run) out->count = FM_ModAction_optionCount(action, FM_Id_item(id));
    return FM_Result_DONE;
}

enum FM_Result FM_ModAction_get(FM_ActionId id, struct FM_Action *out)
{
    const struct FM_ActionDecl *action = FM_ModAction_declared(id);
    const uint32_t item = FM_Id_item(id);
    struct FM_ActionOption found;
    int index;
    if (FM_ModAction_describe(id, out) != FM_Result_DONE) return FM_Result_REJECTED;
    out->enabled = !action->enabled || action->enabled(item);
    out->busy = action->busy && action->busy(item);
    if (action->run) return FM_Result_DONE;
    if (FM_ModAction_holdsValue(action)) {
        const int value = FM_ModAction_value(action, item);
        /* Computed lists commonly use their option index as the key. Check
         * that candidate first; arbitrary keys and absent values retain the
         * complete lookup below. */
        if (action->count && value >= 0 && FM_ModAction_option(action, item, value, &found) &&
            FM_ModAction_optionValue(action, &found) == value) {
            out->current = found.key;
        } else {
            for (index = 0; FM_ModAction_option(action, item, index, &found); ++index)
                if (FM_ModAction_optionValue(action, &found) == value) {
                    out->current = found.key;
                    break;
                }
        }
    }
    return FM_Result_DONE;
}

enum FM_Result FM_ModAction_getOption(FM_ActionId id, int index, struct FM_ActionOption *out)
{
    const struct FM_ActionDecl *action = FM_ModAction_declared(id);
    const char *translated;
    if (!action || !out || action->run || !FM_ModAction_option(action, FM_Id_item(id), index, out))
        return FM_Result_REJECTED;
    /* A fixed choice's caption in the camera's locale. Its name, which saved
     * settings and artwork go by, stays the declared one. */
    translated = action->count ? 0 : FM_Text_choice(FM_Id_number(id) - FM_ID_MOD_FIRST, out->key);
    if (translated)
        FM_ModAction_copyText(&out->caption, translated);
    else if (action->count)
        /* A computed option's caption is runtime text (FM_N). */
        FM_Text_translateRuntime(&out->caption);
    return FM_Result_DONE;
}

/* The options of a fixed list never change. */
#define FIXED_REVISION 1u
#define HASH_START 0xcbf29ce484222325ull
#define HASH_PRIME 0x100000001b3ull

static uint64_t FM_ModAction_hash(uint64_t hash, const void *data, size_t size)
{
    const unsigned char *bytes = data;
    while (size--)
        hash = (hash ^ *bytes++) * HASH_PRIME;
    return hash;
}

static uint64_t FM_ModAction_hashText(uint64_t hash, const char *text)
{
    return FM_ModAction_hash(hash, text ? text : "", text ? strlen(text) + 1 : 1);
}

/* Computed options can change while their count stays the same, so the
 * revision covers what identifies each one: its key, its name and its caption. */
struct FM_ActionReading FM_ModAction_reading(FM_ActionId id)
{
    const struct FM_ActionDecl *action = FM_ModAction_declared(id);
    struct FM_ActionReading reading = {id, 0, 0};
    struct FM_ActionOption option;
    int index;
    if (!action) return reading;
    if (action->instance && !(reading.instance = action->instance())) return reading;
    reading.revision = FIXED_REVISION;
    if (action->run || !action->count) return reading;
    reading.revision = HASH_START;
    for (index = 0; FM_ModAction_getOption(id, index, &option) == FM_Result_DONE; ++index) {
        reading.revision = FM_ModAction_hash(reading.revision, &option.key, sizeof option.key);
        reading.revision = FM_ModAction_hashText(reading.revision, option.name);
        reading.revision = FM_ModAction_hashText(reading.revision, option.caption.utf8);
    }
    return reading;
}

/* Show an option without committing it, or end the preview when the key is
 * FM_ACTION_NONE. One preview runs at a time: any request ends the one before
 * it, so a picker that closes hands the mod's last preview back. */
enum FM_Result FM_ModAction_preview(FM_ActionId id, uint32_t key)
{
    const struct FM_ActionDecl *action = FM_ModAction_declared(id);
    const uint32_t item = FM_Id_item(id);
    struct FM_ActionOption found;
    if (!action) return FM_Result_REJECTED;
    FM_ModAction_endPreview();
    if (key == FM_ACTION_NONE) return FM_Result_DONE;
    if (!action->preview || action->run || !FM_ModAction_holdsValue(action))
        return FM_Result_REJECTED;
    if (action->enabled && !action->enabled(item)) return FM_Result_REJECTED;
    if (!FM_ModAction_chosen(action, item, key, &found)) return FM_Result_REJECTED;
    if (action->preview(item, FM_ModAction_optionValue(action, &found)) != FM_Result_DONE)
        return FM_Result_REJECTED;
    previewing = action;
    previewing_item = item;
    return FM_Result_DONE;
}

enum FM_Result FM_ModAction_apply(FM_ActionId id, uint32_t key)
{
    const struct FM_ActionDecl *action = FM_ModAction_declared(id);
    const uint32_t item = FM_Id_item(id);
    struct FM_ActionOption found;
    if (!action || (action->enabled && !action->enabled(item))) return FM_Result_REJECTED;
    if (action->run) {
        if (key != FM_ACTION_NONE) return FM_Result_REJECTED;
        action->run(item);
    } else {
        if (!FM_ModAction_holdsValue(action) || key == FM_ACTION_NONE) return FM_Result_REJECTED;
        if (!FM_ModAction_chosen(action, item, key, &found)) return FM_Result_REJECTED;
        if (action->value) {
            *action->value = FM_ModAction_optionValue(action, &found);
            if (action->changed) action->changed(item, *action->value);
        } else {
            /* The mod stores the item's value itself, and may refuse it. */
            const enum FM_Result stored =
                action->write(item, FM_ModAction_optionValue(action, &found));
            if (stored != FM_Result_DONE) return stored;
        }
        /* The value is the mod's to keep: ask for its settings to be saved. */
        if (action->settings && FM_NativeSettingsRequestSave)
            FM_NativeSettingsRequestSave(action->settings, 0);
    }
    /* The applied value is stored: what the mod shows without a preview is
     * that value. A preview left running would hide later changes of it. */
    FM_ModAction_endPreview();
    FM_MenuChanged_emit();
    return FM_Result_DONE;
}

void FM_ModAction_checkpoint(FM_ActionId id)
{
    const struct FM_ActionDecl *action = FM_ModAction_declared(id);
    if (action && action->checkpoint) action->checkpoint(FM_Id_item(id));
}

void FM_ModAction_restore(FM_ActionId id)
{
    const struct FM_ActionDecl *action = FM_ModAction_declared(id);
    if (!action || !action->restore) return;
    action->restore(FM_Id_item(id));
    if (action->settings && FM_NativeSettingsRequestSave)
        FM_NativeSettingsRequestSave(action->settings, 0);
    FM_MenuChanged_emit();
}

FM_ActionId FM_ModAction_find(const char *name)
{
    unsigned int index;
    for (index = 0; index < FM_modActionCount; ++index)
        if (!strcmp(FM_ModAction_name(index), name))
            return FM_Id_make((uint16_t)(FM_ID_MOD_FIRST + index), 0);
    return FM_ACTION_NONE;
}

const char *FM_ModAction_savedName(FM_ActionId id)
{
    return FM_ModAction_declared(id) ?
        FM_ModAction_name(FM_Id_number(id) - FM_ID_MOD_FIRST) : 0;
}

FM_ActionId FM_ModAction_next(FM_ActionId after, unsigned int assign)
{
    unsigned int number = after == FM_ACTION_NONE ? FM_ID_MOD_FIRST : FM_Id_number(after) + 1u;
    unsigned int index = number < FM_ID_MOD_FIRST ? 0 : number - FM_ID_MOD_FIRST;
    for (; index < FM_modActionCount; ++index)
        if (FM_modActions[index]->assign & assign)
            return FM_Id_make((uint16_t)(FM_ID_MOD_FIRST + index), 0);
    return FM_ACTION_NONE;
}
