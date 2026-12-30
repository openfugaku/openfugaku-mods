#include "xt3_caption_text.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static void check_strip(const char *input, const char *expected)
{
    char buffer[64];
    assert(strlen(input) < sizeof buffer);
    strcpy(buffer, input);
    xt3_strip_dr_suffix(buffer);
    assert(strcmp(buffer, expected) == 0);
}

int main(void)
{
    /* Exact DR badge + repeated percentage pairs become badge alone. */
    check_strip("\xef\x81\xa5" "100%", "\xef\x81\xa5");
    check_strip("\xef\x81\xa6" "200%", "\xef\x81\xa6");
    check_strip("\xef\x81\xa7" "400%", "\xef\x81\xa7");

    /* Unrelated, mismatched, and already-stripped captions stay unchanged. */
    check_strip("AUTO", "AUTO");
    check_strip("\xef\x81\xa5", "\xef\x81\xa5");
    check_strip("\xef\x81\xa5" "200%", "\xef\x81\xa5" "200%");
    check_strip("\xef\x81\xa5" "100% ", "\xef\x81\xa5" "100% ");
    check_strip("\xef\x80\xb5" " 2 SEC", "\xef\x80\xb5" " 2 SEC");
    check_strip("", "");
    xt3_strip_dr_suffix(0);

    puts("xt3 caption text checks passed");
    return 0;
}
