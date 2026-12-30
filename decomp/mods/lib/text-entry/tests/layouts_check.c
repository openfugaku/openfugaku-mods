/* The layers type every printable ASCII character, every key of every layer
 * is reachable with the buttons, keys tile their rows, the bar above every
 * layer holds the caret keys, long-press choices hold the key's own
 * character first, and typing and deleting work at the caret. */
#include "text_entry_layouts.h"
#include "text_entry_editing.h"
#include <assert.h>
#include <string.h>

static void editing(void)
{
    struct FM_TextEntryState s = {0};
    for (const char *c = "ab d"; *c; ++c) assert(FM_TextEntry__insert(&s, *c, 8));
    assert(!strcmp(s.text, "ab d") && s.length == 4 && s.cursor == 4);
    FM_TextEntry__moveCaret(&s, -1);
    FM_TextEntry__moveCaret(&s, -1);
    assert(FM_TextEntry__insert(&s, 'c', 8));
    assert(!strcmp(s.text, "abc d") && s.cursor == 3);
    FM_TextEntry__erase(&s, s.cursor - 1u);
    assert(!strcmp(s.text, "ab d") && s.cursor == 2 && s.length == 4);
    s.cursor = 3;
    assert(FM_TextEntry__wordStart(&s) == 0);
    FM_TextEntry__erase(&s, FM_TextEntry__wordStart(&s));
    assert(!strcmp(s.text, "d") && s.cursor == 0 && s.length == 1);
    FM_TextEntry__moveCaret(&s, -1);
    assert(s.cursor == 0);
    FM_TextEntry__moveCaret(&s, 1);
    FM_TextEntry__moveCaret(&s, 1);
    assert(s.cursor == 1);
    while (FM_TextEntry__insert(&s, 'x', 8)) {}
    assert(s.length == 8 && s.text[8] == 0);

    /* A normal text session still caps at 63. The reusable editor can carry
     * a full WPA2 hex key, including insertion/deletion in the middle. */
    memset(&s, 0, sizeof s);
    while (FM_TextEntry__insert(&s, 'a', FM_TEXT_ENTRY_MAX)) {}
    assert(s.length == 63 && s.text[63] == 0);
    s.cursor = 31;
    assert(FM_TextEntry__insert(&s, 'F', 64));
    assert(s.length == 64 && s.cursor == 32 && s.text[31] == 'F' && s.text[64] == 0);
    assert(!FM_TextEntry__insert(&s, '0', 64));
    FM_TextEntry__erase(&s, 31);
    assert(s.length == 63 && s.cursor == 31 && s.text[63] == 0);
    assert(FM_TextEntry__insert(&s, '0', 64));
    assert(s.length == 64 && s.text[31] == '0' && s.text[64] == 0);
}

static void ip_layout(void)
{
    struct FM_TextEntryKey keys[FM_TEXT_ENTRY_KEYS];
    unsigned count = FM_TextEntry__keys_for(FM_TEXT_ENTRY_CHARSET_IP, 0, 0, keys);
    unsigned seen[FM_TEXT_ENTRY_KEYS] = {0}, queue[FM_TEXT_ENTRY_KEYS];
    unsigned head = 0, tail = 1, clear = 0, reset = 0, done = 0, erase = 0;
    unsigned char typed[128] = {0};
    queue[0] = 0; seen[0] = 1;
    while (head < tail) {
        unsigned from = queue[head++];
        for (unsigned d = 0; d < 4; ++d) {
            unsigned next = FM_TextEntry__move(keys, count, from, (enum FM_TextEntryDirection)d);
            assert(next < count);
            if (!seen[next]) { seen[next] = 1; queue[tail++] = next; }
        }
    }
    assert(tail == count);
    for (unsigned i = 0; i < count; ++i) {
        if (keys[i].kind == FM_TEXT_ENTRY_KEY_CHARACTER)
            typed[(unsigned char)keys[i].character] = 1;
        clear += keys[i].kind == FM_TEXT_ENTRY_KEY_CLEAR;
        reset += keys[i].kind == FM_TEXT_ENTRY_KEY_RESET;
        done += keys[i].kind == FM_TEXT_ENTRY_KEY_RETURN;
        erase += keys[i].kind == FM_TEXT_ENTRY_KEY_DELETE;
    }
    assert(clear == 1 && reset == 1 && done == 1 && erase == 1);
    for (unsigned c = 0; c < 128; ++c) {
        int allowed = (c >= '0' && c <= '9') || c == '.';
        assert(FM_TextEntry__allowed(FM_TEXT_ENTRY_CHARSET_IP, (char)c) == allowed);
        assert(typed[c] == allowed);
    }
    assert(!strcmp(FM_TextEntry__characters_for(FM_TEXT_ENTRY_CHARSET_IP), "0123456789."));
}

int main(void)
{
    struct FM_TextEntryKey keys[FM_TEXT_ENTRY_KEYS];
    unsigned char typed[128] = {0};
    for (unsigned int layer = 0; layer < 3u; ++layer) {
        for (unsigned int shift = 0; shift < 3u; ++shift) {
            const unsigned int count = FM_TextEntry__keys(layer, shift, keys);
            assert(count && count <= FM_TEXT_ENTRY_KEYS);
            unsigned int row_end[FM_TEXT_ENTRY_ROWS] = {0};
            for (unsigned int i = 0; i < count; ++i) {
                assert(keys[i].row < FM_TEXT_ENTRY_ROWS);
                assert(!i || keys[i].row >= keys[i - 1].row);
                assert(keys[i].left >= row_end[keys[i].row]);
                row_end[keys[i].row] = keys[i].left + keys[i].width;
                assert(row_end[keys[i].row] <= FM_TEXT_ENTRY_ROW_WIDTH);
                if (keys[i].kind == FM_TEXT_ENTRY_KEY_CHARACTER)
                    typed[(unsigned char)keys[i].character] = 1;
                if (keys[i].kind == FM_TEXT_ENTRY_KEY_SPACE) typed[' '] = 1;
            }
            /* Breadth-first over the four buttons from the first key. */
            unsigned int queue[FM_TEXT_ENTRY_KEYS], seen[FM_TEXT_ENTRY_KEYS] = {0};
            unsigned int head = 0, tail = 1;
            queue[0] = 0;
            seen[0] = 1;
            while (head < tail) {
                const unsigned int key = queue[head++];
                for (unsigned int d = 0; d < 4u; ++d) {
                    const unsigned int next = FM_TextEntry__move(keys, count, key,
                                                                 (enum FM_TextEntryDirection)d);
                    assert(next < count);
                    if (!seen[next]) { seen[next] = 1; queue[tail++] = next; }
                }
            }
            assert(tail == count);
            assert(keys[0].row == 0 && keys[0].kind == FM_TEXT_ENTRY_KEY_CARET_LEFT);
            assert(keys[1].row == 0 && keys[1].kind == FM_TEXT_ENTRY_KEY_CARET_RIGHT);
            assert(keys[2].row == 1);
        }
    }
    for (unsigned int c = 32; c < 127; ++c) assert(typed[c]);

    /* Every printable character but space, in code order. */
    const char *characters = FM_TextEntry__characters();
    assert(strlen(characters) == 126u - 32u);
    for (unsigned int c = 33; c < 127; ++c) assert(characters[c - 33u] == (char)c);

    char choices[FM_TEXT_ENTRY_ALTERNATIVES];
    assert(FM_TextEntry__alternatives('e', choices) == 3);
    assert(choices[0] == 'e' && choices[1] == 'E' && choices[2] == '3');
    assert(FM_TextEntry__alternatives('A', choices) == 2);
    assert(choices[0] == 'A' && choices[1] == 'a');
    assert(FM_TextEntry__alternatives('(', choices) == 4 && choices[0] == '(');
    assert(FM_TextEntry__alternatives('7', choices) == 0);

    /* Focus crossing layers lands on the key in the same place. */
    struct FM_TextEntryKey numbers[FM_TEXT_ENTRY_KEYS];
    const unsigned int letters = FM_TextEntry__keys(FM_TEXT_ENTRY_LETTERS, 0, keys);
    const unsigned int count = FM_TextEntry__keys(FM_TEXT_ENTRY_NUMBERS, 0, numbers);
    const unsigned int layer_key = letters - 3u;
    assert(keys[layer_key].kind == FM_TEXT_ENTRY_KEY_LAYER);
    assert(numbers[FM_TextEntry__nearest(numbers, count, &keys[layer_key])].kind ==
           FM_TEXT_ENTRY_KEY_LAYER);
    editing();
    ip_layout();
    return 0;
}
