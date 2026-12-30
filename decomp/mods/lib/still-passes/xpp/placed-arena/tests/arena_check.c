/* The X-E3's still memory: every shot gets the placed buffer, one run at a time. */
#undef NDEBUG
#include <assert.h>
#include <stdint.h>
#include "xpp_still_arena.h"

int main(void)
{
    unsigned char *arena = 0;
    assert(!FM_XppStillArena_reserve(0, 0));
    assert(!FM_XppStillArena_reserve(XPP_STILL_ARENA_BYTES, 1));
    assert(!FM_XppStillArena_reserve(XPP_STILL_ARENA_BYTES + 1u, 0));
    for (int shot = 0; shot < 100; ++shot) {
        arena = FM_XppStillArena_reserve(XPP_STILL_ARENA_BYTES, 0);
        assert(arena && !((uintptr_t)arena & 63u));
        assert(!FM_XppStillArena_reserve(64, 0));
        FM_XppStillArena_release(arena + 64, 0);
        FM_XppStillArena_release(arena, 1);
        assert(!FM_XppStillArena_reserve(64, 0));
        FM_XppStillArena_release(arena, 0);
    }
    FM_XppStillArena_release(arena, 0);
    assert(FM_XppStillArena_reserve(64, 0) == arena);
    return 0;
}
