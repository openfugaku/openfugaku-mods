/* X-Processor 4. A target whose card_compile_defines name
 * XPP_FILM_EFFECTS_PAGES has the FILM EFFECTS page in its I.Q. list and the
 * effects' pages on it; any other menu lists the rows themselves. With
 * XPP_HALATION_AFTER_CLARITY HALATION's page follows CLARITY instead. Their Q and
 * Fn artwork is not drawn for this generation, so the rows stay in the menu;
 * HALATION asks for a button of its own (FM_ASSIGN_WORDED). */
#ifdef XPP_FILM_EFFECTS_PAGES
#define FM_FILM_EFFECTS_PAGES 1
#define FM_FILM_EFFECTS_HOME film_effects
#define FM_FILM_EFFECTS_LISTED 1
#define FM_FILM_EFFECTS_WORDING FM_FILM_EFFECTS_SHORT
#ifdef XPP_HALATION_AFTER_CLARITY
#define FM_FILM_EFFECTS_HALATION_PLACE AFTER(shooting.clarity)
#endif
#else
#define FM_FILM_EFFECTS_PAGES 0
#define FM_FILM_EFFECTS_HOME shooting
#define FM_FILM_EFFECTS_LISTED 0
#define FM_FILM_EFFECTS_WORDING FM_FILM_EFFECTS_WHOLE
#endif
#define FM_FILM_EFFECTS_ASSIGN 0
#define FM_FILM_EFFECTS_ONE_ROW 0
#define FM_FILM_EFFECTS_RECORDS 1
