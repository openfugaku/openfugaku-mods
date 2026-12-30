/* Host C unit tests for lib/grouped-filenames + lib/picture-naming/xp4 (opt-in OFF-by-default
 * 10-aligned strict-DCF grouped filenames, end-of-folder stock pass-through without folder + 1
 * rollover, and DATE FOLDERS compatibility). */
#include "../../../../targets/gfx100s-213.h"
#include "../grouped_names.c"
#include <assert.h>
#include <string.h>

static unsigned int fake_shot_total;
static uint32_t fake_shot_id;
static uint32_t set_file_calls;
static uint32_t last_set_file;
static char stock_next_path[FM_GROUPED_NAME_PATH_MAX];
static int stock_alloc_calls;

unsigned int FM_Development_bracketShotInfo(uint32_t rnum, uint32_t *shot_id)
{
    (void)rnum;
    if (shot_id)
        *shot_id = fake_shot_id;
    return fake_shot_total;
}

uint32_t reccf_dcf_set_file(uint32_t file_num)
{
    ++set_file_calls;
    last_set_file = file_num;
    return 0u;
}

int32_t reccf_dcf_alloc_name(int32_t drive, char *dst, uint32_t arg2, void *arg3)
{
    (void)drive;
    (void)arg2;
    (void)arg3;
    ++stock_alloc_calls;
    strcpy(dst, stock_next_path);
    return 0;
}

void reccf_dcf_alloc_call(void) {}

static void reset_env(void)
{
    memset(grouped_ring, 0, sizeof grouped_ring);
    memset(&grouped_cursor, 0, sizeof grouped_cursor);
    FM_PictureNaming_setBracketGroupedNames(false);
    fake_shot_total = 6u;
    fake_shot_id = 1u;
    set_file_calls = 0u;
    last_set_file = 0u;
    stock_alloc_calls = 0;
    stock_next_path[0] = '\0';
}

static void init_req(unsigned char req[0x6000], uint8_t drive, uint8_t raw_mode, uint16_t cnum, uint32_t rnum)
{
    memset(req, 0, 0x6000);
    req[XPP_BKT_REQUEST_DRIVE] = drive;
    req[XPP_BKT_REQ_RAW_MODE] = raw_mode;
    memcpy(req + XPP_BKT_REQ_CNUM, &cnum, sizeof cnum);
    memcpy(req + XPP_BKT_REQ_RNUM, &rnum, sizeof rnum);
}

static void test_off_by_default_stock_passthrough(void)
{
    unsigned char req[0x6000];
    char dst[0x270];
    reset_env();
    assert(!FM_PictureNaming_bracketGroupedNamesEnabled());
    strcpy(stock_next_path, "A:\\DCIM\\107_FUJI\\DSCF7001");
    init_req(req, XPP_BKT_FILM_DRIVE, 2, 1, 1);
    memset(dst, 0, sizeof dst);
    assert(FM_PictureNaming_allocGroupedPath('A', dst, 0, req + XPP_BKT_REQ_DCF_ARG_OFF) == 0);
    assert(strcmp(dst, "A:\\DCIM\\107_FUJI\\DSCF7001") == 0);
    assert(set_file_calls == 0u);
    assert(stock_alloc_calls == 1);

    /* Frame 2 while OFF also goes straight to stock untouched. */
    strcpy(stock_next_path, "A:\\DCIM\\107_FUJI\\DSCF7002");
    init_req(req, XPP_BKT_FILM_DRIVE, 2, 2, 1);
    memset(dst, 0, sizeof dst);
    assert(FM_PictureNaming_allocGroupedPath('A', dst, 0, req + XPP_BKT_REQ_DCF_ARG_OFF) == 0);
    assert(strcmp(dst, "A:\\DCIM\\107_FUJI\\DSCF7002") == 0);
    assert(set_file_calls == 0u);
    assert(stock_alloc_calls == 2);
}

static void test_prefix_letters_skip_F(void)
{
    assert(FM_GroupedName_prefixLetter(100) == 'A');
    assert(FM_GroupedName_prefixLetter(104) == 'E');
    assert(FM_GroupedName_prefixLetter(105) == 'G'); /* 'F' skipped */
    assert(FM_GroupedName_prefixLetter(107) == 'I');
    assert(FM_GroupedName_prefixLetter(124) == 'Z');
    assert(FM_GroupedName_prefixLetter(125) == 'A'); /* wraps modulo 25 */
    for (uint32_t f = 100; f <= 999; ++f)
        assert(FM_GroupedName_prefixLetter(f) != 'F');
}

static void test_empty_banded_folder_and_10_alignment(void)
{
    struct FM_GroupedNameCursor cur = {0};
    struct FM_GroupedNameBlock blk = {0};
    char path[FM_GROUPED_NAME_PATH_MAX];

    /* Banded empty folder 107 starting at 7001 -> uses 7000 (##0# rule). */
    strcpy(path, "A:\\DCIM\\107_FUJI\\DSCF7001");
    assert(FM_GroupedName_allocBlock(path, sizeof path, 6, &cur, &blk) == 1);
    assert(strcmp(path, "A:\\DCIM\\107_FUJI\\DSCI7000") == 0);
    assert(blk.folder == 107 && blk.base_file == 7000 && blk.end_file == 7005);

    /* Non-empty folder 107 at 7002 -> rounds up to 7010. */
    memset(&cur, 0, sizeof cur);
    strcpy(path, "A:\\DCIM\\107_FUJI\\DSCF7002");
    assert(FM_GroupedName_allocBlock(path, sizeof path, 6, &cur, &blk) == 1);
    assert(strcmp(path, "A:\\DCIM\\107_FUJI\\DSCI7010") == 0);
    assert(blk.base_file == 7010 && blk.end_file == 7015);

    /* Folder 100 (folder % 10 == 0): 0000 is invalid DCF, starts at 0010. */
    memset(&cur, 0, sizeof cur);
    strcpy(path, "A:\\DCIM\\100_FUJI\\DSCF0001");
    assert(FM_GroupedName_allocBlock(path, sizeof path, 3, &cur, &blk) == 1);
    assert(strcmp(path, "A:\\DCIM\\100_FUJI\\DSCA0010") == 0);
    assert(blk.base_file == 10 && blk.end_file == 12);

    /* Adobe RGB prefix "_DS<letter>". */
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

    /* Banded folder 107 at 7990 still fits (7990..7995). */
    strcpy(path, "A:\\DCIM\\107_FUJI\\DSCF7981");
    assert(FM_GroupedName_allocBlock(path, sizeof path, 6, &cur, &blk) == 1);
    assert(strcmp(path, "A:\\DCIM\\107_FUJI\\DSCI7990") == 0);
    assert(blk.folder == 107 && blk.base_file == 7990 && blk.end_file == 7995);

    /* Last 9 numbers of banded folder 107 (7991..7999): must NOT roll to folder 108!
     * Returns 0 and leaves path and cursor completely untouched so stock handles rollover. */
    struct FM_GroupedNameCursor saved_cur = cur;
    strcpy(path, "A:\\DCIM\\107_FUJI\\DSCF7991");
    assert(FM_GroupedName_allocBlock(path, sizeof path, 6, &cur, &blk) == 0);
    assert(strcmp(path, "A:\\DCIM\\107_FUJI\\DSCF7991") == 0);
    assert(memcmp(&cur, &saved_cur, sizeof cur) == 0);

    /* Monotonic guard hitting end of folder: returns 0 cleanly without rollover. */
    strcpy(path, "A:\\DCIM\\107_FUJI\\DSCF7990");
    assert(FM_GroupedName_allocBlock(path, sizeof path, 6, &cur, &blk) == 0);
    assert(strcmp(path, "A:\\DCIM\\107_FUJI\\DSCF7990") == 0);
    assert(memcmp(&cur, &saved_cur, sizeof cur) == 0);

    /* Once stock itself opens folder 108 (8001), grouping resumes cleanly at 8000! */
    strcpy(path, "A:\\DCIM\\108_FUJI\\DSCF8001");
    assert(FM_GroupedName_allocBlock(path, sizeof path, 6, &cur, &blk) == 1);
    assert(strcmp(path, "A:\\DCIM\\108_FUJI\\DSCJ8000") == 0);
    assert(blk.folder == 108 && blk.base_file == 8000 && blk.end_file == 8005);

    /* Unbanded folder 100 at 9991: also returns 0 cleanly without manual rollover. */
    memset(&cur, 0, sizeof cur);
    strcpy(path, "A:\\DCIM\\100_FUJI\\DSCF9991");
    assert(FM_GroupedName_allocBlock(path, sizeof path, 3, &cur, &blk) == 0);
    assert(strcmp(path, "A:\\DCIM\\100_FUJI\\DSCF9991") == 0);
}

static void test_end_of_folder_runtime_hook_passthrough(void)
{
    unsigned char req[0x6000];
    char dst[0x270];
    reset_env();
    FM_PictureNaming_setBracketGroupedNames(true);
    fake_shot_total = 4u;
    fake_shot_id = 10u;

    /* Frame 1 at 7991: allocBlock returns 0 -> stock filename kept, file counter NOT advanced,
     * ring entry invalid so Frame 2 also uses stock filename cleanly! */
    strcpy(stock_next_path, "A:\\DCIM\\107_FUJI\\DSCF7991");
    init_req(req, XPP_BKT_FILM_DRIVE, 2, 1, 1);
    memset(dst, 0, sizeof dst);
    assert(FM_PictureNaming_allocGroupedPath('A', dst, 0, req + XPP_BKT_REQ_DCF_ARG_OFF) == 0);
    assert(strcmp(dst, "A:\\DCIM\\107_FUJI\\DSCF7991") == 0);
    assert(set_file_calls == 0u);

    strcpy(stock_next_path, "A:\\DCIM\\107_FUJI\\DSCF7992");
    init_req(req, XPP_BKT_FILM_DRIVE, 2, 2, 1);
    memset(dst, 0, sizeof dst);
    assert(FM_PictureNaming_allocGroupedPath('A', dst, 0, req + XPP_BKT_REQ_DCF_ARG_OFF) == 0);
    assert(strcmp(dst, "A:\\DCIM\\107_FUJI\\DSCF7992") == 0);

    /* Next shot once stock opened folder 108: grouping resumes cleanly at DSCJ8000..8003. */
    fake_shot_id = 11u;
    strcpy(stock_next_path, "A:\\DCIM\\108_FUJI\\DSCF8001");
    init_req(req, XPP_BKT_FILM_DRIVE, 2, 1, 1);
    memset(dst, 0, sizeof dst);
    assert(FM_PictureNaming_allocGroupedPath('A', dst, 0, req + XPP_BKT_REQ_DCF_ARG_OFF) == 0);
    assert(strcmp(dst, "A:\\DCIM\\108_FUJI\\DSCJ8000") == 0);
    assert(set_file_calls == 1u && last_set_file == 8003u);
}

static void test_date_folders_compatibility(void)
{
    struct FM_GroupedNameCursor cur = {0};
    struct FM_GroupedNameBlock blk = {0};
    char path[FM_GROUPED_NAME_PATH_MAX];
    char slot[FM_GROUPED_NAME_PATH_MAX];

    /* 1. DATE FOLDERS suffix "_1221" in folder 107 -> preserved verbatim across all frames. */
    strcpy(path, "A:\\DCIM\\107_1221\\DSCF7001");
    assert(FM_GroupedName_allocBlock(path, sizeof path, 6, &cur, &blk) == 1);
    assert(strcmp(path, "A:\\DCIM\\107_1221\\DSCI7000") == 0);
    assert(memcmp(blk.suffix5, "_1221", 5) == 0);
    assert(FM_GroupedName_formatSlot(slot, sizeof slot, &blk, 'A', 5) == 1);
    assert(strcmp(slot, "A:\\DCIM\\107_1221\\DSCI7005") == 0);

    /* 2. Back-to-back shot on SAME day "_1221" -> monotonic guard bumps to 7010. */
    strcpy(path, "A:\\DCIM\\107_1221\\DSCF7002");
    assert(FM_GroupedName_allocBlock(path, sizeof path, 6, &cur, &blk) == 1);
    assert(strcmp(path, "A:\\DCIM\\107_1221\\DSCI7010") == 0);

    /* 3. Next day under DATE FOLDERS ("_1222" in same folder number 107) -> suffix changed,
     * monotonic guard resets cleanly instead of bumping past yesterday's end_file! */
    strcpy(path, "A:\\DCIM\\107_1222\\DSCF7001");
    assert(FM_GroupedName_allocBlock(path, sizeof path, 6, &cur, &blk) == 1);
    assert(strcmp(path, "A:\\DCIM\\107_1222\\DSCI7000") == 0);
    assert(memcmp(blk.suffix5, "_1222", 5) == 0);

    /* 4. End of day folder (7991 in 107_1222) -> returns 0 cleanly, never rolls to 108_1222. */
    strcpy(path, "A:\\DCIM\\107_1222\\DSCF7991");
    assert(FM_GroupedName_allocBlock(path, sizeof path, 4, &cur, &blk) == 0);
    assert(strcmp(path, "A:\\DCIM\\107_1222\\DSCF7991") == 0);

    /* 5. Non-DCF / out-of-range paths -> clean pass-through (return 0, path untouched). */
    const char *non_dcf[] = {
        "A:\\DCIM\\20261222\\DSCF0001", /* 8-digit folder name, not NNN+suffix5 */
        "A:\\DCIM\\099_1222\\DSCF0001", /* folder < 100 */
        "A:\\DCIM\\107_122\\DSCF7001",  /* short folder name */
        "A:\\CUSTOM\\107_1222\\DSCF7001", /* non-DCIM root */
    };
    for (unsigned int i = 0; i < sizeof non_dcf / sizeof non_dcf[0]; ++i) {
        strcpy(path, non_dcf[i]);
        assert(FM_GroupedName_allocBlock(path, sizeof path, 4, &cur, &blk) == 0);
        assert(strcmp(path, non_dcf[i]) == 0);
    }
}

static void test_runtime_hook_full_stack_rnum_reuse_and_midshot_toggle(void)
{
    unsigned char req[0x6000];
    char dst[0x270];
    uint16_t f_num = 0, file_num = 0;
    reset_env();
    FM_PictureNaming_setBracketGroupedNames(true);
    fake_shot_total = 4u;
    fake_shot_id = 100u;

    /* Shot 1 (RNum=1, shot_id=100, DATE FOLDERS 107_1222):
     * Frame 1 RAW -> DSCI7000; Frame 1 JPG -> reuses DSCI7000; Frame 2..4 JPG -> 7001..7003. */
    strcpy(stock_next_path, "A:\\DCIM\\107_1222\\DSCF7001");
    init_req(req, XPP_BKT_FILM_DRIVE, 2, 1, 1);
    memset(dst, 0, sizeof dst);
    assert(FM_PictureNaming_allocGroupedPath('A', dst, 0, req + XPP_BKT_REQ_DCF_ARG_OFF) == 0);
    assert(strcmp(dst, "A:\\DCIM\\107_1222\\DSCI7000") == 0);
    assert(memcmp(dst + XPP_BKT_DCF_DST_FOLDER_NAME_OFF, "107_1222", 8) == 0);
    memcpy(&f_num, dst + XPP_BKT_DCF_DST_FOLDER_NUM_OFF, 2);
    memcpy(&file_num, dst + XPP_BKT_DCF_DST_FILE_NUM_OFF, 2);
    assert(f_num == 107 && file_num == 7000);
    assert(set_file_calls == 1u && last_set_file == 7003u);

    /* User toggles grouped filenames OFF mid-shot: Frame 1 JPG and Frames 2..4 of shot_id=100
     * still finish their already-allocated block cleanly! */
    FM_PictureNaming_setBracketGroupedNames(false);
    memset(dst, 0, sizeof dst);
    assert(FM_PictureNaming_allocGroupedPath('A', dst, 0, req + XPP_BKT_REQ_DCF_ARG_OFF) == 0);
    assert(strcmp(dst, "A:\\DCIM\\107_1222\\DSCI7000") == 0);
    assert(stock_alloc_calls == 1);

    for (uint16_t cnum = 2; cnum <= 4; ++cnum) {
        char expected[FM_GROUPED_NAME_PATH_MAX];
        strcpy(expected, "A:\\DCIM\\107_1222\\DSCI7000");
        expected[24] = (char)('0' + (cnum - 1));
        init_req(req, XPP_BKT_FILM_DRIVE, 2, cnum, 1);
        memset(dst, 0, sizeof dst);
        assert(FM_PictureNaming_allocGroupedPath('A', dst, 0, req + XPP_BKT_REQ_DCF_ARG_OFF) == 0);
        assert(strcmp(dst, expected) == 0);
        memcpy(&file_num, dst + XPP_BKT_DCF_DST_FILE_NUM_OFF, 2);
        assert(file_num == 7000u + (cnum - 1u));
    }

    /* Shot 2 reuses RNum=1 after idle drain (new shot_id=101), while grouped is re-enabled:
     * must NOT reuse stale DSCI7000; allocates fresh DSCI7010..7013! */
    FM_PictureNaming_setBracketGroupedNames(true);
    fake_shot_id = 101u;
    strcpy(stock_next_path, "A:\\DCIM\\107_1222\\DSCF7004");
    init_req(req, XPP_BKT_FILM_DRIVE, 2, 1, 1);
    memset(dst, 0, sizeof dst);
    assert(FM_PictureNaming_allocGroupedPath('A', dst, 0, req + XPP_BKT_REQ_DCF_ARG_OFF) == 0);
    assert(strcmp(dst, "A:\\DCIM\\107_1222\\DSCI7010") == 0);
    assert(last_set_file == 7013u);

    /* 1-frame shot (total == 1) and stock FILM SIM BKT shot (total == 0) always pass through. */
    fake_shot_total = 1u;
    fake_shot_id = 102u;
    strcpy(stock_next_path, "A:\\DCIM\\107_1222\\DSCF7014");
    init_req(req, XPP_BKT_FILM_DRIVE, 1, 1, 2);
    memset(dst, 0, sizeof dst);
    assert(FM_PictureNaming_allocGroupedPath('A', dst, 0, req + XPP_BKT_REQ_DCF_ARG_OFF) == 0);
    assert(strcmp(dst, "A:\\DCIM\\107_1222\\DSCF7014") == 0);

    fake_shot_total = 0u;
    fake_shot_id = 0u;
    strcpy(stock_next_path, "A:\\DCIM\\107_1222\\DSCF7015");
    init_req(req, XPP_BKT_FILM_DRIVE, 2, 1, 3);
    memset(dst, 0, sizeof dst);
    assert(FM_PictureNaming_allocGroupedPath('A', dst, 0, req + XPP_BKT_REQ_DCF_ARG_OFF) == 0);
    assert(strcmp(dst, "A:\\DCIM\\107_1222\\DSCF7015") == 0);
}

int main(void)
{
    test_off_by_default_stock_passthrough();
    test_prefix_letters_skip_F();
    test_empty_banded_folder_and_10_alignment();
    test_end_of_folder_passthrough_no_manual_rollover();
    test_end_of_folder_runtime_hook_passthrough();
    test_date_folders_compatibility();
    test_runtime_hook_full_stack_rnum_reuse_and_midshot_toggle();
    return 0;
}
