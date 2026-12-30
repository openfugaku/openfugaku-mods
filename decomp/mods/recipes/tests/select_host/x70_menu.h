/* The one menu library call select.c makes, and the build's record of a
 * function that tools call by symbol, which a host program has no use for. */
int x70_menu_post(void (*fn)(void));
#define X70_TOOL_ENTRY(fn) _Static_assert(1, #fn)
