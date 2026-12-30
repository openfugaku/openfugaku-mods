#ifndef FM_XP5_FILM_CAPTIONS_H
#define FM_XP5_FILM_CAPTIONS_H

/* Film captions in the stock FILM SIMULATION list of an X-Processor 5 body. lib/menu-projection/xp5
 * draws them; a feature that renames films (film-lut) provides FM_Projection_filmCaption, which is null
 * when no such feature is linked. */
#if defined(FM_PROJECTION_FILM_CAPTIONS_PROVIDER)
#define FM_PROJECTION_FILM_CAPTIONS_BINDING
#else
#define FM_PROJECTION_FILM_CAPTIONS_BINDING __attribute__((weak))
#endif

/* The caption of the film with this FILM SIMULATION key (ASCII, at most 26 characters), or null to keep
 * stock's. Read each time the list opens. */
FM_PROJECTION_FILM_CAPTIONS_BINDING const char *FM_Projection_filmCaption(int key);

#endif
