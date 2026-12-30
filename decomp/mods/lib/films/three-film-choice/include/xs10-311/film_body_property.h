/* X-S10 3.11: UI_SETP_FILM_SIM (menu_setting_names; the FSIM headers' property, X-T4 0x42e). */
#define FILM_BODY_PROPERTY 0x446u
/* Stock keeps one FILM SIMULATION for each group of mode dial positions: P, S, A and M share one (settings store
 * +0x2e9), AUTO and SP another (+0x2eb), and each of C1 to C4 its own. FILM_BODY_PROPERTY reads the one of the
 * position in use, and a dial turn writes none of them (stock without Fujimod, strict emulator: Velvia chosen at
 * M and ASTIA at AUTO; AUTO and SP then show ASTIA, M Velvia again, C1 PROVIA, with +0x2e9 4 and +0x2eb 2 at
 * every position). */
#define FILM_BODY_POSITION_FILMS 1
/* The icon stock's shooting display draws for PROVIA: word 6 of PROVIA's FILM SIMULATION record (0x0153bfc8) and
 * the resource of the icon part in the UILIB's film lists (0x03ce64ac and six more; RAM image, movie position). */
#define FILM_BODY_REC_ICON 0xff0003bcu
/* The same on the INFO display, 60x30 (icon table entry 0x739; drawn at (356,323), emulator). */
#define FILM_BODY_REC_INFO_ICON 0xff000739u
