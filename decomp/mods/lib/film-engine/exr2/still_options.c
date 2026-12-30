#include "include/fm_film_still_options.h"
#include "x70mod.h"

struct stage_state;
struct scan_import_source;
struct record_scan_metadata;
struct record_stage_request_output;
extern void record_stage_submit_primary_request_helper_3(int serialized, int options);
extern void record_publish_scan_configuration(struct stage_state *, struct scan_import_source *,
                                              struct record_scan_metadata *, struct scan_import_source *, int,
                                              unsigned int, int, int, int, int, unsigned int *);
extern void record_stage_submit_primary_request(struct stage_state *, int, struct record_stage_request_output *);
extern void record_stage_submit_secondary_request(struct stage_state *, int, struct record_stage_request_output *);

/* Every EXR II body builds a film stage in five places (tests/test_still_callers.py). Three belong to a capture and fill
 * their options from its stage just before: they are hooked here. The other two are live view's
 * (dcfu_import_scan_record after a half-press or a change of mode, and s53c_submit_scan_request into the same
 * record) and are left alone, so live view can never take a still's look. No capture caller runs in a movie. */
static const void *volatile still_options;

bool FM_FilmExr2_developsStill(const void *options)
{
    return options == still_options;
}

static void serialize_still(int serialized, int options)
{
    FM_FilmExr2_takeStillLook((const void *)options);
    still_options = (const void *)options;
    record_stage_submit_primary_request_helper_3(serialized, options);
    still_options = 0;
}
FM_HOOK_CALL(record_publish_scan_configuration, record_stage_submit_primary_request_helper_3, 1, serialize_still);
FM_HOOK_CALL(record_stage_submit_primary_request, record_stage_submit_primary_request_helper_3, 1,
             serialize_still);
FM_HOOK_CALL(record_stage_submit_secondary_request, record_stage_submit_primary_request_helper_3, 1,
             serialize_still);
