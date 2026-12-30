#ifndef FM_PLAYBACK_ENGINE_H
#define FM_PLAYBACK_ENGINE_H

#include <stdint.h>

/* Provisional backend contract. The catalog is enumerated when playback
 * opens. Keys identify the same entry for the lifetime of that catalog. All
 * callbacks run on the playback host's task and must return without waiting
 * for I/O. IDs are nonzero and private to a backend instance. */
enum FM_PlaybackKind { FM_PB_JPEG, FM_PB_RAW, FM_PB_JPEG_RAW, FM_PB_MOVIE };
enum FM_PlaybackGroupKind {
    FM_PB_NO_GROUP, FM_PB_BURST, FM_PB_AE_BRACKET, FM_PB_FILM_BRACKET, FM_PB_INTERVAL,
    FM_PB_EDITS
};
/* Bit 64 belongs to the model (FM_PB_PICK_HELD in fm_playback.h).
 *
 * A provisional record comes from a folder listing alone, before the file's
 * header was read. Its key, kind, bytes, file_number, directory and the
 * PROTECTED flag are final. Its captured is the file's write time (0 when
 * the listing has none), and its width, height, orientation, rating and
 * group fields are zero. The backend reads the header later and reports the
 * finished record through catalog_changes.
 *
 * UNGROUPED is set on the first frame of a group only and holds for the
 * whole group. */
enum FM_PlaybackFlags {
    FM_PB_PICK = 1, FM_PB_REJECT = 2, FM_PB_PROTECTED = 4, FM_PB_ERASED = 8,
    FM_PB_KEY = 16, FM_PB_UNGROUPED = 32, FM_PB_PROVISIONAL = 128
};

/* Civil capture time in seconds from 1970-01-01. Size is the encoded size,
 * saturating at UINT32_MAX. Dimensions describe the oriented picture. The
 * group index orders frames with the same tag. A zero tag permits gap-based
 * grouping for entries that still declare a group kind. In a tagged burst a
 * developed copy carries the index of the frame it was made from, or
 * FM_PB_INDEX_LOOSE when that frame is not known. edit_variant is 1..4
 * for a JPEG the RAW editor saved from its variant A..D, else 0; the host's
 * mark hooks set it, a backend leaves it 0. */
enum { FM_PB_VARIANTS = 4, FM_PB_INDEX_LOOSE = 0xffff };
struct FM_PlaybackEntry {
    uint32_t key, captured, bytes, group_tag;
    uint16_t file_number, directory, width, height, group_index;
    uint8_t kind, group_kind, orientation, flags, rating, edit_variant;
};

struct FM_PlaybackDetail {
    char film[24], recipe[24], shutter[12], aperture[8], iso[10], ev[8];
    char mode[18], lens[28], focal_length[10], drive[16], group_label[26];
    char image_size[12], quality[12];
    char grain[16], dynamic_range[10], white_balance[16], wb_shift[16];
    char color[8], highlight[8], shadow[8], sharpness[8], noise_reduction[8];
    char chrome_effect[16], clarity[8];
    char shutter_type[8], focus_mode[8], stabilization[8], flash[8];
    char focal_equivalent[18], lens_modulation[8], color_space[10];
    char dynamic_range_priority[8], long_exposure_nr[8];
    char raw_bits[12], jpeg_size[14], raw_size[14];
    /* The shown component's file name and its folder as on the card
     * ("DSCF0001.JPG", "100_FUJI"); empty when the backend does not know. */
    char file_name[14], folder[10];
    uint16_t movie_seconds;
    uint16_t af_x, af_y; /* Oriented normalized AF point [0,65535] (MakerNote 0x1023). */
    uint8_t has_af;
};

enum FM_PlaybackPurpose { FM_PB_THUMB, FM_PB_SCREEN, FM_PB_ZOOM };

/* Oriented normalized source box in [0,65535]. A zoom backend can decode a
 * low-resolution preview then a resized crop of this box. */
struct FM_PlaybackWindow { uint16_t x, y, width, height; };
struct FM_PlaybackPictureRequest {
    uint32_t key;
    struct FM_PlaybackWindow window;
    uint16_t width, height;
    uint8_t purpose, fill;
};

/* A surface is a host-compositor token, not storage owned by the UI. A
 * revision remains valid until cancel or the next successful poll of this
 * request. The compositor must retire its previous plane use before that
 * point. R/G/B histograms are optional, with FM_PB_HIST_BINS normalized bins
 * per channel (four code values each). */
enum { FM_PB_HIST_BINS = 64 };
struct FM_PlaybackPicture {
    uint32_t surface, revision;
    uint16_t width, height;
    uint8_t final, has_histogram;
    uint8_t histogram[3][FM_PB_HIST_BINS];
};

enum FM_PlaybackJobKind { FM_PB_PROTECT, FM_PB_RATE, FM_PB_ERASE, FM_PB_SAVE_RECIPE };
enum FM_PlaybackCapability {
    FM_PB_CAN_ERASE = 1u << 0, FM_PB_CAN_ERASE_JPEG = 1u << 1,
    FM_PB_CAN_ERASE_RAW = 1u << 2, FM_PB_CAN_PROTECT = 1u << 3,
    FM_PB_CAN_RATE = 1u << 4, FM_PB_CAN_LOAD_RECIPE = 1u << 5,
    /* A host with the camera's own editing screens hands a frame to them
     * instead of drawing it: the model records the request (Q on a frame and
     * the frame menu's EDIT, CROP, RESIZE and PLAY BACK MENU rows) and the host drives the stock
     * screens, closes the page for their duration and reopens it. The library
     * only carries the request; FM_Playback_takeHandoff names its frame. */
    FM_PB_CAN_HANDOFF_RAW = 1u << 6, FM_PB_CAN_HANDOFF_CROP = 1u << 7,
    /* The host plays a clip with the camera's movie engine while the page stays
     * on screen: the model keeps FM_PlaybackMovie, the host runs the engine. */
    FM_PB_CAN_PLAY_MOVIE = 1u << 8,
    /* More stock screens a frame can be handed to: RESIZE and the camera's PLAY BACK MENU. */
    FM_PB_CAN_HANDOFF_RESIZE = 1u << 9, FM_PB_CAN_HANDOFF_MENU = 1u << 10
};
/* A request erases one file. A RAW+JPEG frame requires a request for each
 * component. The component capabilities control whether those files can
 * also be erased individually from the UI.
 * Protection is the file's read-only attribute. Rating rewrites the
 * picture file and is unavailable unless explicitly advertised. */
enum FM_PlaybackErase { FM_PB_ERASE_FRAME, FM_PB_ERASE_JPEG, FM_PB_ERASE_RAW };
struct FM_PlaybackJob { uint32_t key; uint8_t kind, value; };
enum FM_PlaybackPoll { FM_PB_PENDING, FM_PB_READY, FM_PB_FAILED };

/* Allow a whole intermediate frame or use the destination geometry. A
 * rescale counts toward both the placement budget and the resize budget.
 * A zero-initialized capability keeps picture geometry static. Opacity is
 * optional; the host can move or resize an opaque placement without it. */
struct FM_PlaybackMotionBudget {
    uint16_t placements, resizes;
    uint8_t translate, opacity;
};

static inline int FM_Playback_motion_allowed(struct FM_PlaybackMotionBudget budget,
                                             unsigned moved, unsigned rescaled)
{
    return rescaled <= moved && moved <= budget.placements && rescaled <= budget.resizes &&
        (moved == rescaled || budget.translate);
}

/* The catalogue's order. By capture time (the default) a record whose
 * header is not read yet sorts by the time its file was written and may move
 * once the header arrives. By folder and file number, as the camera's own
 * playback, the order is final from the traversal on. */
enum FM_PlaybackOrder { FM_PB_ORDER_CAPTURED, FM_PB_ORDER_FILE };

/* The group strip's places: the ones across a 720-pixel screen and one past
 * each edge, so a step rolls a thumbnail in instead of leaving a hole. */
enum { FM_PB_STRIP_CELLS = 15 };

/* One place of the group strip, from the left; key 0 where the group has no
 * frame. surface is 0 until the thumbnail is there. */
struct FM_PlaybackStripCell {
    struct FM_PlaybackPictureRequest request;
    uint32_t surface, revision;
    uint16_t entry;
};

struct FM_PlaybackEngine {
    void *context;
    uint16_t capabilities;
    uint8_t order; /* enum FM_PlaybackOrder */
    /* Start a catalogue traversal. A poll can return up to capacity records
     * even when PENDING. READY ends traversal and consumes the ID, as does
     * FAILED. Output records are copied into caller storage. */
    uint32_t (*catalog_start)(void *context);
    enum FM_PlaybackPoll (*catalog_poll)(void *context, uint32_t id,
        struct FM_PlaybackEntry *entries, uint8_t capacity, uint8_t *written);
    void (*catalog_cancel)(void *context, uint32_t id);
    /* Optional. Records that changed after the traversal delivered them: a
     * provisional record whose header was read. Copies up to capacity
     * records, each change once, and returns the number copied; 0 when none
     * is waiting. Only keys the traversal delivered are reported. Valid from
     * a traversal's READY until the next catalog_start. From a changed
     * record the model takes captured, bytes, width, height, orientation,
     * kind, rating, the group fields and the PROTECTED and PROVISIONAL
     * flags; it keeps its other flags. A backend may hold changes back and
     * release them in batches, so the model can sort and group again once
     * per batch. */
    uint8_t (*catalog_changes)(void *context, struct FM_PlaybackEntry *entries, uint8_t capacity);
    /* Optional hint: the UI shows this provisional record now, so its header
     * should be read before others and its change released without waiting
     * for a batch. A backend keeps only the most recent hints. */
    void (*catalog_want)(void *context, uint32_t key);
    /* Optional: how many pictures or files the last completed traversal could
     * not represent, such as frames beyond the backend's table or listing
     * entries beyond its buffer. Read once when the traversal returns READY
     * and added to the model's omitted count, which shows its truncation
     * notice. NULL counts nothing. */
    uint32_t (*catalog_omitted)(void *context);
    /* Start is idempotent by key and may return 0 when the queue is full.
     * Poll is a nonconsuming cached lookup. An asynchronous provider bumps
     * detail_revision when a pending or refused request becomes available
     * for polling or retry, so layout only asks for cached results.
     * An immediate provider can omit detail_revision. */
    int (*detail_start)(void *context, uint32_t key);
    enum FM_PlaybackPoll (*detail_poll)(void *context, uint32_t key, struct FM_PlaybackDetail *detail);
    uint32_t (*detail_revision)(void *context);
    int (*slot_name)(void *context, uint8_t slot, char *name, uint32_t capacity);
    uint32_t (*request)(void *context, const struct FM_PlaybackPictureRequest *request);
    enum FM_PlaybackPoll (*picture)(void *context, uint32_t id, struct FM_PlaybackPicture *picture);
    void (*cancel)(void *context, uint32_t id);
    uint32_t (*submit)(void *context, const struct FM_PlaybackJob *job);
    /* Terminal results consume the job. The model updates metadata only on
     * success. The backend must enforce protection at the write boundary. */
    /* Stop any queued work after the current file. The current request is
     * still polled to its real terminal result. */
    void (*cancel_job)(void *context, uint32_t id);
    enum FM_PlaybackPoll (*job)(void *context, uint32_t id);
    /* Optional picture-plane dimming, from 0 (unchanged) to 255 (black).
     * Modal preview placements are excluded. */
    void (*dim_picture)(void *context, uint8_t amount);
    struct FM_PlaybackMotionBudget (*motion_budget)(void *context);
    /* Optional: declare the group strip's thumbnails as one picture, 66 pixels
     * a place and 40 high, that fills the element being laid out. The page
     * then keeps them out of the picture plane. */
    void (*strip_picture)(void *context, const struct FM_PlaybackStripCell *cells, uint8_t count);
};

#endif
