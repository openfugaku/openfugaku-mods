#ifndef FM_FAKE_PROVIDERS_H
#define FM_FAKE_PROVIDERS_H

#include <stdbool.h>
#include <stdint.h>

#include "fm_action.h"
#include "fm_menu_body.h"

#define FM_FAKE_ACTION_CAPACITY 12
#define FM_FAKE_OPTION_CAPACITY 8
#define FM_FAKE_NODE_CAPACITY 32
#define FM_FAKE_CHILD_CAPACITY 8

struct FM_FakeAction {
    FM_ActionId id;
    struct FM_Action action;
    int option_count;
    struct FM_ActionOption options[FM_FAKE_OPTION_CAPACITY];
};

struct FM_FakeActionProvider {
    struct FM_ActionProvider provider;
    struct FM_FakeAction actions[FM_FAKE_ACTION_CAPACITY];
    int action_count;
    int preview_count;
    int apply_count;
    FM_ActionId last_preview_id;
    FM_ActionId last_apply_id;
    uint32_t last_preview_key;
    uint32_t last_apply_key;
};

struct FM_FakeNode {
    FM_MenuId id;
    FM_MenuId parent;
    struct FM_MenuNode node;
    FM_MenuId children[FM_FAKE_CHILD_CAPACITY];
    int child_storage_count;
};

struct FM_FakeMenuProvider {
    void (*didRead)(FM_MenuId id);
    struct FM_FakeNode nodes[FM_FAKE_NODE_CAPACITY];
    int node_count;
    FM_MenuId root;
    int enter_count;
    int leave_count;
    FM_MenuId last_enter;
    FM_MenuId last_leave;
};

void FM_Fake_text(struct FM_Text *text, const char *value);

void FM_FakeActionProvider_init(struct FM_FakeActionProvider *fake);
struct FM_FakeAction *FM_FakeActionProvider_add(struct FM_FakeActionProvider *fake,
                                                FM_ActionId id);
struct FM_ActionOption *FM_FakeActionProvider_addOption(
    struct FM_FakeActionProvider *fake, struct FM_FakeAction *action,
    uint32_t key, const char *caption, bool allowed);

/* Initialize the fixture read by the linked menu body. Publish it after
 * setting up its rows, or reset the current fixture in place. */
void FM_FakeMenuProvider_init(struct FM_FakeMenuProvider *fake);
struct FM_FakeNode *FM_FakeMenuProvider_add(struct FM_FakeMenuProvider *fake,
                                            FM_MenuId id, FM_MenuId parent);
int FM_FakeMenuProvider_setChildren(struct FM_FakeMenuProvider *fake,
                                    struct FM_FakeNode *node,
                                    const FM_MenuId *children, int count);

#endif
