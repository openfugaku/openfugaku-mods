#ifndef X70_COLOR_CHROME_SETTING_H
#define X70_COLOR_CHROME_SETTING_H
#include "x70_color_chrome.h"

/* COLOR CHROME EFFECT and COLOR CHROME FX BLUE levels (the X100VI's
 * OFF / WEAK / STRONG), and the banks of decoded X100VI 1.31 profiles. */
#define X70_CHROME_OFF 0
#define X70_CHROME_WEAK 1
#define X70_CHROME_STRONG 2
#define X70_CHROME_LEVELS 3
#define X70_CHROME_ORDINARY 0
#define X70_CHROME_REALA_ACE 1    /* REALA ACE's built-in correction, active at OFF / OFF */
/* The same rows under the node law, for a still in X100VI working codes (lib/films film_still_working_codes), where
 * the X100VI runs its selective color. */
#define X70_CHROME_REALA_ACE_WORKING 2
#define X70_CHROME_ORDINARY_WORKING 3
#define X70_CHROME_BANKS 4

/* 1 when a bank changes colors at these levels: REALA ACE's always, an
 * ordinary one with either level on. */
static inline int x70_chrome_applies(unsigned int bank, int effect, int blue)
{
    return effect || blue || (bank != X70_CHROME_ORDINARY && bank != X70_CHROME_ORDINARY_WORKING);
}

/* The fitted parameters of one sector law: kappa per family, Q24. */
struct x70_chrome_law {
    unsigned int kappa[2];
};

/* The film family of a captured film value (lib/films'
 * film_still_selected): 1.. for a film with its own law in law.json's
 * "assumed.families", 0 for the default law. */
unsigned int x70_chrome_film_family(unsigned int film);

/* Family `family`'s law, or 0 for family 0 or an unknown family. */
const struct x70_chrome_law *x70_chrome_family_law(unsigned int family);

/* The configuration for (effect, blue) in `bank` under `law` (0: law.json's,
 * via the generated header; a working-code bank has none to take). Returns 1 with *out filled, 0 when
 * nothing applies (an ordinary bank at OFF / OFF), or -22 for an invalid argument. */
int x70_chrome_setting(unsigned int bank, const struct x70_chrome_law *law, unsigned int effect,
                       unsigned int blue, struct x70_chrome_config *out);

#endif
