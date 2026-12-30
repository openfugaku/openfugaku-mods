/* The appearance section of FUJIMOD/SETTINGS.JSN: REC, SET-UP and PLAY
 * swatches, the background, THEME and TEXT SIZE. Defaults are omitted on
 * save. */
#include "x70mod.h"
#include "fm_event.h"
#include "x70_json.h"
#include "x70_settings.h"

#include "../settings/generated/appearance.generated.h"
#include "fujimod_setup_appearance.h"

X70_SHARED volatile int fujimod_setup_appearance_rec;
X70_SHARED volatile int fujimod_setup_appearance_setup = 5;
X70_SHARED volatile int fujimod_setup_appearance_play = 3;
X70_SHARED volatile int fujimod_setup_appearance_background = FUJIMOD_SETUP_APPEARANCE_GRAY;

X70_SHARED volatile int fujimod_setup_appearance_theme;
X70_SHARED volatile int fujimod_setup_appearance_text_size = 1;

static char settings_buffer[176];

static int decode(const char *text, int length)
{
    settings_appearance_t candidate;
    if (json_parse_settings_appearance_with_len(text, length, &candidate)) return -22;
    fujimod_setup_appearance_rec = (int) candidate.rec;
    fujimod_setup_appearance_setup = (int) candidate.setup;
    fujimod_setup_appearance_play = (int) candidate.play;
    fujimod_setup_appearance_background = (int) candidate.background;
    fujimod_setup_appearance_theme = (int) candidate.theme - SETTINGS_APPEARANCE_THEME_DEFAULT;
    fujimod_setup_appearance_text_size = (int) candidate.text_size - SETTINGS_APPEARANCE_TEXT_SIZE_SMALL;
    return 1;
}

static int encode(struct x70_json_writer *writer)
{
    settings_appearance_t current;
    int rec = fujimod_setup_appearance_rec;
    int setup = fujimod_setup_appearance_setup;
    int play = fujimod_setup_appearance_play;
    int background = fujimod_setup_appearance_background;
    int theme = fujimod_setup_appearance_theme + SETTINGS_APPEARANCE_THEME_DEFAULT;
    int text_size = fujimod_setup_appearance_text_size + SETTINGS_APPEARANCE_TEXT_SIZE_SMALL;
    if ((unsigned int) rec >= FUJIMOD_SETUP_APPEARANCE_SWATCHES ||
        (unsigned int) setup >= FUJIMOD_SETUP_APPEARANCE_SWATCHES ||
        (unsigned int) play >= FUJIMOD_SETUP_APPEARANCE_SWATCHES ||
        background < FUJIMOD_SETUP_APPEARANCE_BLACK ||
        background >= FUJIMOD_SETUP_APPEARANCE_TINTS ||
        theme < SETTINGS_APPEARANCE_THEME_DEFAULT || theme > SETTINGS_APPEARANCE_THEME_FUJI_DARK ||
        text_size < SETTINGS_APPEARANCE_TEXT_SIZE_SMALL ||
        text_size > SETTINGS_APPEARANCE_TEXT_SIZE_LARGE) return -22;
    json_defaults_settings_appearance(&current);
    current.rec = (uint64_t) rec;
    current.setup = (uint64_t) setup;
    current.play = (uint64_t) play;
    current.background = background;
    current.theme = (settings_appearance_theme_t) theme;
    current.text_size = (settings_appearance_text_size_t) text_size;
    return json_emit_settings_appearance(&current, 0, writer);
}

X70_SHARED struct x70_settings_file fujimod_setup_appearance_settings =
    X70_SETTINGS_SECTION("appearance", decode, encode, settings_buffer,
                         sizeof settings_buffer, 0);

static void initialize(void)
{
    (void) x70_settings_start(&fujimod_setup_appearance_settings, 300);
}
FM_ON(FM_BootScreenOn, initialize);
