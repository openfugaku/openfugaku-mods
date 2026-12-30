#ifndef FM_XPP_GL_SCANOUT_H
#define FM_XPP_GL_SCANOUT_H

/* The selected split-scanout target qualifies and claims its second page. */
int FM_xpp_scanout_boot_ready(void);
unsigned int FM_xpp_scanout_claim_back(void);

#endif
