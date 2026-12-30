/* Private to cardio/exr2 and its variants. */
#ifndef FM_CARDIO_EXR2_H
#define FM_CARDIO_EXR2_H

#include "../../include/fm_cardio.h"

/* Stock's SD card device context; +0x114 is its presence word. */
extern int *storage_context_slot;
#define FM_CARDIO_EXR2_CONTEXT (*(int *volatile *)&storage_context_slot)
#define FM_CARDIO_EXR2_PRESENCE (0x114 / 4)

/* medium/presence.c: stock has an SD card selected as its storage device. */
int FM_CardioExr2_selected(void);
/* stock-busy: before storage opens again, on the storage task while no file is open. Takes back the tokens and
 * handles of the files that were open when it closed. */
void FM_CardioExr2_releaseEndedFiles(void);
/* medium/selected-device or medium/inverted-device: what stock's device word means. */
int FM_CardioExr2_isSdCard(int device);

/* As FM_Cardio_list, handing each file to visit in the storage callback instead of storing it. Nonzero
 * from visit ends the job FM_CARDIO_CANCELED. written is 0 when the write time cannot be read. */
int FM_CardioExr2_listVisit(struct FM_CardioJob *job, const char *folder, const char *pattern,
                            int (*visit)(const char *name, unsigned int bytes, unsigned int written));

#endif
