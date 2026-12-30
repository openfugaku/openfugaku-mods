#ifndef FOCAL_MONOGRAM_H
#define FOCAL_MONOGRAM_H

#include "clay.h"

/* Up to four ASCII letters in a film tile. Lowercase ink is drawn as
 * small capitals, with the original case kept in the text. */
void Focal_Monogram(const char *letters, float size, Clay_Color ink);
void Focal_Monogram_letters(const char *letters, unsigned int count,
                            unsigned int size, unsigned int font, Clay_Color ink);
float Focal_Monogram_letterWidth(char letter, unsigned int size, unsigned int font);

#endif
