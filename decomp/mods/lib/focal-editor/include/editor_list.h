/* What the editors' recipe list asks the camera for, besides the recipes (editor_recipe.h). */
#ifndef FM_EDITOR_LIST_H
#define FM_EDITOR_LIST_H

/* Settings of the recipe list, kept by the host. FM_ED_LIST_GLOBAL + enum FM_EditorControl: 1 when no
 * recipe changes that setting. */
enum FM_EditorListSetting { FM_ED_LIST_SORT, FM_ED_LIST_SHOW, FM_ED_LIST_FILM, FM_ED_LIST_AUTO_UPDATE, FM_ED_LIST_GLOBAL };
enum FM_EditorControl {
    FM_ED_CONTROL_GRAIN, FM_ED_CONTROL_CHROME, FM_ED_CONTROL_HALATION, FM_ED_CONTROL_MIST, FM_ED_CONTROL_LEAKS,
    FM_ED_CONTROL_CLARITY, FM_ED_CONTROL_SKIN, FM_ED_CONTROLS
};
/* What the recipe list asks for besides the recipes; every member may be 0. */
struct FM_EditorListOps {
    /* Reads a setting, after setting it unless value is -1. -1: the host does not have it. */
    int (*setting)(int what, int value);
    const char *(*author)(int item);
    /* The name on recipes made here; `name` (0: only read) sets it. */
    const char *(*owner)(const char *name);
    int (*showQr)(int item);                /* on a screen of the host's own */
    int (*import)(void);                    /* the same; the editor closes first */
    /* The MY MENU profile the MENU button opens with C(slot + 1), after stepping through them unless
     * step is 0. 0: the host has none to choose from. */
    const char *(*menu)(int slot, int step);
};

#endif
