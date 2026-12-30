#ifndef FM_MENU_POSITION_H
#define FM_MENU_POSITION_H

/* Stock keeps where its menu stands in a block: the page shown, its row, and
 * for every level above it the row and the page left. Closing the menu leaves
 * the block as it was, and stock saves whole copies of it and reads them
 * back. A page of a mod's can stand in any of them.
 *
 * FM_MenuPosition_hold has TEARDOWN take them out. A block whose page is the
 * image's goes back to no page, no level and a closed menu, the state stock's
 * own reset leaves before its menu first opens. A block that stands on a page
 * of stock's keeps its place, also when it is open: stock puts its menu aside
 * in a copy while a custom setting is edited or an item of MY MENU is moved,
 * and goes on from there. Only the image's pages above
 * it go; for a level without a page stock takes the page's own parent. The
 * rows stock remembers by page stay.
 *
 * An open word of 1 in a copy says nothing about use: stock copies the block
 * before every menu command, so one stays behind after the menu closed.
 *
 * A menu open on such a page holds up the whole TEARDOWN (a lifetime drain):
 * its rows name captions, and stock faults on the text ID of a caption that
 * was undone. Once no such page is open the registry closes, before anything
 * is undone: the menu hooks stay live until ROLLBACK writes stock's words
 * back, which a busy resource can put off for seconds, and a menu opened in
 * that time gets stock's pages only.
 *
 * Returns 1 when held (once for the image), 0 when lifetime refused: then no
 * page may be given to stock. */
int FM_MenuPosition_hold(void);

/* registry.c: from close on, lookups and cursor stores give stock's nodes and
 * nothing configures or extends the registry. 0: a configuration is running,
 * so nothing changed. reopen undoes a close. */
int FM_MenuStock_close(void);
void FM_MenuStock_reopen(void);

#endif
