#ifndef FM_BOOT_MESSAGE_H
#define FM_BOOT_MESSAGE_H

#include <stdint.h>

#define FM_BOOT_MESSAGE_SIZE 256u

struct fm_boot_message {
    char text[FM_BOOT_MESSAGE_SIZE];
    unsigned int length;
    int overflow;
};

void fm_boot_message_begin(struct fm_boot_message *message, const char *text);
void fm_boot_message_text(struct fm_boot_message *message, const char *text);
void fm_boot_message_u32(struct fm_boot_message *message, uint32_t value);
void fm_boot_message_hex(struct fm_boot_message *message, uint32_t value,
                         unsigned int digits);
void fm_boot_message_bytes(struct fm_boot_message *message, const uint8_t *bytes,
                           unsigned int count);

#endif
