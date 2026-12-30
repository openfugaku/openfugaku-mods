#ifndef FM_TEXT_PACK_H
#define FM_TEXT_PACK_H

#include <stdint.h>

/* The language pack: the translated declared text of one build, which
 * decomp/mods/lib/actions/fm_i18n.py writes and the sd-boot-v2-runtime locales run-once
 * extension hands over from the SD card's extension pack
 * (decomp/mods/locales/README.md). Little-endian, 4-byte aligned; the
 * resident image holds only the reader.
 *
 *   struct FM_TextPack
 *   uint32_t locale[languages]  per UI language setting value: the offset of
 *                               its locale's text from the pack's start, 0
 *                               for the declared English
 *   locale text, each:          uint16_t offsets from the locale's start:
 *                               runtime (0 for none), a reserved 0,
 *                               label[actions], short_label[actions],
 *                               choices[actions], menu[nodes]; 0 shows the
 *                               declared English. A choice list is a
 *                               uint16_t count and one offset per fixed
 *                               choice. The runtime text table is a
 *                               uint16_t count and (English, translation)
 *                               offset pairs sorted by the English UTF-8
 *                               bytes, unsigned (FM_Text_runtime). Then
 *                               NUL-terminated UTF-8.
 *
 * The extension pack is checked against the resident image it was built
 * with, so the tables always match this build's declarations. */
struct FM_TextPack {
    uint32_t languages;
};

/* Publish the pack, which the caller keeps for the rest of the session, and
 * redraw the menus. Defined only in a build with a pack (FM_TEXT_PACK). */
void FM_Text_setPack(const struct FM_TextPack *pack);

#endif
