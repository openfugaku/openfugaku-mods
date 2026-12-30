#include "fm_boot_message.h"

#include <assert.h>
#include <string.h>

int main(void)
{
    struct fm_boot_message message;
    const uint8_t bytes[] = {0x05, 0xaf};
    fm_boot_message_begin(&message, "Boot ");
    fm_boot_message_u32(&message, UINT32_MAX);
    fm_boot_message_text(&message, " 0x");
    fm_boot_message_hex(&message, 0x0e, 4);
    fm_boot_message_text(&message, " ");
    fm_boot_message_bytes(&message, bytes, sizeof bytes);
    assert(strcmp(message.text, "Boot 4294967295 0x000e 05 af") == 0);
    assert(message.length == strlen(message.text));
    assert(!message.overflow);

    char text[FM_BOOT_MESSAGE_SIZE];
    memset(text, 'a', sizeof text - 1);
    text[sizeof text - 1] = '\0';
    fm_boot_message_begin(&message, text);
    assert(!message.overflow);
    fm_boot_message_text(&message, "extra");
    assert(message.overflow);
    assert(message.length == sizeof text - 1);
    assert(strcmp(message.text, text) == 0);

    fm_boot_message_begin(&message, "");
    fm_boot_message_u32(&message, 0);
    assert(strcmp(message.text, "0") == 0 && !message.overflow);
    return 0;
}
