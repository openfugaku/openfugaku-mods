/* The choice editor's late hooks: held before the first word changes, restored by TEARDOWN, and never installed
 * again once TEARDOWN has begun. And its extensions: a list one of them holds publishes no selection to stock,
 * and one that writes into stock's nodes is undone by TEARDOWN. */
#include <assert.h>
#include <stdint.h>

/* The editor's own handlers are reached by name. */
#include "../choices/choices.c"

#include "api.h"
#include "fm_late_hooks.h"
#include "fm_menu_nodes.h"
#include "fm_menu_stock.h"
#include "fm_menu_stock_choices.h"
#include "x70_lifetime.h"

enum { SITES = 10 };
extern const FM_LateHook FM_LateHook_deferred_choices[];
struct fm_menu_node *volatile menu_cursor;
unsigned int FM_MenuStock_configured;
static struct fm_menu_nodes nodes;
static uint32_t words[SITES];
static int refused_site = -1, writable = 1, writes, busy;

static uint32_t branch(unsigned int site)
{
    return 0x94000000u | (site + 1);
}

static unsigned int installed(void)
{
    unsigned int count = 0;
    for (unsigned int site = 0; site < SITES; ++site)
        count += words[site] != FM_LateHook_deferred_choices[site].old;
    return count;
}

void FM_LateHook_apply(const FM_LateHook *hook, FM_LateHookResult *result)
{
    const unsigned int site = (unsigned int)(hook - FM_LateHook_deferred_choices);
    assert(site < SITES && hook->link == 1 && x70_lifetime_live() >= 1);
    if ((int)site == refused_site) {
        result->result = FM_LateHookStatus_NOT_WRITABLE;
        return;
    }
    ++writes;
    words[site] = branch(site);
    result->result = FM_LateHookStatus_WRITTEN;
}

int FM_LateHook_restoreAll(const FM_LateHook *hooks, unsigned int count)
{
    assert(hooks == FM_LateHook_deferred_choices && count == SITES);
    if (!writable)
        return 0;
    while (count--)
        words[count] = hooks[count].old;
    return 1;
}

static int other(void *context)
{
    (void)context;
    return busy ? X70_LIFETIME_BUSY : 0;
}

/* A stock list an extension lengthened, and an extension that writes into stock's own nodes. */
static struct fm_menu_node list;
static bool held_list(const struct fm_menu_node *active) { return active == &list; }
static const struct FM_MenuStockChoiceExtension lengthened = {.stores_on_confirm = held_list};
static unsigned int given_back;
static void give_back(void) { ++given_back; }
static const struct FM_MenuStockChoiceExtension writer = {.restore = give_back};
static const struct FM_MenuStockChoiceExtension late_writer = {.restore = give_back};

int main(void)
{
    for (unsigned int site = 0; site < SITES; ++site)
        words[site] = FM_LateHook_deferred_choices[site].old;

    /* A site that is not mapped yet leaves a partial install, which is held; a later call completes it. */
    refused_site = 4;
    assert(FM_MenuStock_prepareChoices() == -1 && installed() == 4 && x70_lifetime_live() == 1);
    refused_site = -1;
    assert(!FM_MenuStock_prepareChoices() && installed() == SITES);
    assert(!FM_MenuStock_prepareChoices() && x70_lifetime_live() == 1);

    /* Stock stores the highlighted row at once, and its own value for a key it does not know: the selection
     * events of a list an extension holds stay here; another list's and any other event go on to stock. */
    assert(FM_MenuStock_extendChoices(&lengthened) && x70_lifetime_live() == 1);
    menu_cursor = &list;
    assert(!choice_event(SELECTION_EVENT, 0x527, 14, 0, 0, 0, 0, 0));
    assert(choice_event(SELECTION_EVENT + 1, 0x527, 14, 0, 0, 0, 0, 0) == SELECTION_EVENT + 1 + 0x527 + 14);
    menu_cursor = 0;
    assert(choice_event(SELECTION_EVENT, 0x527, 14, 0, 0, 0, 0, 0) == SELECTION_EVENT + 0x527 + 14);

    /* An extension that writes into stock's nodes is held once, for TEARDOWN to undo. */
    assert(FM_MenuStock_extendChoices(&writer) && x70_lifetime_live() == 2);
    assert(FM_MenuStock_extendChoices(&writer) && x70_lifetime_live() == 2 && !given_back);

    /* TEARDOWN puts stock's words back once they can be written. */
    busy = 1;
    assert(x70_lifetime_hold(other, 0) > 0);
    writable = 0;
    assert(x70_lifetime_teardown(0) == 2 && installed() == SITES && given_back == 1);
    writable = 1;
    assert(x70_lifetime_teardown(0) == 1 && !installed());

    /* The menu hooks are live while the other resource is busy: a page built now installs nothing. */
    writes = 0;
    assert(FM_MenuStock_prepareChoices() == -1 && !writes && !installed());
    assert(!FM_MenuStock_extendChoices(&late_writer) && given_back == 1);
    busy = 0;
    assert(!x70_lifetime_teardown(0) && !x70_lifetime_teardown(1) && !installed());
    return 0;
}

/* What choices.c refers to outside this check. */
struct fm_menu_nodes *FM_MenuStock_nodes(void) { return &nodes; }
struct fm_menu_node *FM_MenuStock_lookup(int index) { (void)index; return 0; }
const unsigned char menu_setting_validity[4];
void FM_MenuStock_listLeft(const struct fm_menu_node *list, bool confirmed) { (void)list; (void)confirmed; }
void FM_MenuStock_choiceValidityEntry(void) {}
void uilib_draw_widget(const void *widget) { (void)widget; }
int menu_setting_get_raw_impl(int setting, int index) { return setting + index; }
int menu_setting_value_map_impl(unsigned int setting, int value, int mode, int kind)
{
    return (int)setting + value + mode + kind;
}
int menu_report_mode_whitelist(int id, int setting, int key, void *parent, void *child)
{
    return id + setting + key + (parent != child);
}
int menu_event_post(uint32_t ev, uint32_t setting, uint32_t option, uint32_t a3,
                    uint32_t a4, uint32_t a5, uint32_t a6, uint32_t a7)
{
    return (int)(ev + setting + option + a3 + a4 + a5 + a6 + a7);
}
int menu_msg_send(uint32_t ev, uint32_t setting, uint32_t option, uint32_t a3, uint32_t a4)
{
    return (int)(ev + setting + option + a3 + a4);
}
int menu_cursor_change_level(int mode, int direction, int index, int kind, int reason)
{
    return mode + direction + index + kind + reason;
}
void ui_menu_update_input_state(int key, int arg, int code, int id)
{
    (void)key; (void)arg; (void)code; (void)id;
}
int menu_rebuild_selected_key(int mode, int action, int index, int setting)
{
    return mode + action + index + setting;
}
