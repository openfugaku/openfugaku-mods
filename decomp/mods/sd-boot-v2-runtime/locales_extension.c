/* sd-boot-v2-runtime's run-once extension (lib/extension/DESIGN.md
 * "Run-once extensions"): copies the build's language pack into the memory
 * the resident image plans for it (locales.c) and hands it to lib/actions.
 * Without room for it, or in a build without a pack, every text stays
 * English. */
#include <string.h>
#include "fm_action_declarations.h"
#include "fm_text_pack_data.h"

#ifdef FM_TEXT_PACK
#include "fm_locales.h"
#include "fm_text_pack.h"
#endif

/* The loader requires an exports table; nothing calls into this image. */
const unsigned int fm_extension_exports = FM_TEXT_PACK_BYTES;

int fm_extension_init(void)
{
#ifdef FM_TEXT_PACK
    void *pack = FM_Locales_reservePack();
    if (pack) {
        memcpy(pack, FM_textPackData, FM_TEXT_PACK_BYTES);
        FM_Text_setPack(pack);
    }
#endif
    return 0;
}
