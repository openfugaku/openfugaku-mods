/* The provider's surroundings for test_stock_numbering.py: every stock function goes to the stock code the check runs,
 * and the stock variables are copies the check keeps up to date. */
#include "../../folder.c"

uint8_t dcf_numbers[24], dcf_created[30];
uint8_t movie_state;

struct stock {
    int32_t (*volume_info_get)(uint32_t, uint32_t, void *);
    uint32_t (*volume_base_path_get)(uint32_t, const char *, char *);
    void (*dcf_folder_suffix_set)(const char *);
    void (*recf_save_entry_get)(void *);
    uint32_t (*volume_remaining_files_after_reserve)(uint32_t, uint32_t);
    uint32_t (*requested)(char *);
} stock;
int (*teardown)(void *context);

int32_t volume_info_get(uint32_t volume, uint32_t query, void *answer) { return stock.volume_info_get(volume, query, answer); }
uint32_t volume_base_path_get(uint32_t volume, const char *prefix, char *path) { return stock.volume_base_path_get(volume, prefix, path); }
void dcf_folder_suffix_set(const char *characters) { stock.dcf_folder_suffix_set(characters); }
uint32_t volume_remaining_files_after_reserve(uint32_t volume, uint32_t reserve) { return stock.volume_remaining_files_after_reserve(volume, reserve); }

void *recf_save_entry_get(void *picture, uint32_t volume, uint32_t type, uint32_t format, int32_t *entry)
{
    (void)volume, (void)type, (void)format, (void)entry;
    stock.recf_save_entry_get(picture);
    return picture;
}

int x70_lifetime_hold(int (*stop)(void *context), void *context)
{
    (void)context;
    teardown = stop;
    return 1;
}

static bool requested(char characters[FM_PICTURE_FOLDER_CHARACTERS]) { return stock.requested(characters); }
void start(void) { FM_PictureNaming_supplyFolder(requested); }

void power_on(void)
{
    supplied[0] = 0;
    start();
}

/* The entries as stock calls them. */
void name_still(void *picture) { int32_t entry; hook_recf_save_entry_get(picture, 0, 0, 0, &entry); }
uint32_t name_file(const char *prefix, char *path) { return hook_volume_base_path_get(0, prefix, path); }
uint32_t count_files(uint32_t reserve) { return hook_volume_remaining_files_after_reserve(0, reserve); }
