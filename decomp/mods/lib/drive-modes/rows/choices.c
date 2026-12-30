#include "x70_drive_choices.h"

int x70_drive_mode_offered(const struct x70_drive_mode *mode)
{
    return !mode->plain && !mode->own_action;
}

unsigned int x70_drive_choice_count(const struct x70_drive_mode *const *modes, unsigned int rows)
{
    unsigned int row, count = 0;
    for (row = 0; row < rows; ++row)
        if (x70_drive_mode_offered(modes[row])) count += modes[row]->count;
    return count;
}

int x70_drive_choice_at(const struct x70_drive_mode *const *modes, unsigned int rows, unsigned int index,
                        struct x70_drive_choice *out)
{
    unsigned int row;
    for (row = 0; row < rows; ++row) {
        if (!x70_drive_mode_offered(modes[row])) continue;
        if (index < modes[row]->count) {
            *out = (struct x70_drive_choice){modes[row], row, index};
            return 1;
        }
        index -= modes[row]->count;
    }
    return 0;
}

int x70_drive_choice_for_key(const struct x70_drive_mode *const *modes, unsigned int rows, unsigned int key,
                             struct x70_drive_choice *out)
{
    const unsigned int row = (key >> 16) - X70_DRIVE_VIRTUAL_KEY;
    unsigned int index;
    if (row >= rows || !x70_drive_mode_offered(modes[row])) return 0;
    index = (key & 0xffffu) - modes[row]->first_key;
    if (index >= modes[row]->count) return 0;
    *out = (struct x70_drive_choice){modes[row], row, index};
    return 1;
}

unsigned int x70_drive_choice_key(const struct x70_drive_choice *choice)
{
    return ((X70_DRIVE_VIRTUAL_KEY + choice->row) << 16) | (choice->mode->first_key + choice->index);
}
