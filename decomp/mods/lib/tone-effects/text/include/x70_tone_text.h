#ifndef X70_TONE_TEXT_H
#define X70_TONE_TEXT_H
/* The tone effects as recipe text (lib/tone-effects/text).
 *
 * Effects: "vignette weak, rolloff strong, shadows cyan weak, highlights
 * orange strong, balance +1": a name, then its values, in any order;
 * separators are spaces and punctuation, case is ignored; "highlight",
 * "split", "toning" are ignored, so "highlight rolloff strong" reads.
 * MONOCHROMATIC COLOR: "WC +2 MG -1", as Fuji and recipe sites write it
 * ("Monochromatic Color: WC +2, MG -1" also reads; "toning" is ignored). */
struct x70_tone_settings;          /* x70_tone_fx.h */

/* Adds the text's values to *s (which the caller starts at the defaults).
 * 1, or 0 for a word or value it does not know (nothing is guessed). */
int x70_tone_text_parse(const char *text, struct x70_tone_settings *s);

/* The canonical texts of *s: effects (only what is on) and MONOCHROMATIC
 * COLOR ("" when WC and MG are 0). Each is cut to its buffer. */
void x70_tone_text_format(const struct x70_tone_settings *s, char *effects, unsigned int effects_size, char *mono,
                          unsigned int mono_size);

#endif
