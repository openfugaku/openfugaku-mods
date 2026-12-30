/* lib/xpp-stock-settings: the stock INPUT block (ui_input_settings) on X-Processor Pro bodies,
 * in place of the X70 layout (ui/record/ui_input_settings.h), whose include
 * guard it shares. Only fields checked on the bodies exist, so a shared source that reads
 * another one does not compile (README.md). The X70 header reaching a unit first
 * leaves ui_input_settings undefined at the link instead.
 *
 * eRecordMode is the block's first byte on every body (target symbol input_settings);
 * eAspect and eFocusMode lie at body-specific offsets (eAspect: X-T20 2.11 +0x4d, X-T2 4.41
 * +0x66), so each is read through its own target symbol (input_aspect, input_focus_mode). ui_input_settings is therefore a
 * value, read when used: its fields can be read but not written or addressed. */
#ifndef X70_SHARED_UI_INPUT_SETTINGS_H
#define X70_SHARED_UI_INPUT_SETTINGS_H

struct shared_ui_input_block {
    unsigned char record_mode;      /* +0x00 eRecordMode (ui_input_set_record_mode's byte) */
};
extern struct shared_ui_input_block input_settings;
extern unsigned char input_aspect;      /* eAspect (ui_input_set_aspect: "$INPUT eAspect") */
/* eFocusMode: 0 manual, 1..4 AF-S, 5..8 AF-C. focus_mode_selector_key reads it with one
 * ldrb from the INPUT block (X-T20 2.11 +0x48) and folds it into the selector key. */
extern unsigned char input_focus_mode;

struct shared_ui_input_settings {
    unsigned char record_mode;
    unsigned char aspect;
    unsigned char focus_mode;
};

static inline __attribute__((always_inline)) struct shared_ui_input_settings shared_ui_input_settings_read(void)
{
    struct shared_ui_input_settings settings = {
        input_settings.record_mode, input_aspect, input_focus_mode
    };
    return settings;
}

#define ui_input_settings (shared_ui_input_settings_read())

#endif
