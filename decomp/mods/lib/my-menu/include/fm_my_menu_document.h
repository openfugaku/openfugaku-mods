#ifndef FM_MY_MENU_DOCUMENT_H
#define FM_MY_MENU_DOCUMENT_H

#include "fm_my_menu.h"
#include "fm_json.h"

/* Root and document consume 13 tokens, each profile 9, each entry 5.
 * Allow one extension token per 64 document bytes in addition to that. */
#define FM_MY_MENU_EXTRA_TOKENS (FM_MY_MENU_DOCUMENT_SIZE / 64)
#define FM_MY_MENU_TOKENS (13 + FM_MY_MENU_PROFILES * (9 + 5 * FM_MY_MENU_ENTRIES) + \
                           FM_MY_MENU_EXTRA_TOKENS)

/* Decode into scratch storage. On error the scratch model is unspecified.
 * -27 denotes unsupported capacity or version, -22 invalid syntax or shape.
 * The caller publishes the model only on success. */
int FM_MyMenu_decode(struct FM_MyMenu *, jsmntok_t *, const char *text, int length);
bool FM_MyMenu_documentFits(const struct FM_MyMenu *);
int FM_MyMenu_encode(const struct FM_MyMenu *, struct x70_json_writer *);

#endif
