/* The keyboard's three layers, laid out as the iPhone's: letters, then
 * numbers and punctuation, then the remaining symbols. Together they type
 * every printable ASCII character. Above every layer, a bar holds the keys
 * that move the caret. */
#include "text_entry_layouts.h"

#define CH(c, l, w) {FM_TEXT_ENTRY_KEY_CHARACTER, (c), 0, ROW, (l), (w)}
#define KEY(kind, layer, l, w) {(kind), 0, (layer), ROW, (l), (w)}
#define LETTERS10(a, b, c, d, e, f, g, h, i, j) \
    CH(a, 0, 10), CH(b, 10, 10), CH(c, 20, 10), CH(d, 30, 10), CH(e, 40, 10), \
    CH(f, 50, 10), CH(g, 60, 10), CH(h, 70, 10), CH(i, 80, 10), CH(j, 90, 10)
/* The bottom row of every layer: the layer key, space and return. */
#define BOTTOM(layer) \
    KEY(FM_TEXT_ENTRY_KEY_LAYER, (layer), 0, 25), \
    KEY(FM_TEXT_ENTRY_KEY_SPACE, 0, 25, 50), \
    KEY(FM_TEXT_ENTRY_KEY_RETURN, 0, 75, 25)
/* . , ? ! ' between a layer key and DELETE. */
#define PUNCTUATION(layer) \
    KEY(FM_TEXT_ENTRY_KEY_LAYER, (layer), 0, 15), \
    CH('.', 15, 14), CH(',', 29, 14), CH('?', 43, 14), CH('!', 57, 14), \
    CH('\'', 71, 14), KEY(FM_TEXT_ENTRY_KEY_DELETE, 0, 85, 15)

#define ROW 0
static const struct FM_TextEntryKey bar[] = {
    KEY(FM_TEXT_ENTRY_KEY_CARET_LEFT, 0, 0, 15), KEY(FM_TEXT_ENTRY_KEY_CARET_RIGHT, 0, 85, 15),
};
#undef ROW
#define ROW 1
static const struct FM_TextEntryKey letters0[] = {LETTERS10('q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p')};
static const struct FM_TextEntryKey numbers0[] = {LETTERS10('1', '2', '3', '4', '5', '6', '7', '8', '9', '0')};
static const struct FM_TextEntryKey symbols0[] = {LETTERS10('[', ']', '{', '}', '#', '%', '^', '*', '+', '=')};
#undef ROW
#define ROW 2
static const struct FM_TextEntryKey letters1[] = {
    CH('a', 5, 10), CH('s', 15, 10), CH('d', 25, 10), CH('f', 35, 10), CH('g', 45, 10),
    CH('h', 55, 10), CH('j', 65, 10), CH('k', 75, 10), CH('l', 85, 10),
};
static const struct FM_TextEntryKey numbers1[] = {LETTERS10('-', '/', ':', ';', '(', ')', '$', '&', '@', '"')};
static const struct FM_TextEntryKey symbols1[] = {
    CH('_', 0, 14), CH('\\', 14, 14), CH('|', 28, 15), CH('~', 43, 14), CH('<', 57, 14),
    CH('>', 71, 15), CH('`', 86, 14),
};
#undef ROW
#define ROW 3
static const struct FM_TextEntryKey letters2[] = {
    KEY(FM_TEXT_ENTRY_KEY_SHIFT, 0, 0, 15),
    CH('z', 15, 10), CH('x', 25, 10), CH('c', 35, 10), CH('v', 45, 10), CH('b', 55, 10),
    CH('n', 65, 10), CH('m', 75, 10),
    KEY(FM_TEXT_ENTRY_KEY_DELETE, 0, 85, 15),
};
static const struct FM_TextEntryKey numbers2[] = {PUNCTUATION(FM_TEXT_ENTRY_SYMBOLS)};
static const struct FM_TextEntryKey symbols2[] = {PUNCTUATION(FM_TEXT_ENTRY_NUMBERS)};
#undef ROW
#define ROW 4
static const struct FM_TextEntryKey letters3[] = {BOTTOM(FM_TEXT_ENTRY_NUMBERS)};
static const struct FM_TextEntryKey numbers3[] = {BOTTOM(FM_TEXT_ENTRY_LETTERS)};
static const struct FM_TextEntryKey symbols3[] = {BOTTOM(FM_TEXT_ENTRY_LETTERS)};
#undef ROW

/* Ratio fields have one layer. All presenters use the same positions
 * for digits, both separators, delete and confirmation. */
static const struct FM_TextEntryKey ratio_keys[] = {
#define ROW 1
    CH('1', 0, 25), CH('2', 25, 25), CH('3', 50, 25), KEY(FM_TEXT_ENTRY_KEY_DELETE, 0, 75, 25),
#undef ROW
#define ROW 2
    CH('4', 0, 25), CH('5', 25, 25), CH('6', 50, 25), CH(':', 75, 25),
#undef ROW
#define ROW 3
    CH('7', 0, 25), CH('8', 25, 25), CH('9', 50, 25), CH('.', 75, 25),
#undef ROW
#define ROW 4
    CH('0', 0, 50), KEY(FM_TEXT_ENTRY_KEY_RETURN, 0, 50, 50),
#undef ROW
};

/* IPv4 editing uses only digits and dots, with explicit clear and reset
 * actions supplied by the field's host. */
static const struct FM_TextEntryKey ip_keys[] = {
#define ROW 1
    LETTERS10('1', '2', '3', '4', '5', '6', '7', '8', '9', '0'),
#undef ROW
#define ROW 2
    CH('.', 0, 20), KEY(FM_TEXT_ENTRY_KEY_CLEAR, 0, 20, 20),
    KEY(FM_TEXT_ENTRY_KEY_RESET, 0, 40, 20), KEY(FM_TEXT_ENTRY_KEY_DELETE, 0, 60, 20),
    KEY(FM_TEXT_ENTRY_KEY_RETURN, 0, 80, 20),
#undef ROW
};

#define COUNT(array) ((uint8_t)(sizeof array / sizeof array[0]))
static const struct {
    const struct FM_TextEntryKey *keys[FM_TEXT_ENTRY_ROWS];
    uint8_t counts[FM_TEXT_ENTRY_ROWS];
} layers[] = {
    {{bar, letters0, letters1, letters2, letters3},
     {COUNT(bar), COUNT(letters0), COUNT(letters1), COUNT(letters2), COUNT(letters3)}},
    {{bar, numbers0, numbers1, numbers2, numbers3},
     {COUNT(bar), COUNT(numbers0), COUNT(numbers1), COUNT(numbers2), COUNT(numbers3)}},
    {{bar, symbols0, symbols1, symbols2, symbols3},
     {COUNT(bar), COUNT(symbols0), COUNT(symbols1), COUNT(symbols2), COUNT(symbols3)}},
};

static int lower(char c) { return c >= 'a' && c <= 'z'; }

unsigned int FM_TextEntry__keys(unsigned int layer, unsigned int shift,
                                struct FM_TextEntryKey *out)
{
    unsigned int count = 0;
    if (layer > FM_TEXT_ENTRY_SYMBOLS) layer = FM_TEXT_ENTRY_LETTERS;
    for (unsigned int row = 0; row < FM_TEXT_ENTRY_ROWS; ++row)
        for (unsigned int i = 0; i < layers[layer].counts[row]; ++i) {
            struct FM_TextEntryKey key = layers[layer].keys[row][i];
            if (shift != FM_TEXT_ENTRY_SHIFT_OFF && lower(key.character))
                key.character = (char)(key.character - 'a' + 'A');
            out[count++] = key;
        }
    return count;
}

/* A name field's characters: capitals and digits, as the camera's file-name
 * and identity keyboards take them. */
int FM_TextEntry__allowed(unsigned int charset, char character)
{
    if (charset == FM_TEXT_ENTRY_CHARSET_IP)
        return (character >= '0' && character <= '9') || character == '.';
    if (charset == FM_TEXT_ENTRY_CHARSET_RATIO)
        return (character >= '0' && character <= '9') || character == ':' || character == '.';
    if (charset == FM_TEXT_ENTRY_CHARSET_UPPER_NAME)
        return (character >= 'A' && character <= 'Z') || (character >= '0' && character <= '9');
    return (unsigned char)character >= 32 && (unsigned char)character <= 126;
}

unsigned int FM_TextEntry__keys_for(unsigned int charset, unsigned int layer,
                                    unsigned int shift, struct FM_TextEntryKey *out)
{
    if (charset == FM_TEXT_ENTRY_CHARSET_RATIO || charset == FM_TEXT_ENTRY_CHARSET_IP) {
        const struct FM_TextEntryKey *keys =
            charset == FM_TEXT_ENTRY_CHARSET_IP ? ip_keys : ratio_keys;
        const unsigned int count =
            charset == FM_TEXT_ENTRY_CHARSET_IP ? COUNT(ip_keys) : COUNT(ratio_keys);
        for (unsigned int i = 0; i < COUNT(bar); ++i) out[i] = bar[i];
        for (unsigned int i = 0; i < count; ++i) out[COUNT(bar) + i] = keys[i];
        return COUNT(bar) + count;
    }
    unsigned int count = FM_TextEntry__keys(layer, shift, out), kept = 0;
    if (charset != FM_TEXT_ENTRY_CHARSET_UPPER_NAME) return count;
    for (unsigned int i = 0; i < count; ++i) {
        const struct FM_TextEntryKey *key = &out[i];
        if (key->kind == FM_TEXT_ENTRY_KEY_SPACE || key->kind == FM_TEXT_ENTRY_KEY_SHIFT) continue;
        if (key->kind == FM_TEXT_ENTRY_KEY_LAYER && key->layer == FM_TEXT_ENTRY_SYMBOLS) continue;
        if (key->kind == FM_TEXT_ENTRY_KEY_CHARACTER &&
            !FM_TextEntry__allowed(charset, key->character)) continue;
        out[kept++] = *key;
    }
    return kept;
}

static int center(const struct FM_TextEntryKey *key)
{
    return 2 * key->left + key->width;
}

unsigned int FM_TextEntry__move(const struct FM_TextEntryKey *keys, unsigned int count,
                                unsigned int focus, enum FM_TextEntryDirection direction)
{
    if (!count) return 0;
    if (focus >= count) focus = 0;
    const struct FM_TextEntryKey *from = &keys[focus];
    if (direction == FM_TEXT_ENTRY_MOVE_LEFT || direction == FM_TEXT_ENTRY_MOVE_RIGHT) {
        unsigned int first = focus, last = focus;
        while (first && keys[first - 1].row == from->row) --first;
        while (last + 1 < count && keys[last + 1].row == from->row) ++last;
        if (direction == FM_TEXT_ENTRY_MOVE_LEFT) return focus == first ? last : focus - 1;
        return focus == last ? first : focus + 1;
    }
    /* UP and DOWN wrap between the top and bottom rows, to the key nearest
     * the focused one's middle. */
    const unsigned int rows = keys[count - 1].row + 1u;
    const unsigned int row = (from->row + (direction == FM_TEXT_ENTRY_MOVE_UP ? rows - 1u : 1u)) % rows;
    unsigned int best = focus;
    int distance = 1 << 30;
    for (unsigned int i = 0; i < count; ++i) {
        if (keys[i].row != row) continue;
        int d = center(&keys[i]) - center(from);
        if (d < 0) d = -d;
        if (d < distance) { distance = d; best = i; }
    }
    return best;
}

unsigned int FM_TextEntry__nearest(const struct FM_TextEntryKey *keys, unsigned int count,
                                   const struct FM_TextEntryKey *to)
{
    unsigned int best = 0;
    int distance = 1 << 30;
    for (unsigned int i = 0; i < count; ++i) {
        int d = (center(&keys[i]) - center(to)) + 200 * ((int)keys[i].row - (int)to->row);
        if (d < 0) d = -d;
        if (d < distance) { distance = d; best = i; }
    }
    return best;
}

/* A letter's other case, and on the top row its digit, as other phone
 * keyboards offer them; a few punctuation keys' neighbors. */
unsigned int FM_TextEntry__alternatives(char character, char *out)
{
    static const char top[] = "qwertyuiop", digits[] = "1234567890";
    static const char *const marks[] = {"-_", "/\\", "'`\"", "\"'`", "(<[{", ")>]}", ".,", "$#", "?!"};
    unsigned int count = 0;
    out[count++] = character;
    if ((character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z')) {
        const char low = (char)(character | 0x20);
        out[count++] = (char)(character ^ 0x20);
        for (unsigned int i = 0; top[i]; ++i)
            if (top[i] == low) out[count++] = digits[i];
        return count;
    }
    for (unsigned int i = 0; i < sizeof marks / sizeof marks[0]; ++i) {
        if (marks[i][0] != character) continue;
        for (unsigned int j = 1; marks[i][j] && count < FM_TEXT_ENTRY_ALTERNATIVES; ++j)
            out[count++] = marks[i][j];
    }
    return count > 1 ? count : 0;
}

static const char upper_name[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";

const char *FM_TextEntry__characters_for(unsigned int charset)
{
    if (charset == FM_TEXT_ENTRY_CHARSET_IP) return "0123456789.";
    if (charset == FM_TEXT_ENTRY_CHARSET_RATIO) return "0123456789:.";
    return charset == FM_TEXT_ENTRY_CHARSET_UPPER_NAME ? upper_name : FM_TextEntry__characters();
}

const char *FM_TextEntry__characters(void)
{
    static char characters[96];
    struct FM_TextEntryKey keys[FM_TEXT_ENTRY_KEYS];
    char choices[FM_TEXT_ENTRY_ALTERNATIVES];
    unsigned char shown[128] = {0};
    if (characters[0]) return characters;
    for (unsigned int layer = FM_TEXT_ENTRY_LETTERS; layer <= FM_TEXT_ENTRY_SYMBOLS; ++layer) {
        for (unsigned int shift = 0; shift < 2u; ++shift) {
            const unsigned int count = FM_TextEntry__keys(layer, shift, keys);
            for (unsigned int i = 0; i < count; ++i) {
                if (keys[i].kind != FM_TEXT_ENTRY_KEY_CHARACTER) continue;
                const unsigned int choice_count = FM_TextEntry__alternatives(keys[i].character, choices);
                shown[keys[i].character & 0x7f] = 1;
                for (unsigned int j = 0; j < choice_count; ++j) shown[choices[j] & 0x7f] = 1;
            }
        }
    }
    unsigned int at = 0;
    for (unsigned int code = 33; code < 127u && at + 1u < sizeof characters; ++code)
        if (shown[code]) characters[at++] = (char)code;
    characters[at] = 0;
    return characters;
}
