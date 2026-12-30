#ifndef FM_OWNER_H
#define FM_OWNER_H

/* The camera owner's name and web address, from the owner section of
 * FUJIMOD/SETTINGS.JSN. Mods sign what the owner makes with them (a recipe's
 * author or remixed_by, and their URLs). */
#define FM_OWNER_TEXT_MAX 63

/* "" until the owner sets one. Valid until the next change. */
const char *FM_ownerName(void);
const char *FM_ownerUrl(void);
/* 1 when `text` can be a name or URL: up to FM_OWNER_TEXT_MAX printable
 * ASCII characters without '"' or '\\'; "" clears it. */
int FM_ownerTextValid(const char *text);
/* Set and save. 0, or -22 when the text is not valid. */
int FM_setOwnerName(const char *name);
int FM_setOwnerUrl(const char *url);

#endif
