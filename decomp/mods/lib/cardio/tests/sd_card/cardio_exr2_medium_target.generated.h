/* Host stand-ins for the addresses of a target. */
#define CARDIO_EXR2_MEDIUM_SD_CARD_DETECT_STATE_ADDRESS (&host_sd_card_detected)
#define CARDIO_EXR2_MEDIUM_SD_CARD_IDENTITY_ADDRESS (host_sd_card_identity)
extern unsigned char host_sd_card_detected;
extern unsigned int host_sd_card_identity[4];
