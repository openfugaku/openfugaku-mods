#include <stdio.h>
#include <string.h>

#include "fm_gpt_partition.h"

#define FALLBACK 0x1234u
static unsigned char disk[8][512];
static int fail_at = -1, reads;
static int failed;

static int read(void *context, unsigned int lba, unsigned char *sector)
{
    (void)context;
    reads++;
    if ((int)lba == fail_at || lba >= 8)
        return 2;
    memcpy(sector, disk[lba], 512);
    return 0;
}

static void put(unsigned char *p, unsigned int v)
{
    p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24;
}

static void reset(void)
{
    memset(disk, 0, sizeof disk);
    fail_at = -1;
    reads = 0;
}

static void protective(void)
{
    disk[0][0x1c2] = 0xee;
    memcpy(disk[1], "EFI PART", 8);
    put(disk[1] + 72, 2);
    put(disk[1] + 84, 128);
}

/* entry n of the entry sector: guid first dword and first LBA */
static void entry(unsigned int n, unsigned int guid, unsigned int lo, unsigned int hi)
{
    put(disk[2] + n * 128, guid);
    put(disk[2] + n * 128 + 32, lo);
    put(disk[2] + n * 128 + 36, hi);
}

static void expect(const char *name, unsigned int want)
{
    unsigned char sector[512];
    memcpy(sector, disk[0], 512);
    unsigned int got = FM_GptPartitionStart(sector, FALLBACK, read, 0);
    if (got != want) {
        printf("%s: got %#x, want %#x\n", name, got, want);
        failed = 1;
    }
}

int main(void)
{
    reset(); disk[0][0x1c2] = 0x0c; expect("MBR disk", FALLBACK);
    if (reads) { puts("MBR disk must not read"); failed = 1; }
    reset(); expect("bare volume", FALLBACK);
    reset(); protective(); entry(0, 0xebd0a0a2u, 2048, 0); expect("first entry", 2048);
    reset(); protective(); entry(0, 0xc12a7328u, 34, 0); entry(1, 0xebd0a0a2u, 4096, 0); expect("reserved then data", 4096);
    reset(); protective(); entry(3, 0xebd0a0a2u, 8192, 0); expect("fourth entry", 8192);
    reset(); protective(); disk[1][0] = 'X'; entry(0, 0xebd0a0a2u, 2048, 0); expect("bad signature", FALLBACK);
    reset(); protective(); put(disk[1] + 84, 0); entry(0, 0xebd0a0a2u, 2048, 0); expect("entry size 0", FALLBACK);
    reset(); protective(); put(disk[1] + 84, 513); entry(0, 0xebd0a0a2u, 2048, 0); expect("entry size 513", FALLBACK);
    reset(); protective(); entry(0, 0xebd0a0a2u, 2048, 1); expect("start above 2 TiB", FALLBACK);
    reset(); protective(); entry(0, 0xebd0a0a2u, 0, 0); expect("start 0", FALLBACK);
    reset(); protective(); entry(0, 0xebd0a0a2u, 2048, 0); fail_at = 1; expect("header read fails", FALLBACK);
    reset(); protective(); entry(0, 0xebd0a0a2u, 2048, 0); fail_at = 2; expect("entry read fails", FALLBACK);
    reset(); protective(); put(disk[1] + 84, 512); entry(0, 0xc12a7328u, 34, 0); expect("only entry not data", FALLBACK);
    reset(); protective(); put(disk[1] + 84, 300); put(disk[2] + 300, 0xebd0a0a2u); put(disk[2] + 332, 7); expect("entry crossing the sector", FALLBACK);
    return failed;
}
