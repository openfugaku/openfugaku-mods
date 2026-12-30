/* The loaded card films (film_sims.h, struct film_user_state), shared by every body: the
 * loader (films/files) fills it and the body's film_user_publish turns it into
 * choices (film_user.c on the X70, xpp/cards.c on the X-T20). */
#include "x70mod.h"
#include <string.h>
#include "film_sims.h"

X70_SHARED struct film_user_state film_users;

/* Walkthrough readers use the linked layout for this body. */
#define FILM_USER_LAYOUT(name, value) \
    const unsigned int name \
    FM_WALKTHROUGH_LAYOUT = (value)
FILM_USER_LAYOUT(film_user_slots_offset, __builtin_offsetof(struct film_user_state, films));
FILM_USER_LAYOUT(film_user_slot_size, sizeof(struct film_user));
FILM_USER_LAYOUT(film_user_recipe_offset, __builtin_offsetof(struct film_user, recipe));
FILM_USER_LAYOUT(film_user_builtin_offset, __builtin_offsetof(struct film_user, builtin));

const struct film_user *film_user_at(unsigned int index)
{
    return index < film_users.count && index < FILM_USER_CAPACITY ? &film_users.films[index] : 0;
}

int film_user_curves(const struct film_user *film, unsigned short green[28], unsigned short blue[28])
{
#ifdef FM_FILM_RGB_CURVES
    if (film->rgb) {
        memcpy(green, film->points_g, sizeof film->points_g);
        memcpy(blue, film->points_b, sizeof film->points_b);
        return 1;
    }
#endif
    memcpy(green, film->recipe.points, sizeof film->recipe.points);
    memcpy(blue, film->recipe.points, sizeof film->recipe.points);
    return 0;
}

const struct film_user *film_user_find(unsigned int id)
{
    unsigned int i, count = film_users.count;
    for (i = 0; i < count && i < FILM_USER_CAPACITY; i++)
        if (film_users.films[i].id == id)
            return &film_users.films[i];
    return 0;
}

/* Replace the entry with this ID in place, or insert it in ID order. The
 * caller publishes. -1 when the table is full and the ID is not loaded. */
int film_user_store(const struct film_user *film)
{
    unsigned int i, count = film_users.count;
    for (i = 0; i < count && i < FILM_USER_CAPACITY; i++)
        if (film_users.films[i].id == film->id) {
            film_users.films[i] = *film;
            return 0;
        }
    if (count >= FILM_USER_CAPACITY)
        return -1;
    for (i = count; i > 0 && film_users.films[i - 1].id > film->id; i--)
        film_users.films[i] = film_users.films[i - 1];
    film_users.films[i] = *film;
    film_users.count = count + 1;
    return 0;
}

/* Drop the entry with this ID, keeping the others in order. The caller publishes. */
void film_user_remove(unsigned int id)
{
    unsigned int i, count = film_users.count;
    for (i = 0; i < count && i < FILM_USER_CAPACITY; i++)
        if (film_users.films[i].id == id) {
            for (; i + 1 < count && i + 1 < FILM_USER_CAPACITY; i++)
                film_users.films[i] = film_users.films[i + 1];
            film_users.count = count - 1;
            return;
        }
}
