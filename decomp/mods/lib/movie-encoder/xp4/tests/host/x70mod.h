/* Host stand-in for decomp/mods/include/x70mod.h: what movie_encoder.c uses. */
#ifndef MOVIE_ENCODER_XP4_HOST_X70MOD_H
#define MOVIE_ENCODER_XP4_HOST_X70MOD_H

#define X70_SHARED
#define FM_HOOK_BL(address, fn) \
    _Static_assert(sizeof(&(address)) && sizeof(&(fn)), "hook")

#endif
