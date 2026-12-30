#include "fm_hook.h"
#include "fm_card_film_lut.h"
#include "fm_film_engine.h"

#ifdef XPP_PREPARED_LUT
/* The build of this profile develops with a prepared LUT (platform.c's films). */
static bool prepared(const unsigned char *profile)
{
    FM_FilmId film;
    return FM_FilmEngine_developing(profile, &film) && film - FM_PREPARED_LUT_FIRST < FM_PREPARED_LUT_COUNT;
}
/* X-T20 2.11 uses the same three native level mappers in its REC and still
 * profile builders. Replace the argument to each mapper for the selected LUT
 * build so every downstream consumer sees the neutral profile. */
static int prepared_level(unsigned int *args, unsigned int offset)
{
    const unsigned char *profile = (const unsigned char *)args[0] - offset;
    if (prepared(profile))
        args[1] = XPP_PREPARED_LUT_NEUTRAL;
    return 0;
}

__attribute__((used)) static int FM_lutProfileColor(unsigned int *args) { return prepared_level(args, 0x55); }
__attribute__((used)) static int FM_lutProfileHighlight(unsigned int *args) { return prepared_level(args, 0x4f); }
__attribute__((used)) static int FM_lutProfileShadow(unsigned int *args) { return prepared_level(args, 0x50); }
FM_HOOK_ENTRY_ARGS(profile_color_level_map, FM_lutProfileColor);
FM_HOOK_ENTRY_ARGS(profile_highlight_level_map, FM_lutProfileHighlight);
FM_HOOK_ENTRY_ARGS(profile_shadow_level_map, FM_lutProfileShadow);

/* A preview can stand over a native monochrome mode. Keep the profile
 * chromatic for the preview without changing the selected stock film. */
__attribute__((used)) static int FM_lutProfileMonochrome(unsigned int *args)
{
    if (prepared((const unsigned char *)args[0]))
        args[1] = 0;
    return 0;
}
FM_HOOK_ENTRY_ARGS(profile_monochrome_map, FM_lutProfileMonochrome);
#endif
