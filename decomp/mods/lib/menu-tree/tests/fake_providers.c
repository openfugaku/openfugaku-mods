#include "fake_providers.h"
#include <string.h>

void FM_Fake_text(struct FM_Text *text, const char *value)
{
    int i;

    text->resource = 0;
    if (!value) {
        text->utf8[0] = 0;
        return;
    }
    for (i = 0; i < 47 && value[i]; ++i)
        text->utf8[i] = value[i];
    text->utf8[i] = 0;
}

static struct FM_FakeAction *findAction(struct FM_FakeActionProvider *fake,
                                        FM_ActionId id)
{
    int i;

    for (i = 0; i < fake->action_count; ++i)
        if (fake->actions[i].id == id) return &fake->actions[i];
    return 0;
}

static enum FM_Result fakeGet(void *self, FM_ActionId id, struct FM_Action *out)
{
    struct FM_FakeAction *action = findAction(self, id);

    if (!action || !out) return FM_Result_REJECTED;
    *out = action->action;
    return FM_Result_DONE;
}

static enum FM_Result fakeGetOption(void *self, FM_ActionId id, int index,
                                    struct FM_ActionOption *out)
{
    struct FM_FakeAction *action = findAction(self, id);

    if (!action || !out || index < 0 || index >= action->option_count)
        return FM_Result_REJECTED;
    *out = action->options[index];
    return FM_Result_DONE;
}

static enum FM_Result fakePreview(void *self, FM_ActionId id, uint32_t key)
{
    struct FM_FakeActionProvider *fake = self;
    struct FM_FakeAction *action = findAction(fake, id);

    if (!action || !action->action.enabled) return FM_Result_REJECTED;
    ++fake->preview_count;
    fake->last_preview_id = id;
    fake->last_preview_key = key;
    return FM_Result_DONE;
}

static enum FM_Result fakeApply(void *self, FM_ActionId id, uint32_t key)
{
    struct FM_FakeActionProvider *fake = self;
    struct FM_FakeAction *action = findAction(fake, id);

    if (!action || !action->action.enabled) return FM_Result_REJECTED;
    ++fake->apply_count;
    fake->last_apply_id = id;
    fake->last_apply_key = key;
    return FM_Result_DONE;
}

static FM_ActionId fakeFind(void *self, const char *name)
{
    struct FM_FakeActionProvider *fake = self;
    int i;
    for (i = 0; i < fake->action_count; ++i)
        if (fake->actions[i].action.name && !strcmp(fake->actions[i].action.name, name))
            return fake->actions[i].id;
    return FM_ACTION_NONE;
}

void FM_FakeActionProvider_init(struct FM_FakeActionProvider *fake)
{
    *fake = (struct FM_FakeActionProvider){0};
    fake->provider.get = fakeGet;
    fake->provider.getOption = fakeGetOption;
    fake->provider.preview = fakePreview;
    fake->provider.apply = fakeApply;
    fake->provider.self = fake;
    fake->provider.find = fakeFind;
    fake->last_preview_id = FM_ACTION_NONE;
    fake->last_apply_id = FM_ACTION_NONE;
}

struct FM_FakeAction *FM_FakeActionProvider_add(struct FM_FakeActionProvider *fake,
                                                FM_ActionId id)
{
    struct FM_FakeAction *action;

    if (fake->action_count == FM_FAKE_ACTION_CAPACITY || findAction(fake, id))
        return 0;
    action = &fake->actions[fake->action_count++];
    *action = (struct FM_FakeAction){0};
    action->id = id;
    action->action.kind = FM_ActionKind_CHOICE;
    action->action.enabled = true;
    action->action.current = FM_ACTION_NONE;
    return action;
}

struct FM_ActionOption *FM_FakeActionProvider_addOption(
    struct FM_FakeActionProvider *fake, struct FM_FakeAction *action,
    uint32_t key, const char *caption, bool allowed)
{
    struct FM_ActionOption *option;

    (void)fake;
    if (action->option_count == FM_FAKE_OPTION_CAPACITY) return 0;
    option = &action->options[action->option_count++];
    *option = (struct FM_ActionOption){0};
    option->key = key;
    option->allowed = allowed;
    FM_Fake_text(&option->caption, caption);
    option->artwork.kind = FM_IconKind_NONE;
    action->action.count = action->option_count;
    return option;
}

static struct FM_FakeMenuProvider *activeMenu;

static struct FM_FakeNode *findNode(FM_MenuId id)
{
    for (int i = 0; i < activeMenu->node_count; ++i)
        if (activeMenu->nodes[i].id == id) return &activeMenu->nodes[i];
    return 0;
}

enum FM_Result FM_MenuBody_getNode(FM_MenuId id, struct FM_MenuNode *out)
{
    struct FM_FakeNode *node = findNode(id);

    if (!node || !out) return FM_Result_REJECTED;
    *out = node->node;
    if (activeMenu->didRead) activeMenu->didRead(id);
    return FM_Result_DONE;
}

FM_MenuId FM_MenuBody_getChildId(FM_MenuId parent, int index)
{
    struct FM_FakeNode *node = findNode(parent);

    if (!node || index < 0 || index >= node->child_storage_count) return FM_MENU_NONE;
    return node->children[index];
}

FM_MenuId FM_MenuBody_getParentId(FM_MenuId id)
{
    struct FM_FakeNode *node = findNode(id);

    return node ? node->parent : FM_MENU_NONE;
}

FM_MenuId FM_MenuBody_getRootId(void)
{
    return activeMenu->root;
}

void FM_MenuBody_enter(FM_MenuId node)
{
    ++activeMenu->enter_count;
    activeMenu->last_enter = node;
}

void FM_MenuBody_leave(FM_MenuId node)
{
    ++activeMenu->leave_count;
    activeMenu->last_leave = node;
}

void FM_FakeMenuProvider_init(struct FM_FakeMenuProvider *fake)
{
    *fake = (struct FM_FakeMenuProvider){.root = FM_MENU_NONE};
    activeMenu = fake;
}

struct FM_FakeNode *FM_FakeMenuProvider_add(struct FM_FakeMenuProvider *fake,
                                            FM_MenuId id, FM_MenuId parent)
{
    struct FM_FakeNode *node;

    if (fake->node_count == FM_FAKE_NODE_CAPACITY) return 0;
    node = &fake->nodes[fake->node_count++];
    *node = (struct FM_FakeNode){0};
    node->id = id;
    node->parent = parent;
    node->node.id = id;
    node->node.kind = FM_MenuKind_PAGE;
    node->node.status = FM_MenuStatus_ENABLED;
    node->node.action = FM_ACTION_NONE;
    node->node.target = FM_MENU_NONE;
    node->node.icon.kind = FM_IconKind_NONE;
    if (fake->root == FM_MENU_NONE) fake->root = id;
    return node;
}

int FM_FakeMenuProvider_setChildren(struct FM_FakeMenuProvider *fake,
                                    struct FM_FakeNode *node,
                                    const FM_MenuId *children, int count)
{
    int i;

    (void)fake;
    if (count < 0 || count > FM_FAKE_CHILD_CAPACITY) return 0;
    for (i = 0; i < count; ++i) node->children[i] = children[i];
    node->child_storage_count = count;
    node->node.child_count = count;
    return 1;
}
