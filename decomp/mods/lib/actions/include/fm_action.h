#ifndef FM_ACTION_H
#define FM_ACTION_H

#include <stdbool.h>
#include <stdint.h>

#include "fm_id.h"

struct FM_Text {                 /* text to show */
    uint32_t resource;           /* nonzero: a text id the provider resolves */
    char utf8[48];               /* otherwise: the text itself */
};
/* A text id for text that is given and empty: nothing is shown, where an
 * unset text would let whoever shows it choose a default. */
#define FM_TEXT_EMPTY 0xffffffffu

/* Text a mod builds while the camera runs: a computed option's caption, a
 * TEXT() or label callback's value, a custom view's label. FM_N marks an
 * English literal the build collects for translators
 * (decomp/mods/locales/README.md, "Runtime text") and leaves it as it is;
 * FM_T marks one and gives its translation where it is shown. Only a string
 * literal written directly inside the parentheses is collected.
 * FM_Text_runtime(english) gives the translation in the camera's language of
 * runtime text the pack holds, compared by its English bytes, or `english`
 * itself: no translation, no pack yet, or a build that writes none. A
 * translation stays valid for the session. */
#define FM_N(text) text
#define FM_T(text) FM_Text_runtime(text)
const char *FM_Text_runtime(const char *english);
/* Replace a text's UTF-8 with its translation as runtime text (FM_Text_runtime),
 * cut at a whole character to fit. Its resource, which stock menus draw, is
 * left as it is. */
void FM_Text_translateRuntime(struct FM_Text *text);

struct FM_Description {          /* longer text than a label */
    uint32_t resource;           /* nonzero: a text id the provider resolves */
    const char *utf8;            /* otherwise: the text, or null. It is valid
                                  * until the next read of an action. */
};

enum FM_IconKind {
    FM_IconKind_NONE,
    FM_IconKind_GLYPH,
    FM_IconKind_ARTWORK,
};

struct FM_Icon {
    enum FM_IconKind kind;
    uint32_t value;              /* glyph code point or artwork id */
};

enum FM_Result {
    FM_Result_DONE,
    FM_Result_REJECTED,
};

typedef uint32_t FM_ActionId;
#define FM_ACTION_NONE 0xffffffffu

/* Closing a value list is not an explicit choice. Native and shared pickers
 * use the same policy: keep a changed, allowed value only when a value was
 * held at entry and no explicit confirmation or continued list is required. */
static inline bool FM_Action_keepChoiceOnExit(uint32_t held, uint32_t candidate,
                                               bool allowed, bool confirmation,
                                               bool keeps_open)
{
    return held != FM_ACTION_NONE && candidate != held && allowed &&
        !confirmation && !keeps_open;
}

/* Where an action can be assigned; combine the destinations as a bit field. */
#define FM_ASSIGN_Q       1u
#define FM_ASSIGN_FN      2u
#define FM_ASSIGN_CONTROL 4u
/* Where a setting without artwork of its own can go. A button's list names it and the button opens its choices, both
 * in words; a target says so (card_compile_defines) once that list was looked at on the body. Q is no such place: the
 * Focal Q of the X-Processor 4 bodies offers stock's own functions only. */
#ifdef FM_BUTTONS_TAKE_WORDED_SETTINGS
#define FM_ASSIGN_WORDED  FM_ASSIGN_FN
#else
#define FM_ASSIGN_WORDED  0u
#endif

enum FM_ActionKind {
    FM_ActionKind_CHOICE,        /* a list of named options */
    FM_ActionKind_TOGGLE,        /* two options: off and on */
    FM_ActionKind_RANGE,         /* numbered steps, shown as a slider */
    FM_ActionKind_COMMAND,       /* no options; applying it runs it */
};

struct FM_Action {               /* filled by FM_Action_get */
    enum FM_ActionKind kind;
    bool enabled;                /* false: cannot be changed or run now */
    bool busy;                   /* an apply is still running */
    bool requires_confirmation;  /* do not apply on picker exit */
    int count;                   /* number of options */
    uint32_t current;            /* key of the current option, or FM_ACTION_NONE */
    struct FM_Text label;        /* the action's name, e.g. "IMAGE QUALITY" */
    struct FM_Text reason;       /* disabled: why, as text; empty for none */
    struct FM_Icon icon;         /* menu and assignment-list icon */
    struct FM_Icon q_icon;       /* selected Q tile title icon */
    struct FM_Icon q_badge;      /* drawn left of an option's q_artwork, as stock's "Color 0"; none: the artwork alone */
    struct FM_Icon reason_icon;  /* disabled: why, as an icon; none for none */
    struct FM_Description description; /* what the action is for; empty for none */
    const char *name;            /* what saved settings and bindings know the
                                  * action by, or null: it is not found by name */
    const char *short_label;     /* its name where room is short (a control
                                  * ring's wheel), or null: its label */
    unsigned int assign;        /* FM_ASSIGN_* destinations */
};

struct FM_ActionOption {         /* filled by FM_Action_getOption */
    uint32_t key;                /* identifies the option to preview and apply */
    bool allowed;                /* false: shown but cannot be chosen now */
    bool keeps_open;             /* choosing it turns the list's page rather than making a
                                  * choice: the list stays open and reads its options again */
    unsigned char artwork_height; /* pixels the artwork draws tall in an option list;
                                  * 0: the list's own icon height */
    FM_MenuId opens;             /* nonzero: the menu page this option opens */
    struct FM_Text caption;      /* the option's name, e.g. "FINE" */
    struct FM_Icon artwork;      /* option menu icon */
    struct FM_Icon q_artwork;    /* option Q tile picture */
    struct FM_Description description; /* what choosing it does; empty for none */
    const char *name;            /* what saved settings know the option by, or
                                  * null: its caption */
};

/* What a picker keeps of the action it listed: which instance it belonged to
 * and which options it had. FM_Action_isCurrent tells a choice made from that
 * list from one the action no longer offers. A revision of zero belongs to an
 * action that is gone, which is never current. */
struct FM_ActionReading {
    FM_ActionId id;
    uint64_t instance;
    uint64_t revision;
};

enum FM_Result FM_Action_get(FM_ActionId id, struct FM_Action *out);
/* What a declared action is, without asking for its state: `enabled` and
 * `busy` are false and `current` is FM_ACTION_NONE. A menu is built while the
 * camera starts, before the stock code that a value comes from is loaded.
 * A registered provider has no such answer and gives all of FM_Action_get. */
enum FM_Result FM_Action_describe(FM_ActionId id, struct FM_Action *out);
/* Read this with the options that are shown, and check it before applying one
 * of them. When it is not current, list the options again and let the user
 * choose from those. A computed list reads every option for either call. */
struct FM_ActionReading FM_Action_reading(FM_ActionId id);
bool FM_Action_isCurrent(const struct FM_ActionReading *reading);
/* Live availability without reading the action's values or options. */
bool FM_Action_isEnabled(FM_ActionId id);
enum FM_Result FM_Action_getOption(FM_ActionId id, int index, struct FM_ActionOption *out);
enum FM_Result FM_Action_preview(FM_ActionId id, uint32_t key);   /* FM_ACTION_NONE ends it */
enum FM_Result FM_Action_apply(FM_ActionId id, uint32_t key);     /* a command takes FM_ACTION_NONE */
/* Keep a declared action's exact value, and put it back: for an action that
 * declares both (fm_action_declare.h), where its option does not say it all. */
void FM_Action_checkpoint(FM_ActionId id);
void FM_Action_restore(FM_ActionId id);
/* The action with this name, or FM_ACTION_NONE: what a saved binding or
 * assignment names is found again after the build numbers actions afresh. */
FM_ActionId FM_Action_find(const char *name);
/* Stable saved name without reading current values or options; null for an
 * anonymous action or an unregistered id. */
const char *FM_Action_name(FM_ActionId id);
/* Enumerate declarations in action-number order, matching any asked bit.
 * FM_ACTION_NONE starts the list and is returned at its end. */
FM_ActionId FM_Action_nextAssignable(FM_ActionId after, unsigned int assign);
/* The place of the option with this key, or of the option saved settings
 * know by this name: what FM_Action_getOption takes, or -1 when the action
 * has no such option. The provider answers when it can find the option
 * without reading each one; otherwise every option is read in turn. */
int FM_Action_optionIndex(FM_ActionId id, uint32_t key);
int FM_Action_optionNamed(FM_ActionId id, const char *name);

struct FM_ActionProvider {
    enum FM_Result (*get)(void *self, FM_ActionId id, struct FM_Action *out);
    /* Rejects an index past the last option: a search tries the key as an
     * index before it knows how many options there are. */
    enum FM_Result (*getOption)(void *self, FM_ActionId id, int index, struct FM_ActionOption *out);
    enum FM_Result (*preview)(void *self, FM_ActionId id, uint32_t key);
    enum FM_Result (*apply)(void *self, FM_ActionId id, uint32_t key);
    void *self;
    /* Optional: the provider's action with this name, or FM_ACTION_NONE. */
    FM_ActionId (*find)(void *self, const char *name);
    /* Optional: the place of the option with this key, and of the option
     * with this saved name, or -1. A provider whose options are costly to
     * read gives these, so that finding one does not read them all. */
    int (*optionIndex)(void *self, FM_ActionId id, uint32_t key);
    int (*optionNamed)(void *self, FM_ActionId id, const char *name);
    /* Optional: the next assignable declaration after this action number,
     * with item handle zero; FM_ACTION_NONE starts or ends the list. */
    FM_ActionId (*next)(void *self, FM_ActionId after, unsigned int assign);
    /* Optional for providers with named actions: identity only, no state reads. */
    const char *(*name)(void *self, FM_ActionId id);
    /* Optional: live availability alone, for providers with costly descriptions. */
    bool (*isEnabled)(void *self, FM_ActionId id);
    /* Optional: the instance and options revision, for a provider whose
     * actions end or list other options while a picker shows them. Without it
     * a reading stays current, and apply checks the key it is given. */
    struct FM_ActionReading (*reading)(void *self, FM_ActionId id);
};

/* Register a runtime range. An image with linked mod declarations reserves
 * FM_ID_MOD_FIRST through FM_ID_MOD_LAST even before boot. Ranges cannot
 * overlap and registration fails when the table is full. */
enum FM_Result FM_Action_registerProvider(const struct FM_ActionProvider *provider,
                                          uint16_t first, uint16_t last);
#endif

