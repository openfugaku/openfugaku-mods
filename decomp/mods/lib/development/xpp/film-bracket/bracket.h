#ifndef XPP_FILM_BRACKET_H
#define XPP_FILM_BRACKET_H

#include "../../include/fm_development_bracket.h"

/* What a frame develops with now. */
struct FM_BracketSettings bracket_settings(void);
/* A custom setting's (context 0..6, 7 for the live settings) stored value of
 * a stock property, and the code the developer takes for it, -1 for none. */
unsigned int bracket_read(unsigned int property, unsigned int context);
int bracket_developer_code(unsigned int property, unsigned int context);
/* A frame's own white balance gains, given to the color unit when the frame
 * develops (white_balance.c). context -1 leaves the shot's. */
void bracket_prepare_white_balance(unsigned char *metadata, const unsigned char *request,
                                   unsigned int frame, int context);

#endif
