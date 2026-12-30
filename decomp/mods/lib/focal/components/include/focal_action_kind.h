#ifndef FOCAL_ACTION_KIND_H
#define FOCAL_ACTION_KIND_H

enum Focal_ItemKind {
    FOCAL_ITEM_CHOICE,
    FOCAL_ITEM_SUBMENU,
    FOCAL_ITEM_EDITOR,
    FOCAL_ITEM_HANDOFF,
    FOCAL_ITEM_HEADING,
    FOCAL_ITEM_CHECKLIST,
    FOCAL_ITEM_ACTIONS,   /* popup of native actions, including a BACK row */
    FOCAL_ITEM_BACK,
    FOCAL_ITEM_SLIDER,
    FOCAL_ITEM_COMMAND,   /* a mod row's own action (Focalized_MenuSource.activate) */
    FOCAL_ITEM_VALUE,     /* a mod row that only shows its value */
};

#endif
