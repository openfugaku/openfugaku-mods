#ifndef FM_FILM_NOISE_H
#define FM_FILM_NOISE_H

/* EXR II only: the other generations set a film's noise reduction with its look.
 * The NOISE REDUCTION option a development imports: VALUE, or one step lower for
 * a film with ACROS's detail. Whoever hooks the import passes it through this;
 * the setting's own value is kept for the record. DEVELOPMENT is the
 * generation's own settings, with the film already imported. */
int FM_FilmEngine_noiseReduction(const void *development, int value);

#endif
