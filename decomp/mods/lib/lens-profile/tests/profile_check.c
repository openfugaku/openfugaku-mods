#include <assert.h>
#include <string.h>

#include "fm_lens_profile.h"

enum {
    STARTUP = 1u << 0,
    STATUS = 1u << 1,
    APERTURE = 1u << 2,
    PREPARATION = 1u << 3,
    ALL_HOOKS = STARTUP | STATUS | APERTURE | PREPARATION,
};

static const uint8_t first_identity[] = {'A', '7', 0, 'P', 0x91, 0};
static const uint8_t second_identity[] = {'B', '8', 0, 'Q', 0x92, 0};
static const char *const first_firmwares[] = {"test-a-100", "test-b-101"};
static const char *const second_firmwares[] = {"test-b-101"};
static const struct FM_LensProfileStartupEdit first_edits[] = {
    {1, 0x36}, {4, 0x00},
};
static const struct FM_LensProfile profiles[] = {
    {
        .identity = first_identity,
        .identity_length = sizeof first_identity,
        .firmware_ids = first_firmwares,
        .firmware_count = sizeof first_firmwares / sizeof first_firmwares[0],
        .startup_edits = first_edits,
        .startup_edit_count = sizeof first_edits / sizeof first_edits[0],
        .fixes = STARTUP | STATUS | APERTURE,
        .required_hooks = ALL_HOOKS,
    }, {
        .identity = second_identity,
        .identity_length = sizeof second_identity,
        .firmware_ids = second_firmwares,
        .firmware_count = sizeof second_firmwares / sizeof second_firmwares[0],
        .fixes = PREPARATION,
        .required_hooks = PREPARATION,
    },
};

static const struct FM_LensProfile *match(const uint8_t *identity, size_t length,
                                          const char *firmware_id, uint32_t available_hooks)
{
    return FM_LensProfile_match(profiles, sizeof profiles / sizeof profiles[0],
                                identity, length, firmware_id, available_hooks);
}

static void check_matching(void)
{
    const struct FM_LensProfile *first = match(
        first_identity, sizeof first_identity, "test-b-101", ALL_HOOKS);
    const struct FM_LensProfile *second = match(
        second_identity, sizeof second_identity, "test-b-101", PREPARATION);
    assert(first == &profiles[0] && first->fixes == (STARTUP | STATUS | APERTURE));
    assert(second == &profiles[1] && second->fixes == PREPARATION);
    assert(match(first_identity, sizeof first_identity, "test-a-100", ALL_HOOKS) == first);
    assert(match(second_identity, sizeof second_identity, "test-b-101", ALL_HOOKS) == second);
    assert(!match(second_identity, sizeof second_identity, "test-a-100", ALL_HOOKS));

    const uint8_t *identities[] = {first_identity, second_identity};
    for (size_t profile = 0; profile < sizeof identities / sizeof identities[0]; ++profile) {
        uint8_t changed[sizeof first_identity + 1];
        memcpy(changed, identities[profile], sizeof first_identity);
        for (size_t i = 0; i < sizeof first_identity; ++i) {
            changed[i] ^= 1;
            assert(!match(changed, sizeof first_identity, "test-b-101", ALL_HOOKS));
            changed[i] ^= 1;
        }
        changed[sizeof first_identity] = 0;
        assert(!match(changed, sizeof first_identity + 1, "test-b-101", ALL_HOOKS));
        assert(!match(changed, sizeof first_identity - 1, "test-b-101", ALL_HOOKS));
    }
    const char *wrong_firmware[] = {"test-b-102", "test-b-101-extra", "TEST-B-101", "", NULL};
    for (size_t i = 0; i < sizeof wrong_firmware / sizeof wrong_firmware[0]; ++i)
        assert(!match(first_identity, sizeof first_identity, wrong_firmware[i], ALL_HOOKS));
    for (uint32_t bit = STARTUP; bit <= PREPARATION; bit <<= 1)
        assert(!match(first_identity, sizeof first_identity, "test-b-101", ALL_HOOKS & ~bit));
    assert(!match(second_identity, sizeof second_identity, "test-b-101", ALL_HOOKS & ~PREPARATION));
    assert(!match(NULL, sizeof first_identity, "test-b-101", ALL_HOOKS));
    assert(!match(first_identity, 0, "test-b-101", ALL_HOOKS));
    assert(!FM_LensProfile_match(NULL, 1, first_identity, sizeof first_identity, "test-b-101", ALL_HOOKS));
    assert(!FM_LensProfile_match(profiles, 0, first_identity, sizeof first_identity, "test-b-101", ALL_HOOKS));
}

static void check_edits(void)
{
    const uint8_t original[] = {4, 8, 12, 16, 20};
    const uint8_t expected[] = {4, 0x36, 12, 16, 0};
    uint8_t page[sizeof original];
    memcpy(page, original, sizeof page);
    assert(FM_LensProfile_patchPage(&profiles[0], page, sizeof page));
    assert(memcmp(page, expected, sizeof page) == 0);

    memcpy(page, original, sizeof page);
    assert(!FM_LensProfile_patchPage(&profiles[0], page, sizeof page - 1));
    assert(memcmp(page, original, sizeof page) == 0);
    assert(!FM_LensProfile_patchPage(&profiles[0], page, 0));
    assert(memcmp(page, original, sizeof page) == 0);

    const struct FM_LensProfileStartupEdit out_of_range[] = {{1, 0}, {SIZE_MAX, 0}};
    const struct FM_LensProfile invalid = {.startup_edits = out_of_range, .startup_edit_count = 2};
    assert(!FM_LensProfile_patchPage(&invalid, page, sizeof page));
    assert(memcmp(page, original, sizeof page) == 0);
    const struct FM_LensProfile missing_edits = {.startup_edit_count = 1};
    assert(!FM_LensProfile_patchPage(&missing_edits, page, sizeof page));
    assert(!FM_LensProfile_patchPage(&profiles[0], NULL, sizeof page));
    assert(!FM_LensProfile_patchPage(NULL, page, sizeof page));
    assert(!FM_LensProfile_patchPage(&profiles[1], NULL, 0));
    assert(FM_LensProfile_patchPage(&profiles[1], page, 0));
    assert(memcmp(page, original, sizeof page) == 0);
}

int main(void)
{
    check_matching();
    check_edits();
    return 0;
}
