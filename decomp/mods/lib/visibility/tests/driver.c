/* 100 keys 1000, 1003, ..., 1297 (bit n is key 1000 + 3n); the last ten are
 * not installed and key 1294 is invalid. Defaults hide 1003, 1297 and 1291.
 * usage: driver OP... with the settings object on stdin. Each OP is
 * d (decode stdin), h:KEY or s:KEY (hide or show), e (encode), l (list what is hidden), or a switch
 * to an unguarded set: u (the same defaults, a profile build), r (no
 * defaults, a release build) or k (no defaults and only key 1000, a kit). */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "x70_visibility.h"
#define COUNT 100
static unsigned int keys[COUNT], bits[X70_VISIBILITY_WORDS];
static struct x70_visibility_stored stored;
static const unsigned int defaults[] = {1003, 1297, 1291};
static jsmntok_t tokens[COUNT + X70_VISIBILITY_MAX_KEPT + 3];
static int publishes;
static int installed(unsigned int key) { return key < 1000 + 3 * 90; }
static int valid(unsigned int key) { return key != 1294; }
static unsigned int before_decode[X70_VISIBILITY_WORDS];
static int reachable(unsigned int key)
{
    /* Even while validating the final choice, readers see the prior set. */
    assert(!memcmp(before_decode, bits, sizeof bits));
    return installed(key);
}
static unsigned int shown(void);
static void publish(void) { ++publishes; }
static const struct x70_visibility set = {
    .keys = keys, .count = COUNT, .hidden = bits, .stored = &stored, .defaults = defaults, .default_count = 3,
    .tokens = tokens, .token_count = COUNT + X70_VISIBILITY_MAX_KEPT + 3, .valid = valid, .installed = installed,
    .reachable = reachable, .shown = shown, .publish = publish
};
#define UNGUARDED(key_count, defaults_count) { \
    .keys = keys, .count = key_count, .hidden = bits, .stored = &stored, \
    .defaults = defaults, .default_count = defaults_count, \
    .tokens = tokens, .token_count = COUNT + X70_VISIBILITY_MAX_KEPT + 3, .installed = installed, .publish = publish \
}
static const struct x70_visibility profile = UNGUARDED(COUNT, 3), release = UNGUARDED(COUNT, 0),
    kit = UNGUARDED(1, 0);
static unsigned int shown(void)
{
    unsigned int k, n = 0;
    for (k = 0; k < COUNT; ++k) n += installed(keys[k]) && !x70_visibility_hidden(&set, keys[k]);
    return n;
}
int main(int argc, char **argv)
{
    static char text[8192], out[8192];
    const struct x70_visibility *current = &set;
    int i, n;
    for (i = 0; i < COUNT; ++i) keys[i] = 1000 + 3 * i;
    n = (int)fread(text, 1, sizeof text - 1, stdin);
    text[n] = 0;
    for (i = 1; i < argc; ++i) {
        if (argv[i][0] == 'u') current = &profile;
        else if (argv[i][0] == 'r') current = &release;
        else if (argv[i][0] == 'k') current = &kit;
        else if (argv[i][0] == 'l') {
            unsigned int k;
            printf("l");
            for (k = 0; k < current->count; ++k)
                if (x70_visibility_hidden(current, keys[k])) printf(" %u", keys[k]);
            printf("\n");
        }
        else if (argv[i][0] == 'd') {
            memcpy(before_decode, bits, sizeof bits);
            printf("d %d\n", FM_VisibilityDecode(current, text, n, NULL));
        }
        else if (argv[i][0] == 'h' || argv[i][0] == 's')
            printf("%c %d\n", argv[i][0], x70_visibility_set_hidden(current, (unsigned int)atoi(argv[i] + 2), argv[i][0] == 'h'));
        else {
            struct x70_json_writer writer = X70_JSON_WRITER(out, sizeof out);
            int error = x70_visibility_encode(current, &writer);
            x70_json_finish(&writer);
            printf("e %d %s\n", error, out);
        }
    }
    printf("publishes %d\n", publishes);
    return 0;
}
