/* Mod setting id namespace, shared by C and the ARM settings entry gates.
 *
 * Ids FIRST..FIRST+SPAN-1 belong to mod settings: the allocator in
 * lib/resources/settings.c hands them out (X70_MOD_SETTING_FIRST/_LIMIT in
 * x70_mod_settings.h, checked against these at build time) and every
 * settings gate routes them to mod code. Ids FIRST+SPAN..FIRST+RESERVED_SPAN-1
 * are never allocated; a gate that sees one routes it to mod code too, which
 * refuses it and records it (x70_mod_setting_refusals) instead of handing
 * an id outside the stock tables to stock. No stock menu, code, flag,
 * candidate, Q, Fn or profile table holds an id in FIRST..FIRST+RESERVED_SPAN-1
 * (lib/resources/tests/stock_ids.py; stock maxima 0x37f/0x802).
 *
 * Plain integers only: ARM gates compare with `cmp r12, #SPAN`, so SPAN and
 * RESERVED_SPAN must be ARM-encodable immediates (0x200 is, 0x1ff is not). */
#ifndef X70_MOD_SETTING_IDS_H
#define X70_MOD_SETTING_IDS_H
#define X70_MOD_SETTING_ID_FIRST 0x7000
#define X70_MOD_SETTING_ID_SPAN 0x200
#define X70_MOD_SETTING_ID_RESERVED_SPAN 0x1000
#endif
