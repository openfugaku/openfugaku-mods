#ifndef FM_TEXT_ENTRY_HOST_H
#define FM_TEXT_ENTRY_HOST_H

/* What the keyboard needs from the screen that presents it. Each body's
 * host defines both; the keyboard calls them on the UI task. */

/* 1 while the host's page is up, so the keyboard may open and stay open. */
int FM_TextEntryHost_presenting(void);
/* The keyboard's state changed: the host draws the page again. */
void FM_TextEntryHost_redraw(void);
/* 1 when no host page is up but the body can still take the keyboard over with a stock one. */
int FM_TextEntryHost_canOpenStock(void);
/* Optional: 1 when the body starts a page of its own for the keyboard, registering it as the
 * presenter (FM_TextEntry_setPresenter), because a row of stock's menu asked for text. */
int FM_TextEntryHost_presentPage(void);

#endif
