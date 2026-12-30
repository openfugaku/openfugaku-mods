/* The FUJIMOD page on X-Processor 5 bodies: HIDE FEATURES among the app's
 * rows, and stock's own FUJIMOD entry kept for MENU STYLE.
 *
 * A feature mod (instax SHARE, TETHERED SHOOTING, ...) links lib/features,
 * whose rows are not declared rows: on the X70 they are records of stock's
 * menu, on this generation lib/fujimod-page attaches them to stock's FUJIMOD
 * entry (FM_Features_attach) in place of the projection. With the app linked
 * both would be wrong: the app's FUJIMOD page lists only declared rows, and stock's
 * entry would lose MENU STYLE, the one way back from STOCK.
 *
 * So the app lists the features itself, as computed rows of a group on its
 * FUJIMOD page (HIDE FEATURES, one SHOW/HIDE row per feature under the
 * feature's own name, changed through lib/features as its page does), and
 * configures stock's FUJIMOD entry with the projection before stock's first
 * menu lookup, so the entry keeps MENU STYLE and STOCK MENU. lib/features is
 * linked only by a feature mod: the app does not name the library, and
 * features_none.c answers its list calls for an image without one (no
 * feature), so the group lists nothing then. Nothing changes for a build
 * without the app.
 * Emulator only so far: nothing here has run on a camera. */
#include <stdint.h>
#include <string.h>
#include "fm_action_declare.h"
#include "fm_menu_declare.h"
#include "fm_menu_declarations.h"
#include "fm_menu_stock.h"
#include "fm_xp5_projection.h"
#include "xp5_style.h"


/* The feature list of the image (lib/features' list calls, fm_features.h):
 * defined by lib/features when a feature mod links it, by features_none.c
 * otherwise, and by the host check's own list. The header is not included:
 * the app does not name lib/features, and the host check compiles this file
 * too. */
unsigned int fm_features_count(void);
const char *fm_feature_label_at(unsigned int index);
int fm_feature_hidden_at(unsigned int index);
int fm_feature_set_hidden_at(unsigned int index, int hidden);
void fm_features_start(void);

struct Focalized_Xp5FeaturesState Focalized_xp5FeaturesState = {.configure_result = 0x7fffffff};

static unsigned int feature_count(void)
{
    return fm_features_count();
}

/* ---- The rows ------------------------------------------------------------ */

/* A row's item is its feature's place plus one. */
static int feature_read(uint32_t item)
{
    return item && item <= feature_count() ? fm_feature_hidden_at(item - 1u) != 0 : 0;
}

static enum FM_Result feature_write(uint32_t item, int value)
{
    if (!item || item > feature_count()) return FM_Result_REJECTED;
    /* lib/features saves the set itself (mods.hidden in SETTINGS.JSN). */
    (void)fm_feature_set_hidden_at(item - 1u, value != 0);
    ++Focalized_xp5FeaturesState.changes;
    return FM_Result_DONE;
}

static const struct FM_ActionChoiceDeclaration show_hide[] = {
    {"SHOW", 0, 0, "show"},
    {"HIDE", 1, 0, "hide"},
};
FM_ACTION(focalized_feature, .label = "FEATURE", .read = feature_read, .write = feature_write,
          FM_CHOICES(show_hide));

int Focalized_xp5FeatureCount(uint32_t parent)
{
    (void)parent;
    return (int)feature_count();
}

void Focalized_xp5FeatureNode(uint32_t item, struct FM_MenuNode *out)
{
    const char *label = item && item <= feature_count() ? fm_feature_label_at(item - 1u) : "";
    unsigned int length = 0;
    out->kind = FM_MenuKind_VALUE;
    out->status = FM_MenuStatus_ENABLED;
    out->action = FM_ACTION_focalized_feature;
    while (label[length] && length + 1u < sizeof out->label.utf8) ++length;
    memcpy(out->label.utf8, label, length);
    out->label.utf8[length] = 0;
}

/* After the app's own rows: the projection counts no computed row, so stock's
 * entry stays as it was. A group without rows is not listed. */
FM_MENU(focalized_features,
    GROUP("HIDE FEATURES",
        ROWS(Focalized_xp5FeatureCount, Focalized_xp5FeatureNode)));
FM_MENU_ATTACH(focalized_features, IN(fujimod_page), ORDER(1000));

/* ---- Start ---------------------------------------------------------------- */

/* At the first display update, on stock's UI task, before stock can have
 * looked its menu up (camera.c): stock's FUJIMOD entry is the projection.
 * The saved hidden set is read now, so a feature hidden before a restart is
 * hidden from the start (lib/features alone reads it when its page is first
 * drawn). */
void Focalized_xp5FeaturesStart(void)
{
    if (Focalized_xp5FeaturesState.configure_result != 0x7fffffff) return;
    Focalized_xp5FeaturesState.configure_result = FM_MenuStock_configureWith(FM_Projection_attach);
    Focalized_xp5FeaturesState.features = feature_count();
    if (Focalized_xp5FeaturesState.features) fm_features_start();
}
