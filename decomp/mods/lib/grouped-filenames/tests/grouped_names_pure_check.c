/* Pure host C unit tests for lib/grouped-filenames (10-aligned strict-DCF block alignment,
 * prefix letter selection skipping 'F', end-of-folder stock pass-through without manual
 * folder + 1 rollover, and DATE FOLDERS compatibility). */
#include "fm_grouped_names.h"
#include <assert.h>
#include <string.h>

static void test_prefix_letters_skip_F(void)
{
    assert(FM_GroupedName_prefixLetter(100) == 'A');
    assert(FM_GroupedName_prefixLetter(104) == 'E');
    assert(FM_GroupedName_prefixLetter(105) == 'G');
    assert(FM_GroupedName_prefixLetter(107) == 'I');
    assert(FM_GroupedName_prefixLetter(124) == 'Z');
    assert(FM_GroupedName_prefixLetter(125) == 'A');
    for (uint32_t f = 100; f <= 999; ++f)
        assert(FM_GroupedName_prefixLetter(f) != 'F');
}

static void test_empty_banded_folder_and_10_alignment(void)
{
    struct FM_GroupedNameCursor cur = {0};
    struct FM_GroupedNameBlock blk = {0};
    char path[FM_GROUPED_NAME_PATH_MAX];

    strcpy(path, "A:\\DCIM\\107_FUJI\\DSCF7001");
    assert(FM_GroupedName_allocBlock(path, sizeof path, 6, &cur, &blk) == 1);
    assert(strcmp(path, "A:\\DCIM\\107_FUJI\\DSCI7000") == 0);
    assert(blk.folder == 107 && blk.base_file == 7000 && blk.end_file == 7005);

    memset(&cur, 0, sizeof cur);
    strcpy(path, "A:\\DCIM\\107_FUJI\\DSCF7002");
    assert(FM_GroupedName_allocBlock(path, sizeof path, 6, &cur, &blk) == 1);
    assert(strcmp(path, "A:\\DCIM\\107_FUJI\\DSCI7010") == 0);
    assert(blk.base_file == 7010 && blk.end_file == 7015);

    memset(&cur, 0, sizeof cur);
    strcpy(path, "A:\\DCIM\\100_FUJI\\DSCF0001");
    assert(FM_GroupedName_allocBlock(path, sizeof path, 3, &cur, &blk) == 1);
    assert(strcmp(path, "A:\\DCIM\\100_FUJI\\DSCA0010") == 0);
    assert(blk.base_file == 10 && blk.end_file == 12);

    memset(&cur, 0, sizeof cur);
    strcpy(path, "A:\\DCIM\\105_FUJI\\_DSF5013");
    assert(FM_GroupedName_allocBlock(path, sizeof path, 4, &cur, &blk) == 1);
    assert(strcmp(path, "A:\\DCIM\\105_FUJI\\_DSG5020") == 0);
    assert(blk.is_adobe == 1);
}

static void test_end_of_folder_passthrough_no_manual_rollover(void)
{
    struct FM_GroupedNameCursor cur = {0};
    struct FM_GroupedNameBlock blk = {0};
    char path[FM_GROUPED_NAME_PATH_MAX];

    strcpy(path, "A:\\DCIM\\107_FUJI\\DSCF7981");
    assert(FM_GroupedName_allocBlock(path, sizeof path, 6, &cur, &blk) == 1);
    assert(strcmp(path, "A:\\DCIM\\107_FUJI\\DSCI7990") == 0);
    assert(blk.folder == 107 && blk.base_file == 7990 && blk.end_file == 7995);

    struct FM_GroupedNameCursor saved_cur = cur;
    strcpy(path, "A:\\DCIM\\107_FUJI\\DSCF7991");
    assert(FM_GroupedName_allocBlock(path, sizeof path, 6, &cur, &blk) == 0);
    assert(strcmp(path, "A:\\DCIM\\107_FUJI\\DSCF7991") == 0);
    assert(memcmp(&cur, &saved_cur, sizeof cur) == 0);

    strcpy(path, "A:\\DCIM\\107_FUJI\\DSCF7990");
    assert(FM_GroupedName_allocBlock(path, sizeof path, 6, &cur, &blk) == 0);
    assert(strcmp(path, "A:\\DCIM\\107_FUJI\\DSCF7990") == 0);
    assert(memcmp(&cur, &saved_cur, sizeof cur) == 0);

    strcpy(path, "A:\\DCIM\\108_FUJI\\DSCF8001");
    assert(FM_GroupedName_allocBlock(path, sizeof path, 6, &cur, &blk) == 1);
    assert(strcmp(path, "A:\\DCIM\\108_FUJI\\DSCJ8000") == 0);
    assert(blk.folder == 108 && blk.base_file == 8000 && blk.end_file == 8005);

    memset(&cur, 0, sizeof cur);
    strcpy(path, "A:\\DCIM\\100_FUJI\\DSCF9991");
    assert(FM_GroupedName_allocBlock(path, sizeof path, 3, &cur, &blk) == 0);
    assert(strcmp(path, "A:\\DCIM\\100_FUJI\\DSCF9991") == 0);
}

static void test_date_folders_compatibility(void)
{
    struct FM_GroupedNameCursor cur = {0};
    struct FM_GroupedNameBlock blk = {0};
    char path[FM_GROUPED_NAME_PATH_MAX];
    char slot[FM_GROUPED_NAME_PATH_MAX];

    strcpy(path, "A:\\DCIM\\107_1221\\DSCF7001");
    assert(FM_GroupedName_allocBlock(path, sizeof path, 6, &cur, &blk) == 1);
    assert(strcmp(path, "A:\\DCIM\\107_1221\\DSCI7000") == 0);
    assert(FM_GroupedName_formatSlot(slot, sizeof slot, &blk, 'A', 5) == 1);
    assert(strcmp(slot, "A:\\DCIM\\107_1221\\DSCI7005") == 0);

    strcpy(path, "A:\\DCIM\\107_1221\\DSCF7002");
    assert(FM_GroupedName_allocBlock(path, sizeof path, 6, &cur, &blk) == 1);
    assert(strcmp(path, "A:\\DCIM\\107_1221\\DSCI7010") == 0);

    strcpy(path, "A:\\DCIM\\107_1222\\DSCF7001");
    assert(FM_GroupedName_allocBlock(path, sizeof path, 6, &cur, &blk) == 1);
    assert(strcmp(path, "A:\\DCIM\\107_1222\\DSCI7000") == 0);

    strcpy(path, "A:\\DCIM\\107_1222\\DSCF7991");
    assert(FM_GroupedName_allocBlock(path, sizeof path, 4, &cur, &blk) == 0);
    assert(strcmp(path, "A:\\DCIM\\107_1222\\DSCF7991") == 0);

    const char *non_dcf[] = {
        "A:\\DCIM\\20261222\\DSCF0001",
        "A:\\DCIM\\099_1222\\DSCF0001",
        "A:\\DCIM\\107_122\\DSCF7001",
        "A:\\CUSTOM\\107_1222\\DSCF7001",
    };
    for (unsigned int i = 0; i < sizeof non_dcf / sizeof non_dcf[0]; ++i) {
        strcpy(path, non_dcf[i]);
        assert(FM_GroupedName_allocBlock(path, sizeof path, 4, &cur, &blk) == 0);
        assert(strcmp(path, non_dcf[i]) == 0);
    }
}

int main(void)
{
    test_prefix_letters_skip_F();
    test_empty_banded_folder_and_10_alignment();
    test_end_of_folder_passthrough_no_manual_rollover();
    test_date_folders_compatibility();
    return 0;
}
