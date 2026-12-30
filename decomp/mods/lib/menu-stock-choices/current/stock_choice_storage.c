/* The stock-choice section on bodies without custom-profile copies: the current
 * values alone. A card written by an X-T20 also carries c1..c7; the section
 * boundary takes only its current member, so every other section still loads. */
#include "x70mod.h"
#include "x70_json.h"
#include "x70_settings.h"
#include "x70_stock_choices.h"
#include "stock_choice_storage.h"
#include "stock_choices.generated.h"
#include <string.h>

extern struct x70_settings_file x70_stock_choice_settings;

static X70_SHARED settings_stock_choices_t stored;

int stock_choice_storage_parse(const char *text, int length, stock_choice_storage_check_t *check)
{
    static settings_stock_choices_t next X70_DATA_REGION_PERSIST(stock_choice_next_current);
    int start, size, present;
    unsigned int i;
    present = x70_json_section(text, length, "current", &start, &size);
    if (present == -16) return -16;
    if (present < 0) return -22;
    if (present == 0) memset(&next, 0, sizeof next);
    else if (json_parse_settings_stock_choices_with_len(text + start, size, &next)) return -22;
    if (check)
        for (i = 0; i < next.values.n; ++i)
            if (check(next.values.items[i].setting, next.values.items[i].value)) return -22;
    memcpy(&stored, &next, sizeof stored);
    return 0;
}

int stock_choice_storage_emit(struct x70_json_writer *writer)
{
    x70_json_text(writer, "{\"current\":");
    if (json_emit_settings_stock_choices(&stored, 0, writer)) return -28;
    x70_json_text(writer, "}");
    return 0;
}

unsigned int stock_choice_storage_count(void)
{
    return stored.values.n;
}

const char *stock_choice_storage_setting(unsigned int index)
{
    return stored.values.items[index].setting;
}

const char *stock_choice_storage_value(unsigned int index)
{
    return stored.values.items[index].value;
}

int stock_choice_storage_remember(const char *setting, const char *value)
{
    settings_stock_choices_values_item_t *item = 0;
    unsigned int i;
    for (i = 0; i < stored.values.n; ++i)
        if (!strcmp(stored.values.items[i].setting, setting))
            item = &stored.values.items[i];
    if (!item) {
        if (stored.values.n == X70_STOCK_CHOICE_CAPACITY) return -1;
        item = &stored.values.items[stored.values.n++];
    }
    memset(item, 0, sizeof *item);
    strcpy(item->setting, setting);
    strcpy(item->value, value);
    return 0;
}

void stock_choice_storage_request_save(void)
{
    FM_NativeSettingsRequestSave(&x70_stock_choice_settings, 0);
}

