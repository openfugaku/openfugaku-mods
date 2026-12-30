#ifndef FM_BUILT_IN_FILM_LISTS_H
#define FM_BUILT_IN_FILM_LISTS_H

/* The built-in films in the camera's own lists, without the body's film table. */
/* Offer them, at boot, and enroll their rows. */
void film_register_builtin(void);
/* Offer them or not from now on. A chosen one stays saved. */
void film_offer_builtin(int offered);

#endif
