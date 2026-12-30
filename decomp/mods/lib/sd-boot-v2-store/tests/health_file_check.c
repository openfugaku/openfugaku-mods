/* Host checks of HEALTH.JSN's codec and its file round trip over an
 * in-memory file system. */
#include "fm_boot_health_file.h"
#include "memory_files.h"

static struct FM_BootHealth record(int slot, int gen, int open, int unclean)
{
    struct FM_BootHealth health = {1, slot, gen, open, unclean};
    return health;
}

static void codec_round_trip_and_rejection(void)
{
    char text[FM_BOOT_HEALTH_TEXT_SIZE];
    struct FM_BootHealth health = record(1, 2147483647, 1, 1000), back;
    int length = FM_BootHealth_format(&health, text, sizeof text);
    /* The longest record fits the one size, padded to a final newline. */
    CHECK(length == FM_BOOT_HEALTH_RECORD_SIZE);
    CHECK(text[FM_BOOT_HEALTH_RECORD_SIZE - 1] == '\n');
    FM_BootHealth_parse(text, length, &back);
    CHECK(back.present && back.slot == 1 && back.gen == 2147483647 &&
          back.open == 1 && back.unclean == 1000);
    health = record(0, 0, 0, 0);
    CHECK(FM_BootHealth_format(&health, text, sizeof text) == FM_BOOT_HEALTH_RECORD_SIZE);
    FM_BootHealth_parse(text, FM_BOOT_HEALTH_RECORD_SIZE, &back);
    CHECK(back.present && back.slot == 0 && back.gen == 0 && !back.open && !back.unclean);
    CHECK(FM_BootHealth_format(&health, text, FM_BOOT_HEALTH_RECORD_SIZE - 1) < 0);
    health = record(1, 2147483647, 1, 1000);
    static const char *const rejected[] = {
        "", "{", "{}",
        "{\"slot\":\"c\",\"gen\":1,\"open\":true,\"unclean\":0}",
        "{\"slot\":\"a\",\"gen\":-1,\"open\":true,\"unclean\":0}",
        "{\"slot\":\"a\",\"gen\":1,\"open\":true}",
        "{\"slot\":\"a\",\"gen\":1,\"open\":true,\"unclean\":0,\"extra\":1}",
        "{\"slot\":\"a\",\"gen\":1,\"open\":true,\"unclean\":1001}",
    };
    unsigned int index;
    for (index = 0; index < sizeof rejected / sizeof *rejected; ++index) {
        back.present = 1;
        FM_BootHealth_parse(rejected[index], (int)strlen(rejected[index]), &back);
        CHECK(!back.present);
    }
    health.present = 0;
    CHECK(FM_BootHealth_format(&health, text, sizeof text) < 0);
}

static void file_round_trip(void)
{
    static const char path[] = "FUJIMOD/SYSTEM/XE2S-111/HEALTH.JSN";
    struct x70_ota_store store;
    struct FM_BootHealth health = record(0, 4, 1, 2), back;
    memset(files, 0, sizeof files);
    memset(&store, 0, sizeof store);
    store.files = &memory_ops;
    store.base = "";
    store.firmware = "XE2S-111";

    back.present = 1;
    CHECK(FM_BootHealth_read(&store, &back) == 0 && !back.present);
    CHECK(FM_BootHealth_write(&store, &health) == 0);
    CHECK(find(path) != 0);
    CHECK(FM_BootHealth_read(&store, &back) == 0);
    CHECK(back.present && back.slot == 0 && back.gen == 4 && back.open && back.unclean == 2);

    /* An interrupted replace left only the complete temporary. */
    CHECK(memory_rename(0, path, "FUJIMOD/SYSTEM/XE2S-111/HEALTH.JS~") == 0);
    CHECK(FM_BootHealth_read(&store, &back) == 0 && back.present && back.gen == 4);
    CHECK(find(path) != 0);

    /* A torn file and an oversized file count nothing. */
    put(path, "{\"slot\":\"a\",\"ge");
    back.present = 1;
    CHECK(FM_BootHealth_read(&store, &back) == 0 && !back.present);
    memory_remove(0, path);
    {
        char large[200];
        memset(large, ' ', sizeof large - 1);
        large[sizeof large - 1] = 0;
        put(path, large);
    }
    back.present = 1;
    CHECK(FM_BootHealth_read(&store, &back) == 0 && !back.present);

    /* A read error is reported, not taken for a missing record. */
    CHECK(FM_BootHealth_write(&store, &health) == 0);
    fail_reads = 1;
    CHECK(FM_BootHealth_read(&store, &back) < 0);
    fail_reads = 0;

    /* Base prefixes join with one separator. */
    store.base = "card/";
    CHECK(FM_BootHealth_write(&store, &health) == 0);
    CHECK(find("card/FUJIMOD/SYSTEM/XE2S-111/HEALTH.JSN") != 0);
}

int main(void)
{
    codec_round_trip_and_rejection();
    file_round_trip();
    if (failures) return 1;
    printf("PASS\n");
    return 0;
}
