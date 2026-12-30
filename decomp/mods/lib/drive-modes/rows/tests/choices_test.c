/* The DRIVE action offers every selectable mod mode, whichever registers
 * first, and none that only the DRIVE screen can turn on. */
#include "x70_drive_choices.h"
#include <stdio.h>

static const struct x70_drive_mode
    scanner = {.label = "PLAIN", .first_key = 1, .count = 1, .plain = 1},
    own = {.label = "OWN", .first_key = 1, .count = 1, .own_action = 1},
    strength = {.label = "FIVE", .first_key = 1, .count = 5},
    second = {.label = "TWO", .first_key = 3, .count = 2};

static int failures;
#define CHECK(value) do { if (!(value)) { \
    printf("%s:%d: %s\n", __FILE__, __LINE__, #value); ++failures; } } while (0)

/* Each choice appears once, in order, under a key that leads back to it. */
static void check(const struct x70_drive_mode *const *modes, unsigned int rows)
{
    unsigned int index, seen[4] = {0}, row;
    struct x70_drive_choice choice, back;
    CHECK(x70_drive_choice_count(modes, rows) == 7);
    for (index = 0; index < 7; ++index) {
        CHECK(x70_drive_choice_at(modes, rows, index, &choice));
        CHECK(choice.mode == &strength || choice.mode == &second);
        CHECK(choice.mode == modes[choice.row] && choice.index == seen[choice.row]++);
        CHECK(x70_drive_choice_for_key(modes, rows, x70_drive_choice_key(&choice), &back));
        CHECK(back.mode == choice.mode && back.row == choice.row && back.index == choice.index);
    }
    CHECK(!x70_drive_choice_at(modes, rows, 7, &choice));
    for (row = 0; row < rows; ++row) {
        const unsigned int key = (X70_DRIVE_VIRTUAL_KEY + row) << 16;
        CHECK(seen[row] == (x70_drive_mode_offered(modes[row]) ? modes[row]->count : 0));
        CHECK(x70_drive_choice_for_key(modes, rows, key | modes[row]->first_key, &choice) ==
              x70_drive_mode_offered(modes[row]));
        CHECK(!x70_drive_choice_for_key(modes, rows, key | (modes[row]->first_key + modes[row]->count), &choice));
        CHECK(!x70_drive_choice_for_key(modes, rows, key, &choice));
    }
    CHECK(!x70_drive_choice_for_key(modes, rows, 0, &choice));
    CHECK(!x70_drive_choice_for_key(modes, rows, 15u << 16 | 1, &choice));
    CHECK(!x70_drive_choice_for_key(modes, rows, (X70_DRIVE_VIRTUAL_KEY + rows) << 16 | 1, &choice));
}

int main(void)
{
    const struct x70_drive_mode *const all[4] = {&scanner, &own, &strength, &second};
    unsigned int a, b, c;
    for (a = 0; a < 4; ++a)
        for (b = 0; b < 4; ++b)
            for (c = 0; c < 4; ++c)
                if (a != b && a != c && b != c) {
                    const struct x70_drive_mode *const modes[] = {all[a], all[b], all[c], all[6 - a - b - c]};
                    check(modes, 4);
                }
    CHECK(x70_drive_choice_count(all, 2) == 0);
    return failures != 0;
}
