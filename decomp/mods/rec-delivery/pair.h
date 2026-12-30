#ifndef FM_REC_PAIR_H
#define FM_REC_PAIR_H

void FM_RecDelivery_phoneLoaded(void);
void FM_RecDelivery_settingChanged(void);

/* Pairing and transmission never occupy the SD card profile concurrently. */
int FM_RecDelivery_claimPairing(void);
void FM_RecDelivery_releasePairing(void);
struct FM_RecPairing;
/* Retain the Wi-Fi fields only, never the delivery key. */
void FM_RecPair_observe(const struct FM_RecPairing *profile);
void FM_RecPair_ready(void);
int FM_RecPair_saving(void);

#endif
