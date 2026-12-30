#ifndef HIGHLIGHT_SELECTION_TEST_XPP_HOOK_H
#define HIGHLIGHT_SELECTION_TEST_XPP_HOOK_H

/* The host probe exercises the production handler while the ARM entry-hook
 * thunk itself is covered by lib/xpp-hook's target tests. */
#define FM_HOOK_ENTRY_ARGS(target, handler, ...) extern char target[]

#endif
