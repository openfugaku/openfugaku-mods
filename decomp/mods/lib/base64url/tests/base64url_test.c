#include "fm_base64url.h"

#include <assert.h>
#include <string.h>

int main(void)
{
    char text[32];
    unsigned char bytes[24];

    /* The URL-safe alphabet: - for 62 and _ for 63, no padding. */
    FM_Base64Url_encode(text, "\xfb\xff", 2);
    assert(strcmp(text, "-_8") == 0);
    FM_Base64Url_encode(text, "hello", 5);
    assert(strcmp(text, "aGVsbG8") == 0);
    assert(FM_Base64Url_decode(bytes, sizeof bytes, text, strlen(text)) == 5);
    assert(memcmp(bytes, "hello", 5) == 0);

    /* Every length modulo three, including the empty input. */
    static const char *const inputs[] = {"", "a", "ab", "abc", "abcd", "abcde", "abcdef"};
    for (unsigned int i = 0; i < sizeof inputs / sizeof inputs[0]; ++i) {
        size_t length = strlen(inputs[i]);
        FM_Base64Url_encode(text, inputs[i], length);
        assert(strlen(text) == (length * 4 + 2) / 3);
        assert(FM_Base64Url_decode(bytes, sizeof bytes, text, strlen(text)) == (int)length);
        assert(memcmp(bytes, inputs[i], length) == 0);
    }

    /* A partial group must carry zero bits; a one-character group is never
     * a whole byte; unknown characters and short buffers fail. */
    assert(FM_Base64Url_decode(bytes, sizeof bytes, "aGVsbG9", 7) == -1);
    assert(FM_Base64Url_decode(bytes, sizeof bytes, "aGVsbG8", 6) == -1);
    assert(FM_Base64Url_decode(bytes, sizeof bytes, "a", 1) == -1);
    assert(FM_Base64Url_decode(bytes, sizeof bytes, "ab+", 3) == -1);
    assert(FM_Base64Url_decode(bytes, 1, "aGVsbG8", 7) == -1);
    return 0;
}
