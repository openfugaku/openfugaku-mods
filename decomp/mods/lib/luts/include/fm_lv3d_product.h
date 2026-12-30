#ifndef FM_LV3D_PRODUCT_H
#define FM_LV3D_PRODUCT_H

/* Engine side of the opt-in display path. Pinning protects the selected
 * residual from replacement until the single renderer unpins it. */
unsigned int FM_Lv3dProduct_request(unsigned int *neutral_revision,
                                    unsigned int (*effects_request)(unsigned int *));
const unsigned int *FM_Lv3dProduct_pin(unsigned int revision,
                                      const unsigned int *(*effects_pin)(unsigned int));
void FM_Lv3dProduct_unpin(void);
/* Copies the table of a revision FM_Lv3dProduct_request gave; 0 when it is no longer the live one. */
int FM_Lv3dProduct_copy(unsigned int revision, unsigned int *out);
/* The handoff clears the request before suspending the neutral generation. */
void FM_Lv3dProduct_neutral(const unsigned int *request);
int FM_Lv3dProduct_suspend(void);
int FM_Lv3dProduct_restore(unsigned int *ticket);
int FM_Lv3dProduct_restored(unsigned int ticket, unsigned int *tick);
unsigned int FM_Lv3dProduct_publication(unsigned int *tick);

#endif
