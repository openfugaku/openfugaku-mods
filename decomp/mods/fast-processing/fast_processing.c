/* FAST PROCESSING: ON (default) lets still processing hand work to core 1
 * through lib/core1-job; OFF makes FM_CoreJobs_submit refuse every job, so the
 * caller does the work on CPU0, one core only. The FUJIMOD page row saves the
 * choice in the fast_processing section of SETTINGS.JSN. */
#include "x70mod.h"
#include "fm_event.h"
#include "fm_action_declare.h"
#include "fm_menu_declare.h"
#include "x70_settings.h"
#include "fm_core_jobs.h"
#include "../lib/settings/generated/fast_processing.generated.h"

/* ON, also before SETTINGS.JSN is read. */
X70_SHARED volatile int fast_processing = 1;
static char buffer[64];

static void apply(void) { FM_CoreJobs_refused = fast_processing ? 0u : 1u; }

static int decode(const char *text, int length)
{
    settings_fast_processing_t candidate;
    if (json_parse_settings_fast_processing_with_len(text, length, &candidate)) return -22;
    fast_processing = candidate.fast_processing;
    apply();
    return 1;
}
static int encode(struct x70_json_writer *writer)
{
    settings_fast_processing_t current;
    current.fast_processing = fast_processing != 0;
    return json_emit_settings_fast_processing(&current, 0, writer);
}
X70_SHARED struct x70_settings_file fast_processing_settings =
    X70_SETTINGS_SECTION("fast_processing", decode, encode, buffer, sizeof buffer, 0);

static const struct FM_ActionChoiceDeclaration on_off[] = {{"ON", 1, 0, "on"}, {"OFF", 0, 0, "off"}};
static void changed(uint32_t item, int value) { (void)item; (void)value; apply(); }
FM_ACTION(fast_processing, .label = "FAST PROCESSING", .value = &fast_processing,
          FM_CHOICES(on_off), .changed = changed, .settings = &fast_processing_settings);
FM_MENU(fast_processing, VALUE(fast_processing));
/* After PIXEL MAP (ORDER 9), before HIDE FILMS (ORDER 419). */
FM_MENU_ATTACH(fast_processing, IN(fujimod_page), ORDER(10));

static void start(void)
{
    apply();
    x70_settings_start(&fast_processing_settings, 300);
}
FM_ON(FM_BootScreenOn, start);
