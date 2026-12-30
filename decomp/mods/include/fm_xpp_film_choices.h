/* Optional native XPP film-choice providers used by mod backends.
 * Persistent file IDs and transient picker keys are different namespaces. */
#ifndef FM_XPP_FILM_CHOICES_H
#define FM_XPP_FILM_CHOICES_H

int FM_FilmDocument_id(const char *name) __attribute__((weak));
_Bool FM_FilmFiles_pending(void) __attribute__((weak));
const char *FM_filmCardFile(unsigned int id) __attribute__((weak));
const char *FM_filmCardName(unsigned int id) __attribute__((weak));
int FM_filmCardKeyForId(unsigned int id) __attribute__((weak));
int FM_filmCardIdForKey(unsigned int key) __attribute__((weak));
int FM_filmCurrentKey(void) __attribute__((weak));
/* Remembered extra choice over PROVIA, including any pending card file ID.
 * Returns -1 for a native film. */
int FM_filmCurrentIdentity(void) __attribute__((weak));
void FM_filmApplyCard(unsigned int id) __attribute__((weak));

#ifdef FILM_USER_FIRST
static inline int FM_XppFilm_isCardId(unsigned int id)
{
    return id >= FILM_USER_FIRST && id <= FILM_USER_LAST;
}

static inline int FM_XppFilm_cardIdForKey(unsigned int key)
{
    return FM_filmCardIdForKey ? FM_filmCardIdForKey(key) : -1;
}
#endif

#endif
