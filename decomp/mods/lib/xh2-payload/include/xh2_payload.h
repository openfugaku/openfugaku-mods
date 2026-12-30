#ifndef XH2_PAYLOAD_H
#define XH2_PAYLOAD_H
#include <stdint.h>
/* A payload file is this 64-byte header followed by a payload-mode build's
 * region image (decomp/tools/mod.py --mode payload), which is linked at
 * load_address. The card loader reads the image to load_address, checks its
 * CRC32 (IEEE), makes it visible to instruction fetch and calls start once,
 * then event for every UI event it receives. A payload with an idle entry
 * also runs between events: the loader's receive waits at most the
 * milliseconds idle last returned (1 before its first call), and calls idle
 * when that wait ends without an event. start also receives the loader's
 * services. tools/sd_boot/xh2_payload.py writes the header. */
#define XH2_PAYLOAD_MAGIC 0x4c325848u /* "XH2L" */
#define XH2_PAYLOAD_VERSION 3u

struct xh2_payload_header {
    unsigned int magic, version, header_size, image_size;
    uint64_t load_address;
    uint64_t start;  /* xh2_payload_start_fn */
    uint64_t event;  /* xh2_payload_event_fn */
    unsigned int image_crc32, reserved0;
    uint64_t idle;   /* xh2_payload_idle_fn, or 0 */
    unsigned int reserved[2];
};
_Static_assert(sizeof(struct xh2_payload_header) == 64, "payload header layout");

/* DRAM here powers up close to all ones. On some boots about 1.5-3% of the
 * bits come up zero, spread across every page; written data has far more.
 * A page holds power-up content when at most XH2_POWER_UP_ZERO_BITS of its
 * 32,768 bits are zero. The caller checks that the page is mapped. */
#define XH2_POWER_UP_ZERO_BITS 2048u

static inline int xh2_power_up_page(const volatile uint64_t *words)
{
    unsigned int zero = 0;
    for (unsigned int n = 0; n < 4096 / 8; ++n) {
        uint64_t x = ~words[n];
        x -= (x >> 1) & 0x5555555555555555ul;
        x = (x & 0x3333333333333333ul) + ((x >> 2) & 0x3333333333333333ul);
        x = (x + (x >> 4)) & 0x0f0f0f0f0f0f0f0ful;
        zero += (unsigned int)((x * 0x0101010101010101ul) >> 56);
        if (zero > XH2_POWER_UP_ZERO_BITS)
            return 0;
    }
    return 1;
}

/* Elsewhere, and on other boots, it powers up close to all zeros. The bits of a
 * page that differ from the most: ones among zeros, or zeros among ones. How
 * many there are differs from boot to boot, 0 to 339 were seen in a page, but
 * they lie evenly: a page with far more than its neighbors was written to. */
static inline unsigned int xh2_stray_bits(const volatile uint64_t *words)
{
    unsigned int ones = 0;
    for (unsigned int n = 0; n < 4096 / 8; ++n) {
        uint64_t x = words[n];
        x -= (x >> 1) & 0x5555555555555555ul;
        x = (x & 0x3333333333333333ul) + ((x >> 2) & 0x3333333333333333ul);
        x = (x + (x >> 4)) & 0x0f0f0f0f0f0f0f0ful;
        ones += (unsigned int)((x * 0x0101010101010101ul) >> 56);
    }
    return ones < 4u * 4096u ? ones : 8u * 4096u - ones;
}

/* Resident mailbox for host uploads into a checked span of the loader's run.
 * Its address is the xh2_loader_mailbox symbol in the exact resident build.
 * Host writes the request body, publishes sequence last, then sends K_Q.
 * Use acknowledged + 1 with no wrap and wait for its acknowledgement.
 * Keep sequence published through completion so a repeated Q cannot fall
 * through to SD. Clear it after a terminal phase to restore SD loading. */
#define XH2_UPLOAD_MAGIC 0x55324858u /* "XH2U" */
#define XH2_UPLOAD_VERSION 4u
#define XH2_UPLOAD_PIECE 0x10000u

enum xh2_upload_command {
    XH2_UPLOAD_PREPARE = 1, XH2_UPLOAD_START, XH2_UPLOAD_ABORT, XH2_UPLOAD_VERIFY,
    XH2_UPLOAD_PUBLISH, XH2_UPLOAD_ACTIVATE, XH2_UPLOAD_ACQUIRE,
};

enum xh2_upload_phase {
    XH2_UPLOAD_IDLE, XH2_UPLOAD_GRANTED, XH2_UPLOAD_RUNNING, XH2_UPLOAD_FINISHED,
    XH2_UPLOAD_ABORTED, XH2_UPLOAD_VERIFIED, XH2_UPLOAD_PUBLISHED, XH2_UPLOAD_STARTED,
    XH2_UPLOAD_ACQUIRED,
};

enum xh2_upload_result {
    XH2_UPLOAD_OK, XH2_UPLOAD_BAD_COMMAND, XH2_UPLOAD_BUSY, XH2_UPLOAD_BAD_GENERATION,
    XH2_UPLOAD_BAD_HEADER, XH2_UPLOAD_BAD_EXTENT, XH2_UPLOAD_USED_PAGE, XH2_UPLOAD_BAD_CRC,
    XH2_UPLOAD_BAD_PHASE, XH2_UPLOAD_BAD_CONTEXT,
};

/* Each direction owns separate cache lines. PREPARE takes generation 0;
 * Later commands name the generation published with the grant and carry the
 * identical header, except ABORT. Send VERIFY or ABORT only
 * after transport is known quiescent and the bulk destination is restored.
 * Keep the image unchanged after VERIFY succeeds. PUBLISH synchronizes the
 * code, ACQUIRE synchronizes the receiver, START checks the core and enters
 * the image, and ACTIVATE enables event and idle dispatch.
 * On uncertain completion leave the grant in place. ABORT only applies
 * before an entry attempt. */
struct xh2_upload_request {
    unsigned int sequence, command, generation, reserved[13];
    struct xh2_payload_header header;
};

struct xh2_upload_response {
    unsigned int magic, version, size, acknowledged;
    unsigned int phase, result, generation, padded_bytes;
    uint64_t address;
    unsigned int image_crc32;
    int start_result;
    uint64_t acquired_core, entry_core; /* Raw MPIDR_EL1 values. */
};

struct xh2_upload_mailbox {
    struct xh2_upload_request request;
    struct xh2_upload_response response;
};

_Static_assert(sizeof(struct xh2_upload_request) == 128, "upload request layout");
_Static_assert(sizeof(struct xh2_upload_response) == 64, "upload response layout");
_Static_assert(sizeof(struct xh2_upload_mailbox) == 192, "upload mailbox layout");

/* The overlay: stock's display task encodes each UI frame into one of its two
 * overlay sets (layer 0 on the rear screen) and installs it through
 * vglib_install_osd_buffers, whose addresses the vsync handler loads into the
 * display controller. An RLE overlay is rows at a 3,648-byte stride with a
 * u16 byte count per row in its length table (601 rows). */
enum xh2_payload_ui_event {
    XH2_PAYLOAD_Q_RECEIVED = 1,
    XH2_PAYLOAD_Q_FORWARDED,
    XH2_PAYLOAD_Q_CONSUMED,
    XH2_PAYLOAD_Q_STOCK_RETURN,
};
typedef void (*xh2_payload_ui_observer)(unsigned int kind, unsigned int ticks,
                                        unsigned int id, unsigned int parameter);
struct xh2_payload_ui_status {
    unsigned int receive_entries, idle_entries, idle_returns, stock_presents;
    unsigned int q_received, q_forwarded, q_consumed, last_q_id;
    int last_idle_result;
    unsigned int reserved[3];
};
_Static_assert(sizeof(struct xh2_payload_ui_status) == 48, "UI status layout");

enum xh2_payload_write_phase {
    XH2_PAYLOAD_WRITE_IDLE = 0,
    XH2_PAYLOAD_WRITE_PENDING,
    XH2_PAYLOAD_WRITE_COMPLETE,
    XH2_PAYLOAD_WRITE_REJECTED,
};
struct xh2_payload_write_status {
    uint64_t ticket, result;
    unsigned int phase;
    int submit_result;
};
_Static_assert(sizeof(struct xh2_payload_write_status) == 24, "write status layout");

struct xh2_payload_services {
    unsigned int version, size;
    /* Installs the overlay rows at rle with the row byte counts at lengths for
     * layer 0, through stock's routine on the caller's task; the display
     * controller takes them at a vertical blank. From the first call until
     * release, stock's own presents are encoded but not installed, when the
     * loader could hook them (its status records whether). Returns 0. */
    int (*show)(uint64_t rle, uint64_t lengths);
    /* Installs stock's last present again and gives the overlay back. */
    void (*release)(void);
    /* UI task only. The observer must return promptly without waiting or
     * changing event dispatch. It sees Q reception/disposition and the next
     * receive entry after forwarding Q. That entry witnesses stock UI loop
     * progress, not that a menu painted. Dispatch starts only when running
     * (after ACTIVATE for USB loading). Registration/activation during an
     * event may expose its disposition without a prior receipt. Cleared
     * before payload reclamation. */
    void (*set_ui_observer)(xh2_payload_ui_observer observer);
    /* UI task only. Counters wrap at 32 bits; presents count stock overlay
     * installation calls, not sensor frames or display scanout completion. */
    void (*read_ui_status)(struct xh2_payload_ui_status *status);
    /* UI task only. Post one immutable, nonempty checkpoint buffer. Returns
     * a new boot-wide ticket, including for a stock rejection. Zero refuses
     * a busy service, null/empty input or exhausted tickets. Keep the buffer
     * alive until the ticket is terminal. */
    uint64_t (*write_file)(const char *path, const void *buffer, unsigned int bytes);
    /* UI task only. Snapshot the latest ticket. REJECTED means no request
     * was queued. COMPLETE includes stock callback errors in result. Zero
     * callback result witnesses stock write completion, not media durability. */
    void (*read_write_status)(struct xh2_payload_write_status *status);
    /* UI task only, from the event entry. The message being dispatched ({u32 id, u32 param,
     * 64-byte payload}); Null outside an event. Present when size covers it. 5.33 instax saves
     * real key presses from it and re-posts them with stock ui_post_event; rewriting the message
     * in place does not work (its payload points at stock's key buffer). */
    volatile unsigned int *(*current_message)(void);
};
#define XH2_PAYLOAD_SERVICES_VERSION 3u

/* Called once on UI task 1 after loading; ticks is the kernel tick (100 Hz). */
typedef int (*xh2_payload_start_fn)(unsigned int ticks,
                                    const struct xh2_payload_services *services);
/* Called for each event received on UI task 1 (id with phase bits, the low
 * parameter word). A nonzero return consumes the event. */
typedef int (*xh2_payload_event_fn)(unsigned int id, unsigned int param, unsigned int ticks);
/* Called on UI task 1 when no event arrived within the last wait. Returns the
 * next wait in milliseconds; 0 or less waits for the next event only, as
 * stock does. */
typedef int (*xh2_payload_idle_fn)(unsigned int ticks);
/* Returned by idle once the payload has finished and nothing in flight uses
 * its memory (no file write still reads a buffer or will call back into it):
 * the loader stops calling it, gives the overlay back if the payload still
 * holds it, reclaims its memory and loads it afresh on the next Q press.
 * If a resident service write is still pending, the loader keeps its last
 * finite wait and calls idle again so the payload can check completion. */
#define XH2_PAYLOAD_FINISHED (-1)
#endif
