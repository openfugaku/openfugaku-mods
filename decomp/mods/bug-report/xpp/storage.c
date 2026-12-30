/* One bounded TAR buffer is leased for one lib/cardio whole-file write. */
#include <stdint.h>
#include <string.h>
#include "fm_cardio.h"
#include "x70_spare_memory.h"
#include "fm_xpp_graphics_lease.h"
#include "port.h"

extern unsigned char *volatile storage_context_slot;
extern const volatile unsigned int report_sd_card_present_state;

enum { SDHCI_CARD_INSERTED = 1u << 16, SDHCI_CARD_LOCKED = 1u << 19 };
extern int dispatch_delay_request(int);

static const char FM_report_folder[] = "FUJIMOD\\REPORTS";
static struct FM_CardioJob FM_report_io;
static struct FM_CardioEntry FM_report_existing;
static char *FM_report_archive;
static unsigned int FM_report_archive_used;
static unsigned int FM_report_media_epoch;
static int FM_report_refused;
static int FM_report_archive_retained;

/* The media task publishes these fields after reading the mounted filesystem.
 * Offsets are checked against the X-T20 2.11 volume-information copy. */
static int FM_ReportMountedStatus(unsigned int bytes)
{
    const volatile unsigned char *context = storage_context_slot;
    unsigned int present_state = report_sd_card_present_state;
    unsigned int flags, cluster_bytes, free_low, free_high;
    uint64_t required;

    if (!(present_state & SDHCI_CARD_INSERTED) || !context ||
        *(const volatile int *)(context + XPP_REPORT_MEDIA_DEVICE) < 0)
        return FM_REPORT_NO_SD_CARD;
    flags = context[XPP_REPORT_MEDIA_FLAGS];
    if ((present_state & SDHCI_CARD_LOCKED) || (flags & XPP_REPORT_MEDIA_READ_ONLY))
        return FM_REPORT_SD_CARD_LOCKED;
    if (flags & XPP_REPORT_MEDIA_UNAVAILABLE) return FM_REPORT_SD_CARD_ERROR;
    cluster_bytes = *(const volatile unsigned int *)(context + XPP_REPORT_CLUSTER_BYTES);
    if (!cluster_bytes || (cluster_bytes & (cluster_bytes - 1))) return FM_REPORT_SD_CARD_ERROR;
    free_high = *(const volatile unsigned int *)(context + XPP_REPORT_FREE_HIGH);
    free_low = *(const volatile unsigned int *)(context + XPP_REPORT_FREE_LOW);
    /* Cluster rounding, both possible directories and directory growth. */
    required = (uint64_t)bytes + 4ull * cluster_bytes;
    if (!free_high && required > free_low) return FM_REPORT_SD_CARD_FULL;
    return 0;
}

int FM_ReportSdCardStatus(unsigned int bytes)
{
    if (!FM_Cardio_ready()) return FM_REPORT_NO_SD_CARD;
    return FM_ReportMountedStatus(bytes);
}

static int FM_ReportWaitForStorage(unsigned int bytes)
{
    unsigned int attempt;
    for (attempt = 0; attempt < 100; ++attempt) {
        int status = FM_ReportSdCardStatus(bytes);
        if (status) return status;
        if (!FM_ReportMenuOpen()) return FM_REPORT_SD_CARD_ERROR;
        if (!FM_Cardio_busy() && !FM_Cardio_stockBusy()) return 0;
        /* Listing itself starts the stock media quiet interval. Yield the
         * report task while lib/cardio waits for the next admission window. */
        dispatch_delay_request(50);
    }
    return FM_REPORT_SD_CARD_ERROR;
}

static int FM_ReportWait(void)
{
    while (FM_report_io.state == FM_CARDIO_BUSY) {
        (void)FM_Cardio_busy(); /* also services the shared watchdog */
        dispatch_delay_request(20);
    }
    if (FM_report_io.state != FM_CARDIO_DONE) return FM_REPORT_SD_CARD_ERROR;
    return 0;
}

int FM_ReportReserveArchive(char **buffer)
{
    if (FM_report_archive_retained) return FM_REPORT_SD_CARD_ERROR;
    FM_report_archive = x70_spare_memory_reserve(report_total_bytes, 64);
    if (!FM_report_archive) return FM_REPORT_NO_MEMORY;
    FM_report_archive_used = 0;
    *buffer = FM_report_archive;
    return 0;
}

int report_storage_open(void)
{
    int status;
    unsigned int candidate;
    char name[13], hex[9];

    status = FM_ReportSdCardStatus(report_total_bytes);
    if (status) return status;
    FM_report_media_epoch = FM_Cardio_mediaEpoch();
    candidate = (report_ticks ^ ++report_serial) & 0x0fffffffu;
    while (report_open_probes < 64) {
        status = FM_ReportWaitForStorage(report_total_bytes);
        if (status) return status;
        ++report_open_probes;
        report_hex(hex, candidate++ & 0x0fffffffu);
        name[0] = 'R';
        memcpy(name + 1, hex + 1, 7);
        memcpy(name + 8, ".TAR", 5);
        if (FM_Cardio_listAll(&FM_report_io, FM_report_folder, name, &FM_report_existing, 1))
            return FM_REPORT_SD_CARD_ERROR;
        if (FM_ReportWait()) return FM_REPORT_SD_CARD_ERROR;
        if (!FM_report_io.count) {
            strcpy(report_path, "A:\\FUJIMOD\\REPORTS\\");
            strcpy(report_path + strlen(report_path), name);
            return 0;
        }
    }
    return FM_REPORT_SD_CARD_ERROR;
}

int report_storage_write(const void *data, unsigned int bytes)
{
    char *destination = FM_report_archive + FM_report_archive_used;
    if (bytes > report_total_bytes - FM_report_archive_used) return FM_REPORT_SD_CARD_ERROR;
    /* screen.bmp was composed directly after its TAR header. */
    if (destination != data) memcpy(destination, data, bytes);
    FM_report_archive_used += bytes;
    return 0;
}

/* Also runs on the media task. Only read the mounted-volume and menu state
 * there. The shared execution gate checks removal and holds the job live. */
static int FM_ReportProceed(struct FM_CardioJob *job)
{
    int status = FM_ReportMountedStatus(job->length);
    if (!status && !FM_ReportMenuOpen()) status = FM_REPORT_SD_CARD_ERROR;
    FM_report_refused = status;
    return !status;
}

int report_storage_close(int failed)
{
    int status = failed;
    if (!status) {
        status = FM_ReportWaitForStorage(report_total_bytes);
        if (!status && FM_report_media_epoch != FM_Cardio_mediaEpoch())
            status = FM_REPORT_NO_SD_CARD;
        if (!status && FM_report_archive_used != report_total_bytes)
            status = FM_REPORT_SD_CARD_ERROR;
        if (!status) {
            FM_report_refused = 0;
            status = FM_Cardio_writeChecked(&FM_report_io,
                FM_CardioEpochMedium(FM_report_media_epoch), FM_report_folder,
                report_path + strlen(report_path) - 12, FM_report_archive, FM_report_archive_used,
                FM_ReportProceed, 0);
            if (status) {
                status = FM_REPORT_SD_CARD_ERROR;
            } else {
                status = FM_ReportWait();
                if (FM_report_refused) status = FM_report_refused;
                /* A lost native request may still hold this DMA source. */
                if (FM_report_io.lost || FM_report_io.status == FM_CARDIO_TIMED_OUT)
                    FM_report_archive_retained = 1;
            }
        }
    }
    return status;
}

void FM_ReportReleaseArchive(void)
{
    if (FM_report_archive && !FM_report_archive_retained &&
        FM_XppGraphics_releaseLease(FM_report_archive))
        FM_report_archive_retained = 1;
    if (!FM_report_archive_retained) FM_report_archive = 0;
}
