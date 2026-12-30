#ifndef FM_LOCALES_H
#define FM_LOCALES_H

/* The storage the locales run-once extension (locales_extension.c) copies
 * the build's language pack into, FM_TEXT_PACK_BYTES of cached memory kept
 * for the session; 0 when the plan has no room for it. Defined by the
 * resident image (locales.c) in a build with a pack (FM_TEXT_PACK). */
void *FM_Locales_reservePack(void);

#endif
