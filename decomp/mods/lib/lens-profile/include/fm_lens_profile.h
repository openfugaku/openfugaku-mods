#ifndef FM_LENS_PROFILE_H
#define FM_LENS_PROFILE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

struct FM_LensProfileStartupEdit {
    size_t offset;
    uint8_t value;
};

struct FM_LensProfile {
    const uint8_t *identity;
    size_t identity_length;
    const char *const *firmware_ids;
    size_t firmware_count;
    const struct FM_LensProfileStartupEdit *startup_edits;
    size_t startup_edit_count;
    uint32_t fixes;
    uint32_t required_hooks;
};

/* Return the first profile for these exact identity bytes and canonical
 * firmware ID whose required hooks are all available. The caller owns the
 * profile table and the returned record. */
const struct FM_LensProfile *FM_LensProfile_match(
    const struct FM_LensProfile *profiles, size_t profile_count,
    const uint8_t *identity, size_t identity_length, const char *firmware_id,
    uint32_t available_hooks);

/* Apply edits to the caller's private page. A null page or profile, missing
 * edit table, or edit outside the page fails without changing any bytes. */
bool FM_LensProfile_patchPage(const struct FM_LensProfile *profile,
                             uint8_t *page, size_t page_length);

#endif
