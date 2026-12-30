/* C1-C7 carry the chosen film on the X-T3 5.11 (lib/custom-setting-extras). The stock film byte
 * of a slot is its own stock film; an added film and an SD card film stand on PROVIA
 * (picker/xpp/choice.c), so the slot records which one beside it: the added film's key, the SD card
 * film's file number, 0 for none. Recall restores the stock film first and then applies this value,
 * so a slot whose stock film is another film ends with no film over it. An SD card film that is not
 * loaded develops as PROVIA and stays the slot's. */
#include "x70mod.h"
#include "fm_custom_extra.h"
#include "film_gen_xt3.h"
#include "film_body_xt3.h"

/* picker/xpp/choice.c */
int FM_filmCurrentIdentity(void);
void FM_filmApplyCard(unsigned int id);
void FM_filmRestoreBuiltin(unsigned int key);
void FM_filmClearChoice(void);

static int film_extra_get(void)
{
    int identity = FM_filmCurrentIdentity();
    return identity < 0 ? 0 : identity;
}

static void film_extra_set(int value)
{
    unsigned int identity = (unsigned int)value;
    if (identity >= FILM_BODY_FIRST && identity < FILM_BODY_FIRST + FILM_BODY_COUNT)
        FM_filmRestoreBuiltin(identity);
    else if (identity >= FILM_USER_FIRST && identity <= FILM_USER_LAST)
        FM_filmApplyCard(identity);
    else
        FM_filmClearChoice();
}

static const struct FM_CustomExtra film_extra = {"film_simulation", 0, film_extra_get, film_extra_set,
                                                 FILM_BODY_PROPERTY};
FM_CUSTOM_EXTRA_ENROLL(film_extra);
