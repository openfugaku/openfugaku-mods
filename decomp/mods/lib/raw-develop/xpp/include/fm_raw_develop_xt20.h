/* X-T20 2.11 adapter for lib/raw-develop. */
#ifndef FM_RAW_DEVELOP_XT20_H
#define FM_RAW_DEVELOP_XT20_H

#include "../../include/fm_raw_develop.h"

enum { FM_RAWDEV_XT20_KEYS = 3 }; /* Q, OK, BACK */

struct FM_RawDevelopXt20 {
    struct FM_RawDevelop sm;
    void (*on_changed)(void *context, enum FM_RawDevelopPhase phase);
    void *context;
    uint8_t posted_presses[FM_RAWDEV_XT20_KEYS];
    uint8_t posted_releases[FM_RAWDEV_XT20_KEYS];
    unsigned int lut;           /* the photo's own LUT, 0 without one */
    unsigned int lut_key;       /* card LUT key in the applied film, 0 none */
    unsigned int lut_dr;        /* development dynamic range for lut_key (0..2) */
    unsigned int lut_token;     /* engine conversion request token */
    unsigned int lut_fingerprint; /* ready conversion bank fingerprint */
    uint8_t lut_read;           /* lut was captured from the conversion session */
    uint8_t lut_pending;        /* waiting for the engine conversion bank */
    uint8_t lut_failed;         /* last card LUT request could not be prepared */
    uint8_t left_posted;        /* stock is leaving its preview for a direct development */
    uint32_t picture_serial;    /* before the direct development under way */
    unsigned int (*picture_serial_fn)(void);
};

/* Returns 1 if (key, phase) matches a synthetic key posted by this driver
 * (and decrements the counter), meaning the key hook should let it reach stock. */
int FM_RawDevelopXt20_consumePostedKey(struct FM_RawDevelopXt20 *dev,
                                       unsigned int key, unsigned int is_release);

void FM_RawDevelopXt20_init(struct FM_RawDevelopXt20 *dev,
                            void (*on_changed)(void *context, enum FM_RawDevelopPhase phase),
                            void *context);
void FM_RawDevelopXt20_open(struct FM_RawDevelopXt20 *dev, uint32_t now_ms, int auto_preview);
void FM_RawDevelopXt20_step(struct FM_RawDevelopXt20 *dev, uint32_t now_ms);
void FM_RawDevelopXt20_close(struct FM_RawDevelopXt20 *dev, uint32_t now_ms);

/* Give up at once. Returns the key code whose release was just posted, 0 if none
 * was down; the key hook must let that release reach stock. */
unsigned int FM_RawDevelopXt20_abort(struct FM_RawDevelopXt20 *dev, uint32_t now_ms);

/* The films RAW CONVERSION offers: stock's and the card's added ones. */
unsigned int FM_RawDevelopXt20_filmList(uint16_t *keys, unsigned int capacity);
const char *FM_RawDevelopXt20_filmName(unsigned int key);
const char *FM_RawDevelopXt20_filmShort(unsigned int key);
unsigned int FM_RawDevelopXt20_filmIdentity(unsigned int key);
unsigned int FM_RawDevelopXt20_filmKey(unsigned int identity);

/* Optional mod capabilities present on this card. */
int FM_RawDevelopXt20_hasModEffects(void);
int FM_RawDevelopXt20_hasToneHalf(void);

/* Bind the playback plane's picture serial counter for direct developments. */
void FM_RawDevelopXt20_setPictureSerial(struct FM_RawDevelopXt20 *dev,
                                        unsigned int (*picture_serial_fn)(void));

/* Read the current full-size developed detail plane metadata (0 if none). */
unsigned int FM_RawDevelopXt20_detailPlane(unsigned int *serial_out);

enum FM_RawDevelopScreen FM_RawDevelopXt20_classifyScreen(unsigned int screen);

#endif
