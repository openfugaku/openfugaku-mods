/* X-Processor 5: supplies the five characters of a new picture's folder (NOTES.md). Stock alone chooses the folder and
 * file numbers, creates the folder and writes the file. */
#include "api.h"
#include "fm_hook.h"
#include "folder.h"
#include "picture_naming_xp5_target.generated.h"
#include "x70_lifetime.h"

enum { NEWEST_FOLDER = 2, BOTH_SD_CARDS = 3 };          /* volume_info_get's query; stock's volume number */

static const struct FM_PictureNamingXp5_Numbers *const stock_numbers =
    (const void *)(uintptr_t)PICTURE_NAMING_XP5_DCF_NUMBERS;
static const struct FM_PictureNamingXp5_Folder *const stock_created =
    (const void *)(uintptr_t)PICTURE_NAMING_XP5_DCF_CREATED;

static FM_PictureFolderSource source;
static unsigned int choosing;                           /* a task is changing the characters */
static char supplied[FM_PICTURE_FOLDER_CHARACTERS];     /* the characters given last; none when the first is 0 */
static char stock_own[FM_PICTURE_FOLDER_CHARACTERS];    /* what stock had in place of them */
static const char *still_picture;                       /* the picture whose path stock is asking for */

static void copy(char *to, const char *from)
{
    for (unsigned int i = 0; i < FM_PICTURE_FOLDER_CHARACTERS; ++i)
        to[i] = from[i];
}

/* The characters in use are ours. SELECT FOLDER goes through stock's setter too, and then they are stock's again. */
static bool ours(void)
{
    return supplied[0] && FM_PictureNamingXp5_same(stock_numbers->last.characters, supplied);
}

static void supply(const char *characters)
{
    if (!ours())
        copy(stock_own, stock_numbers->last.characters);
    copy(supplied, characters);
    dcf_folder_suffix_set(supplied);
}

static void restore(void)
{
    if (ours())
        dcf_folder_suffix_set(stock_own);
    supplied[0] = 0;
}

/* The names are given on the tasks that ask here, so a file cannot become pending behind the answer. */
static bool file_pending(void)
{
    return FM_PictureNamingXp5_filePending(stock_numbers, stock_created);
}

static int stop(void *context)
{
    (void)context;
    __atomic_store_n(&source, 0, __ATOMIC_SEQ_CST);
    if (__atomic_exchange_n(&choosing, 1, __ATOMIC_SEQ_CST))
        return X70_LIFETIME_BUSY;
    const bool wait = ours() && file_pending();
    if (!wait)
        restore();
    __atomic_store_n(&choosing, 0, __ATOMIC_SEQ_CST);
    return wait ? X70_LIFETIME_BUSY : 0;
}

void FM_PictureNaming_supplyFolder(FM_PictureFolderSource folder)
{
    static int hold;
    if (hold <= 0)
        hold = x70_lifetime_hold(stop, 0);
    if (hold > 0)
        __atomic_store_n(&source, folder, __ATOMIC_SEQ_CST);
}

/* Stock numbers two SD cards from the higher one. */
static void newest_folder(uint32_t volume, struct FM_PictureNamingXp5_Folder *folder)
{
    const uint32_t first = volume == BOTH_SD_CARDS ? 0 : volume, last = volume == BOTH_SD_CARDS ? 1 : volume;
    *folder = (struct FM_PictureNamingXp5_Folder){0};
    for (uint32_t index = first; index <= last; ++index) {
        struct FM_PictureNamingXp5_Folder found;
        if (!volume_info_get(index, NEWEST_FOLDER, &found) && found.number > folder->number)
            *folder = found;
    }
}

/* last_only: act only when folder 999 is the newest. Two tasks may ask at once, a picture's path and the count for the
 * next one; the second leaves the characters as they are. */
static void choose(uint32_t volume, bool last_only)
{
    if (__atomic_exchange_n(&choosing, 1, __ATOMIC_SEQ_CST))
        return;
    const FM_PictureFolderSource ask = __atomic_load_n(&source, __ATOMIC_SEQ_CST);
    char requested[FM_PICTURE_FOLDER_CHARACTERS];
    const bool asked = ask && ask(requested), in_use = ours();
    if ((asked || in_use) && !file_pending()) {
        const char *characters = 0;
        struct FM_PictureNamingXp5_Folder newest;
        newest_folder(volume, &newest);
        if (!last_only || newest.number == FM_PictureNamingXp5_LAST_FOLDER)
            switch (FM_PictureNamingXp5_change(stock_numbers->last.characters, asked ? requested : 0, &newest, in_use, &characters)) {
            case FM_PictureNamingXp5_KEEP:
                break;
            case FM_PictureNamingXp5_SUPPLY:
                supply(characters);
                break;
            case FM_PictureNamingXp5_RESTORE:
                restore();
                break;
            }
    }
    __atomic_store_n(&choosing, 0, __ATOMIC_SEQ_CST);
}

/* The step that names a still, once for each of its files. RAW and JPEG share the path the first one got. */
static void *still(void *picture, uint32_t volume, uint32_t type, uint32_t format, int32_t *entry)
{
    __atomic_store_n(&still_picture, picture, __ATOMIC_RELEASE);
    void *result = FM_STOCK(recf_save_entry_get)(picture, volume, type, format, entry);
    __atomic_store_n(&still_picture, 0, __ATOMIC_RELEASE);
    return result;
}
FM_HOOK_ENTRY(recf_save_entry_get, still);

static uint32_t path_get(uint32_t volume, const char *prefix, char *path)
{
    /* A still passes the prefix in its own record, which tells it from a movie that starts at the same time. */
    const char *picture = __atomic_load_n(&still_picture, __ATOMIC_ACQUIRE);
    const int series = picture && prefix == picture + PICTURE_NAMING_XP5_STILL_PREFIX
                           ? *(const uint16_t *)(picture + PICTURE_NAMING_XP5_STILL_SERIES_NUMBER) : -1;
    const unsigned int movie = *(const volatile uint8_t *)(uintptr_t)PICTURE_NAMING_XP5_MOVIE_RECORD_STATE;
    if (path && FM_PictureNamingXp5_mayChange(series, movie))
        choose(volume, false);
    return FM_STOCK(volume_base_path_get)(volume, prefix, path);
}
FM_HOOK_ENTRY(volume_base_path_get, path_get);

/* Stock counts before it asks for a path. With other characters than folder 999's it finds no number left, although
 * that folder has room: then, and only then, the count is asked again with that folder's own. */
static uint32_t count_get(uint32_t volume, uint32_t reserve)
{
    uint32_t left = FM_STOCK(volume_remaining_files_after_reserve)(volume, reserve);
    if (!left) {
        choose(volume, true);
        left = FM_STOCK(volume_remaining_files_after_reserve)(volume, reserve);
    }
    return left;
}
FM_HOOK_ENTRY(volume_remaining_files_after_reserve, count_get);
