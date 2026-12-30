/* A value of the menu tree: the options of its action, in the toolkit's
 * option list over the page it was opened from. Moving previews the focused
 * option. OK chooses it. LEFT and shutter half-press keep a changed value
 * unless it requires explicit confirmation. BACK ends the preview. */
#include "MenuStack.h"

#include "OptionList.h"
#include "fm_action.h"
#include "focal_components.h"
#include "focal_ui.h"
#include "input_profile.h"
#include "menu_observation.h"
#include "menu_rows.h"
#include "x70_action_resources.h"
#include <string.h>

#define DESCRIPTION_BYTES 192

struct menu_picker {
    struct MenuPickerProps props;
    struct Focal_OptionListSource source;
    struct Focal_OptionListDelegate delegate;
    struct Focal_FocusRequest focus;
    struct Focal_Row title;
    FM_MenuId node;
    FM_ActionId action;
    struct FM_ActionReading reading; /* the options as the list shows them */
    uint32_t held_key;         /* the option the action held when the list opened */
    uint32_t focused_key;      /* the focused option, by key */
    int focused_index;         /* and by its place */
    int current_index;         /* where the option the action holds was last found */
    FM_MenuRevision described_at; /* the tree "described" was read in */
    unsigned char applied;     /* an option was applied: nothing to restore */
    unsigned char described;   /* the action or one of its options has a description */
    unsigned char described_known;
    char description[DESCRIPTION_BYTES]; /* the one shown under the list */
};

/* Every option that opens a page opens it as it is chosen, unless the body names a mark for it. */
__attribute__((weak)) const char *Focalized_optionPageMark(FM_MenuId page)
{
    (void)page;
    return 0;
}

static const char *Focalized_MenuPicker_pageMark(const struct FM_ActionOption *option)
{
    return option->opens ? Focalized_optionPageMark(option->opens) : 0;
}

static int Focalized_MenuPicker_option(const struct menu_picker *picker, unsigned int index,
                                        struct FM_ActionOption *out)
{
    return FM_Action_getOption(picker->action, (int)index, out) == FM_Result_DONE;
}

static int Focalized_MenuPicker_count(const struct menu_picker *picker)
{
    struct FM_Action action;
    return FM_Action_get(picker->action, &action) == FM_Result_DONE ? action.count : 0;
}

/* An icon-only choice can put a single line of metadata beside its
 * artwork. Keep prose and multiline notes in the description band. */
static const char *Focalized_MenuPicker_tag(const struct FM_ActionOption *option)
{
    const char *text = option->description.utf8;
    if (option->artwork.kind == FM_IconKind_NONE || option->caption.utf8[0] ||
        option->description.resource || !text || !text[0] || strchr(text, '\n')) return 0;
    return text;
}

/* Option "index" of "action" as its option row draws it. */
static int Focalized_MenuPicker_fill(FM_ActionId action, unsigned int index,
                                      struct Focal_Row *out)
{
    struct FM_Action read;
    struct FM_ActionOption option;
    if (FM_Action_get(action, &read) != FM_Result_DONE ||
        index >= (unsigned int)read.count ||
        FM_Action_getOption(action, (int)index, &option) != FM_Result_DONE) return 0;
    memset(out, 0, sizeof *out);
    Focalized_menuOptionLabel(out, option.caption.utf8,
        option.artwork.kind != FM_IconKind_NONE ? option.artwork.value : 0);
    out->icon_vector_height = option.artwork_height;
    if (option.artwork.kind == FM_IconKind_GLYPH) {
        out->icon_vector = 0;
        out->icon_glyph = option.artwork.value;
    }
    const char *tag = Focalized_MenuPicker_pageMark(&option);
    if (!tag) tag = Focalized_MenuPicker_tag(&option);
    if (tag) Focal_textSet(&out->value, tag);
    out->disabled = !option.allowed;
    /* Stock's option lists draw no arrow, even on an option that opens
     * a page (ISO's AUTO profiles). */
    out->opens = 0;
    return 1;
}

static int Focalized_MenuPicker_row(const void *context, unsigned int index, struct Focal_Row *out)
{
    const struct menu_picker *picker = context;
    return Focalized_MenuPicker_fill(picker->action, index, out);
}

/* Tell tools the focused option's label as its row shows it, from the
 * option focus just read. */
static void Focalized_MenuPicker_observeLabel(const struct FM_ActionOption *option)
{
#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
    struct Focal_Row row;
    memset(&row, 0, sizeof row);
    Focal_textSet(&row.label, option ? option->caption.utf8 : "");
    /* An option drawn by its artwork alone shows what its row draws for it. */
    if (option && !option->caption.utf8[0] && option->artwork.kind == FM_IconKind_ARTWORK)
        Focalized_menuOptionLabel(&row, "", option->artwork.value);
    Focalized_MenuObservation_optionText(row.label.utf8);
#else
    struct Focal_Text label;
    Focal_textSet(&label, option ? option->caption.utf8 : "");
    Focalized_MenuObservation_optionText(label.utf8);
#endif
}

int Focalized_MenuPicker_describe(FM_MenuId value, int index, struct Focal_Row *out)
{
    struct FM_MenuNode node;
    if (!out || index < 0 || !Focalized_resolveNode(value, &node)) return 0;
    return Focalized_MenuPicker_fill(node.action, (unsigned int)index, out);
}

static int Focalized_MenuPicker_allowed(const void *context, uint32_t index)
{
    struct FM_ActionOption option;
    return Focalized_MenuPicker_option(context, index, &option) && option.allowed;
}

/* The place of the option with `key`, or -1. The option at `place` is read
 * first, and the others only when it is another one. */
static int Focalized_MenuPicker_find(const struct menu_picker *picker, uint32_t key,
                                     int place, struct FM_ActionOption *out)
{
    if (key == FM_ACTION_NONE) return -1;
    if (place >= 0 && Focalized_MenuPicker_option(picker, (unsigned int)place, out) &&
        out->key == key) return place;
    const int count = Focalized_MenuPicker_count(picker);
    for (int index = 0; index < count; ++index)
        if (index != place && Focalized_MenuPicker_option(picker, (unsigned int)index, out) &&
            out->key == key) return index;
    return -1;
}

static int Focalized_MenuPicker_key(const struct menu_picker *picker, uint32_t key)
{
    struct FM_ActionOption option;
    return Focalized_MenuPicker_find(picker, key, -1, &option);
}

/* The place of the option the action holds, or -1. The list asks for each
 * row it shows, so the place is kept. */
static int Focalized_MenuPicker_current(const void *context)
{
    struct menu_picker *picker = (void *)context;
    struct FM_Action action;
    struct FM_ActionOption option;
    if (FM_Action_get(picker->action, &action) != FM_Result_DONE) return -1;
    picker->current_index = Focalized_MenuPicker_find(picker, action.current,
                                                      picker->current_index, &option);
    return picker->current_index;
}

/* The option list measures its popup again only when its options may have
 * changed: the action is another one, or the tree's change event was raised
 * (every apply raises it). Reading the options to compare them would cost
 * a move of the focus what the measurement it saves does. */
static uint32_t Focalized_MenuPicker_revision(const void *context)
{
    const struct menu_picker *picker = context;
    return (FM_Menu_revision() * 16777619u) ^ (uint32_t)picker->action;
}

/* Copy a description's text; it is only valid until the next read. A
 * resource the body has no caption for is shown by the text it came with. */
static void Focalized_MenuPicker_copyDescription(char *out, const struct FM_Description *from)
{
    const char *text = from->resource ? x70_action_resource_caption(from->resource, 0) : 0;
    if (!text) text = from->utf8;
    unsigned int length = 0;
    while (text && text[length] && length + 1 < DESCRIPTION_BYTES) ++length;
    while (length && text[length] && ((unsigned char)text[length] & 0xc0u) == 0x80u) --length;
    if (length) memcpy(out, text, length);
    out[length] = 0;
}

/* Whether the action or any of its options has a description, which every
 * option is read for: once for each revision of the tree. */
static void Focalized_MenuPicker_findDescriptions(struct menu_picker *picker,
                                                  const struct FM_Action *action)
{
    const FM_MenuRevision revision = FM_Menu_revision();
    struct FM_ActionOption option;
    char text[DESCRIPTION_BYTES];
    if (picker->described_known && picker->described_at == revision) return;
    picker->described_known = 1;
    picker->described_at = revision;
    picker->described = picker->description[0] != 0;
    for (int index = 0; index < action->count && !picker->described; ++index) {
        if (!Focalized_MenuPicker_option(picker, (unsigned int)index, &option) ||
            Focalized_MenuPicker_tag(&option)) continue;
        Focalized_MenuPicker_copyDescription(text, &option.description);
        picker->described = text[0] != 0;
    }
}

/* What is shown under the list: the focused option's description, or the
 * action's. Inline tags need no description band. */
static void Focalized_MenuPicker_readDescription(struct menu_picker *picker)
{
    struct FM_Action action;
    struct FM_ActionOption option;
    char text[DESCRIPTION_BYTES];
    picker->description[0] = 0;
    if (FM_Action_get(picker->action, &action) != FM_Result_DONE) {
        picker->described = picker->described_known = 0;
        return;
    }
    Focalized_MenuPicker_copyDescription(picker->description, &action.description);
    Focalized_MenuPicker_findDescriptions(picker, &action);
    if (!picker->described ||
        Focalized_MenuPicker_find(picker, picker->focused_key, picker->focused_index, &option) < 0 ||
        Focalized_MenuPicker_tag(&option)) return;
    Focalized_MenuPicker_copyDescription(text, &option.description);
    if (text[0]) memcpy(picker->description, text, sizeof picker->description);
}

static void Focalized_MenuPicker_observe(const struct menu_picker *picker, int index)
{
    const uint32_t revision = FM_Menu_revision();
    struct FM_Action action;
    struct FM_ActionOption option;
    int at, count = 0;
    uint32_t current = FM_ACTION_NONE;
    if (Focalized_MenuObservation_optionsKept(FOCALIZED_MENU_OPTIONS_LIST, picker->node, revision)) {
        Focalized_MenuObservation_pickerAction(picker->action);
        Focalized_MenuObservation_optionFocus(picker->focused_key, index);
        return;
    }
    if (FM_Action_get(picker->action, &action) == FM_Result_DONE) {
        count = action.count;
        current = action.current;
    }
    Focalized_MenuObservation_beginOptions(FOCALIZED_MENU_OPTIONS_LIST, picker->node, picker->action, current);
    for (at = 0; at < count; ++at) {
        const int read = Focalized_MenuPicker_option(picker, (unsigned int)at, &option);
        Focalized_MenuObservation_option(read ? option.key : FM_ACTION_NONE,
                                         read && option.allowed);
    }
    Focalized_MenuObservation_endOptions(picker->focused_key, count, index);
    Focalized_MenuObservation_keepOptions(revision);
}

/* Whether the options need the sheet: they do not fit beside the row that
 * opened them, as stock's FUNCTION (Fn) assignment list did not. */
static int Focalized_MenuPicker_needsSheet(const struct menu_picker *picker)
{
    const struct Focal_Theme *theme = Focal_theme();
    const float screen = Focal_screenSize().height;
    const float row = Focal_Row_height(theme, screen);
    const float fit = (screen - (float)theme->title_height -
                       2.0f * (float)theme->popup_border_width) / row;
    return row > 0.0f && (float)Focalized_MenuPicker_count(picker) > fit;
}

/* Focus previews an option that can be chosen and ends the preview on one
 * that cannot. */
static void Focalized_MenuPicker_focused(void *context, unsigned int index)
{
    struct menu_picker *picker = context;
    struct FM_ActionOption option;
    if (!Focalized_MenuPicker_option(picker, index, &option)) return;
    picker->focused_key = option.key;
    picker->focused_index = (int)index;
    if (picker->props.focused) picker->props.focused(picker->props.context, option.key);
    (void)FM_Action_preview(picker->action, option.allowed ? option.key : FM_ACTION_NONE);
    Focalized_MenuPicker_observeLabel(&option);
    Focalized_MenuPicker_observe(picker, (int)index);
    /* The description under the list follows the focused option. */
    if (picker->described)
        Focal_relayout(picker);
}

static int Focalized_MenuPicker_apply(struct menu_picker *picker, unsigned int index)
{
    struct FM_ActionOption option;
    /* The action has ended or lists other options than the ones shown: list
     * those, and write nothing until one of them is chosen. */
    if (!FM_Action_isCurrent(&picker->reading)) {
        Focal_relayout(picker);
        return 0;
    }
    if (!Focalized_MenuPicker_option(picker, index, &option) || !option.allowed ||
        FM_Action_apply(picker->action, option.key) != FM_Result_DONE) return 0;
    Focalized_MenuObservation_applied(picker->node, picker->action, option.key);
    picker->applied = 1;
    return 1;
}

static void Focalized_MenuPicker_chosen(void *context, unsigned int index)
{
    struct menu_picker *picker = context;
    struct FM_ActionOption option;
    if (!Focalized_MenuPicker_option(picker, index, &option) ||
        !Focalized_MenuPicker_apply(picker, index)) return;
#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
    if (option.keeps_open) {
        /* A page turn, not a choice: the list stays and reads its options again (the tree changed
         * under it), the focus on the same place or the last one the page now has. */
        struct FM_ActionOption focus;
        const int count = Focalized_MenuPicker_count(picker);
        picker->applied = 0;
        picker->focus.index = index < (unsigned int)count ? index : (uint32_t)(count > 0 ? count - 1 : 0);
        picker->focus.serial = Focal_FocusRequest_nextSerial();
        picker->focused_index = (int)picker->focus.index;
        picker->focused_key = FM_ACTION_NONE;
        if (Focalized_MenuPicker_option(picker, picker->focus.index, &focus)) {
            picker->focused_key = focus.key;
            Focalized_MenuPicker_observeLabel(&focus);
        }
        Focalized_MenuPicker_observe(picker, picker->focused_index);
        Focal_relayout(picker);
        return;
    }
#endif
    if (option.opens && picker->props.open && !Focalized_MenuPicker_pageMark(&option))
        picker->props.open(picker->props.context, option.opens);
    else
        picker->props.dismiss(picker->props.context);
}

/* Leaving a list can keep a setting, but must never choose a destination
 * from a list with no current value or repeat an action already taken. */
static int Focalized_MenuPicker_keepOnExit(struct menu_picker *picker, unsigned int index)
{
    struct FM_Action action;
    struct FM_ActionOption option;
    if (FM_Action_get(picker->action, &action) != FM_Result_DONE ||
        !Focalized_MenuPicker_option(picker, index, &option)) return 0;
#if defined(XP4_TARGET) || defined(XPP_TARGET) || !defined(__arm__)
    const bool keeps_open = option.keeps_open;
#else
    const bool keeps_open = false;
#endif
    return FM_Action_keepChoiceOnExit(picker->held_key, option.key, option.allowed,
                                       action.requires_confirmation, keeps_open);
}

static int Focalized_MenuPicker_input(void *context, unsigned int index,
                                      const struct Focal_Event *event)
{
    const unsigned int app_key = event->kind == FOCAL_KEY ? event->key : 0;
    struct menu_picker *picker = context;
    struct FM_ActionOption option;
    /* Keep ISO AUTO and similar choices without entering their editors.
     * Leave the list open if the provider refuses the change. */
    if (event->kind == FOCAL_MOVE && event->direction == FOCAL_LEFT &&
        Focalized_MenuPicker_keepOnExit(picker, index)) {
        if (Focalized_MenuPicker_apply(picker, index))
            picker->props.dismiss(picker->props.context);
        return 1;
    }
    if (event->kind == FOCAL_MOVE && event->direction == FOCAL_RIGHT &&
        Focalized_MenuPicker_option(picker, index, &option) && option.opens) {
        if (picker->props.open && Focalized_MenuPicker_pageMark(&option)) {
            if (option.allowed) picker->props.open(picker->props.context, option.opens);
        } else {
            Focalized_MenuPicker_chosen(context, index);
        }
        return 1;
    }
    /* Stock exits to shooting on S1. Keep the focused choice before passing
     * the same press on to the app and stock. */
    if (app_key == FOCALIZED_KEY_CAPTURE && Focalized_MenuPicker_keepOnExit(picker, index))
        (void)Focalized_MenuPicker_apply(context, index);
    return 0;
}

static void Focalized_MenuPicker_endPreview(struct menu_picker *picker)
{
    if (!picker->applied) (void)FM_Action_preview(picker->action, FM_ACTION_NONE);
}

static void Focalized_MenuPicker_dismissed(void *context)
{
    struct menu_picker *picker = context;
    Focalized_MenuPicker_endPreview(picker);
    picker->props.dismiss(picker->props.context);
}

static void Focalized_MenuPicker_movedOut(void *context)
{
    struct menu_picker *picker = context;
    picker->props.dismissed(picker->props.context);
}

static void Focalized_MenuPicker_cleanup(void *state)
{
    Focalized_MenuPicker_endPreview(state);
}

void MenuPicker(struct MenuPickerProps props)
{
    FOCAL_COMPONENT(MenuPicker) {
        struct menu_picker *picker = FOCAL_STATE(struct menu_picker);
        struct FM_MenuNode node;
        struct FM_ActionOption option;
        struct FM_Action action;
        int current;
        int opening;
        if (!picker) return;
        /* A picker presented again (the same row opened a second time) opens
         * on the option its action holds now, as the first presentation did:
         * the component keeps the focus and the apply of the last time. */
        if (!picker->props.presented && props.presented) {
            picker->focus.serial = 0;
            picker->applied = 0;
        }
        picker->props = props;
        Focalized_MenuObservation_pickerList(FOCAL_ID("options").id);
        if (!Focalized_resolveNode(props.id, &node)) return;
        picker->node = node.id;
        picker->action = node.action;
        picker->reading = FM_Action_reading(node.action);
        current = Focalized_MenuPicker_current(picker);
        if (!picker->focus.serial) {
            /* It opens on the option it was asked for, else the one the
             * action holds now. */
            opening = Focalized_MenuPicker_key(picker, props.focused_key);
#ifdef FM_XPP_NATIVE_FOCAL_MENU
            if (opening < 0 && FM_Action_get(picker->action, &action) == FM_Result_DONE)
                opening = Focalized_MenuPicker_key(picker, action.current);
#endif
            if (opening < 0) opening = current;
            picker->focus.index = opening < 0 ? 0u : (uint32_t)opening;
            picker->held_key = current >= 0 && Focalized_MenuPicker_option(picker, (unsigned int)current, &option) ?
                option.key : FM_ACTION_NONE;
            /* The option list applies a focus request only when its serial is
             * new. A picker presented again (the same row reopened) must take
             * the focus back from the list it left, so every opening takes the
             * next serial instead of restarting at one. */
            picker->focus.serial = Focal_FocusRequest_nextSerial();
            picker->focused_index = (int)picker->focus.index;
            picker->focused_key = Focalized_MenuPicker_option(picker, picker->focus.index,
                                                                &option) ?
                option.key : FM_ACTION_NONE;
            Focalized_MenuPicker_observeLabel(
                picker->focused_key == FM_ACTION_NONE ? 0 : &option);
            Focal_onCleanup(picker, Focalized_MenuPicker_cleanup);
            Focalized_MenuPicker_observe(picker, (int)picker->focus.index);
            if (picker->props.focused)
                picker->props.focused(picker->props.context, picker->focused_key);
        } else if (!Focalized_MenuObservation_optionsKept(FOCALIZED_MENU_OPTIONS_LIST, picker->node,
                                                          FM_Menu_revision())) {
            /* The tree changed under the open list: its options and the one
             * the action holds are listed again. */
            Focalized_MenuPicker_observe(picker, picker->focused_index);
        }
        picker->source = (struct Focal_OptionListSource){
            .row = Focalized_MenuPicker_row,
            .allowed = Focalized_MenuPicker_allowed,
            .current = Focalized_MenuPicker_current,
            .revision = Focalized_MenuPicker_revision,
        };
        picker->delegate = (struct Focal_OptionListDelegate){
            .focused = Focalized_MenuPicker_focused,
            .chosen = Focalized_MenuPicker_chosen,
            .input = Focalized_MenuPicker_input,
            .dismissed = Focalized_MenuPicker_dismissed,
            .moved_out = Focalized_MenuPicker_movedOut,
        };
        memset(&picker->title, 0, sizeof picker->title);
        Focal_textSet(&picker->title.label,
            FM_Action_get(picker->action, &action) == FM_Result_DONE && action.label.utf8[0] ?
                action.label.utf8 : node.label.utf8);
        Focalized_MenuPicker_readDescription(picker);
        const int sheet = picker->described || !props.anchor ||
            Focalized_MenuPicker_needsSheet(picker);
        FOCAL_OPTION_LIST(
            .id = FOCAL_ID("options").id,
            .source = &picker->source,
            .delegate = &picker->delegate,
            .context = picker,
            .count = (unsigned int)Focalized_MenuPicker_count(picker),
            .current = current,
            .focus = picker->focus,
            /* With no row to point at, with descriptions to show, or with
             * more options than fit beside the row, it is a sheet under the
             * value's name. */
            .title = sheet ? &picker->title : 0,
            .description = picker->description[0] ? picker->description : 0,
            .anchor = sheet ? 0 : props.anchor,
            .underneath = props.underneath,
            .presented = props.presented,
            .accent = props.accent,
        );
    }
}
