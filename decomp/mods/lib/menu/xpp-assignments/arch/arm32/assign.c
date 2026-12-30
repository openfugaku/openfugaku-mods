/* Fn and Q assignments of mod rows, kept in FUJIMOD/SETTINGS.JSN (target switch XPP_MENU_ASSIGN_PERSIST).
 *
 * lib/menu/xpp keeps a button's or Q slot's mod entry as RAM bits only (the stored stock FUNCx/QMENU
 * value stays stock), so an assignment was gone after power off. This section stores them by the
 * entry's title, so a card build that adds or reorders entries keeps them:
 *
 *     "xpp_assignments": {"fn1": "COLOR CHROME", "q4": "TONE CURVE"}
 *
 * fn1..fn8 (more on X-Processor 4) are the FUNC1_SET.. properties (the Fn buttons as stock numbers them), q1..q16 the Q slots.
 * A missing section assigns nothing. A section with anything else (unknown key, a non-string, a title
 * too long) is refused whole and the live assignments stay. A title no assignable entry of this card
 * has is kept in the file (written back on the next save) and assigns nothing here.
 *
 * Threads: the decode runs on lib/settings' timer and only stores titles; the assignment itself is
 * posted to the ui task (x70_menu_post), where lib/menu builds and reads its entries. A change made in
 * the Fn or Q list calls xpp_menu_assignments_changed on the ui task, which takes the titles and
 * requests the save. Nothing runs while nothing changes (no timer).
 */
#include "x70mod.h"

#ifdef XPP_MENU_ASSIGN_PERSIST
#include "x70_menu.h"
#include "x70_json.h"
#include "xpp_settings.h"
#include "xpp_menu_entries.h"
#ifdef XP4_TARGET
#include "xpp_menu_layout.h"
#endif

/* A slot is an Fn property counted from the first one. The X-Processor 4 bodies have more than eight, with gaps: the X-T4's Fn5 is 0x42A, slot 20. */
#ifdef XP4_TARGET
enum { FN_SLOTS = XPP_FN_PROPERTIES, Q_SLOTS = 16, SLOTS = FN_SLOTS + Q_SLOTS };
#else
enum { FN_SLOTS = 8, Q_SLOTS = 16, SLOTS = FN_SLOTS + Q_SLOTS };
#endif
/* The section's titles per slot (fn1..fn8, q1..q16); "" = not assigned. */
static char titles[SLOTS][XPP_MENU_LABEL];
static char loaded_titles[SLOTS][XPP_MENU_LABEL];
static char buffer[SLOTS * (XPP_MENU_LABEL + 12) + 16];

static int slot_of(const char *key)
{
    int n = 0, quick = key[0] == 'q', i = quick ? 1 : 2;
    if (!(quick || (key[0] == 'f' && key[1] == 'n'))) return -1;
    if (key[i] < '1' || key[i] > '9') return -1;
    for (; key[i]; ++i) {
        if (key[i] < '0' || key[i] > '9' || n > 9) return -1;
        n = n * 10 + key[i] - '0';
    }
    if (n < 1 || n > (quick ? Q_SLOTS : FN_SLOTS)) return -1;
    return quick ? FN_SLOTS + n - 1 : n - 1;
}

static void slot_key(int slot, char *key)
{
    int n = slot < FN_SLOTS ? slot + 1 : slot - FN_SLOTS + 1, i = 0;
    if (slot < FN_SLOTS) { key[i++] = 'f'; key[i++] = 'n'; } else key[i++] = 'q';
    if (n >= 10) key[i++] = (char)('0' + n / 10);
    key[i++] = (char)('0' + n % 10);
    key[i] = 0;
}

static void copy_title(char *out, const char *in)
{
    int i;
    for (i = 0; in && in[i] && i < XPP_MENU_LABEL - 1; ++i) out[i] = in[i];
    out[i] = 0;
}

/* ui task: the loaded titles become the assignments (an unknown title assigns nothing). */
static void apply_on_ui(void)
{
    int slot;
    for (slot = 0; slot < SLOTS; ++slot) {
        int quick = slot >= FN_SLOTS;
        int e = loaded_titles[slot][0] ? xpp_menu_entry_by_title(loaded_titles[slot]) : -1;
        copy_title(titles[slot], loaded_titles[slot]);
        /* `controls.function` restores a direct action by its identity; two
         * entries may share a title. */
        if (!quick && xpp_menu_fn_assignment_saved((unsigned int)slot)) continue;
        (void)xpp_menu_assign_slot(quick, (unsigned int)(quick ? slot - FN_SLOTS : slot), e);
    }
}

static int decode(const char *text, int length)
{
    static jsmntok_t tokens[1 + 2 * SLOTS];   /* 784 B: not on the 4 KB timer-callback stack (one decoder: the settings timer) */
    struct x70_json json;
    char key[8], value[XPP_MENU_LABEL];
    int k, t, slot;
    static char fresh[SLOTS][XPP_MENU_LABEL];
    if (x70_json_parse(&json, text, length, tokens, (int)(sizeof tokens / sizeof tokens[0])) < 0 ||
        tokens[0].type != JSMN_OBJECT) return -22;
    for (slot = 0; slot < SLOTS; ++slot) fresh[slot][0] = 0;
    for (k = 0, t = 1; k < tokens[0].size; ++k, t = x70_json_next(&json, t + 1)) {
        if (x70_json_string(&json, t, key, sizeof key) < 0 || (slot = slot_of(key)) < 0 ||
            tokens[t + 1].type != JSMN_STRING || fresh[slot][0] ||
            x70_json_string(&json, t + 1, value, sizeof value) < 0 || !value[0]) return -22;
        copy_title(fresh[slot], value);
    }
    for (slot = 0; slot < SLOTS; ++slot) copy_title(loaded_titles[slot], fresh[slot]);
    (void)x70_menu_post(apply_on_ui);   /* refused (queue full): the next load or change retries */
    return 1;
}

static int encode(struct x70_json_writer *w)
{
    char key[8];
    int slot, first = 1;
    x70_json_text(w, "{");
    for (slot = 0; slot < SLOTS; ++slot) {
        if (!titles[slot][0]) continue;
        if (!first) x70_json_text(w, ",");
        first = 0;
        slot_key(slot, key);
        x70_json_quote(w, key, sizeof key);
        x70_json_text(w, ":");
        x70_json_quote(w, titles[slot], XPP_MENU_LABEL);
    }
    x70_json_text(w, "}");
    return w->error ? -28 : 0;
}

X70_SHARED struct x70_settings_file xpp_assign_settings =
    X70_SETTINGS_SECTION("xpp_assignments", decode, encode, buffer, sizeof buffer, 0);
XPP_SETTINGS_FILE(xpp_assign_settings);

/* ui task (lib/menu, after an Fn or Q list choice changed an entry's assignment). A slot whose title
 * names no entry of this card keeps it unless a mod entry was chosen for it. */
void xpp_menu_assignments_changed(void)
{
    int slot;
    for (slot = 0; slot < SLOTS; ++slot) {
        int quick = slot >= FN_SLOTS;
        int e = xpp_menu_assigned(quick, (unsigned int)(quick ? slot - FN_SLOTS : slot));
        if (e >= 0) copy_title(titles[slot], xpp_menu_entry_title((unsigned int)e));
        else if (titles[slot][0] && xpp_menu_entry_by_title(titles[slot]) >= 0) titles[slot][0] = 0;
    }
    FM_NativeSettingsRequestSave(&xpp_assign_settings, 0);
}
#endif
