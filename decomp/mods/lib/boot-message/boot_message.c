#include "fm_boot_message.h"

static void put(struct fm_boot_message *message, char value)
{
    if (message->overflow) return;
    if (message->length + 1u >= FM_BOOT_MESSAGE_SIZE) {
        message->overflow = 1;
        return;
    }
    message->text[message->length++] = value;
    message->text[message->length] = 0;
}

void fm_boot_message_begin(struct fm_boot_message *message, const char *text)
{
    if (!message) return;
    message->length = 0;
    message->overflow = 0;
    message->text[0] = 0;
    fm_boot_message_text(message, text);
}

void fm_boot_message_text(struct fm_boot_message *message, const char *text)
{
    if (!message || !text) return;
    while (*text) put(message, *text++);
}

void fm_boot_message_u32(struct fm_boot_message *message, uint32_t value)
{
    char digits[10];
    unsigned int count = 0;
    if (!message) return;
    if (!value) { put(message, '0'); return; }
    while (value && count < sizeof digits) {
        digits[count++] = (char)('0' + value % 10u);
        value /= 10u;
    }
    while (count) put(message, digits[--count]);
}

void fm_boot_message_hex(struct fm_boot_message *message, uint32_t value,
                         unsigned int digits)
{
    static const char alphabet[] = "0123456789abcdef";
    if (!message) return;
    while (digits) {
        unsigned int shift = 4u * (digits - 1u);
        put(message, alphabet[(value >> shift) & 15u]);
        --digits;
    }
}

void fm_boot_message_bytes(struct fm_boot_message *message, const uint8_t *bytes,
                           unsigned int count)
{
    static const char alphabet[] = "0123456789abcdef";
    unsigned int index;
    if (!message || !bytes) return;
    for (index = 0; index < count; ++index) {
        if (index) put(message, ' ');
        put(message, alphabet[bytes[index] >> 4]);
        put(message, alphabet[bytes[index] & 15u]);
    }
}
