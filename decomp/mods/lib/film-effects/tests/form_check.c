/* A generation's form answers every question film_effects.h asks, and the
 * place macros expand to one page or list and one order. */
#include <assert.h>
#include <string.h>
#include "fm_action_declare.h"
#include "film_effects.h"

#define TEXT_(...) #__VA_ARGS__
#define TEXT(...) TEXT_(__VA_ARGS__)

int main(void)
{
    enum { ASSIGN = FM_FILM_EFFECTS_ASSIGN };
    static const char home[] = TEXT(FM_FILM_EFFECTS_HOME);
    assert(!strcmp(TEXT(FM_FILM_EFFECTS_PAGE_PLACE(11)), TEXT(IN(FM_FILM_EFFECTS_HOME), ORDER(11))));
    assert(FM_FILM_EFFECTS_HALATION_APART ? !strncmp(TEXT(FM_FILM_EFFECTS_HALATION_PLACE), "AFTER(shooting.", 15) :
           !strcmp(TEXT(FM_FILM_EFFECTS_HALATION_PLACE), TEXT(IN(FM_FILM_EFFECTS_HOME), ORDER(10))));
    assert((strcmp(home, "film_effects") == 0) == FM_FILM_EFFECTS_LISTED);
    assert(!strcmp(TEXT(FM_FILM_EFFECTS_ROW_PLACE(light_leaks, 10, 0x155)),
                   FM_FILM_EFFECTS_PAGES ? "IN(light_leaks), ORDER(10)" : "IN(shooting), ORDER(0x155)"));
    assert(FM_FILM_EFFECTS_WORDING >= FM_FILM_EFFECTS_SHORT && FM_FILM_EFFECTS_WORDING <= FM_FILM_EFFECTS_WHOLE);
    assert(FM_FILM_EFFECTS_PAGES || !FM_FILM_EFFECTS_LISTED);
    assert(!(ASSIGN & ~(FM_ASSIGN_Q | FM_ASSIGN_FN | FM_ASSIGN_CONTROL)));
    assert(FM_FILM_EFFECTS_ONE_ROW == 0 || FM_FILM_EFFECTS_ONE_ROW == 1);
    return 0;
}
