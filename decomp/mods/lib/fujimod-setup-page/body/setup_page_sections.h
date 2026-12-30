/* The sections FUJIMOD SET-UP has on this body. A body without a section's
 * platform code clears its flag in lib.json (architecture_flags) and leaves
 * the section's sources out; the build's identity and MODS are on every
 * body. */
#ifndef FM_SETUP_PAGE_SECTIONS_H
#define FM_SETUP_PAGE_SECTIONS_H

/* CHECK FOR UPDATES with CONNECT WI-FI, the page's own BOOT SETUP and BACK
 * UP INTERNAL DATA: the views over lib/fujimod-setup's jobs. */
#ifndef FM_SETUP_PAGE_JOBS
#define FM_SETUP_PAGE_JOBS 1
#endif

/* APPEARANCE: the four colors of lib/fujimod-setup-page's settings, which
 * the app's theme reads. */
#ifndef FM_SETUP_PAGE_APPEARANCE
#define FM_SETUP_PAGE_APPEARANCE 1
#endif

#endif
