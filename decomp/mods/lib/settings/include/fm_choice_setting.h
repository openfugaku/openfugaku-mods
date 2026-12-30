#ifndef FM_CHOICE_SETTING_H
#define FM_CHOICE_SETTING_H

#include "x70_json.h"
#include "x70_settings.h"

/* One integer choice in its own section. The settings service skips the
 * initial decode if the user already has an unsaved edit on this medium.
 * Only the background event starts I/O. Capture sees the build default
 * until the service publishes the saved choice or the user applies one. The
 * choice is one aligned word, read and written whole on ARMv7 and AArch64. */
#define FM_CHOICE_SETTING(id, path, value, choices)                                     \
    FM_CHOICE_SETTING_WITH_NAMES(id, path, value, choices, )

/* The same setting, which also reads {"member": "name"} with a choice's name (struct
 * FM_ActionChoiceDeclaration's `name`): for a mod whose section was once that. It writes the number, and the first
 * save replaces the name. */
#define FM_NAMED_CHOICE_SETTING(id, path, value, choices, member)                        \
    static int id##_named(const struct x70_json *doc)                                    \
    {                                                                                   \
        unsigned int index;                                                             \
        int only = 0;                                                                   \
        for (index = 0; index < sizeof(choices) / sizeof((choices)[0]); ++index)          \
            if (x70_json_enum(doc, member, &(choices)[index].name, 1, &only) == 1)       \
                return (int)index;                                                      \
        return -1;                                                                      \
    }                                                                                   \
    FM_CHOICE_SETTING_WITH_NAMES(id, path, value, choices, && (index = id##_named(&doc)) < 0)

/* `or_name` is what else to try when the value is no number: nothing, or `&& (reading fails)`. */
#define FM_CHOICE_SETTING_WITH_NAMES(id, path, value, choices, or_name)                  \
    static char id##_bytes[24];                                                         \
    static int id##_decode(const char *text, int length)                                 \
    {                                                                                   \
        struct x70_json doc;                                                            \
        jsmntok_t tokens[3];                                                            \
        int index;                                                                      \
        if (x70_json_parse(&doc, text, length, tokens, 3) ||                             \
            tokens[0].type != JSMN_OBJECT || tokens[0].size != 1 ||                     \
            (x70_json_integer(&doc, x70_json_find(&doc, 0, "value"), &index) or_name) || \
            (unsigned int)index >= sizeof(choices) / sizeof((choices)[0]))               \
            return -22;                                                                 \
        *(volatile __typeof__(value) *)&(value) = index;                                \
        return 1;                                                                       \
    }                                                                                   \
    static int id##_encode(struct x70_json_writer *writer)                               \
    {                                                                                   \
        x70_json_text(writer, "{\"value\":");                                             \
        x70_json_int(writer, *(volatile __typeof__(value) *)&(value));                   \
        x70_json_text(writer, "}");                                                      \
        return writer->error ? -28 : 0;                                                  \
    }                                                                                   \
    static FM_NATIVE_SETTINGS_SHARED struct x70_settings_file id =                       \
        X70_SETTINGS_SECTION(path, id##_decode, id##_encode, id##_bytes,                 \
                             sizeof id##_bytes, 0);                                     \
    FM_CHOICE_SETTING_START(id)

#if FM_SETTINGS_ARE_STORED
#define FM_CHOICE_SETTING_START(id)                                                      \
    static void id##_start(void) { (void)x70_settings_start(&id, 300); }                 \
    FM_ON(FM_BootBackground, id##_start)
#else
/* Nothing is read or saved here: the value keeps the one built in. */
#define FM_CHOICE_SETTING_START(id) _Static_assert(sizeof(id), "A choice setting")
#endif

#endif
