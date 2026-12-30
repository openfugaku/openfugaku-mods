/* The language pack's copy, planned in the resident image so the build
 * places it (lib/memory/include/fm_memory_plan.h); the locales run-once
 * extension fills it and hands it to lib/actions. */
#include "fm_action_declarations.h"

#ifdef FM_TEXT_PACK
#include "fm_locales.h"
#include "x70_spare_memory.h"

/* Translated text is an upgrade: without room every text stays English.
 * Lookups read it through the cached view; nothing but the CPU writes it. */
FM_MEMORY_PLAN(pack_plan, "sd-boot-v2-runtime/locales", FM_PLAN_OPTIONAL, FM_PLAN_ALL_PHASES, "",
               FM_PLAN_CACHED, FM_TEXT_PACK_BYTES, 32, 1);

void *FM_Locales_reservePack(void)
{
    return FM_PLAN_RESERVE(pack_plan, FM_TEXT_PACK_BYTES);
}
#endif
