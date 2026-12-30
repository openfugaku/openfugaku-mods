/* Picker descriptions of the added films, and the film choice count of the special record modes. */
#include "api.h"
#include "x70mod.h"
#include "film_sims.h"
#include "fm_action.h"

/* Called only for the generated description IDs. All other resource calls
 * resume the original guarded instructions through the generated thunks. */
const struct film_user *film_user_by_description(unsigned int resource);

/* The widest translated description line kept, in characters. */
#define FILM_DESCRIPTION_SHOWN 24u

/* An added film's description in the camera's language: its translation as
 * runtime text (descriptions.json, lines joined by newlines), or null for the
 * English lines. */
static const char *film_description_translated(const struct film_description *description)
{
    char english[3u * (FILM_DESCRIPTION_SHOWN + 1u)];
    unsigned int line, used = 0;
    const char *translated;
    for (line = 0; line < description->count && line < 3u; ++line) {
        const unsigned short *text = description->lines[line];
        if (line) english[used++] = '\n';
        while (*text && used + 1u < sizeof english) english[used++] = (char)*text++;
    }
    english[used] = 0;
    translated = FM_Text_runtime(english);
    return translated != english ? translated : 0;
}

static unsigned int film_description_lines(const char *text)
{
    unsigned int count = 1;
    while (*text) count += *text++ == '\n';
    return count < 3u ? count : 3u;
}

/* Line `line` of a translated description, as the stock text engine reads it. */
static const unsigned short *film_description_decode(const char *text, unsigned int line)
{
    static unsigned short shown[3][FILM_DESCRIPTION_SHOWN + 1u];
    const unsigned char *at = (const unsigned char *)text;
    unsigned int index, used = 0;
    for (index = 0; index < line; ++index) {
        while (*at && *at != '\n') ++at;
        if (*at) ++at;
    }
    while (*at && *at != '\n' && used < FILM_DESCRIPTION_SHOWN) {
        unsigned int code = *at++;
        if (code >= 0xe0u && at[0] && at[1]) {
            code = (code & 0x0fu) << 12 | (at[0] & 0x3fu) << 6 | (at[1] & 0x3fu);
            at += 2;
        } else if (code >= 0xc0u && at[0]) {
            code = (code & 0x1fu) << 6 | (at[0] & 0x3fu);
            at += 1;
        }
        shown[line][used++] = (unsigned short)code;
    }
    shown[line][used] = 0;
    return shown[line];
}

static const struct film_description *film_description_of(unsigned int resource)
{
    unsigned int i;
    for (i = 0; i < FILM_COUNT; ++i)
        if (film_descriptions[i].resource == resource)
            return &film_descriptions[i];
    return 0;
}

unsigned int film_description_count(unsigned int resource)
{
    const struct film_user *film = film_user_by_description(resource);
    const struct film_description *description;
    const char *translated;
    /* An unused card-film slot is one empty line, like any empty stock text. */
    if (resource >= FILM_USER_DESCRIPTION_FIRST)
        return film ? film->line_count : 1;
    if (!(description = film_description_of(resource)))
        return 0;
    translated = film_description_translated(description);
    return translated ? film_description_lines(translated) : description->count;
}

const unsigned short *film_description_line(unsigned int resource, unsigned int line)
{
    const struct film_user *film = film_user_by_description(resource);
    const struct film_description *description;
    const char *translated;
    static const unsigned short empty[1];
    if (resource >= FILM_USER_DESCRIPTION_FIRST) {
        if (!film)
            return line == 0 ? empty : 0;
        return line < film->line_count ? film->lines[line] : 0;
    }
    if (!(description = film_description_of(resource)))
        return 0;
    if ((translated = film_description_translated(description)))
        return line < film_description_lines(translated) ? film_description_decode(translated, line) : 0;
    return line < description->count ? description->lines[line] : 0;
}

#if FILM_TARGET_X70
static void film_description_background(void *packet)
{
    unsigned int resource=apply_menu_action_seven();
    if (resource && ov48b_resource_variants(resource)>0) overlay_draw_canvas_packet(packet);
}
/* The film-style Fn scene queues its description plate independently of
 * the text packet. Do not draw that plate for a description-free choice. */
FM_HOOK_CALL(ov48_draw_status_panel_01b04024, overlay_draw_canvas_packet, 10,
              film_description_background);
#endif

/* Special film count for modes 0x1d/0x1f, leaving mode 0x20 at one choice.
 * No stock caller queries the film key (0x19a); X30 has no such routine. */
/* movne r0, #FILM_STATIC_CHOICES: every static film row (stock plus built-in). */
_Static_assert(FILM_STATIC_CHOICES <= 0xff, "film choice count exceeds the mov immediate");
/* movne r0, #imm (MOV immediate, A1: cond NE, immediate operand, opcode MOV, Rd r0); stock counts 11. */
#define MOVNE_R0_IMM(imm) ((1u << 28) | (1u << 25) | (13u << 21) | (imm))
#if FILM_TARGET_X70
extern void film_visible_count_thunk(void);
FM_HOOK_INSN((unsigned int)&ui_special_record_mode_setting_count+0x108, film_visible_count_thunk, MOVNE_R0_IMM(11));
#elif FILM_SPECIAL_RECORD_MODE_COUNT
FM_HOOK_CODE_WORD((unsigned int)&ui_special_record_mode_setting_count+0x108, MOVNE_R0_IMM(FILM_STATIC_CHOICES), MOVNE_R0_IMM(11));
#endif
