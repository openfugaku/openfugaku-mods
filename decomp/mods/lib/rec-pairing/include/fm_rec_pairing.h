#ifndef FM_REC_PAIRING_H
#define FM_REC_PAIRING_H

#define FM_REC_PAIRING_MAX 176
struct FM_RecPairing {
    unsigned char key[32];
    char network[33];
    char password[64];
};
int FM_RecPairing_decode(struct FM_RecPairing *out, const void *code, unsigned int length);

#endif
