/* XPP (X-T20) recipe QR scan backend: arm, poll for a decoded share URL,
 * disarm. No UI: a caller arms the scanner in shooting mode (REC), the
 * live-view observer copies decimated luma while armed, a worker task
 * detects and validates the QR code in the recipe-qr-import extension,
 * and poll hands back the URL text. Nothing runs and no heap memory is
 * held while not armed. */
#ifndef FM_RECIPE_QR_SCAN_XPP_H
#define FM_RECIPE_QR_SCAN_XPP_H

/* Arm the scanner. 0 once arming has started (the extension load completes
 * asynchronously), <0 on error. A refused timer leaves it armed: poll tries
 * again, and status says ERR_TIMER until the scanner runs. */
int FM_RecipeQrScan_start(void);
/* Disarm at once (the observer stops copying) and release everything the
 * supervisor holds: worker, scanner and the extension reference. */
void FM_RecipeQrScan_stop(void);
/* >0: length of a decoded recipe/settings URL, copied NUL-terminated into
 * url (capacity includes the terminator). 0: nothing decoded yet.
 * <0: error (not armed, bad arguments, or the URL does not fit). */
int FM_RecipeQrScan_poll(char *url, int capacity);
/* The part of the live picture the scanner reads, for the marks a page draws over live view: pixels of a slot of
 * slot_width x slot_rows, which fills the panel's width. 1 once a frame was scanned; 0 before, with *area untouched. */
struct FM_RecipeQrScanArea {
    unsigned int slot_width, slot_rows, x, y, width, height;
};
int FM_RecipeQrScan_area(struct FM_RecipeQrScanArea *area);
/* Health status while armed (for surfacing why nothing was scanned yet). */
enum FM_RecipeQrScanStatus {
    FM_QR_SCAN_ERR_TIMER = -5,
    FM_QR_SCAN_ERR_NO_FRAMES = -4,
    FM_QR_SCAN_ERR_LAYOUT = -3,
    FM_QR_SCAN_ERR_MEMORY = -2,
    FM_QR_SCAN_ERR_EXTENSION = -1,
    FM_QR_SCAN_OK = 0,
    FM_QR_SCAN_LOADING = 1,
};
int FM_RecipeQrScan_status(void);

/* Emulator probe block and host-request seam for tests without a UI
 * caller: the host writes `request` (1 start, 2 poll into `url`, 3 stop)
 * and the supervisor runs the API above in guest task context, reporting
 * through start_result/poll_result. Counters are maintained only while
 * armed. Layout is fixed for the host tests that mirror it. */
#define FM_QR_SCAN_URL_CAPACITY 3200
#define FM_QR_SCAN_REQUEST_NONE 0
#define FM_QR_SCAN_REQUEST_START 1
#define FM_QR_SCAN_REQUEST_POLL 2
#define FM_QR_SCAN_REQUEST_STOP 3

struct FM_RecipeQrScanProbe {
    unsigned int request;
    int start_result;
    int poll_result;
    unsigned int request_done;
    unsigned int armed;
    unsigned int want_armed;
    unsigned int extension_status;
    int extension_error;
    unsigned int worker_active;
    unsigned int scan_width;
    unsigned int scan_height;
    unsigned int held_bytes;
    unsigned int copies;
    unsigned int copy_refused;
    unsigned int frames_seen;
    unsigned int detections;
    unsigned int candidates;
    unsigned int results;
    unsigned int detect_ticks_last;
    unsigned int detect_ticks_max;
    unsigned int layout_refused;
    unsigned int last_width;
    unsigned int last_rows;
    unsigned int result_ready;
    int result_length;
    char url[FM_QR_SCAN_URL_CAPACITY];
    /* After url (offsets above are fixed): 0 = full-resolution center crop
     * (the production default), 1 = 2x2-decimated luma (test comparison). */
    unsigned int decimate_mode;
    unsigned int read_fail;
    unsigned int raw_fail;
    unsigned int crop_fallbacks; /* crop refused (heap), decimated created instead */
    unsigned int area_width;     /* what FM_RecipeQrScan_area reports; 0 while not scanning */
    unsigned int area_height;
    unsigned int arena_bytes;    /* the crop's pixels held in the still scratch; 0 on the heap */
};

extern volatile struct FM_RecipeQrScanProbe FM_RecipeQrScan_probe;

#endif
