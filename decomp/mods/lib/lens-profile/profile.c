#if defined(__GNUC__) && !defined(__clang__) && __GNUC__ >= 10 && !defined(__SOFTFP__)
#pragma GCC target("general-regs-only")
#endif

#include "fm_lens_profile.h"

static bool same_identity(const struct FM_LensProfile *profile,
                          const uint8_t *identity, size_t length)
{
    if (!profile->identity || profile->identity_length != length)
        return false;
    for (size_t i = 0; i < length; ++i)
        if (profile->identity[i] != identity[i])
            return false;
    return true;
}

static bool same_id(const char *left, const char *right)
{
    if (!left)
        return false;
    while (*left && *left == *right) {
        ++left;
        ++right;
    }
    return *left == *right;
}

static bool supports_firmware(const struct FM_LensProfile *profile,
                              const char *firmware_id)
{
    if (!profile->firmware_ids)
        return false;
    for (size_t i = 0; i < profile->firmware_count; ++i)
        if (same_id(profile->firmware_ids[i], firmware_id))
            return true;
    return false;
}

const struct FM_LensProfile *FM_LensProfile_match(
    const struct FM_LensProfile *profiles, size_t profile_count,
    const uint8_t *identity, size_t identity_length, const char *firmware_id,
    uint32_t available_hooks)
{
    if (!profiles || !identity || !identity_length || !firmware_id || !*firmware_id)
        return NULL;
    for (size_t i = 0; i < profile_count; ++i) {
        const struct FM_LensProfile *profile = &profiles[i];
        if ((profile->required_hooks & available_hooks) == profile->required_hooks &&
            same_identity(profile, identity, identity_length) &&
            supports_firmware(profile, firmware_id))
            return profile;
    }
    return NULL;
}

bool FM_LensProfile_patchPage(const struct FM_LensProfile *profile,
                             uint8_t *page, size_t page_length)
{
    if (!profile || !page || (!profile->startup_edits && profile->startup_edit_count))
        return false;
    for (size_t i = 0; i < profile->startup_edit_count; ++i)
        if (profile->startup_edits[i].offset >= page_length)
            return false;
    for (size_t i = 0; i < profile->startup_edit_count; ++i)
        page[profile->startup_edits[i].offset] = profile->startup_edits[i].value;
    return true;
}
