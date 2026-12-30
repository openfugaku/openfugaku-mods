/* Unlocked controls: the rows that give each dial, lever and button of the
 * body a function. A labeled group on BUTTON/DIAL SETTING lists one row per
 * control. A button or a turning control is a value: its function. A control
 * with positions is a page of its FUNCTION and one value for each position.
 * lib/bindings has the controls, does what they are bound to and saves them
 * in controls.dial.
 *
 * Handles: a control's row is its place plus one. A row of its page has a
 * range of its own, carrying the control and the row there (0 is FUNCTION,
 * then one per position). */
#include "fm_action_declare.h"
#include "fm_control_bindings.h"
#include "fm_menu_declare.h"

enum {
    CONTROL_ROW = 1,
    CONTROL_PAGE = 0x100,
    CONTROL_PAGE_STRIDE = 32,
};
_Static_assert(CONTROL_PAGE + FM_CONTROL_ROWS * CONTROL_PAGE_STRIDE < 0x10000 &&
               FM_CONTROL_PAGE_ROWS <= CONTROL_PAGE_STRIDE,
               "A page row handle fits the id's 16 bits");

static int on_page(uint32_t item) { return item >= CONTROL_PAGE; }
/* The control a handle stands for; one the body does not have is refused by
 * every read and write of it. */
static int control_of(uint32_t item)
{
    return on_page(item) ? (int)((item - CONTROL_PAGE) / CONTROL_PAGE_STRIDE) : (int)item - CONTROL_ROW;
}
/* The position a page row stands for, or -1 for FUNCTION. */
static int position_of(uint32_t item) { return (int)((item - CONTROL_PAGE) % CONTROL_PAGE_STRIDE) - 1; }

static void put(struct FM_Text *out, const char *text)
{
    unsigned int length = 0;
    while (text[length] && length + 1 < sizeof out->utf8) {
        out->utf8[length] = text[length];
        ++length;
    }
    out->utf8[length] = 0;
}

/* The declared actions the rows act through, named here because the tree asks
 * for a row's action by id. An id stays the same once found. */
static FM_ActionId named(FM_ActionId *id, const char *name)
{
    if (!*id) {
        const FM_ActionId found = FM_Action_find(name);
        if (found == FM_ACTION_NONE) return found;
        *id = found;
    }
    return *id;
}
static FM_ActionId function_id, position_id;
static FM_ActionId function_action(void) { return named(&function_id, "bindings_function"); }
static FM_ActionId position_action(void) { return named(&position_id, "bindings_position"); }

int Controls_count(uint32_t parent)
{
    struct FM_Control control;
    if (!parent) return FM_ControlBinding_count();
    if (on_page(parent) || !FM_ControlBinding_control(control_of(parent), &control) ||
        control.kind != FM_ControlKind_POSITION) return 0;
    return 1 + (int)control.position_count;
}

uint32_t Controls_item(uint32_t parent, int index)
{
    if (index < 0 || index >= Controls_count(parent)) return 0;
    return parent ? CONTROL_PAGE + (uint32_t)control_of(parent) * CONTROL_PAGE_STRIDE + (uint32_t)index :
                    CONTROL_ROW + (uint32_t)index;
}

uint32_t Controls_parent(uint32_t item)
{
    return on_page(item) ? CONTROL_ROW + (uint32_t)control_of(item) : 0;
}

void Controls_node(uint32_t item, struct FM_MenuNode *out)
{
    const int place = control_of(item);
    struct FM_Control control;
    if (!FM_ControlBinding_control(place, &control)) return;
    out->status = FM_MenuStatus_ENABLED;
    out->kind = FM_MenuKind_VALUE;
    if (!on_page(item)) {
        put(&out->label, control.label);
        FM_ControlBinding_functionCaption(place, FM_ControlBinding_function(place), &out->value);
        if (control.kind == FM_ControlKind_POSITION) out->kind = FM_MenuKind_PAGE;
        else out->action = function_action();
    } else if (position_of(item) < 0) {
        put(&out->label, "FUNCTION");
        out->action = function_action();
    } else if ((unsigned int)position_of(item) < control.position_count) {
        put(&out->label, control.position_labels[position_of(item)]);
        out->action = position_action();
        /* The positions wait for a function that lists values. */
        if (!FM_ControlBinding_valueCount(place)) out->status = FM_MenuStatus_HIDDEN;
    }
}

/* The options are computed while the camera runs: which actions this build
 * enrolled, and which values the bound action has. */
static int function_count(uint32_t item) { return FM_ControlBinding_functionCount(control_of(item)); }
static void function_option(uint32_t item, int index, struct FM_ActionOption *out)
{
    out->key = (uint32_t)index;
    out->allowed = 1;
    FM_ControlBinding_functionCaption(control_of(item), index, &out->caption);
}
static int function_read(uint32_t item) { return FM_ControlBinding_function(control_of(item)); }
static enum FM_Result function_write(uint32_t item, int value)
{ return FM_ControlBinding_setFunction(control_of(item), value); }
FM_ACTION(bindings_function, .label = "FUNCTION", .read = function_read, .write = function_write,
          .count = function_count, .option = function_option);

/* A position's value configures a future dial position, not the live setting:
 * every option may be chosen, for several positions, even one that is not
 * available now. */
static int value_count(uint32_t item) { return FM_ControlBinding_valueCount(control_of(item)); }
static void value_option(uint32_t item, int index, struct FM_ActionOption *out)
{
    out->key = (uint32_t)index;
    out->allowed = 1;
    FM_ControlBinding_valueCaption(control_of(item), index, &out->caption);
}
static int value_read(uint32_t item)
{ return FM_ControlBinding_value(control_of(item), position_of(item)); }
static enum FM_Result value_write(uint32_t item, int value)
{ return FM_ControlBinding_setValue(control_of(item), position_of(item), value); }
FM_ACTION(bindings_position, .label = "POSITION", .read = value_read, .write = value_write,
          .count = value_count, .option = value_option);

/* A body whose controls are written down says which of them have positions. */
#ifdef FM_CONTROL_PAGES
#define CONTROL_LIMIT LIMIT(FM_CONTROL_ROWS, FM_CONTROL_OPTIONS, FM_CONTROL_PAGE_ROWS, FM_CONTROL_PAGES, FM_CONTROL_VALUES)
#else
#define CONTROL_LIMIT LIMIT(FM_CONTROL_ROWS, FM_CONTROL_OPTIONS, FM_CONTROL_PAGE_ROWS)
#endif
#ifdef FM_CONTROL_LIST_TITLE
/* This body lists its dials and levers on a page of their own; its other
 * controls are rows of BUTTON/DIAL SETTING. */
int Controls_dialCount(uint32_t parent)
{
    const int count = Controls_count(parent);
    return !parent && count > FM_CONTROL_LIST_ROWS ? FM_CONTROL_LIST_ROWS : count;
}
int Controls_buttonCount(uint32_t parent)
{ return parent ? 0 : Controls_count(0) - Controls_dialCount(0); }
uint32_t Controls_buttonItem(uint32_t parent, int index)
{
    return index < 0 || index >= Controls_buttonCount(parent) ? 0 :
        Controls_item(0, FM_CONTROL_LIST_ROWS + index);
}
FM_MENU(controls,
    PAGE(FM_CONTROL_LIST_TITLE,
        ROWS(Controls_dialCount, Controls_node, Controls_item, Controls_parent,
             LIMIT(FM_CONTROL_LIST_ROWS, FM_CONTROL_OPTIONS, FM_CONTROL_PAGE_ROWS, FM_CONTROL_PAGES, FM_CONTROL_VALUES))));
FM_MENU_ATTACH(controls, OPTIONAL(AFTER(setup.fn_ae_l_af_l_button_setting)));
FM_MENU(control_buttons,
    GROUP(
        ROWS(Controls_buttonCount, Controls_node, Controls_buttonItem, Controls_parent,
             LIMIT(FM_CONTROL_BUTTON_ROWS, FM_CONTROL_OPTIONS))));
FM_MENU_ATTACH(control_buttons, IN(button_dial));
#else
FM_MENU(controls,
    GROUP("UNLOCKED CONTROLS",
        ROWS(Controls_count, Controls_node, Controls_item, Controls_parent,
             CONTROL_LIMIT)));
FM_MENU_ATTACH(controls, IN(button_dial), SET_UP_RESET);
#endif

/* The control's next-photometry action projects the stock action's options,
 * so its normal binding step applies one value through the stock provider. */
static FM_ActionId next_photometry_source(void)
{ return FM_Action_find("photometrymode"); }
static int next_photometry_read(uint32_t item)
{
    struct FM_Action action;
    FM_ActionId source=next_photometry_source();
    (void)item;
    return source!=FM_ACTION_NONE && FM_Action_get(source,&action)==FM_Result_DONE ?
        FM_Action_optionIndex(source,action.current) : -1;
}
static enum FM_Result next_photometry_write(uint32_t item,int index)
{
    struct FM_ActionOption option;
    FM_ActionId source=next_photometry_source();
    (void)item;
    if(source==FM_ACTION_NONE || FM_Action_getOption(source,index,&option)!=FM_Result_DONE ||
       !option.allowed) return FM_Result_REJECTED;
    return FM_Action_apply(source,option.key);
}
static int next_photometry_count(uint32_t item)
{
    struct FM_Action action;
    FM_ActionId source=next_photometry_source();
    (void)item;
    return source!=FM_ACTION_NONE && FM_Action_get(source,&action)==FM_Result_DONE ? action.count : 0;
}
static void next_photometry_option(uint32_t item,int index,struct FM_ActionOption *out)
{
    FM_ActionId source=next_photometry_source();
    (void)item;
    if(source==FM_ACTION_NONE || FM_Action_getOption(source,index,out)!=FM_Result_DONE) {
        out->key=FM_ACTION_NONE;
        out->allowed=0;
        out->caption.utf8[0]=0;
    }
}
FM_ACTION(next_photometry, .label = "NEXT PHOTOMETRY",
          .read = next_photometry_read, .write = next_photometry_write,
          .count = next_photometry_count, .option = next_photometry_option,
          .assign = FM_ASSIGN_CONTROL);

#ifdef FM_CONTROL_FN_QUICK_MENU
/* Q as a function of FUNCTION (Fn) SETTING. The bindings' key filter sends the
 * press on to stock as Q's (lib/bindings), so running the action itself does
 * nothing. */
static void quick_menu_run(uint32_t item) { (void)item; }
FM_ACTION(quick_menu, .label = "QUICK MENU", .run = quick_menu_run, .assign = FM_ASSIGN_FN);
#endif
