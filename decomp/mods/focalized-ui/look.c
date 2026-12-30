/* Which theme the Focal screens draw with now (fm_look.h). */
#include "look.h"

#include "fujimod_setup_appearance.h"

/* A look and the one before it: the address changes with every change. */
struct look_slot {
    struct Focal_Theme theme[2];
    struct look_key key;
    unsigned char at, built;
};

/* A menu or playback page, and the drawer over it. */
static struct look_slot look_page, look_drawer;

static int look_same(const struct look_key *a, const struct look_key *b)
{
    return a->theme == b->theme && a->size == b->size && a->place == b->place && a->rec == b->rec &&
        a->setup == b->setup && a->play == b->play && a->background == b->background;
}

const struct Focal_Theme *FM_Look_theme(enum Focal_LookPlace place)
{
    struct look_slot *look = place == FOCAL_LOOK_DRAWER ? &look_drawer : &look_page;
    const struct look_key key = {
        (signed char)fujimod_setup_appearance_theme, (signed char)fujimod_setup_appearance_text_size,
        (signed char)place, (signed char)fujimod_setup_appearance_rec,
        (signed char)fujimod_setup_appearance_setup, (signed char)fujimod_setup_appearance_play,
        (signed char)fujimod_setup_appearance_background,
    };
    if (!look->built || !look_same(&key, &look->key)) {
        look->at ^= 1u;
        FM_Look_builder(&look->theme[look->at], &key);
        look->key = key;
        look->built = 1;
    }
    return &look->theme[look->at];
}

unsigned int FM_Look_size(void)
{
    const int size = fujimod_setup_appearance_text_size;
    return size >= 0 && size < FOCAL_LOOK_SIZES ? (unsigned int)size : FOCAL_LOOK_NORMAL;
}
