/* X-Processor Pro. A feature is compiled with the target's
 * card_compile_defines and without its header, so the target names its form
 * there:
 *   XPP_FILM_EFFECTS_NATIVE_WORDING   the X-T20 menu: each effect is a page,
 *                                     which menu-order's layout moves to
 *                                     FILM EFFECTS.
 * Any other menu lists the rows themselves; where menu-order is built, its
 * layout puts them on pages. */
#define FM_FILM_EFFECTS_HOME shooting
#define FM_FILM_EFFECTS_LISTED 0
#define FM_FILM_EFFECTS_ASSIGN FM_ASSIGN_Q | FM_ASSIGN_FN
#ifdef XPP_FILM_EFFECTS_NATIVE_WORDING
#define FM_FILM_EFFECTS_PAGES 1
#define FM_FILM_EFFECTS_WORDING FM_FILM_EFFECTS_NATIVE
#else
#define FM_FILM_EFFECTS_PAGES 0
#define FM_FILM_EFFECTS_WORDING FM_FILM_EFFECTS_WHOLE
#endif
#define FM_FILM_EFFECTS_ONE_ROW 0
#define FM_FILM_EFFECTS_RECORDS 1
